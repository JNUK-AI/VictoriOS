#include "victorios/xcu/ShellCore.hpp"
#include "victorios/xcu/XcuFsCore.hpp"
#include "victorios/xcu/XcuProgCore.hpp"
#include "victorios/xcu/XcuSearchCore.hpp"
#include "victorios/xcu/XcuTextCore.hpp"

#include <gtest/gtest.h>
#include <string>

TEST(XcuCoreTest, ShellLexerDecodesOperatorsQuotesAndRedirections)
{
    using victorios::xcu::lexShellLine;
    using victorios::xcu::ShellToken;
    using victorios::xcu::ShellTokKind;

    ShellToken toks[32] { };
    EXPECT_EQ(lexShellLine(nullptr, 10U, toks, 32U), 0U);
    EXPECT_EQ(lexShellLine("echo", 4U, nullptr, 32U), 0U);
    EXPECT_EQ(lexShellLine("echo", 4U, toks, 0U), 0U);

    const std::string line
        = "echo 'a b' \"c\\nd\" $'e\\nf' 2>&1 >>out <<EOF <in <&0 | grep x && (true; false) || cat & # comment\n";
    const size_t n = lexShellLine(line.c_str(), line.size(), toks, 32U);
    ASSERT_GT(n, 15U);
    EXPECT_EQ(toks[0].kind, ShellTokKind::Word);
    EXPECT_EQ(std::string(toks[0].start, toks[0].len), "echo");
    EXPECT_EQ(toks[4].kind, ShellTokKind::RedirDupOut);
    EXPECT_EQ(toks[4].fd, 2);
    EXPECT_EQ(toks[5].kind, ShellTokKind::Word);
    EXPECT_EQ(toks[6].kind, ShellTokKind::RedirAppend);
    EXPECT_EQ(toks[8].kind, ShellTokKind::RedirHeredoc);
    EXPECT_EQ(toks[10].kind, ShellTokKind::RedirIn);
    EXPECT_EQ(toks[12].kind, ShellTokKind::RedirDupIn);
    EXPECT_EQ(toks[14].kind, ShellTokKind::Pipe);
    EXPECT_EQ(toks[n - 1U].kind, ShellTokKind::Newline);

    const std::string simple = "cmd >file\\ 1";
    const size_t sn          = lexShellLine(simple.c_str(), simple.size(), toks, 8U);
    ASSERT_EQ(sn, 3U);
    EXPECT_EQ(toks[1].kind, ShellTokKind::RedirOut);
}

TEST(XcuCoreTest, ShellAnsiCStringAndArithmeticAndParamWork)
{
    using victorios::xcu::decodeAnsiCString;
    using victorios::xcu::evalShellArith;
    using victorios::xcu::isPosixSpecialBuiltin;
    using victorios::xcu::ParamOp;
    using victorios::xcu::ParamSpec;
    using victorios::xcu::parseParamExpansion;

    char buf[64] { };
    EXPECT_EQ(decodeAnsiCString(nullptr, 4U, buf, sizeof(buf)), 0U);
    EXPECT_EQ(decodeAnsiCString("abc", 3U, nullptr, 0U), 0U);
    const std::string esc = "\\a\\b\\e\\f\\n\\r\\t\\v\\\\\\'\\\"\\x41\\102\\q\\x";
    const size_t len      = decodeAnsiCString(esc.c_str(), esc.size(), buf, sizeof(buf));
    EXPECT_EQ(len, 16U);
    EXPECT_EQ(buf[0], '\a');
    EXPECT_EQ(buf[11], 'A');
    EXPECT_EQ(buf[12], 'B');
    EXPECT_EQ(buf[13], '\\');
    EXPECT_EQ(buf[14], 'q');
    EXPECT_EQ(buf[15], 'x');

    int64_t val = 0;
    EXPECT_FALSE(evalShellArith(nullptr, val));
    EXPECT_FALSE(evalShellArith("", val));
    EXPECT_FALSE(evalShellArith("1/0", val));
    EXPECT_FALSE(evalShellArith("1%0", val));
    EXPECT_FALSE(evalShellArith("1<<64", val));
    EXPECT_FALSE(evalShellArith("(1+2", val));
    EXPECT_FALSE(evalShellArith("abc", val));
    EXPECT_FALSE(evalShellArith("0x", val));
    EXPECT_TRUE(evalShellArith("0x10 + 010 + (3 * 4) - 2", val) && val == 34);
    EXPECT_TRUE(evalShellArith("!0 && (~0 == -1) || (1 > 2)", val) && val == 1);
    EXPECT_TRUE(evalShellArith("(1 << 4) >> 2", val) && val == 4);
    EXPECT_TRUE(evalShellArith("(5 ^ 3) & 7 | 8", val) && val == 14);
    EXPECT_TRUE(evalShellArith("(2 <= 2) && (3 >= 2) && (2 < 3) && (2 != 3)", val) && val == 1);
    EXPECT_TRUE(evalShellArith("-(+5) + 10 / 2 + 7 % 4", val) && val == 3);

    ParamSpec spec { };
    EXPECT_FALSE(parseParamExpansion(nullptr, 0U, spec));
    EXPECT_FALSE(parseParamExpansion("", 0U, spec));
    EXPECT_FALSE(parseParamExpansion("+", 1U, spec));
    EXPECT_FALSE(parseParamExpansion("#a:b", 4U, spec));
    EXPECT_FALSE(parseParamExpansion("a!b", 3U, spec));
    EXPECT_TRUE(parseParamExpansion("HOME", 4U, spec) && spec.op == ParamOp::Plain && spec.nameLen == 4U);
    EXPECT_TRUE(parseParamExpansion("#HOME", 5U, spec) && spec.op == ParamOp::Length);
    EXPECT_TRUE(parseParamExpansion("?", 1U, spec) && spec.op == ParamOp::Plain && spec.nameLen == 1U);
    EXPECT_TRUE(parseParamExpansion("A:-def", 6U, spec) && spec.op == ParamOp::DefaultIfEmpty && spec.wordLen == 3U);
    EXPECT_TRUE(parseParamExpansion("A-def", 5U, spec) && spec.op == ParamOp::DefaultIfUnset);
    EXPECT_TRUE(parseParamExpansion("A:=def", 6U, spec) && spec.op == ParamOp::AssignIfEmpty);
    EXPECT_TRUE(parseParamExpansion("A:?err", 6U, spec) && spec.op == ParamOp::ErrorIfEmpty);
    EXPECT_TRUE(parseParamExpansion("A:+alt", 6U, spec) && spec.op == ParamOp::AltIfSet);
    EXPECT_TRUE(parseParamExpansion("A#p", 3U, spec) && spec.op == ParamOp::TrimPrefixShort);
    EXPECT_TRUE(parseParamExpansion("A##p", 4U, spec) && spec.op == ParamOp::TrimPrefixLong);
    EXPECT_TRUE(parseParamExpansion("A%s", 3U, spec) && spec.op == ParamOp::TrimSuffixShort);
    EXPECT_TRUE(parseParamExpansion("A%%s", 4U, spec) && spec.op == ParamOp::TrimSuffixLong);

    EXPECT_FALSE(isPosixSpecialBuiltin(nullptr));
    EXPECT_FALSE(isPosixSpecialBuiltin(""));
    EXPECT_FALSE(isPosixSpecialBuiltin("echo"));
    EXPECT_TRUE(isPosixSpecialBuiltin(":"));
    EXPECT_TRUE(isPosixSpecialBuiltin("."));
    EXPECT_TRUE(isPosixSpecialBuiltin("set"));
    EXPECT_TRUE(isPosixSpecialBuiltin("export"));
    EXPECT_TRUE(isPosixSpecialBuiltin("trap"));
    EXPECT_TRUE(isPosixSpecialBuiltin("unset"));
}

TEST(XcuCoreTest, FsCoreParsesChmodDdLsModeBasenameAndDirname)
{
    using victorios::xcu::computeBasename;
    using victorios::xcu::computeDirname;
    using victorios::xcu::formatLsMode;
    using victorios::xcu::parseChmodMode;
    using victorios::xcu::parseDdSize;

    uint32_t outMode = 0U;
    EXPECT_FALSE(parseChmodMode(nullptr, 0644U, outMode));
    EXPECT_FALSE(parseChmodMode("", 0644U, outMode));
    EXPECT_FALSE(parseChmodMode("0789", 0644U, outMode));
    EXPECT_FALSE(parseChmodMode("u!x", 0644U, outMode));
    EXPECT_TRUE(parseChmodMode("0755", 0644U, outMode) && outMode == 0755U);
    EXPECT_TRUE(parseChmodMode("u+x,go-w,a+r", 0666U, outMode) && outMode == 0744U);
    EXPECT_TRUE(parseChmodMode("u=rwx,g=rx,o=X", 0040000U, outMode) && outMode == 0751U);
    EXPECT_TRUE(parseChmodMode("u+s,o+t", 0755U, outMode) && outMode == 05755U);

    uint64_t bytes = 0U;
    EXPECT_FALSE(parseDdSize(nullptr, bytes));
    EXPECT_FALSE(parseDdSize("", bytes));
    EXPECT_FALSE(parseDdSize("abc", bytes));
    EXPECT_FALSE(parseDdSize("12q", bytes));
    EXPECT_FALSE(parseDdSize("12kb", bytes));
    EXPECT_TRUE(parseDdSize("42", bytes) && bytes == 42U);
    EXPECT_TRUE(parseDdSize("4b", bytes) && bytes == 2048U);
    EXPECT_TRUE(parseDdSize("2k", bytes) && bytes == 2048U);
    EXPECT_TRUE(parseDdSize("2M", bytes) && bytes == 2097152U);

    char modeBuf[11] { };
    formatLsMode(0040755U, modeBuf);
    EXPECT_STREQ(modeBuf, "drwxr-xr-x");
    formatLsMode(0120777U, modeBuf);
    EXPECT_STREQ(modeBuf, "lrwxrwxrwx");
    formatLsMode(0104755U | 01000U | 02000U, modeBuf);
    EXPECT_STREQ(modeBuf, "-rwsr-sr-t");
    formatLsMode(0010644U, modeBuf);
    EXPECT_STREQ(modeBuf, "prw-r--r--");
    formatLsMode(0020666U, modeBuf);
    EXPECT_STREQ(modeBuf, "crw-rw-rw-");
    formatLsMode(0060660U, modeBuf);
    EXPECT_STREQ(modeBuf, "brw-rw----");
    formatLsMode(0140700U, modeBuf);
    EXPECT_STREQ(modeBuf, "srwx------");
    formatLsMode(0104000U | 02000U | 01000U, modeBuf);
    EXPECT_STREQ(modeBuf, "---S--S--T");

    const char* slice = nullptr;
    EXPECT_EQ(computeBasename(nullptr, nullptr, slice), 1U);
    EXPECT_EQ(std::string(slice, 1U), ".");
    EXPECT_EQ(computeBasename("///", nullptr, slice), 1U);
    EXPECT_EQ(std::string(slice, 1U), "/");
    size_t bl = computeBasename("/usr/bin/foo.c/", ".c", slice);
    EXPECT_EQ(std::string(slice, bl), "foo");

    EXPECT_EQ(computeDirname(nullptr, slice), 1U);
    EXPECT_EQ(std::string(slice, 1U), ".");
    EXPECT_EQ(computeDirname("///", slice), 1U);
    EXPECT_EQ(std::string(slice, 1U), "/");
    EXPECT_EQ(computeDirname("plain", slice), 1U);
    EXPECT_EQ(std::string(slice, 1U), ".");
    size_t dl = computeDirname("/usr//bin//foo///", slice);
    EXPECT_EQ(std::string(slice, dl), "/usr//bin");
}

TEST(XcuCoreTest, TextCoreCrcCutTrFoldAndExpandWork)
{
    using victorios::xcu::computeFoldBreak;
    using victorios::xcu::CutRange;
    using victorios::xcu::expandTabsLine;
    using victorios::xcu::expandTrSet;
    using victorios::xcu::finalizePosixCrc32;
    using victorios::xcu::parseCutRanges;
    using victorios::xcu::updatePosixCrc32;

    const uint32_t emptyCrc = finalizePosixCrc32(updatePosixCrc32(0U, nullptr, 0U), 0U);
    EXPECT_EQ(emptyCrc, 0xFFFFFFFFU);
    const uint8_t sample[] = "123456789";
    const uint32_t crc     = finalizePosixCrc32(updatePosixCrc32(0U, sample, 9U), 9U);
    EXPECT_EQ(crc, 930766865U);

    CutRange ranges[8] { };
    EXPECT_EQ(parseCutRanges(nullptr, ranges, 8U), 0U);
    EXPECT_EQ(parseCutRanges("", ranges, 8U), 0U);
    EXPECT_EQ(parseCutRanges("-", ranges, 8U), 0U);
    EXPECT_EQ(parseCutRanges("0", ranges, 8U), 0U);
    EXPECT_EQ(parseCutRanges("5-2", ranges, 8U), 0U);
    EXPECT_EQ(parseCutRanges("1;2", ranges, 8U), 0U);
    EXPECT_EQ(parseCutRanges("-0", ranges, 8U), 0U);
    const size_t nr = parseCutRanges("1,-3,4-6,8-", ranges, 8U);
    ASSERT_EQ(nr, 4U);
    EXPECT_EQ(ranges[0].start, 1U);
    EXPECT_EQ(ranges[0].end, 1U);
    EXPECT_EQ(ranges[1].start, 1U);
    EXPECT_EQ(ranges[1].end, 3U);
    EXPECT_EQ(ranges[2].start, 4U);
    EXPECT_EQ(ranges[2].end, 6U);
    EXPECT_EQ(ranges[3].start, 8U);
    EXPECT_EQ(ranges[3].end, 0U);

    uint8_t setBuf[64] { };
    EXPECT_EQ(expandTrSet(nullptr, setBuf, sizeof(setBuf)), 0U);
    EXPECT_EQ(expandTrSet("a-d\\n\\t\\r\\\\\\101\\x", setBuf, sizeof(setBuf)), 10U);
    EXPECT_EQ(setBuf[0], 'a');
    EXPECT_EQ(setBuf[3], 'd');
    EXPECT_EQ(setBuf[4], '\n');
    EXPECT_EQ(setBuf[8], 'A');
    EXPECT_EQ(setBuf[9], 'x');
    EXPECT_EQ(expandTrSet("[:digit:]", setBuf, sizeof(setBuf)), 10U);
    EXPECT_EQ(expandTrSet("[:lower:]", setBuf, sizeof(setBuf)), 26U);
    EXPECT_EQ(expandTrSet("[:upper:]", setBuf, sizeof(setBuf)), 26U);
    EXPECT_EQ(expandTrSet("[:space:]", setBuf, sizeof(setBuf)), 6U);
    EXPECT_EQ(expandTrSet("z-a", setBuf, sizeof(setBuf)), 3U);

    EXPECT_EQ(computeFoldBreak(nullptr, 5U, 10U, true), 0U);
    EXPECT_EQ(computeFoldBreak("short", 5U, 10U, true), 5U);
    EXPECT_EQ(computeFoldBreak("alpha beta gamma", 16U, 8U, true), 6U);
    EXPECT_EQ(computeFoldBreak("abcdefghij", 10U, 4U, false), 4U);

    char tabOut[32] { };
    EXPECT_EQ(expandTabsLine(nullptr, 4U, 4U, tabOut, sizeof(tabOut)), 0U);
    EXPECT_EQ(expandTabsLine("a\tb\nc\td", 7U, 4U, tabOut, sizeof(tabOut)), 11U);
    EXPECT_STREQ(tabOut, "a   b\nc   d");
}

TEST(XcuCoreTest, SearchCoreRegexSedDiffAndEdWork)
{
    using victorios::xcu::DiffHunkHeader;
    using victorios::xcu::matchSimpleRegex;
    using victorios::xcu::parseEdAddress;
    using victorios::xcu::parseSedCommandHeader;
    using victorios::xcu::parseUnifiedHunkHeader;
    using victorios::xcu::SedRange;

    EXPECT_FALSE(matchSimpleRegex(nullptr, "abc", false));
    EXPECT_FALSE(matchSimpleRegex("abc", nullptr, false));
    EXPECT_TRUE(matchSimpleRegex("^a.c$", "abc", false));
    EXPECT_TRUE(matchSimpleRegex("ab*c+d?$", "accd", false));
    EXPECT_TRUE(matchSimpleRegex("^[A-Z]+$", "hello", true));
    EXPECT_TRUE(matchSimpleRegex("[^0-9]+", "abc", false));
    EXPECT_TRUE(matchSimpleRegex("\\[ok\\]", "[ok]", false));
    EXPECT_FALSE(matchSimpleRegex("^xyz", "abc", false));

    SedRange sed { };
    EXPECT_FALSE(parseSedCommandHeader(nullptr, sed));
    EXPECT_FALSE(parseSedCommandHeader("", sed));
    EXPECT_FALSE(parseSedCommandHeader("1,x", sed));
    EXPECT_FALSE(parseSedCommandHeader("1z", sed));
    EXPECT_FALSE(parseSedCommandHeader("12", sed));
    EXPECT_TRUE(parseSedCommandHeader("1,5p", sed) && sed.startLine == 1 && sed.endLine == 5 && sed.cmd == 'p');
    EXPECT_TRUE(parseSedCommandHeader("2,$d", sed) && sed.startLine == 2 && sed.toEof && sed.cmd == 'd');
    EXPECT_TRUE(parseSedCommandHeader("$q", sed) && sed.toEof && sed.cmd == 'q');
    EXPECT_TRUE(parseSedCommandHeader("s/a/b/", sed) && sed.cmd == 's');

    DiffHunkHeader hunk { };
    EXPECT_FALSE(parseUnifiedHunkHeader(nullptr, hunk));
    EXPECT_FALSE(parseUnifiedHunkHeader("invalid", hunk));
    EXPECT_FALSE(parseUnifiedHunkHeader("@@ -a,1 +1,1 @@", hunk));
    EXPECT_FALSE(parseUnifiedHunkHeader("@@ -1,2 +3,4", hunk));
    EXPECT_TRUE(parseUnifiedHunkHeader("@@ -10,5 +20,7 @@", hunk) && hunk.oldStart == 10U && hunk.oldCount == 5U
        && hunk.newStart == 20U && hunk.newCount == 7U);
    EXPECT_TRUE(parseUnifiedHunkHeader("@@ -1 +2 @@", hunk) && hunk.oldCount == 1U && hunk.newCount == 1U);

    int32_t line = 0;
    EXPECT_FALSE(parseEdAddress(nullptr, 1, 10, line));
    EXPECT_FALSE(parseEdAddress("99", 1, 10, line));
    EXPECT_FALSE(parseEdAddress("+x", 1, 10, line));
    EXPECT_FALSE(parseEdAddress("abc", 1, 10, line));
    EXPECT_TRUE(parseEdAddress(".", 4, 10, line) && line == 4);
    EXPECT_TRUE(parseEdAddress("$", 4, 10, line) && line == 10);
    EXPECT_TRUE(parseEdAddress("+", 4, 10, line) && line == 5);
    EXPECT_TRUE(parseEdAddress("-2", 4, 10, line) && line == 2);
    EXPECT_TRUE(parseEdAddress("7", 4, 10, line) && line == 7);
}

TEST(XcuCoreTest, ProgCoreAwkBcPrintfTestAndFindWork)
{
    using victorios::xcu::AwkField;
    using victorios::xcu::AwkSplitRequest;
    using victorios::xcu::classifyFindPredicate;
    using victorios::xcu::evalBcIntegerExpr;
    using victorios::xcu::evalTestBinaryOp;
    using victorios::xcu::FindPredKind;
    using victorios::xcu::parsePrintfSpec;
    using victorios::xcu::PrintfSpec;
    using victorios::xcu::splitAwkFields;

    AwkField fields[8] { };
    EXPECT_EQ(splitAwkFields(AwkSplitRequest { nullptr, 5U, ':', false }, fields, 8U), 0U);
    EXPECT_EQ(splitAwkFields(AwkSplitRequest { "a  b\tc", 6U, ' ', true }, fields, 8U), 3U);
    EXPECT_EQ(std::string(fields[1].start, fields[1].len), "b");
    EXPECT_EQ(splitAwkFields(AwkSplitRequest { "x::z", 4U, ':', false }, fields, 8U), 3U);
    EXPECT_EQ(fields[1].len, 0U);
    EXPECT_EQ(splitAwkFields(AwkSplitRequest { "", 0U, ':', false }, fields, 8U), 0U);

    int64_t val = 0;
    EXPECT_FALSE(evalBcIntegerExpr(nullptr, val));
    EXPECT_FALSE(evalBcIntegerExpr("", val));
    EXPECT_FALSE(evalBcIntegerExpr("2^99", val));
    EXPECT_FALSE(evalBcIntegerExpr("1/0", val));
    EXPECT_FALSE(evalBcIntegerExpr("(1+2", val));
    EXPECT_FALSE(evalBcIntegerExpr("bad", val));
    EXPECT_TRUE(evalBcIntegerExpr("2^5 + 3 * 4 - 10 / 2 + 7 % 4", val) && val == 42);
    EXPECT_TRUE(evalBcIntegerExpr("-(3) + 5 == 2", val) && val == 1);
    EXPECT_TRUE(evalBcIntegerExpr("1 != 2", val) && val == 1);
    EXPECT_TRUE(evalBcIntegerExpr("2 <= 2", val) && val == 1);
    EXPECT_TRUE(evalBcIntegerExpr("3 >= 3", val) && val == 1);
    EXPECT_TRUE(evalBcIntegerExpr("1 < 2", val) && val == 1);
    EXPECT_TRUE(evalBcIntegerExpr("3 > 2", val) && val == 1);

    PrintfSpec spec { };
    EXPECT_FALSE(parsePrintfSpec(nullptr, spec));
    EXPECT_FALSE(parsePrintfSpec("no", spec));
    EXPECT_FALSE(parsePrintfSpec("%q", spec));
    EXPECT_TRUE(parsePrintfSpec("%-0+12.4d", spec) && spec.leftAlign && spec.zeroPad && spec.plusSign
        && spec.width == 12 && spec.precision == 4 && spec.conv == 'd' && spec.consumed == 9U);
    EXPECT_TRUE(parsePrintfSpec("%%", spec) && spec.conv == '%' && spec.consumed == 2U);

    bool res = false;
    EXPECT_FALSE(evalTestBinaryOp(nullptr, "=", "a", res));
    EXPECT_FALSE(evalTestBinaryOp("abc", "-eq", "1", res));
    EXPECT_FALSE(evalTestBinaryOp("1", "-bad", "2", res));
    EXPECT_TRUE(evalTestBinaryOp("hi", "=", "hi", res) && res);
    EXPECT_TRUE(evalTestBinaryOp("hi", "!=", "lo", res) && res);
    EXPECT_TRUE(evalTestBinaryOp("-5", "-eq", "-5", res) && res);
    EXPECT_TRUE(evalTestBinaryOp("1", "-ne", "2", res) && res);
    EXPECT_TRUE(evalTestBinaryOp("1", "-lt", "2", res) && res);
    EXPECT_TRUE(evalTestBinaryOp("2", "-le", "2", res) && res);
    EXPECT_TRUE(evalTestBinaryOp("3", "-gt", "2", res) && res);
    EXPECT_TRUE(evalTestBinaryOp("3", "-ge", "3", res) && res);

    EXPECT_EQ(classifyFindPredicate(nullptr), FindPredKind::Unknown);
    EXPECT_EQ(classifyFindPredicate(""), FindPredKind::Unknown);
    EXPECT_EQ(classifyFindPredicate("-foo"), FindPredKind::Unknown);
    EXPECT_EQ(classifyFindPredicate("-name"), FindPredKind::Name);
    EXPECT_EQ(classifyFindPredicate("-type"), FindPredKind::Type);
    EXPECT_EQ(classifyFindPredicate("-size"), FindPredKind::Size);
    EXPECT_EQ(classifyFindPredicate("-print"), FindPredKind::Print);
    EXPECT_EQ(classifyFindPredicate("-print0"), FindPredKind::Print0);
    EXPECT_EQ(classifyFindPredicate("-a"), FindPredKind::And);
    EXPECT_EQ(classifyFindPredicate("-o"), FindPredKind::Or);
    EXPECT_EQ(classifyFindPredicate("!"), FindPredKind::Not);
}
