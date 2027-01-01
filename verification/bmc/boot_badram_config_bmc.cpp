// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unsigned-overflow-check
#include "victorios/boot/BootBadRam.hpp"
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

/// @brief Bounded model checking entry point for BootBadRam config round-trip and ProcFs formatting.
/// @return Zero when every assertion holds.
int main()
{
    victorios::boot::BootBadRamSet fixed {};
    VICTORIOS_VERIFY_ASSERT(fixed.addFrame(0x200000ULL));
    VICTORIOS_VERIFY_ASSERT(fixed.addFrame(0x305000ULL));

    const uint64_t symOffset = __VERIFIER_nondet_uint64() & 0xFFFULL;
    VICTORIOS_VERIFY_ASSERT(fixed.overlapsRange(0x200000ULL + symOffset, 1U));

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
