// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/mm/PhysicalAllocator.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_ulong(void);

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for PhysicalAllocator.hpp.
/// @return Zero when every assertion holds.
int main()
{
    constexpr size_t kTotalFrames = 264U;
    constexpr size_t kBitmapBytes = kTotalFrames / 8U;
    constexpr uint64_t kUsableFrames = 8ULL;

    uint8_t bitmap[kBitmapBytes] { };
    uint16_t refCounts[kTotalFrames] { };

    const victorios::boot::MemoryRegion regions[1] {
        victorios::boot::MemoryRegion {
            .baseAddress = victorios::mm::kLowReservedLimit,
            .lengthBytes = kUsableFrames * victorios::mm::kFrameSize,
            .kind = victorios::boot::MemoryKind::Usable,
            .reserved = 0U,
        }
    };

    victorios::boot::BootInfo bootInfo { };
    bootInfo.magic = victorios::boot::kBootInfoMagic;
    bootInfo.version = victorios::boot::kBootInfoVersion;
    bootInfo.regionCount = 1U;
    bootInfo.hhdmOffset = 0xFFFF800000000000ULL;
    bootInfo.regions = regions;

    victorios::mm::PhysicalAllocator allocator;
    const bool initOk = allocator.initialize(
        bootInfo,
        victorios::types::Span<uint8_t>(bitmap, kBitmapBytes),
        0ULL);
    VICTORIOS_VERIFY_ASSERT(initOk);
    VICTORIOS_VERIFY_ASSERT(allocator.totalFrames() == kTotalFrames);
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrames() == kUsableFrames);

    const bool attachOk = allocator.attachRefCounts(
        victorios::types::Span<uint16_t>(refCounts, kTotalFrames),
        0ULL);
    VICTORIOS_VERIFY_ASSERT(attachOk);

    // Pre-reserved frames keep refCount 0 and cannot be retained or freed.
    const uint64_t reservedFrame = 0ULL;
    VICTORIOS_VERIFY_ASSERT(allocator.frameRefCount(reservedFrame) == 0U);
    VICTORIOS_VERIFY_ASSERT(!allocator.retainFrame(reservedFrame));
    VICTORIOS_VERIFY_ASSERT(!allocator.freeFrame(reservedFrame));

    const uint64_t f1 = allocator.allocateFrame();
    const uint64_t f2 = allocator.allocateFrame();
    VICTORIOS_VERIFY_ASSERT(f1 >= victorios::mm::kLowReservedLimit);
    VICTORIOS_VERIFY_ASSERT(f2 >= victorios::mm::kLowReservedLimit);
    VICTORIOS_VERIFY_ASSERT((f1 & (victorios::mm::kFrameSize - 1ULL)) == 0ULL);
    VICTORIOS_VERIFY_ASSERT((f2 & (victorios::mm::kFrameSize - 1ULL)) == 0ULL);
    VICTORIOS_VERIFY_ASSERT(f1 != f2);
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrames() == kUsableFrames - 2ULL);
    VICTORIOS_VERIFY_ASSERT(allocator.frameRefCount(f1) == 1U);

    // Reject unaligned, low-reserved, and invalid-frame releases.
    VICTORIOS_VERIFY_ASSERT(!allocator.freeFrame(0ULL));
    VICTORIOS_VERIFY_ASSERT(!allocator.freeFrame(f1 + 1ULL));
    VICTORIOS_VERIFY_ASSERT(!allocator.freeFrame(kTotalFrames * victorios::mm::kFrameSize));
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrames() == kUsableFrames - 2ULL);

    // CoW retain keeps frame allocated until final release.
    VICTORIOS_VERIFY_ASSERT(allocator.retainFrame(f1));
    VICTORIOS_VERIFY_ASSERT(allocator.frameRefCount(f1) == 2U);
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrame(f1));
    VICTORIOS_VERIFY_ASSERT(allocator.frameRefCount(f1) == 1U);
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrames() == kUsableFrames - 2ULL);

    VICTORIOS_VERIFY_ASSERT(allocator.freeFrame(f1));
    VICTORIOS_VERIFY_ASSERT(allocator.frameRefCount(f1) == 0U);
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrames() == kUsableFrames - 1ULL);

    // Double-free fails closed.
    VICTORIOS_VERIFY_ASSERT(!allocator.freeFrame(f1));
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrame(f2));

    // Permanent bad-frame quarantine blocks retain and never returns frame to free pool.
    uint8_t quarantineBitmap[kBitmapBytes] { };
    VICTORIOS_VERIFY_ASSERT(
        allocator.attachQuarantineBitmap(victorios::types::Span<uint8_t>(quarantineBitmap, kBitmapBytes), 0ULL));
    const uint64_t badFrame = allocator.allocateFrame();
    VICTORIOS_VERIFY_ASSERT(badFrame >= victorios::mm::kLowReservedLimit);
    VICTORIOS_VERIFY_ASSERT(allocator.quarantineFrame(badFrame));
    VICTORIOS_VERIFY_ASSERT(allocator.isFrameQuarantined(badFrame));
    VICTORIOS_VERIFY_ASSERT(allocator.quarantinedFrames() == 1U);
    VICTORIOS_VERIFY_ASSERT(!allocator.retainFrame(badFrame));
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrame(badFrame));
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrames() == kUsableFrames - 1ULL);
    VICTORIOS_VERIFY_ASSERT(allocator.quarantineRange(badFrame, badFrame + victorios::mm::kFrameSize) == 1U);

    // Symbolic unaligned or out-of-range frame releases fail closed.
    const uint64_t symAddr = __VERIFIER_nondet_ulong();
    if ((symAddr & (victorios::mm::kFrameSize - 1ULL)) != 0ULL
        || symAddr < victorios::mm::kLowReservedLimit
        || symAddr >= kTotalFrames * victorios::mm::kFrameSize) {
        VICTORIOS_VERIFY_ASSERT(!allocator.freeFrame(symAddr));
    }
    VICTORIOS_VERIFY_ASSERT(allocator.freeFrames() == kUsableFrames - 1ULL);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
