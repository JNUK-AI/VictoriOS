// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/boot/BootBadRam.hpp"
#include "victorios/boot/BootInfo.hpp"
#include "victorios/sys/ProcFs.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint64_t __VERIFIER_nondet_uint64(void);

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for BootBadRam.hpp and BootInfo::badRam.
/// @return Zero when every assertion holds.
int main()
{
    victorios::boot::BootBadRamSet set {};
    const uint64_t symAddr = __VERIFIER_nondet_uint64();
    const bool inserted    = set.addFrame(symAddr);
    if ((symAddr == 0ULL) || ((symAddr & 0xFFFULL) != 0ULL)) {
        VICTORIOS_VERIFY_ASSERT(!inserted);
    } else {
        VICTORIOS_VERIFY_ASSERT(inserted);
        VICTORIOS_VERIFY_ASSERT(set.count() == 1U);
        VICTORIOS_VERIFY_ASSERT(set.contains(symAddr));
        VICTORIOS_VERIFY_ASSERT(set.addFrame(symAddr));
        VICTORIOS_VERIFY_ASSERT(set.count() == 1U);
    }

    victorios::boot::BootBadRamSet fixed {};
    VICTORIOS_VERIFY_ASSERT(fixed.addFrame(0x200000ULL));
    VICTORIOS_VERIFY_ASSERT(fixed.addFrame(0x305000ULL));
    VICTORIOS_VERIFY_ASSERT(fixed.overlapsRange(0x200800ULL, 0x100ULL));
    VICTORIOS_VERIFY_ASSERT(!fixed.overlapsRange(0x201000ULL, 0x1000ULL));

    victorios::boot::BootBadRamSummary summary {};
    summary.preScreenedFrames  = 16U;
    summary.preBadFrames       = 2U;
    summary.persistedBadFrames = 1U;
    summary.badFrameCount      = fixed.count();
    summary.badFrames          = fixed.frames();
    VICTORIOS_VERIFY_ASSERT(summary.isValid());

    char confBuf[256] {};
    const size_t confLen = fixed.formatConfig(confBuf, sizeof(confBuf));
    VICTORIOS_VERIFY_ASSERT(confLen > 0U);
    victorios::boot::BootBadRamSet roundTrip {};
    const victorios::types::Span<const uint8_t> confSpan(
        static_cast<const uint8_t*>(static_cast<const void*>(confBuf)), confLen);
    VICTORIOS_VERIFY_ASSERT(roundTrip.parseConfig(confSpan));
    VICTORIOS_VERIFY_ASSERT(roundTrip.count() == 2U);
    VICTORIOS_VERIFY_ASSERT(roundTrip.frameAt(0U) == 0x200000ULL);
    VICTORIOS_VERIFY_ASSERT(roundTrip.frameAt(1U) == 0x305000ULL);

    char procBuf[256] {};
    const size_t procLen
        = victorios::sys::ProcFs::formatEdacBadRam(fixed.frames(), fixed.count(), procBuf, sizeof(procBuf));
    VICTORIOS_VERIFY_ASSERT(procLen > 0U);

    int32_t pid                             = 0;
    const victorios::sys::ProcPathKind kind = victorios::sys::ProcFs::parsePath("/proc/edac_badram", pid);
    VICTORIOS_VERIFY_ASSERT(kind == victorios::sys::ProcPathKind::EdacBadRam);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
