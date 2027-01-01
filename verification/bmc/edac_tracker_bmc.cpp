// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/mm/EdacPageTracker.hpp"
#include "victorios/mm/EdacStepState.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

namespace {

/// @brief Compact mock page-frame backend with separate 1D buffers for fast ESBMC solving.
struct MockEdacBackend {
    /// @brief Maximum synthetic frames in this pool.
    static constexpr size_t kPoolSize = 4U;
    /// @brief Separate 1D frame buffer 0 (avoids 2D array pointer-aliasing blowup in Z3).
    alignas(16) static inline uint64_t f0[4] {};
    /// @brief Separate 1D frame buffer 1.
    alignas(16) static inline uint64_t f1[4] {};
    /// @brief Separate 1D frame buffer 2.
    alignas(16) static inline uint64_t f2[4] {};
    /// @brief Separate 1D frame buffer 3.
    alignas(16) static inline uint64_t f3[4] {};
    /// @brief Bump allocation cursor inside the pool.
    size_t nextIndex { 0U };

    /// @brief Allocate one synthetic zeroed frame.
    /// @return Synthetic page-aligned physical address or zero on exhaustion.
    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextIndex >= kPoolSize)
            return 0ULL;
        const size_t idx  = nextIndex++;
        uint64_t* const p = static_cast<uint64_t*>(physToVirt(static_cast<uint64_t>(idx + 1U) * 4096ULL));
        if (p != nullptr) {
            for (size_t w = 0U; w < 4U; ++w)
                p[w] = 0ULL;
        }
        return static_cast<uint64_t>(idx + 1U) * 4096ULL;
    }

    /// @brief Validate and release one synthetic frame back to the pool.
    /// @param phys Synthetic physical address.
    /// @return True when valid and within the pool.
    bool freeFrame(uint64_t phys) noexcept
    {
        if ((phys == 0ULL) || ((phys & 4095ULL) != 0ULL))
            return false;
        const size_t idx = static_cast<size_t>(phys / 4096ULL);
        return (idx >= 1U) && (idx <= kPoolSize);
    }

    /// @brief Translate a synthetic physical address to its host buffer pointer.
    /// @param phys Synthetic physical address.
    /// @return Mutable host buffer pointer or `nullptr`.
    void* physToVirt(uint64_t phys) noexcept
    {
        if ((phys == 0ULL) || ((phys & 4095ULL) != 0ULL))
            return nullptr;
        const size_t idx = static_cast<size_t>(phys / 4096ULL);
        switch (idx) {
        case 1U:
            return f0;
        case 2U:
            return f1;
        case 3U:
            return f2;
        case 4U:
            return f3;
        default:
            return nullptr;
        }
    }
};

} // namespace

/// @brief Bounded model checking entry point for EdacPageTracker.hpp and EdacStepState.hpp.
/// @return Zero when every assertion holds.
int main()
{
    MockEdacBackend backend {};
    const uint64_t p1 = backend.allocateZeroedFrame();
    const uint64_t p2 = backend.allocateZeroedFrame();
    VICTORIOS_VERIFY_ASSERT(p1 != 0ULL && p2 != 0ULL);

    uint64_t screenBuf[4] {};
    using FastScreener = victorios::mm::DramFrameScreener<victorios::mm::NullCacheFlushPolicy, 4U>;
    VICTORIOS_VERIFY_ASSERT(FastScreener::screenFrame(screenBuf, victorios::mm::EdacBootScreen::Quick));
    VICTORIOS_VERIFY_ASSERT(FastScreener::screenFrame(screenBuf, victorios::mm::EdacBootScreen::MarchClflush));
    VICTORIOS_VERIFY_ASSERT(!FastScreener::screenFrame(nullptr, victorios::mm::EdacBootScreen::Quick));

    const uint64_t symOff  = static_cast<uint64_t>(__VERIFIER_nondet_uint() & 0xFFU) * 4096ULL;
    const uint64_t symVirt = 0x400000ULL + symOff;
    victorios::mm::EdacStepWindow win {};
    VICTORIOS_VERIFY_ASSERT(!win.isStepping());
    VICTORIOS_VERIFY_ASSERT(win.beginOrExtend(0U, symVirt, true));
    VICTORIOS_VERIFY_ASSERT(win.beginOrExtend(0U, symVirt, false));
    VICTORIOS_VERIFY_ASSERT(win.count() == 1U && win.isStepping() && win.userHadTf());
    win.reset();
    VICTORIOS_VERIFY_ASSERT(!win.isStepping() && !win.userHadTf());

    const uint64_t orig   = victorios::mm::kFlagPresent | victorios::mm::kFlagUser | victorios::mm::kFlagWritable;
    const uint64_t sealed = victorios::mm::computeSealedPteFlags(orig, victorios::mm::EdacEnforce::StrictTrap);
    VICTORIOS_VERIFY_ASSERT((sealed & victorios::mm::kFlagPresent) == 0ULL);
    VICTORIOS_VERIFY_ASSERT((sealed & victorios::mm::kFlagEdacSealed) != 0ULL);
    const uint64_t opened = victorios::mm::computeUnsealedPteFlags(orig | victorios::mm::kFlagDirty);
    VICTORIOS_VERIFY_ASSERT((opened & victorios::mm::kFlagPresent) != 0ULL);
    VICTORIOS_VERIFY_ASSERT((opened & victorios::mm::kFlagDirty) == 0ULL);

    uint8_t strikes                         = static_cast<uint8_t>(__VERIFIER_nondet_uint() & 1U);
    const bool dirty                        = (__VERIFIER_nondet_uint() & 1U) != 0U;
    const uint8_t prevStrikes               = strikes;
    const victorios::mm::ColdSealAction act = victorios::mm::stepColdSealIdle(dirty, strikes);
    if (dirty || (prevStrikes == 0U)) {
        VICTORIOS_VERIFY_ASSERT(act == victorios::mm::ColdSealAction::ClearDirtyAndFlush);
        VICTORIOS_VERIFY_ASSERT(strikes == 1U);
    } else {
        VICTORIOS_VERIFY_ASSERT(act == victorios::mm::ColdSealAction::ProtectFlushAndEncode);
        VICTORIOS_VERIFY_ASSERT(strikes == 0U);
    }

    victorios::mm::EdacPageTracker<2U, victorios::mm::NullCacheFlushPolicy, 4U> tracker {};
    const victorios::mm::EdacDomainPolicy repPol { victorios::mm::EdacCodec::ReplicaCrc,
        victorios::mm::EdacEnforce::ColdSeal, victorios::mm::EdacUePolicy::SigBus, 1U, true };
    const victorios::mm::EdacPageRegSpec repSpec { 0x10000ULL, 0x20000ULL, p1, orig, repPol,
        victorios::mm::EdacDomain::Servers, false };
    VICTORIOS_VERIFY_ASSERT(!tracker.hasPendingMigrations());
    VICTORIOS_VERIFY_ASSERT(tracker.registerPage(repSpec, backend) == 0);
    VICTORIOS_VERIFY_ASSERT(tracker.findSlot(0x10000ULL, 0x20000ULL) == 0);

    // Corrupt primary and verify replica failover heals it and flags migration.
    static_cast<uint64_t*>(backend.physToVirt(p1))[0] ^= 0xFFFFULL;
    VICTORIOS_VERIFY_ASSERT(tracker.verifyAndHealSlot(0U, backend, false) == victorios::mm::EdacStatus::Corrected);
    VICTORIOS_VERIFY_ASSERT(tracker.hasPendingMigrations());
    VICTORIOS_VERIFY_ASSERT(static_cast<uint64_t*>(backend.physToVirt(p1))[0] == 0ULL);
    VICTORIOS_VERIFY_ASSERT(tracker.completeMigration(0U, p2));
    VICTORIOS_VERIFY_ASSERT(!tracker.hasPendingMigrations());
    VICTORIOS_VERIFY_ASSERT(tracker.reencodeSlot(0U, backend));

    const uint64_t p3 = backend.allocateZeroedFrame();
    VICTORIOS_VERIFY_ASSERT(p3 != 0ULL);
    VICTORIOS_VERIFY_ASSERT(tracker.completeReplicaMigration(0U, p3, backend));

    // Also exercise SecDed64 single-bit heal on slot 1.
    const victorios::mm::EdacDomainPolicy secPol { victorios::mm::EdacCodec::SecDed64,
        victorios::mm::EdacEnforce::ColdSeal, victorios::mm::EdacUePolicy::SigBus, 1U, true };
    const victorios::mm::EdacPageRegSpec secSpec { 0x10000ULL, 0x30000ULL, p1, orig, secPol,
        victorios::mm::EdacDomain::Kernel, false };
    VICTORIOS_VERIFY_ASSERT(tracker.registerPage(secSpec, backend) == 1);
    static_cast<uint64_t*>(backend.physToVirt(p1))[0] ^= 1ULL;
    VICTORIOS_VERIFY_ASSERT(tracker.verifyAndHealSlot(1U, backend, false) == victorios::mm::EdacStatus::Corrected);
    VICTORIOS_VERIFY_ASSERT(static_cast<uint64_t*>(backend.physToVirt(p1))[0] == 0ULL);

    size_t cursor = 0U;
    VICTORIOS_VERIFY_ASSERT(tracker.nextScrubSlot(cursor) == 0);
    tracker.recordBootScreenResult(true);
    tracker.recordStrictTrapStep();
    const victorios::abi::EdacTelemetry tel = tracker.telemetry(1ULL, 0x1234ULL);
    VICTORIOS_VERIFY_ASSERT(tel.totalCe == 2ULL && tel.migratedFrames == 2ULL && tel.strictTrapSteps == 1ULL);
    VICTORIOS_VERIFY_ASSERT(!tracker.hasPendingColdReseals());
    VICTORIOS_VERIFY_ASSERT(tracker.markColdResealPending(0U));
    VICTORIOS_VERIFY_ASSERT(tracker.hasPendingColdReseals());
    VICTORIOS_VERIFY_ASSERT(tracker.clearColdResealPending(0U));
    VICTORIOS_VERIFY_ASSERT(!tracker.hasPendingColdReseals());
    VICTORIOS_VERIFY_ASSERT(tracker.markColdResealPending(0U));
    tracker.resetColdSealIdle(0U);
    VICTORIOS_VERIFY_ASSERT(!tracker.hasPendingColdReseals());
    VICTORIOS_VERIFY_ASSERT(tracker.unregisterPage(0x10000ULL, 0x20000ULL, backend));
    VICTORIOS_VERIFY_ASSERT(tracker.unregisterAddressSpace(0x10000ULL, backend) == 1U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
