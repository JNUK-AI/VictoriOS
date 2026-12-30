#include "victorios/boot/BootBadRam.hpp"
#include "victorios/sys/ProcFs.hpp"

#include <cstring>
#include <gtest/gtest.h>

using victorios::boot::BootBadRamSet;
using victorios::boot::BootPreScanner;
using victorios::boot::kMaxBadRamConfBytes;
using victorios::boot::kMaxBadRamConfLines;
using victorios::boot::kMaxBootBadFrames;
using victorios::boot::NullBootFlushPolicy;
using victorios::sys::ProcFs;
using victorios::sys::ProcPathKind;
using victorios::types::Span;

namespace {

struct CountingFlushPolicy {
    static inline size_t calls = 0U;
    static void flushPage4K(const void* ptr) noexcept
    {
        (void)ptr;
        ++calls;
    }
};

Span<const uint8_t> asBytes(const char* text) noexcept
{
    return Span<const uint8_t>(static_cast<const uint8_t*>(static_cast<const void*>(text)), std::strlen(text));
}

} // namespace

TEST(BootBadRamTest, DeduplicatesAndBoundsFramesAndRanges)
{
    BootBadRamSet set {};
    EXPECT_EQ(set.count(), 0U);
    EXPECT_EQ(set.frameAt(0U), 0ULL);
    EXPECT_FALSE(set.addFrame(0ULL));
    EXPECT_FALSE(set.addFrame(0x200001ULL));
    EXPECT_TRUE(set.addFrame(0x200000ULL));
    EXPECT_TRUE(set.addFrame(0x200000ULL));
    EXPECT_EQ(set.count(), 1U);
    EXPECT_TRUE(set.contains(0x200000ULL));
    EXPECT_FALSE(set.contains(0x201000ULL));
    EXPECT_NE(set.frames(), nullptr);

    EXPECT_TRUE(set.overlapsRange(0x200800ULL, 0x100ULL));
    EXPECT_FALSE(set.overlapsRange(0x201000ULL, 0x1000ULL));
    EXPECT_FALSE(set.overlapsRange(0x200000ULL, 0ULL));

    EXPECT_FALSE(set.addRange(0x300000ULL, 0x300000ULL));
    EXPECT_TRUE(set.addRange(0x300100ULL, 0x302100ULL));
    EXPECT_EQ(set.count(), 4U);
    EXPECT_TRUE(set.contains(0x300000ULL));
    EXPECT_TRUE(set.contains(0x301000ULL));
    EXPECT_TRUE(set.contains(0x302000ULL));

    for (uint32_t i = 0U; i < kMaxBootBadFrames + 4U; ++i) {
        const uint64_t addr = 0x1000000ULL + (static_cast<uint64_t>(i) * 0x1000ULL);
        const bool ok       = set.addFrame(addr);
        if (i < (kMaxBootBadFrames - 4U))
            EXPECT_TRUE(ok);
        else
            EXPECT_FALSE(ok);
    }
    EXPECT_EQ(set.count(), kMaxBootBadFrames);
    set.clear();
    EXPECT_EQ(set.count(), 0U);
}

TEST(BootBadRamTest, ParsesFormatsAndRejectsMalformedConfigs)
{
    BootBadRamSet set {};
    const char* validCfg = "# comment\n"
                           "  \r\n"
                           "bad_frame = 0x200000\n"
                           "bad_frames = 0x300000-0x302000\n"
                           "0x400000\n"
                           "0x500000-0x501000\n";
    EXPECT_TRUE(set.parseConfig(asBytes(validCfg)));
    EXPECT_EQ(set.count(), 5U);
    EXPECT_TRUE(set.contains(0x200000ULL));
    EXPECT_TRUE(set.contains(0x301000ULL));
    EXPECT_TRUE(set.contains(0x400000ULL));
    EXPECT_TRUE(set.contains(0x500000ULL));

    char formatted[1024] {};
    const size_t n = set.formatConfig(formatted, sizeof(formatted));
    EXPECT_GT(n, 0U);
    EXPECT_EQ(set.formatConfig(nullptr, 16U), 0U);
    EXPECT_EQ(set.formatConfig(formatted, 0U), 0U);

    BootBadRamSet roundTrip {};
    EXPECT_TRUE(roundTrip.parseConfig(asBytes(formatted)));
    EXPECT_EQ(roundTrip.count(), set.count());
    for (uint32_t i = 0U; i < set.count(); ++i)
        EXPECT_EQ(roundTrip.frameAt(i), set.frameAt(i));

    EXPECT_FALSE(set.parseConfig(asBytes("unknown_key = 0x200000\n")));
    EXPECT_EQ(set.count(), 0U);
    EXPECT_FALSE(set.parseConfig(asBytes("bad_frame = 0x200001\n")));
    EXPECT_FALSE(set.parseConfig(asBytes("bad_frame = 200000\n")));
    EXPECT_FALSE(set.parseConfig(asBytes("bad_frame = 0xZZZ\n")));
    EXPECT_FALSE(set.parseConfig(asBytes("bad_frames = 0x200000-\n")));
    EXPECT_FALSE(set.parseConfig(asBytes("bad_frames = -0x200000\n")));
    EXPECT_FALSE(set.parseConfig(asBytes("bad_frames = 0x300000-0x200000\n")));
    EXPECT_FALSE(set.parseConfig(asBytes("bad_frame = 0x10000000000000000\n")));

    uint8_t oversized[kMaxBadRamConfBytes + 1U] {};
    EXPECT_FALSE(set.parseConfig(Span<const uint8_t>(oversized, sizeof(oversized))));

    char tooManyLines[kMaxBadRamConfLines + 4U] {};
    std::memset(tooManyLines, '\n', sizeof(tooManyLines) - 1U);
    EXPECT_FALSE(set.parseConfig(asBytes(tooManyLines)));
}

TEST(BootBadRamTest, PreScannerPassesHealthyAndRejectsNull)
{
    alignas(64) uint64_t page[512] {};
    CountingFlushPolicy::calls = 0U;
    EXPECT_FALSE(BootPreScanner<CountingFlushPolicy>::screenFrame4K(nullptr, false));
    EXPECT_TRUE(BootPreScanner<CountingFlushPolicy>::screenFrame4K(page, false));
    EXPECT_EQ(CountingFlushPolicy::calls, 3U);
    EXPECT_EQ(page[0], 0ULL);
    EXPECT_TRUE(BootPreScanner<CountingFlushPolicy>::screenFrame4K(page, true));
    EXPECT_EQ(CountingFlushPolicy::calls, 7U);
    const bool smallOk = BootPreScanner<NullBootFlushPolicy, 8U>::screenFrame4K(page, true);
    EXPECT_TRUE(smallOk);
}

TEST(BootBadRamTest, ProcFsParsesAndFormatsEdacBadRam)
{
    int32_t pid             = 0;
    const ProcPathKind kind = ProcFs::parsePath("/proc/edac_badram", pid);
    EXPECT_EQ(kind, ProcPathKind::EdacBadRam);

    const uint64_t frames[] = { 0x200000ULL, 0x305000ULL };
    char out[256] {};
    const size_t len = ProcFs::formatEdacBadRam(frames, 2U, out, sizeof(out));
    EXPECT_GT(len, 0U);
    EXPECT_NE(std::strstr(out, "bad_frame = 0x0000000000200000"), nullptr);
    EXPECT_NE(std::strstr(out, "bad_frame = 0x0000000000305000"), nullptr);
    EXPECT_EQ(ProcFs::formatEdacBadRam(nullptr, 0U, nullptr, 16U), 0U);
    EXPECT_EQ(ProcFs::formatEdacBadRam(nullptr, 0U, out, 0U), 0U);

    BootBadRamSet parsed {};
    EXPECT_TRUE(parsed.parseConfig(asBytes(out)));
    EXPECT_EQ(parsed.count(), 2U);
}
