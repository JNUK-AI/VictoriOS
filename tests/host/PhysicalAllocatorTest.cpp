#include "victorios/mm/PhysicalAllocator.hpp"

#include <array>
#include <gtest/gtest.h>

using victorios::boot::BootInfo;
using victorios::boot::BootModule;
using victorios::boot::kBootInfoMagic;
using victorios::boot::kBootInfoVersion;
using victorios::boot::MemoryKind;
using victorios::boot::MemoryRegion;
using victorios::mm::kFrameSize;
using victorios::mm::PhysicalAllocator;

TEST(PhysicalAllocatorTest, ReservesLowKernelAndBitmapAndAllocatesCleanly)
{
    const MemoryRegion regions[] = {
        { 0x0ULL, 0x100000ULL, MemoryKind::Usable, 0U },
        { 0x100000ULL, 0x20000ULL, MemoryKind::Usable, 0U },
        { 0x120000ULL, 0x10000ULL, MemoryKind::Reserved, 0U },
    };
    const BootModule mods[] = {
        { 0x105000ULL, 0xFFFF800000105000ULL, 0x2000ULL, "init.elf" },
    };
    const BootInfo info {
        .magic              = kBootInfoMagic,
        .version            = kBootInfoVersion,
        .regionCount        = 3U,
        .kernelPhysicalBase = 0x100000ULL,
        .kernelSizeBytes    = 0x4000ULL,
        .hhdmOffset         = 0xFFFF800000000000ULL,
        .pml4PhysicalBase   = 0x1000ULL,
        .acpiRsdpPhysical   = 0ULL,
        .totalUsableBytes   = 0x120000ULL,
        .regions            = regions,
        .moduleCount        = 1U,
        .reserved0          = 0U,
        .modules            = mods,
    };

    std::array<uint8_t, 64U> bitmap { };
    PhysicalAllocator alloc;
    ASSERT_TRUE(alloc.initialize(info, bitmap, 0x104000ULL));

    // Usable above 1 MiB: 0x100000..0x120000 (32 frames), minus 4 kernel, 1 bitmap, 2 module = 25.
    EXPECT_EQ(alloc.freeFrames(), 25U);

    const uint64_t f0 = alloc.allocateFrame();
    const uint64_t f1 = alloc.allocateFrame();
    EXPECT_EQ(f0, 0x107000ULL);
    EXPECT_EQ(f1, 0x108000ULL);
    EXPECT_EQ(alloc.freeFrames(), 23U);
    EXPECT_EQ(alloc.usedFrames(), alloc.totalFrames() - 23U);

    EXPECT_TRUE(alloc.freeFrame(f0));
    EXPECT_FALSE(alloc.freeFrame(f0));
    EXPECT_FALSE(alloc.freeFrame(0x107001ULL));
    EXPECT_FALSE(alloc.freeFrame(0x0ULL));
    EXPECT_FALSE(alloc.freeFrame(0x999000ULL));

    EXPECT_EQ(alloc.allocateFrame(), f0);
}

TEST(PhysicalAllocatorTest, ExhaustsAndRejectsInvalidInitialize)
{
    PhysicalAllocator alloc;
    EXPECT_EQ(alloc.allocateFrame(), 0ULL);

    BootInfo bad { };
    std::array<uint8_t, 64U> bitmap { };
    EXPECT_FALSE(alloc.initialize(bad, bitmap, 0ULL));

    const MemoryRegion region { 0x100000ULL, 0x2000ULL, MemoryKind::Usable, 0U };
    const BootInfo tiny {
        .magic              = kBootInfoMagic,
        .version            = kBootInfoVersion,
        .regionCount        = 1U,
        .kernelPhysicalBase = 0x200000ULL,
        .kernelSizeBytes    = 0x1000ULL,
        .hhdmOffset         = 0xFFFF800000000000ULL,
        .pml4PhysicalBase   = 0x1000ULL,
        .acpiRsdpPhysical   = 0ULL,
        .totalUsableBytes   = 0x2000ULL,
        .regions            = &region,
    };
    ASSERT_TRUE(alloc.initialize(tiny, bitmap, 0ULL));
    EXPECT_EQ(alloc.freeFrames(), 2U);
    EXPECT_EQ(alloc.allocateFrame(), 0x100000ULL);
    EXPECT_EQ(alloc.allocateFrame(), 0x101000ULL);
    EXPECT_EQ(alloc.allocateFrame(), 0ULL);
    EXPECT_EQ(alloc.allocateContiguousFrames(1U), 0ULL);
}

TEST(PhysicalAllocatorTest, AllocatesContiguousRunsAroundGaps)
{
    const MemoryRegion region { 0x100000ULL, 0x8000ULL, MemoryKind::Usable, 0U };
    const BootInfo info {
        .magic              = kBootInfoMagic,
        .version            = kBootInfoVersion,
        .regionCount        = 1U,
        .kernelPhysicalBase = 0x200000ULL,
        .kernelSizeBytes    = 0x1000ULL,
        .hhdmOffset         = 0xFFFF800000000000ULL,
        .pml4PhysicalBase   = 0x1000ULL,
        .acpiRsdpPhysical   = 0ULL,
        .totalUsableBytes   = 0x8000ULL,
        .regions            = &region,
    };

    std::array<uint8_t, 64U> bitmap { };
    PhysicalAllocator alloc;
    ASSERT_TRUE(alloc.initialize(info, bitmap, 0ULL));
    EXPECT_EQ(alloc.allocateContiguousFrames(0U), 0ULL);

    // Reserve frame 2 (0x102000) to split into [0..1] (2 frames) and [3..7] (5 frames).
    alloc.reserveRange(0x102000ULL, 0x1000ULL);
    const uint64_t run = alloc.allocateContiguousFrames(4U);
    EXPECT_EQ(run, 0x103000ULL);
    EXPECT_EQ(alloc.freeFrames(), 3U);
    EXPECT_EQ(alloc.allocateContiguousFrames(3U), 0ULL);
    EXPECT_EQ(alloc.allocateContiguousFrames(2U), 0x100000ULL);
}

TEST(PhysicalAllocatorTest, TracksFrameRefCountsAndDefersReleaseUntilZero)
{
    const MemoryRegion region { 0x100000ULL, 0x10000ULL, MemoryKind::Usable, 0U };
    const BootInfo info {
        .magic              = kBootInfoMagic,
        .version            = kBootInfoVersion,
        .regionCount        = 1U,
        .kernelPhysicalBase = 0x200000ULL,
        .kernelSizeBytes    = 0x1000ULL,
        .hhdmOffset         = 0xFFFF800000000000ULL,
        .pml4PhysicalBase   = 0x1000ULL,
        .acpiRsdpPhysical   = 0ULL,
        .totalUsableBytes   = 0x10000ULL,
        .regions            = &region,
    };

    PhysicalAllocator uninit;
    std::array<uint16_t, 512U> refCounts { };
    EXPECT_FALSE(uninit.attachRefCounts(refCounts, 0ULL));
    EXPECT_FALSE(uninit.retainFrame(0x100000ULL));
    EXPECT_EQ(uninit.frameRefCount(0x100000ULL), 0U);

    std::array<uint8_t, 64U> bitmap { };
    PhysicalAllocator alloc;
    ASSERT_TRUE(alloc.initialize(info, bitmap, 0ULL));
    alloc.reserveRange(0x100000ULL, 0x1000ULL);

    const uint64_t untracked = alloc.allocateFrame();
    EXPECT_EQ(alloc.frameRefCount(untracked), 1U);
    EXPECT_FALSE(alloc.retainFrame(untracked));
    EXPECT_TRUE(alloc.freeFrame(untracked));

    EXPECT_FALSE(alloc.attachRefCounts(victorios::types::Span<uint16_t> { }, 0ULL));
    ASSERT_TRUE(alloc.attachRefCounts(refCounts, 0x10F000ULL));
    // Pre-reserved frames keep refCount 0 and reject retain/free.
    const size_t freeBeforeReserved = alloc.freeFrames();
    EXPECT_EQ(alloc.frameRefCount(0x100000ULL), 0U);
    EXPECT_EQ(alloc.frameRefCount(0x10F000ULL), 0U);
    EXPECT_FALSE(alloc.retainFrame(0x100000ULL));
    EXPECT_FALSE(alloc.retainFrame(0x10F000ULL));
    EXPECT_FALSE(alloc.freeFrame(0x100000ULL));
    EXPECT_FALSE(alloc.freeFrame(0x10F000ULL));
    EXPECT_EQ(alloc.freeFrames(), freeBeforeReserved);
    EXPECT_EQ(alloc.frameRefCount(0x0ULL), 0U);
    EXPECT_EQ(alloc.frameRefCount(0x100001ULL), 0U);
    EXPECT_EQ(alloc.frameRefCount(0x102000ULL), 0U);

    const uint64_t shared = alloc.allocateFrame();
    ASSERT_NE(shared, 0ULL);
    EXPECT_EQ(alloc.frameRefCount(shared), 1U);

    ASSERT_TRUE(alloc.retainFrame(shared));
    ASSERT_TRUE(alloc.retainFrame(shared));
    EXPECT_EQ(alloc.frameRefCount(shared), 3U);

    const size_t freeBefore = alloc.freeFrames();
    EXPECT_TRUE(alloc.freeFrame(shared));
    EXPECT_EQ(alloc.frameRefCount(shared), 2U);
    EXPECT_EQ(alloc.freeFrames(), freeBefore);

    EXPECT_TRUE(alloc.freeFrame(shared));
    EXPECT_EQ(alloc.frameRefCount(shared), 1U);
    EXPECT_EQ(alloc.freeFrames(), freeBefore);

    EXPECT_TRUE(alloc.freeFrame(shared));
    EXPECT_EQ(alloc.frameRefCount(shared), 0U);
    EXPECT_EQ(alloc.freeFrames(), freeBefore + 1U);

    const uint64_t contig = alloc.allocateContiguousFrames(2U);
    ASSERT_NE(contig, 0ULL);
    EXPECT_EQ(alloc.frameRefCount(contig), 1U);
    EXPECT_EQ(alloc.frameRefCount(contig + kFrameSize), 1U);
    EXPECT_TRUE(alloc.freeFrame(contig));
    EXPECT_TRUE(alloc.freeFrame(contig + kFrameSize));

    EXPECT_FALSE(alloc.retainFrame(0x100001ULL));
    EXPECT_FALSE(alloc.retainFrame(0x0ULL));
    EXPECT_FALSE(alloc.retainFrame(shared));
}

TEST(PhysicalAllocatorTest, ScansMultiWordBitmapsWithWrapAroundAndTailBytes)
{
    // Non-multiple-of-8 frame count above 256 exercises 64-bit word scan, mid-byte hint,
    // tail-byte scan, and wrap-around from high hint back to freed low frames.
    constexpr uint64_t kRegionBase   = 0x100000ULL;
    constexpr uint64_t kUsableFrames = 140ULL; // spans 18 bytes (> 2 qwords + tail)
    const MemoryRegion region { kRegionBase, kUsableFrames * kFrameSize, MemoryKind::Usable, 0U };
    const BootInfo info {
        .magic              = kBootInfoMagic,
        .version            = kBootInfoVersion,
        .regionCount        = 1U,
        .kernelPhysicalBase = 0x900000ULL,
        .kernelSizeBytes    = 0x1000ULL,
        .hhdmOffset         = 0xFFFF800000000000ULL,
        .pml4PhysicalBase   = 0x1000ULL,
        .acpiRsdpPhysical   = 0ULL,
        .totalUsableBytes   = kUsableFrames * kFrameSize,
        .regions            = &region,
    };

    // Total tracked frames = (0x100000 / 4096) + 140 = 256 + 140 = 396 (not divisible by 8).
    std::array<uint8_t, 64U> bitmap { };
    PhysicalAllocator alloc;
    ASSERT_TRUE(alloc.initialize(info, bitmap, 0ULL));
    ASSERT_EQ(alloc.freeFrames(), kUsableFrames);

    std::array<uint64_t, kUsableFrames> frames { };
    for (size_t i = 0U; i < kUsableFrames; ++i) {
        frames[i] = alloc.allocateFrame();
        ASSERT_NE(frames[i], 0ULL);
    }
    EXPECT_EQ(alloc.freeFrames(), 0U);
    EXPECT_EQ(alloc.allocateFrame(), 0ULL);

    // Free a mid-byte frame and a tail frame, then reallocate in wrap-around order.
    ASSERT_TRUE(alloc.freeFrame(frames[3]));
    ASSERT_TRUE(alloc.freeFrame(frames[138]));
    EXPECT_EQ(alloc.allocateFrame(), frames[3]);
    EXPECT_EQ(alloc.allocateFrame(), frames[138]);
    EXPECT_EQ(alloc.allocateFrame(), 0ULL);

    // Force wrap-around: free low frame, allocate high frame to move hint high, then allocate low.
    ASSERT_TRUE(alloc.freeFrame(frames[139]));
    EXPECT_EQ(alloc.allocateFrame(), frames[139]);
    ASSERT_TRUE(alloc.freeFrame(frames[5]));
    EXPECT_EQ(alloc.allocateFrame(), frames[5]);
}
