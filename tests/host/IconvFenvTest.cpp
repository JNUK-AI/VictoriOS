#include "victorios/libc/FenvOps.hpp"
#include "victorios/libc/IconvOps.hpp"

#include <cstring>
#include <gtest/gtest.h>

using victorios::libc::iconvConvert;
using victorios::libc::IconvKind;
using victorios::libc::iconvPairKind;
using victorios::libc::utf8Decode;
using victorios::libc::utf8Encode;

TEST(IconvOpsTest, ClassifiesCodesetPairs)
{
    EXPECT_EQ(iconvPairKind("UTF-8", "UTF-8"), IconvKind::Utf8);
    EXPECT_EQ(iconvPairKind("utf-8", "ASCII"), IconvKind::Ascii);
    EXPECT_EQ(iconvPairKind("UTF-8", "ISO-8859-1"), IconvKind::Utf8ToLatin1);
    EXPECT_EQ(iconvPairKind("ISO-8859-1", "UTF-8"), IconvKind::Latin1ToUtf8);
    EXPECT_EQ(iconvPairKind("latin1", "latin1"), IconvKind::Passthrough);
    EXPECT_EQ(iconvPairKind("UTF-16", "UTF-8"), IconvKind::Unsupported);
    EXPECT_EQ(iconvPairKind(nullptr, "UTF-8"), IconvKind::Unsupported);
}

TEST(IconvOpsTest, ConvertsUtf8Latin1AndAscii)
{
    // Latin-1 "caf\xE9" -> UTF-8 "caf\xC3\xA9"
    const uint8_t latin[] = { 'c', 'a', 'f', 0xE9 };
    uint8_t out[16] { };
    size_t outLen = 0U;
    EXPECT_EQ(iconvConvert({ IconvKind::Latin1ToUtf8, latin, sizeof(latin), out, sizeof(out) }, outLen), 0);
    EXPECT_EQ(outLen, 5U);
    EXPECT_EQ(std::memcmp(out, "caf\xC3\xA9", 5U), 0);

    // UTF-8 back to Latin-1.
    const uint8_t utf8[] = { 'c', 'a', 'f', 0xC3, 0xA9 };
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8ToLatin1, utf8, sizeof(utf8), out, sizeof(out) }, outLen), 0);
    EXPECT_EQ(outLen, 4U);
    EXPECT_EQ(std::memcmp(out, latin, 4U), 0);

    // UTF-8 passthrough validates sequences.
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8, utf8, sizeof(utf8), out, sizeof(out) }, outLen), 0);
    EXPECT_EQ(outLen, 5U);
    const uint8_t badUtf8[] = { 0xFF };
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8, badUtf8, 1U, out, sizeof(out) }, outLen), 1);

    // ASCII filter rejects bytes above 0x7F.
    const uint8_t high[] = { 'a', 0x80 };
    EXPECT_EQ(iconvConvert({ IconvKind::Ascii, high, sizeof(high), out, sizeof(out) }, outLen), 1);
    const uint8_t ok[] = { 'a', 'b' };
    EXPECT_EQ(iconvConvert({ IconvKind::Ascii, ok, sizeof(ok), out, sizeof(out) }, outLen), 0);
    EXPECT_EQ(outLen, 2U);

    // Output overflow reports E2BIG (2).
    uint8_t tiny[1] { };
    EXPECT_EQ(iconvConvert({ IconvKind::Latin1ToUtf8, latin, sizeof(latin), tiny, sizeof(tiny) }, outLen), 2);
}

TEST(IconvOpsTest, Utf8CodecRoundTrips)
{
    uint32_t cp          = 0U;
    size_t used          = 0U;
    const uint8_t euro[] = { 0xE2, 0x82, 0xAC }; // U+20AC
    ASSERT_TRUE(utf8Decode(euro, sizeof(euro), cp, used));
    EXPECT_EQ(cp, 0x20ACU);
    EXPECT_EQ(used, 3U);
    uint8_t enc[4] { };
    EXPECT_EQ(utf8Encode(enc, sizeof(enc), cp), 3U);
    EXPECT_EQ(std::memcmp(enc, euro, 3U), 0);
    const uint8_t ascii[] = { 'A' };
    ASSERT_TRUE(utf8Decode(ascii, 1U, cp, used));
    EXPECT_EQ(cp, 'A');
    EXPECT_EQ(used, 1U);
}

TEST(FenvOpsTest, MapsMxcsrAndX87FlagsAndRounding)
{
    using namespace victorios::libc;
    EXPECT_EQ(fenvFlagsFromMxcsr(kMxcsrExcAll | kMxcsrMaskAll), kFeAllExcep);
    EXPECT_EQ(fenvMergeFlags(kX87ExcAll, 0U), kFeAllExcep);
    EXPECT_EQ(fenvRoundFromMxcsr(3U << kMxcsrRoundShift), 3U);
    EXPECT_EQ(fenvRoundFromX87(kX87RoundUp), 2U);
    const uint32_t raised = fenvRaiseMxcsr(0x1F80U, kFeInvalid | kFeDivByZero);
    EXPECT_EQ(raised & kMxcsrExcAll, kFeInvalid | kFeDivByZero);
    EXPECT_EQ(raised & kMxcsrMaskAll, 0U);
    const uint32_t rounded = fenvSetRoundMxcsr(0U, kFeUpward);
    EXPECT_EQ(fenvRoundFromMxcsr(rounded), 2U);
    const uint16_t cw = fenvRaiseX87(0xFFFFU, kFeOverflow);
    EXPECT_EQ(cw & kX87ExcOverflow, 0U);
}

TEST(IconvOpsTest, HandlesFourByteUtf8PassthroughUnsupportedNullsAndOverflow)
{
    uint32_t cp = 0U;
    size_t used = 0U;
    // 4-byte UTF-8 U+1F600 (F0 9F 98 80) round-trip.
    const uint8_t emoji[] = { 0xF0, 0x9F, 0x98, 0x80 };
    ASSERT_TRUE(utf8Decode(emoji, sizeof(emoji), cp, used));
    EXPECT_EQ(cp, 0x1F600U);
    EXPECT_EQ(used, 4U);
    uint8_t enc[4] { };
    EXPECT_EQ(utf8Encode(enc, sizeof(enc), 0x1F600U), 4U);
    EXPECT_EQ(std::memcmp(enc, emoji, 4U), 0);

    // Invalid UTF-8 inputs, truncated sequences, and bad codepoints.
    EXPECT_FALSE(utf8Decode(nullptr, 1U, cp, used));
    EXPECT_FALSE(utf8Decode(emoji, 0U, cp, used));
    EXPECT_FALSE(utf8Decode(emoji, 2U, cp, used));
    const uint8_t badCont[] = { 0xC3, 0x28 };
    EXPECT_FALSE(utf8Decode(badCont, sizeof(badCont), cp, used));
    EXPECT_EQ(utf8Encode(nullptr, 4U, 'A'), 0U);
    EXPECT_EQ(utf8Encode(enc, 0U, 'A'), 0U);
    EXPECT_EQ(utf8Encode(enc, 1U, 0xE9U), 0U);
    EXPECT_EQ(utf8Encode(enc, 2U, 0x20ACU), 0U);
    EXPECT_EQ(utf8Encode(enc, 3U, 0x1F600U), 0U);
    EXPECT_EQ(utf8Encode(enc, 4U, 0x110000U), 0U);

    // Passthrough, Unsupported, null pointers, and E2BIG overflow paths.
    uint8_t out[8] { };
    size_t outLen       = 0U;
    const uint8_t raw[] = { 'x', 0xC3, 0xA9 };
    EXPECT_EQ(iconvConvert({ IconvKind::Passthrough, raw, sizeof(raw), out, sizeof(out) }, outLen), 0);
    EXPECT_EQ(outLen, sizeof(raw));
    EXPECT_EQ(iconvConvert({ IconvKind::Passthrough, raw, sizeof(raw), out, 1U }, outLen), 2);
    EXPECT_EQ(iconvConvert({ IconvKind::Unsupported, raw, 1U, out, sizeof(out) }, outLen), 1);
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8, nullptr, 1U, out, sizeof(out) }, outLen), 1);
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8, raw, 1U, nullptr, sizeof(out) }, outLen), 1);
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8, raw, sizeof(raw), out, 2U }, outLen), 2);
    EXPECT_EQ(iconvConvert({ IconvKind::Ascii, raw, 1U, out, 0U }, outLen), 2);
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8ToLatin1, emoji, sizeof(emoji), out, sizeof(out) }, outLen), 1);
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8ToLatin1, badCont, 1U, out, sizeof(out) }, outLen), 1);
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8ToLatin1, raw, 1U, out, 0U }, outLen), 2);
    const uint8_t euro[] = { 0xE2, 0x82, 0xAC };
    EXPECT_EQ(iconvConvert({ IconvKind::Utf8ToLatin1, euro, sizeof(euro), out, sizeof(out) }, outLen), 1);
}
