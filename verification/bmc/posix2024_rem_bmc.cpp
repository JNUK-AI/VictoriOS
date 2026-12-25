#define _POSIX_C_SOURCE 202405L
#include "../../libc/include/features.h"

#ifdef _VICTORIOS_LEGACY_ISSUE7
#error "Strict _POSIX_C_SOURCE=202405L must hide removed Issue 7 interfaces"
#endif

static_assert(_POSIX_C_SOURCE == 202405L, "Strict POSIX.1-2024 mode active");

constexpr long kVictoriOsPosixCSource = _POSIX_C_SOURCE;

#include <assert.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

int main()
{
    const bool legacyEnabled =
#ifdef _VICTORIOS_LEGACY_ISSUE7
        true;
#else
        false;
#endif
    assert(!legacyEnabled);
    const uint32_t symMode = __VERIFIER_nondet_uint();
    if (symMode == 202405U)
        assert(symMode == kVictoriOsPosixCSource && !legacyEnabled);
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
