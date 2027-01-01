#include "victorios/xcu/XcuParsers.hpp"
#include "victorios/xcu/MdocParser.hpp"
#include "victorios/xcu/XcuSystemUtils.hpp"

#include <gtest/gtest.h>
#include <string>

TEST(XcuParsersTest, PathchkValidatesPortableAndExtraRules)
{
    using victorios::xcu::validatePathName;
    EXPECT_FALSE(validatePathName(nullptr, false, false, 256U, 255U));
    EXPECT_TRUE(validatePathName("", false, false, 256U, 255U));
    EXPECT_FALSE(validatePathName("", false, true, 256U, 255U));
    EXPECT_FALSE(validatePathName("-bad/path", false, true, 256U, 255U));
    EXPECT_FALSE(validatePathName("bad space", true, false, 256U, 14U));
    EXPECT_FALSE(validatePathName("averylongcomponentname", true, false, 256U, 14U));
    EXPECT_TRUE(validatePathName("dir/file_1.txt", true, true, 256U, 14U));
    EXPECT_FALSE(validatePathName("abc/def", false, false, 6U, 10U));
}

TEST(XcuParsersTest, GencatParsesDirectivesAndMessages)
{
    using victorios::xcu::GencatLineKind;
    using victorios::xcu::parseGencatLine;

    char quote       = '\0';
    int id           = 0;
    const char* text = nullptr;
    size_t len       = 0U;

    EXPECT_EQ(parseGencatLine(nullptr, quote, id, text, len), GencatLineKind::Invalid);
    EXPECT_EQ(parseGencatLine("   ", quote, id, text, len), GencatLineKind::EmptyOrComment);
    EXPECT_EQ(parseGencatLine("$ comment", quote, id, text, len), GencatLineKind::EmptyOrComment);
    EXPECT_EQ(parseGencatLine("$other", quote, id, text, len), GencatLineKind::EmptyOrComment);
    EXPECT_EQ(parseGencatLine("$set 3", quote, id, text, len), GencatLineKind::SetDirective);
    EXPECT_EQ(id, 3);
    EXPECT_EQ(parseGencatLine("$set bad", quote, id, text, len), GencatLineKind::Invalid);
    EXPECT_EQ(parseGencatLine("$delset 2", quote, id, text, len), GencatLineKind::DelSetDirective);
    EXPECT_EQ(id, 2);
    EXPECT_EQ(parseGencatLine("$delset", quote, id, text, len), GencatLineKind::Invalid);
    EXPECT_EQ(parseGencatLine("$quote \"", quote, id, text, len), GencatLineKind::QuoteDirective);
    EXPECT_EQ(quote, '"');
    EXPECT_EQ(parseGencatLine("4 \"hello world\"", quote, id, text, len), GencatLineKind::Message);
    EXPECT_EQ(id, 4);
    EXPECT_EQ(std::string(text, len), "hello world");
    EXPECT_EQ(parseGencatLine("$quote", quote, id, text, len), GencatLineKind::QuoteDirective);
    EXPECT_EQ(quote, '\0');
    EXPECT_EQ(parseGencatLine("5 plain text", quote, id, text, len), GencatLineKind::Message);
    EXPECT_EQ(id, 5);
    EXPECT_EQ(std::string(text, len), "plain text");
    EXPECT_EQ(parseGencatLine("invalid", quote, id, text, len), GencatLineKind::Invalid);
}

TEST(XcuParsersTest, JoinAndPrHelpersParseFieldsAndSpecs)
{
    using victorios::xcu::extractJoinField;
    using victorios::xcu::JoinFieldSpec;
    using victorios::xcu::parseJoinOutToken;
    using victorios::xcu::parsePrPageSpec;

    const char* s = nullptr;
    size_t len    = 0U;
    EXPECT_FALSE(extractJoinField(JoinFieldSpec { nullptr, 1U, ':', true }, s, len));
    EXPECT_FALSE(extractJoinField(JoinFieldSpec { "a:b", 0U, ':', true }, s, len));
    EXPECT_TRUE(extractJoinField(JoinFieldSpec { "  alpha\tbeta  gamma", 2U, ' ', false }, s, len));
    EXPECT_EQ(std::string(s, len), "beta");
    EXPECT_FALSE(extractJoinField(JoinFieldSpec { "  alpha  ", 3U, ' ', false }, s, len));
    EXPECT_TRUE(extractJoinField(JoinFieldSpec { "a::c", 2U, ':', true }, s, len));
    EXPECT_EQ(len, 0U);
    EXPECT_TRUE(extractJoinField(JoinFieldSpec { "a::c", 3U, ':', true }, s, len));
    EXPECT_EQ(std::string(s, len), "c");
    EXPECT_FALSE(extractJoinField(JoinFieldSpec { "a::c", 4U, ':', true }, s, len));

    int file     = 0;
    size_t field = 0U;
    EXPECT_TRUE(parseJoinOutToken("0", file, field) && file == 0 && field == 0U);
    EXPECT_TRUE(parseJoinOutToken("1.3", file, field) && file == 1 && field == 3U);
    EXPECT_TRUE(parseJoinOutToken("2.1", file, field) && file == 2 && field == 1U);
    EXPECT_FALSE(parseJoinOutToken("", file, field));
    EXPECT_FALSE(parseJoinOutToken("3.1", file, field));
    EXPECT_FALSE(parseJoinOutToken("1.0", file, field));
    EXPECT_FALSE(parseJoinOutToken("1.2x", file, field));

    int page = 1;
    int cols = 1;
    EXPECT_TRUE(parsePrPageSpec("+5", page, cols) && page == 5);
    EXPECT_TRUE(parsePrPageSpec("-3", page, cols) && cols == 3);
    EXPECT_FALSE(parsePrPageSpec("+0", page, cols));
    EXPECT_FALSE(parsePrPageSpec("-0", page, cols));
    EXPECT_FALSE(parsePrPageSpec("foo", page, cols));
    EXPECT_FALSE(parsePrPageSpec(nullptr, page, cols));
}

TEST(XcuParsersTest, M4EvalTranslitAndSubstrWork)
{
    using victorios::xcu::evalM4Expr;
    using victorios::xcu::substrM4;
    using victorios::xcu::translitM4;

    int64_t val = 0;
    EXPECT_TRUE(evalM4Expr("2 + 3 * (4 - 1)", val) && val == 11);
    EXPECT_TRUE(evalM4Expr("0x10 + 010", val) && val == 24);
    EXPECT_TRUE(evalM4Expr("-(5) + +2", val) && val == -3);
    EXPECT_TRUE(evalM4Expr("!0 && (3 > 2) || (1 == 2)", val) && val == 1);
    EXPECT_TRUE(evalM4Expr("(2 != 3) && (2 <= 2) && (3 >= 3) && (1 < 2)", val) && val == 1);
    EXPECT_TRUE(evalM4Expr("10 / 3", val) && val == 3);
    EXPECT_TRUE(evalM4Expr("10 % 3", val) && val == 1);
    EXPECT_FALSE(evalM4Expr("10 / 0", val));
    EXPECT_FALSE(evalM4Expr("10 % 0", val));
    EXPECT_FALSE(evalM4Expr("(1 + 2", val));
    EXPECT_FALSE(evalM4Expr("1 + x", val));
    EXPECT_FALSE(evalM4Expr(nullptr, val));

    char buf[32] {};
    EXPECT_EQ(translitM4("hello world", "lo", "LO", buf, sizeof(buf)), 11U);
    EXPECT_STREQ(buf, "heLLO wOrLd");
    EXPECT_EQ(translitM4("a-b-c", "-", "", buf, sizeof(buf)), 3U);
    EXPECT_STREQ(buf, "abc");
    EXPECT_EQ(translitM4(nullptr, "a", "b", buf, sizeof(buf)), 0U);
    EXPECT_EQ(translitM4("abc", "a", "b", nullptr, 0U), 0U);

    EXPECT_EQ(substrM4("abcdef", 2, 3, buf, sizeof(buf)), 3U);
    EXPECT_STREQ(buf, "cde");
    EXPECT_EQ(substrM4("abcdef", 4, -1, buf, sizeof(buf)), 2U);
    EXPECT_STREQ(buf, "ef");
    EXPECT_EQ(substrM4("abcdef", 99, 2, buf, sizeof(buf)), 0U);
    EXPECT_EQ(substrM4("abcdef", -1, 2, buf, sizeof(buf)), 0U);
}

TEST(XcuParsersTest, PaxChecksumOctalAndSubstWork)
{
    using victorios::xcu::applyPaxSubst;
    using victorios::xcu::computeUstarChecksum;
    using victorios::xcu::formatOctalField;
    using victorios::xcu::parseOctalField;
    using victorios::xcu::PaxSubstSpec;

    uint8_t hdr[512] {};
    hdr[0] = 'a';
    EXPECT_EQ(computeUstarChecksum(hdr), static_cast<uint32_t>('a') + 8U * static_cast<uint32_t>(' '));
    EXPECT_EQ(computeUstarChecksum(nullptr), 0U);

    char field[8] {};
    EXPECT_TRUE(formatOctalField(field, sizeof(field), 0755ULL));
    uint64_t parsed = 0ULL;
    EXPECT_TRUE(parseOctalField(field, sizeof(field), parsed) && parsed == 0755ULL);
    EXPECT_FALSE(formatOctalField(field, 1U, 0ULL));
    EXPECT_FALSE(parseOctalField(nullptr, 8U, parsed));
    EXPECT_TRUE(parseOctalField("   ", 3U, parsed) && parsed == 0ULL);
    EXPECT_FALSE(parseOctalField("xyz", 3U, parsed));

    char out[64] {};
    EXPECT_TRUE(applyPaxSubst(PaxSubstSpec { "foo/bar/foo", "foo", "baz", false }, out, sizeof(out)));
    EXPECT_STREQ(out, "baz/bar/foo");
    EXPECT_TRUE(applyPaxSubst(PaxSubstSpec { "foo/bar/foo", "foo", "baz", true }, out, sizeof(out)));
    EXPECT_STREQ(out, "baz/bar/baz");
    EXPECT_FALSE(applyPaxSubst(PaxSubstSpec { "hello", "", "x", false }, out, sizeof(out)));
    EXPECT_STREQ(out, "hello");
    EXPECT_FALSE(applyPaxSubst(PaxSubstSpec { nullptr, "a", "b", false }, out, sizeof(out)));
}

TEST(XcuParsersTest, MdocParserTokenizesResolvesAndWraps)
{
    using victorios::xcu::computeWrapBreak;
    using victorios::xcu::isMdocInlineMacro;
    using victorios::xcu::isMdocPunct;
    using victorios::xcu::MdocToken;
    using victorios::xcu::resolveMdocStandard;
    using victorios::xcu::splitMdocTokens;

    EXPECT_TRUE(isMdocPunct(".", 1U));
    EXPECT_TRUE(isMdocPunct(",", 1U));
    EXPECT_FALSE(isMdocPunct("ab", 2U));
    EXPECT_FALSE(isMdocPunct(nullptr, 1U));

    EXPECT_TRUE(isMdocInlineMacro("Nm", 2U));
    EXPECT_TRUE(isMdocInlineMacro("St", 2U));
    EXPECT_FALSE(isMdocInlineMacro("Sh", 2U));
    EXPECT_FALSE(isMdocInlineMacro(nullptr, 2U));

    EXPECT_STREQ(resolveMdocStandard("-p1003.1-2024", 13U), "IEEE Std 1003.1-2024");
    EXPECT_STREQ(resolveMdocStandard("-p1003.1-2008", 13U), "IEEE Std 1003.1-2008");
    EXPECT_EQ(resolveMdocStandard("-p1003.1-1990", 13U), nullptr);

    MdocToken toks[8] {};
    EXPECT_EQ(splitMdocTokens(nullptr, 5U, toks, 8U), 0U);
    EXPECT_EQ(splitMdocTokens("Nm", 2U, nullptr, 8U), 0U);
    EXPECT_EQ(splitMdocTokens("Nm", 2U, toks, 0U), 0U);

    const char* sample = "  Pq Dq \"POSIX.1-2024\" ,";
    const size_t n     = splitMdocTokens(sample, 24U, toks, 8U);
    ASSERT_EQ(n, 4U);
    EXPECT_EQ(std::string(toks[0].start, toks[0].len), "Pq");
    EXPECT_EQ(std::string(toks[1].start, toks[1].len), "Dq");
    EXPECT_EQ(std::string(toks[2].start, toks[2].len), "POSIX.1-2024");
    EXPECT_EQ(std::string(toks[3].start, toks[3].len), ",");

    const char* unclosed = "\"hello";
    EXPECT_EQ(splitMdocTokens(unclosed, 6U, toks, 8U), 1U);
    EXPECT_EQ(std::string(toks[0].start, toks[0].len), "hello");

    EXPECT_EQ(computeWrapBreak(nullptr, 5U, 10U), 0U);
    EXPECT_EQ(computeWrapBreak("short", 5U, 10U), 5U);
    EXPECT_EQ(computeWrapBreak("alpha beta gamma", 16U, 10U), 10U);
    EXPECT_EQ(computeWrapBreak("alpha betagamma", 15U, 10U), 5U);
    EXPECT_EQ(computeWrapBreak("abcdefghijklmno", 15U, 8U), 8U);
}

TEST(XcuParsersTest, GetconfClassificationCoversAllFamilies)
{
    using victorios::xcu::classifyGetconfVar;
    using victorios::xcu::GetconfKind;

    EXPECT_EQ(classifyGetconfVar(nullptr, false), GetconfKind::Unknown);
    EXPECT_EQ(classifyGetconfVar("", false), GetconfKind::Unknown);
    EXPECT_EQ(classifyGetconfVar("UNKNOWN_VAR", false), GetconfKind::Unknown);

    EXPECT_EQ(classifyGetconfVar("_SC_PAGESIZE", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_SC_PAGE_SIZE", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("PAGESIZE", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("PAGE_SIZE", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_SC_VERSION", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_POSIX_VERSION", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_SC_XOPEN_VERSION", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_XOPEN_VERSION", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_SC_2_UPE", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_POSIX2_UPE", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_SC_OPEN_MAX", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("OPEN_MAX", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_SC_CLK_TCK", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("CLK_TCK", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("_SC_ARG_MAX", false), GetconfKind::Sysconf);
    EXPECT_EQ(classifyGetconfVar("ARG_MAX", false), GetconfKind::Sysconf);

    EXPECT_EQ(classifyGetconfVar("PATH", false), GetconfKind::Confstr);
    EXPECT_EQ(classifyGetconfVar("_CS_PATH", false), GetconfKind::Confstr);
    EXPECT_EQ(classifyGetconfVar("_CS_POSIX_VERSION", false), GetconfKind::Confstr);
    EXPECT_EQ(classifyGetconfVar("_CS_V7_VERSION", false), GetconfKind::Confstr);

    EXPECT_EQ(classifyGetconfVar("PATH_MAX", true), GetconfKind::Pathconf);
    EXPECT_EQ(classifyGetconfVar("_PC_PATH_MAX", true), GetconfKind::Pathconf);
    EXPECT_EQ(classifyGetconfVar("NAME_MAX", true), GetconfKind::Pathconf);
    EXPECT_EQ(classifyGetconfVar("_PC_NAME_MAX", true), GetconfKind::Pathconf);
    EXPECT_EQ(classifyGetconfVar("LINK_MAX", true), GetconfKind::Pathconf);
    EXPECT_EQ(classifyGetconfVar("_PC_LINK_MAX", true), GetconfKind::Pathconf);
    EXPECT_EQ(classifyGetconfVar("PIPE_BUF", true), GetconfKind::Pathconf);
    EXPECT_EQ(classifyGetconfVar("_PC_PIPE_BUF", true), GetconfKind::Pathconf);
    EXPECT_EQ(classifyGetconfVar("PATH_MAX", false), GetconfKind::Unknown);
    EXPECT_EQ(classifyGetconfVar("BAD_PC_VAR", true), GetconfKind::Unknown);
}

TEST(XcuParsersTest, GettextEscapeExpansionHandlesEscapesAndBounds)
{
    using victorios::xcu::expandGettextEscapes;

    char dst[16] {};
    EXPECT_EQ(expandGettextEscapes("a\\nb\\tc\\rd\\\\e\\x", dst, sizeof(dst)), 11U);
    EXPECT_STREQ(dst, "a\nb\tc\rd\\e\\x");
    EXPECT_EQ(expandGettextEscapes(nullptr, dst, sizeof(dst)), 0U);
    EXPECT_STREQ(dst, "");
    EXPECT_EQ(expandGettextEscapes("abc", nullptr, 0U), 0U);

    char small[4] {};
    EXPECT_EQ(expandGettextEscapes("abcdef", small, sizeof(small)), 3U);
    EXPECT_STREQ(small, "abc");
}

TEST(XcuParsersTest, NgettextCountParsingValidatesBounds)
{
    using victorios::xcu::kMaxNgettextCount;
    using victorios::xcu::parseNgettextCount;

    unsigned long out = 0UL;
    EXPECT_FALSE(parseNgettextCount(nullptr, out));
    EXPECT_FALSE(parseNgettextCount("", out));
    EXPECT_FALSE(parseNgettextCount("-1", out));
    EXPECT_FALSE(parseNgettextCount("12a", out));
    EXPECT_FALSE(parseNgettextCount("1000000000", out));
    EXPECT_TRUE(parseNgettextCount("0", out) && out == 0UL);
    EXPECT_TRUE(parseNgettextCount("42", out) && out == 42UL);
    EXPECT_TRUE(parseNgettextCount("999999999", out) && out == kMaxNgettextCount);
}

TEST(XcuParsersTest, IconvLocaleAndLocaledefHelpersWork)
{
    using victorios::xcu::isLocaledefSectionHeader;
    using victorios::xcu::isSupportedIconvCodeset;
    using victorios::xcu::LocaleKeyword;
    using victorios::xcu::lookupLocaleKeyword;

    EXPECT_FALSE(isSupportedIconvCodeset(nullptr));
    EXPECT_FALSE(isSupportedIconvCodeset(""));
    EXPECT_FALSE(isSupportedIconvCodeset("EBCDIC"));
    EXPECT_TRUE(isSupportedIconvCodeset("ASCII"));
    EXPECT_TRUE(isSupportedIconvCodeset("ISO-8859-1"));
    EXPECT_TRUE(isSupportedIconvCodeset("LATIN1"));
    EXPECT_TRUE(isSupportedIconvCodeset("UCS-2"));
    EXPECT_TRUE(isSupportedIconvCodeset("UTF-8"));
    EXPECT_TRUE(isSupportedIconvCodeset("UTF-16"));

    EXPECT_EQ(lookupLocaleKeyword(nullptr), LocaleKeyword::Unknown);
    EXPECT_EQ(lookupLocaleKeyword(""), LocaleKeyword::Unknown);
    EXPECT_EQ(lookupLocaleKeyword("bogus"), LocaleKeyword::Unknown);
    EXPECT_EQ(lookupLocaleKeyword("charmap"), LocaleKeyword::Charmap);
    EXPECT_EQ(lookupLocaleKeyword("decimal_point"), LocaleKeyword::DecimalPoint);
    EXPECT_EQ(lookupLocaleKeyword("thousands_sep"), LocaleKeyword::ThousandsSep);
    EXPECT_EQ(lookupLocaleKeyword("yesexpr"), LocaleKeyword::YesExpr);
    EXPECT_EQ(lookupLocaleKeyword("noexpr"), LocaleKeyword::NoExpr);
    EXPECT_EQ(lookupLocaleKeyword("d_fmt"), LocaleKeyword::DateFmt);
    EXPECT_EQ(lookupLocaleKeyword("t_fmt"), LocaleKeyword::TimeFmt);

    EXPECT_FALSE(isLocaledefSectionHeader(nullptr));
    EXPECT_FALSE(isLocaledefSectionHeader(""));
    EXPECT_FALSE(isLocaledefSectionHeader("END LC_CTYPE"));
    EXPECT_TRUE(isLocaledefSectionHeader("LC_CTYPE"));
    EXPECT_TRUE(isLocaledefSectionHeader("LC_NUMERIC"));
    EXPECT_TRUE(isLocaledefSectionHeader("LC_TIME"));
    EXPECT_TRUE(isLocaledefSectionHeader("LC_COLLATE"));
    EXPECT_TRUE(isLocaledefSectionHeader("LC_MONETARY"));
    EXPECT_TRUE(isLocaledefSectionHeader("LC_MESSAGES"));
}

TEST(XcuParsersTest, LoggerAndLpHelpersValidateAndFormat)
{
    using victorios::xcu::clampLpCopies;
    using victorios::xcu::formatLpJobPath;
    using victorios::xcu::kDefaultLoggerSeverity;
    using victorios::xcu::kMaxLpCopies;
    using victorios::xcu::parseLoggerSeverity;

    EXPECT_EQ(parseLoggerSeverity(nullptr), kDefaultLoggerSeverity);
    EXPECT_EQ(parseLoggerSeverity(""), kDefaultLoggerSeverity);
    EXPECT_EQ(parseLoggerSeverity("unknown"), kDefaultLoggerSeverity);
    EXPECT_EQ(parseLoggerSeverity("emerg"), 0);
    EXPECT_EQ(parseLoggerSeverity("kern.alert"), 1);
    EXPECT_EQ(parseLoggerSeverity("user.crit"), 2);
    EXPECT_EQ(parseLoggerSeverity("user.err"), 3);
    EXPECT_EQ(parseLoggerSeverity("local0.warning"), 4);
    EXPECT_EQ(parseLoggerSeverity("notice"), 5);
    EXPECT_EQ(parseLoggerSeverity("daemon.info"), 6);
    EXPECT_EQ(parseLoggerSeverity("user.debug"), 7);

    EXPECT_EQ(clampLpCopies(-5), 1);
    EXPECT_EQ(clampLpCopies(0), 1);
    EXPECT_EQ(clampLpCopies(7), 7);
    EXPECT_EQ(clampLpCopies(5000), kMaxLpCopies);

    char path[32] {};
    EXPECT_FALSE(formatLpJobPath(1, nullptr, 0U));
    EXPECT_FALSE(formatLpJobPath(1, path, 8U));
    EXPECT_STREQ(path, "");
    EXPECT_FALSE(formatLpJobPath(1234, path, 20U));
    EXPECT_STREQ(path, "/var/spool/lp/job-");
    EXPECT_TRUE(formatLpJobPath(-3, path, sizeof(path)));
    EXPECT_STREQ(path, "/var/spool/lp/job-0");
    EXPECT_TRUE(formatLpJobPath(42, path, sizeof(path)));
    EXPECT_STREQ(path, "/var/spool/lp/job-42");

    // INT64_MIN / -1 and INT64_MIN % -1 must fail closed without trapping.
    int64_t out = 0;
    EXPECT_FALSE(victorios::xcu::evalM4Expr("-9223372036854775808 / -1", out));
    EXPECT_FALSE(victorios::xcu::evalM4Expr("-9223372036854775808 % -1", out));
}
