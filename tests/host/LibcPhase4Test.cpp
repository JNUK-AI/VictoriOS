#include "victorios/libc/MathOps.hpp"
#include "victorios/libc/PatternOps.hpp"

#include <gtest/gtest.h>

#include <math.h>
#include <stdint.h>

TEST(LibcPhase4Test, MathBasicRoundingAndBitHelpers)
{
    using namespace victorios::libc;

    const double nanVal = bitsToDouble(0x7FF8000000000000ULL);
    const double infVal = bitsToDouble(0x7FF0000000000000ULL);
    const float fVal    = bitsToFloat(floatToBits(3.5F));

    EXPECT_FLOAT_EQ(fVal, 3.5F);
    EXPECT_TRUE(isNan(nanVal));
    EXPECT_FALSE(isNan(1.0));
    EXPECT_TRUE(isInf(infVal));
    EXPECT_FALSE(isFinite(infVal));
    EXPECT_TRUE(isFinite(42.0));
    EXPECT_TRUE(signBit(-1.5));
    EXPECT_FALSE(signBit(1.5));
    EXPECT_DOUBLE_EQ(copySign(5.0, -2.0), -5.0);
    EXPECT_DOUBLE_EQ(fAbs(-7.25), 7.25);

    EXPECT_DOUBLE_EQ(fTrunc(3.9), 3.0);
    EXPECT_DOUBLE_EQ(fTrunc(-3.9), -3.0);
    EXPECT_DOUBLE_EQ(fTrunc(0.4), 0.0);
    EXPECT_DOUBLE_EQ(fTrunc(4503599627370496.0), 4503599627370496.0);
    EXPECT_TRUE(isInf(fTrunc(infVal)));

    EXPECT_DOUBLE_EQ(fFloor(3.7), 3.0);
    EXPECT_DOUBLE_EQ(fFloor(-3.7), -4.0);
    EXPECT_DOUBLE_EQ(fFloor(-3.0), -3.0);
    EXPECT_TRUE(isInf(fFloor(infVal)));

    EXPECT_DOUBLE_EQ(fCeil(3.2), 4.0);
    EXPECT_DOUBLE_EQ(fCeil(-3.2), -3.0);
    EXPECT_DOUBLE_EQ(fCeil(3.0), 3.0);
    EXPECT_TRUE(isInf(fCeil(infVal)));

    EXPECT_DOUBLE_EQ(fRound(2.5), 3.0);
    EXPECT_DOUBLE_EQ(fRound(-2.5), -3.0);
    EXPECT_TRUE(isNan(fRound(nanVal)));

    EXPECT_DOUBLE_EQ(fMod(5.5, 2.0), 1.5);
    EXPECT_DOUBLE_EQ(fMod(4.0, 2.0), 0.0);
    EXPECT_DOUBLE_EQ(fMod(3.0, infVal), 3.0);
    EXPECT_TRUE(isNan(fMod(1.0, 0.0)));
}

TEST(LibcPhase4Test, MathTranscendentalsAndPowAccuracy)
{
    using namespace victorios::libc;

    int expOut = 0;
    EXPECT_DOUBLE_EQ(fFrexp(0.0, &expOut), 0.0);
    EXPECT_EQ(expOut, 0);
    EXPECT_DOUBLE_EQ(fFrexp(12.0, &expOut), 0.75);
    EXPECT_EQ(expOut, 4);
    EXPECT_DOUBLE_EQ(fLdexp(0.75, 4), 12.0);
    EXPECT_DOUBLE_EQ(fLdexp(8.0, -2), 2.0);
    EXPECT_DOUBLE_EQ(fLdexp(0.0, 5), 0.0);

    EXPECT_NEAR(fSqrt(2.0), 1.4142135623730951, 1e-12);
    EXPECT_NEAR(fSqrt(9.0), 3.0, 1e-12);
    EXPECT_DOUBLE_EQ(fSqrt(0.0), 0.0);
    EXPECT_TRUE(isNan(fSqrt(-1.0)));

    EXPECT_NEAR(fExp(0.0), 1.0, 1e-14);
    EXPECT_NEAR(fExp(1.0), 2.718281828459045, 1e-12);
    EXPECT_NEAR(fExp(-2.0), 0.1353352832366127, 1e-12);
    EXPECT_TRUE(isInf(fExp(1000.0)));
    EXPECT_DOUBLE_EQ(fExp(-1000.0), 0.0);
    EXPECT_TRUE(isNan(fExp(bitsToDouble(0x7FF8000000000000ULL))));

    EXPECT_NEAR(fLog(1.0), 0.0, 1e-14);
    EXPECT_NEAR(fLog(2.718281828459045), 1.0, 1e-12);
    EXPECT_NEAR(fLog10(1000.0), 3.0, 1e-12);
    EXPECT_NEAR(fLog2(1024.0), 10.0, 1e-12);
    EXPECT_TRUE(isInf(fLog(0.0)));
    EXPECT_TRUE(isNan(fLog(-2.0)));
    EXPECT_TRUE(isInf(fLog(bitsToDouble(0x7FF0000000000000ULL))));

    EXPECT_DOUBLE_EQ(fPow(5.0, 0.0), 1.0);
    EXPECT_DOUBLE_EQ(fPow(1.0, 9.0), 1.0);
    EXPECT_DOUBLE_EQ(fPow(-1.0, bitsToDouble(0x7FF0000000000000ULL)), 1.0);
    EXPECT_DOUBLE_EQ(fPow(0.0, 3.0), 0.0);
    EXPECT_TRUE(isInf(fPow(0.0, -2.0)));
    EXPECT_NEAR(fPow(2.0, 10.0), 1024.0, 1e-9);
    EXPECT_NEAR(fPow(-2.0, 3.0), -8.0, 1e-9);
    EXPECT_TRUE(isNan(fPow(-2.0, 0.5)));
    EXPECT_TRUE(isNan(fPow(bitsToDouble(0x7FF8000000000000ULL), 2.0)));

    EXPECT_NEAR(fSin(0.0), 0.0, 1e-14);
    EXPECT_NEAR(fSin(kPiOver2), 1.0, 1e-12);
    EXPECT_NEAR(fSin(kPi), 0.0, 1e-12);
    EXPECT_NEAR(fSin(-kPiOver2), -1.0, 1e-12);
    EXPECT_NEAR(fCos(0.0), 1.0, 1e-12);
    EXPECT_NEAR(fCos(kPi), -1.0, 1e-12);
    EXPECT_NEAR(fTan(0.7853981633974483), 1.0, 1e-11);
    EXPECT_TRUE(isNan(fSin(bitsToDouble(0x7FF0000000000000ULL))));
    EXPECT_TRUE(isNan(fCos(bitsToDouble(0x7FF0000000000000ULL))));

    EXPECT_NEAR(fAtan(0.0), 0.0, 1e-14);
    EXPECT_NEAR(fAtan(1.0), 0.7853981633974483, 1e-12);
    EXPECT_NEAR(fAtan(-2.0), -1.1071487177940904, 1e-11);
    EXPECT_NEAR(fAtan(bitsToDouble(0x7FF0000000000000ULL)), kPiOver2, 1e-14);
    EXPECT_TRUE(isNan(fAtan(bitsToDouble(0x7FF8000000000000ULL))));

    EXPECT_NEAR(fAtan2(1.0, 1.0), 0.7853981633974483, 1e-12);
    EXPECT_NEAR(fAtan2(1.0, -1.0), 2.356194490192345, 1e-12);
    EXPECT_NEAR(fAtan2(-1.0, -1.0), -2.356194490192345, 1e-12);
    EXPECT_DOUBLE_EQ(fAtan2(1.0, 0.0), kPiOver2);
    EXPECT_DOUBLE_EQ(fAtan2(-1.0, 0.0), -kPiOver2);
    EXPECT_DOUBLE_EQ(fAtan2(0.0, 0.0), 0.0);
    EXPECT_TRUE(isNan(fAtan2(bitsToDouble(0x7FF8000000000000ULL), 1.0)));
}

TEST(LibcPhase4Test, FnmatchAndIpv4AndGetopt)
{
    using namespace victorios::libc;

    EXPECT_EQ(fnMatch("*.txt", "hello.txt", 0), 0);
    EXPECT_NE(fnMatch("*.txt", "hello.c", 0), 0);
    EXPECT_EQ(fnMatch("/etc/*", "/etc/hosts", kFnmPathname), 0);
    EXPECT_NE(fnMatch("/etc/*", "/etc/a/b", kFnmPathname), 0);
    EXPECT_NE(fnMatch("*", ".hidden", kFnmPeriod), 0);
    EXPECT_EQ(fnMatch(".*", ".hidden", kFnmPeriod), 0);
    EXPECT_EQ(fnMatch("FOO_[a-z]?", "foo_b1", kFnmCaseFold), 0);
    EXPECT_EQ(fnMatch("[[:digit:]]-[!a-z]", "7-X", 0), 0);
    EXPECT_EQ(fnMatch("\\*", "*", 0), 0);
    EXPECT_EQ(fnMatch("\\*", "\\*", kFnmNoEscape), 0);
    EXPECT_NE(fnMatch(nullptr, "x", 0), 0);

    uint32_t ip = 0U;
    EXPECT_TRUE(parseIpv4("10.0.2.15", ip));
    EXPECT_EQ(ip, 0x0A00020FU);
    char ipBuf[16] { };
    EXPECT_TRUE(formatIpv4(ip, ipBuf, sizeof(ipBuf)));
    EXPECT_STREQ(ipBuf, "10.0.2.15");
    EXPECT_TRUE(parseIpv4("127.1", ip));
    EXPECT_EQ(ip, 0x7F000001U);
    EXPECT_TRUE(parseIpv4("0x7f.0.0.01", ip));
    EXPECT_EQ(ip, 0x7F000001U);
    EXPECT_FALSE(parseIpv4("256.0.0.1", ip));
    EXPECT_FALSE(parseIpv4("1.2.3.", ip));
    EXPECT_FALSE(formatIpv4(ip, ipBuf, 4U));

    char a0[]                     = "prog";
    char a1[]                     = "-a";
    char a2[]                     = "-bval";
    char a3[]                     = "--long=xyz";
    char a4[]                     = "--flag";
    char a5[]                     = "pos";
    char* argv[]                  = { a0, a1, a2, a3, a4, a5, nullptr };
    int flagOut                   = 0;
    const GetoptOption longOpts[] = {
        { "long", 1, nullptr, 'L' },
        { "flag", 0, &flagOut, 99 },
        { nullptr, 0, nullptr, 0 },
    };
    GetoptState st { };
    int lidx = -1;
    const GetoptRequest req { 6, argv, "ab:", longOpts, &lidx };
    EXPECT_EQ(getoptStep(req, st), 'a');
    EXPECT_EQ(getoptStep(req, st), 'b');
    EXPECT_STREQ(st.optarg, "val");
    EXPECT_EQ(getoptStep(req, st), 'L');
    EXPECT_STREQ(st.optarg, "xyz");
    EXPECT_EQ(lidx, 0);
    EXPECT_EQ(getoptStep(req, st), 0);
    EXPECT_EQ(flagOut, 99);
    EXPECT_EQ(getoptStep(req, st), -1);
    EXPECT_EQ(st.optind, 5);
}

TEST(LibcPhase4Test, PosixBreAndEreRegex)
{
    using namespace victorios::libc;

    RegexProgram prog { };
    RegexMatch m[4] { };

    ASSERT_EQ(compileRegex(prog, "^([a-z]+)-([0-9]{2,4})$", kRegExtended), 0);
    EXPECT_EQ(execRegex(prog, "abc-123", 4U, m, 0), 0);
    EXPECT_EQ(m[0].rmSo, 0);
    EXPECT_EQ(m[0].rmEo, 7);
    EXPECT_EQ(m[1].rmSo, 0);
    EXPECT_EQ(m[1].rmEo, 3);
    EXPECT_EQ(m[2].rmSo, 4);
    EXPECT_EQ(m[2].rmEo, 7);
    EXPECT_EQ(execRegex(prog, "abc-1", 4U, m, 0), kRegNoMatch);

    ASSERT_EQ(compileRegex(prog, "\\([[:alpha:]]\\+\\)\\|\\([0-9]\\+\\)", kRegIcase), 0);
    EXPECT_EQ(execRegex(prog, "42", 3U, m, 0), 0);
    EXPECT_EQ(m[0].rmSo, 0);
    EXPECT_EQ(m[0].rmEo, 2);

    ASSERT_EQ(compileRegex(prog, "^foo$", kRegExtended | kRegNewline), 0);
    EXPECT_EQ(execRegex(prog, "bar\nfoo\nbaz", 1U, m, 0), 0);
    EXPECT_EQ(m[0].rmSo, 4);
    EXPECT_EQ(m[0].rmEo, 7);

    EXPECT_EQ(compileRegex(prog, "[unclosed", kRegExtended), kRegBadPat);
    EXPECT_EQ(compileRegex(prog, "(unclosed", kRegExtended), kRegBadPat);
}

TEST(LibcPhase4Test, FnmatchBracketBackslashIsLiteralAndInvalidClassFails)
{
    using namespace victorios::libc;

    // A backslash inside a bracket expression is a literal character.
    EXPECT_EQ(fnMatch("[[?*\\]", "\\", 0), 0);
    EXPECT_EQ(fnMatch("[]?*\\]", "]", 0), 0);
    EXPECT_NE(fnMatch("[[?*\\]", "a", 0), 0);
    // An unterminated `[:` class invalidates the bracket; `[` is literal.
    EXPECT_NE(fnMatch("*[![:digit:]]*/[![:d-d]", "a/b", kFnmPathname), 0);
    EXPECT_NE(fnMatch("*[![:digit:]]*/[[:d-d]", "a/[", kFnmPathname), 0);
}

TEST(LibcPhase4Test, RegexIcaseNegatedBracketAndUtf8EscapedHighByte)
{
    using namespace victorios::libc;

    RegexProgram prog { };
    // Case folding applies to the bracket set itself, not just the input.
    ASSERT_EQ(compileRegex(prog, "[^aBcC]", kRegIcase), 0);
    EXPECT_EQ(execRegex(prog, "A", 1U, nullptr, 0), kRegNoMatch);
    EXPECT_EQ(execRegex(prog, "b", 1U, nullptr, 0), kRegNoMatch);
    EXPECT_EQ(execRegex(prog, "d", 1U, nullptr, 0), 0);
    EXPECT_EQ(execRegex(prog, "D", 1U, nullptr, 0), 0);
    // A backslash before an invalid UTF-8 byte fails only in UTF-8 mode.
    EXPECT_EQ(compileRegex(prog, "\\\xfc", 0, true), kRegBadPat);
    EXPECT_EQ(compileRegex(prog, "\\\xfc", 0, false), 0);
    // UTF-8 validation covers lead bytes, continuations, and overlong forms.
    EXPECT_EQ(compileRegex(prog, "\xc3\xa9", 0, true), 0);
    EXPECT_EQ(compileRegex(prog, "\xc3\x28", 0, true), kRegBadPat);
    EXPECT_EQ(compileRegex(prog, "\x80", 0, true), kRegBadPat);
    EXPECT_EQ(compileRegex(prog, "\xe0\x80\x80", 0, true), kRegBadPat);
    EXPECT_EQ(compileRegex(prog, "\xe0\xa0\x80", 0, true), 0);
    EXPECT_EQ(compileRegex(prog, "\xed\xa0\x80", 0, true), kRegBadPat);
    EXPECT_EQ(compileRegex(prog, "\xf0\x90\x80\x80", 0, true), 0);
    EXPECT_EQ(compileRegex(prog, "\xf4\x90\x80\x80", 0, true), kRegBadPat);
    EXPECT_EQ(compileRegex(prog, "\xf4\x8f\xbf\xbf", 0, true), 0);
    EXPECT_EQ(compileRegex(prog, "\xc3", 0, true), kRegBadPat);
}

TEST(LibcPhase4Test, RejectsInvalidIntervalsAndRunsLinearNfaWithoutStackOverflow)
{
    using namespace victorios::libc;

    RegexProgram prog { };
    EXPECT_EQ(compileRegex(prog, "a{5,2}", kRegExtended), kRegBadPat);
    EXPECT_EQ(compileRegex(prog, "a{300}", kRegExtended), kRegBadPat);
    ASSERT_EQ(compileRegex(prog, "a{2,4}", kRegExtended), 0);
    EXPECT_EQ(execRegex(prog, "a", 1U, nullptr, 0), kRegNoMatch);
    EXPECT_EQ(execRegex(prog, "aaa", 1U, nullptr, 0), 0);

    // Long .* match must run iteratively without exhausting a 32 KiB stack.
    std::string longStr(500U, 'x');
    RegexMatch m[2] { };
    ASSERT_EQ(compileRegex(prog, ".*", kRegExtended), 0);
    EXPECT_EQ(execRegex(prog, longStr.c_str(), 1U, m, 0), 0);
    EXPECT_EQ(m[0].rmSo, 0);
    EXPECT_EQ(m[0].rmEo, 500);

    // Pathological ReDoS pattern completes immediately in linear time.
    const char* evil = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaac";
    ASSERT_EQ(compileRegex(prog, "(a+)+b", kRegExtended), 0);
    EXPECT_EQ(execRegex(prog, evil, 2U, m, 0), kRegNoMatch);
    EXPECT_EQ(fnMatch("*a*a*a*a*a*a*b", evil, 0), 1);

    // Excessive parenthesized nesting depth fails closed without stack overflow.
    std::string deepEre(64U, '(');
    deepEre += 'a';
    deepEre.append(64U, ')');
    EXPECT_EQ(compileRegex(prog, deepEre.c_str(), kRegExtended), kRegBadPat);

    std::string deepBre;
    for (size_t i = 0U; i < 64U; ++i)
        deepBre += "\\(";
    deepBre += 'a';
    for (size_t i = 0U; i < 64U; ++i)
        deepBre += "\\)";
    EXPECT_EQ(compileRegex(prog, deepBre.c_str(), 0), kRegBadPat);
}
