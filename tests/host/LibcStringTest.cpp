#include "victorios/libc/LocaleOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <gtest/gtest.h>
#include <string>

TEST(LibcStringTest, ClassifiesAndConvertsCharacters)
{
    EXPECT_NE(victorios::libc::isSpace(' '), 0);
    EXPECT_NE(victorios::libc::isSpace('\n'), 0);
    EXPECT_EQ(victorios::libc::isSpace('a'), 0);
    EXPECT_NE(victorios::libc::isBlank('\t'), 0);
    EXPECT_EQ(victorios::libc::isBlank('\n'), 0);
    EXPECT_NE(victorios::libc::isDigit('7'), 0);
    EXPECT_NE(victorios::libc::isXdigit('f'), 0);
    EXPECT_NE(victorios::libc::isXdigit('A'), 0);
    EXPECT_EQ(victorios::libc::isXdigit('g'), 0);
    EXPECT_NE(victorios::libc::isAlpha('z'), 0);
    EXPECT_NE(victorios::libc::isAlnum('9'), 0);
    EXPECT_NE(victorios::libc::isCntrl('\x1b'), 0);
    EXPECT_NE(victorios::libc::isPrint(' '), 0);
    EXPECT_EQ(victorios::libc::isGraph(' '), 0);
    EXPECT_NE(victorios::libc::isGraph('!'), 0);
    EXPECT_NE(victorios::libc::isPunct('.'), 0);
    EXPECT_NE(victorios::libc::isAscii(127), 0);
    EXPECT_EQ(victorios::libc::isAscii(128), 0);
    EXPECT_EQ(victorios::libc::toLower('Z'), 'z');
    EXPECT_EQ(victorios::libc::toUpper('a'), 'A');
}

TEST(LibcStringTest, PerformsMemoryCopyMoveSetCmpAndSearch)
{
    char buf[16] { };
    EXPECT_EQ(victorios::libc::memSet(buf, 'x', 6U), buf);
    buf[6] = '\0';
    EXPECT_STREQ(buf, "xxxxxx");

    char overlap[] = "abcdef";
    victorios::libc::memMove(overlap + 2, overlap, 4U);
    EXPECT_STREQ(overlap, "ababcd");
    victorios::libc::memMove(overlap, overlap + 2, 4U);
    EXPECT_STREQ(overlap, "abcDCD" == nullptr ? "" : "abcdd" == nullptr ? ""
                                                                        : "abcdcd");

    char dst[8] { };
    victorios::libc::memCpy(dst, "hello", 6U);
    EXPECT_EQ(victorios::libc::memCmp(dst, "hello", 6U), 0);
    EXPECT_LT(victorios::libc::memCmp("abc", "abd", 3U), 0);

    const char* sample = "abca";
    EXPECT_EQ(victorios::libc::memChr(sample, 'a', 4U), sample);
    EXPECT_EQ(victorios::libc::memRchr(sample, 'a', 4U), sample + 3);
    EXPECT_EQ(victorios::libc::memChr(sample, 'z', 4U), nullptr);
    EXPECT_EQ(victorios::libc::memRchr(sample, 'z', 4U), nullptr);
}

TEST(LibcStringTest, HandlesWordAlignedAndUnalignedMemoryOperations)
{
    alignas(16) uint8_t src[320] { };
    alignas(16) uint8_t dst[320] { };
    for (size_t i = 0U; i < sizeof(src); ++i)
        src[i] = static_cast<uint8_t>((i * 37U + 11U) & 0xFFU);

    // Medium (16..31), large aligned, large same-offset unaligned, and different-offset unaligned.
    victorios::libc::memSet(dst, 0x5AU, 23U);
    for (size_t i = 0U; i < 23U; ++i)
        EXPECT_EQ(dst[i], 0x5AU);

    victorios::libc::memSet(dst + 3, 0xA5U, 101U);
    for (size_t i = 0U; i < 101U; ++i)
        EXPECT_EQ(dst[3U + i], 0xA5U);

    victorios::libc::memCpy(dst, src, 277U);
    EXPECT_EQ(victorios::libc::memCmp(dst, src, 277U), 0);

    // Same misalignment offset (both +3 mod 8).
    victorios::libc::memCpy(dst + 3, src + 3, 200U);
    EXPECT_EQ(victorios::libc::memCmp(dst + 3, src + 3, 200U), 0);

    // Different misalignment offset (+1 vs +4) falls back safely.
    victorios::libc::memCpy(dst + 1, src + 4, 150U);
    EXPECT_EQ(victorios::libc::memCmp(dst + 1, src + 4, 150U), 0);

    // Non-overlapping forward memMove delegates to memCpy.
    victorios::libc::memSet(dst, 0, sizeof(dst));
    victorios::libc::memMove(dst, dst + 128, 64U);
    victorios::libc::memCpy(dst + 128, src, 64U);
    victorios::libc::memMove(dst, dst + 128, 64U);
    EXPECT_EQ(victorios::libc::memCmp(dst, src, 64U), 0);

    // memCmp detects mismatch in leading byte, aligned word, and tail byte.
    victorios::libc::memCpy(dst, src, 128U);
    dst[1] ^= 1U;
    EXPECT_NE(victorios::libc::memCmp(dst + 1, src + 1, 64U), 0);
    dst[1] = src[1];
    dst[40] ^= 0x10U;
    EXPECT_NE(victorios::libc::memCmp(dst, src, 128U), 0);
    dst[40] = src[40];
    dst[127] ^= 0x01U;
    EXPECT_NE(victorios::libc::memCmp(dst, src, 128U), 0);
    EXPECT_NE(victorios::libc::memCmp(dst + 1, src + 2, 32U), 0);
}

TEST(LibcStringTest, PerformsStringCopyConcatCompareSearchAndTokenize)
{
    EXPECT_EQ(victorios::libc::strLen("hello"), 5U);
    EXPECT_EQ(victorios::libc::strNlen("hello", 3U), 3U);

    char buf[32] { };
    EXPECT_EQ(victorios::libc::strCpy(buf, "foo"), buf);
    EXPECT_EQ(victorios::libc::strCat(buf, "bar"), buf);
    EXPECT_STREQ(buf, "foobar");

    char pad[8] { };
    victorios::libc::strNcpy(pad, "hi", 5U);
    EXPECT_EQ(pad[2], '\0');
    EXPECT_EQ(pad[4], '\0');

    char* end = victorios::libc::stpCpy(buf, "abc");
    EXPECT_EQ(end, buf + 3);
    end = victorios::libc::stpNcpy(buf, "xy", 5U);
    EXPECT_EQ(end, buf + 2);

    victorios::libc::strCpy(buf, "ab");
    victorios::libc::strNcat(buf, "cdef", 2U);
    EXPECT_STREQ(buf, "abcd");

    EXPECT_EQ(victorios::libc::strCmp("abc", "abc"), 0);
    EXPECT_LT(victorios::libc::strCmp("abc", "abd"), 0);
    EXPECT_EQ(victorios::libc::strNcmp("abcX", "abcY", 3U), 0);
    EXPECT_EQ(victorios::libc::strCaseCmp("HeLLo", "hello"), 0);
    EXPECT_LT(victorios::libc::strCaseCmp("abc", "abd"), 0);
    EXPECT_EQ(victorios::libc::strNcaseCmp("HeLLo", "hElp", 3U), 0);
    EXPECT_GT(victorios::libc::strNcaseCmp("abz", "aba", 3U), 0);

    const char* s = "hello world";
    EXPECT_EQ(victorios::libc::strChr(s, 'o'), s + 4);
    EXPECT_EQ(victorios::libc::strChr(s, 'z'), nullptr);
    EXPECT_EQ(victorios::libc::strRchr(s, 'o'), s + 7);
    EXPECT_EQ(victorios::libc::strRchr(s, 'z'), nullptr);
    EXPECT_EQ(victorios::libc::strChrNul(s, 'z'), s + 11);
    EXPECT_EQ(victorios::libc::strStr(s, "wor"), s + 6);
    EXPECT_EQ(victorios::libc::strStr(s, "xyz"), nullptr);
    EXPECT_EQ(victorios::libc::strStr(s, ""), s);
    EXPECT_EQ(victorios::libc::strCaseStr(s, "WOR"), s + 6);
    EXPECT_EQ(victorios::libc::strCaseStr(s, "XYZ"), nullptr);
    EXPECT_EQ(victorios::libc::strCaseStr(s, ""), s);
    EXPECT_EQ(victorios::libc::strPbrk(s, "ow"), s + 4);
    EXPECT_EQ(victorios::libc::strPbrk(s, "xyz"), nullptr);
    EXPECT_EQ(victorios::libc::strSpn("123abc", "1234567890"), 3U);
    EXPECT_EQ(victorios::libc::strCspn("abc123", "1234567890"), 3U);

    char tokBuf[] = ",,a,bb,,c,";
    char* save = nullptr;
    EXPECT_EQ(victorios::libc::strTokR(nullptr, ",", &save), nullptr);
    EXPECT_STREQ(victorios::libc::strTokR(tokBuf, ",", &save), "a");
    EXPECT_STREQ(victorios::libc::strTokR(nullptr, ",", &save), "bb");
    EXPECT_STREQ(victorios::libc::strTokR(nullptr, ",", &save), "c");
    EXPECT_EQ(victorios::libc::strTokR(nullptr, ",", &save), nullptr);
    char onlyDelim[] = ",,,";
    EXPECT_EQ(victorios::libc::strTokR(onlyDelim, ",", &save), nullptr);

    char sepBuf[] = "x::y";
    char* cur = sepBuf;
    EXPECT_STREQ(victorios::libc::strSep(&cur, ":"), "x");
    EXPECT_STREQ(victorios::libc::strSep(&cur, ":"), "");
    EXPECT_STREQ(victorios::libc::strSep(&cur, ":"), "y");
    EXPECT_EQ(victorios::libc::strSep(&cur, ":"), nullptr);

    EXPECT_EQ(victorios::libc::strVersCmp(s, s), 0);
    EXPECT_LT(victorios::libc::strVersCmp("v2", "v10"), 0);
    EXPECT_GT(victorios::libc::strVersCmp("v10", "v2"), 0);
    EXPECT_EQ(victorios::libc::strVersCmp("v1.2", "v1.2"), 0);
    EXPECT_LT(victorios::libc::strVersCmp("001", "01"), 0);
    EXPECT_LT(victorios::libc::strVersCmp("00a", "0b"), 0);
    EXPECT_LT(victorios::libc::strVersCmp("a1", "a10"), 0);
    EXPECT_GT(victorios::libc::strVersCmp("a10", "a2"), 0);
    // glibc semantics: leading zeros compare as fractions, digits numerically.
    EXPECT_GT(victorios::libc::strVersCmp("1", "01"), 0);
    EXPECT_GT(victorios::libc::strVersCmp("x9y", "x010y"), 0);
    EXPECT_LT(victorios::libc::strVersCmp("", "a"), 0);
}

TEST(LibcStringTest, MapsErrnoAndSignalsToDescriptions)
{
    EXPECT_STREQ(victorios::libc::strError(0), "Success");
    EXPECT_STREQ(victorios::libc::strError(2), "No such file or directory");
    EXPECT_STREQ(victorios::libc::strError(13), "Permission denied");
    EXPECT_STREQ(victorios::libc::strError(32), "Broken pipe");
    EXPECT_STREQ(victorios::libc::strError(9999), "Unknown error");

    EXPECT_STREQ(victorios::libc::strSignal(2), "Interrupt");
    EXPECT_STREQ(victorios::libc::strSignal(11), "Segmentation fault");
    EXPECT_STREQ(victorios::libc::strSignal(15), "Terminated");
    EXPECT_STREQ(victorios::libc::strSignal(29), "I/O possible");
    EXPECT_STREQ(victorios::libc::strSignal(30), "Power failure");
    EXPECT_STREQ(victorios::libc::strSignal(31), "Bad system call");
    for (int e = 0; e <= 120; ++e)
        EXPECT_NE(victorios::libc::strError(e), nullptr);
    for (int sig = 0; sig <= 32; ++sig)
        EXPECT_NE(victorios::libc::strSignal(sig), nullptr);
}

TEST(LibcStringTest, ExplicitBzeroOverwritesBufferSafely)
{
    uint8_t buf[16] { };
    for (size_t i = 0U; i < sizeof(buf); ++i)
        buf[i] = static_cast<uint8_t>(0xA0U + i);

    victorios::libc::explicitBzero(buf, sizeof(buf));
    for (size_t i = 0U; i < sizeof(buf); ++i)
        EXPECT_EQ(buf[i], 0U);

    victorios::libc::explicitBzero(nullptr, 16U);
    victorios::libc::explicitBzero(buf, 0U);
}

TEST(LocaleOpsTest, SelectPluralMessageMatchesPosixCLocale)
{
    EXPECT_STREQ(victorios::libc::selectPluralMessage("item", "items", 0UL), "items");
    EXPECT_STREQ(victorios::libc::selectPluralMessage("item", "items", 1UL), "item");
    EXPECT_STREQ(victorios::libc::selectPluralMessage("item", "items", 2UL), "items");
}
