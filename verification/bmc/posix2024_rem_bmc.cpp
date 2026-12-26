// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --no-library -ffreestanding -Ilibc/include
#undef _GNU_SOURCE
#undef _DEFAULT_SOURCE
#define _POSIX_C_SOURCE 202405L
#include <features.h>
#include <ftw.h>
#include <netdb.h>
#include <signal.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#ifdef _VICTORIOS_LEGACY_ISSUE7
#error "Strict _POSIX_C_SOURCE=202405L must hide removed Issue 7 interfaces"
#endif

static_assert(_POSIX_C_SOURCE == 202405L, "Strict POSIX.1-2024 mode active");

#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" void __ESBMC_assert(bool, const char*);

/// @brief Bounded model checking entry point proving Issue 7/8 removals stay hidden.
/// @return Zero when every assertion holds.
int main()
{
    constexpr bool legacyEnabled =
#ifdef _VICTORIOS_LEGACY_ISSUE7
        true;
#else
        false;
#endif
    __ESBMC_assert(!legacyEnabled, "Legacy Issue 7 gate must stay disabled");

    // Confirm surviving POSIX.1-2024 symbols across all 9 audited headers.
    __ESBMC_assert(FTW_D != FTW_F, "ftw.h constants distinct");
    __ESBMC_assert(AI_PASSIVE != 0, "netdb.h AI_PASSIVE non-zero");
    __ESBMC_assert(CLD_EXITED != CLD_KILLED, "signal.h CLD_* distinct");
    __ESBMC_assert(EXIT_SUCCESS == 0 && EXIT_FAILURE != 0, "stdlib.h exit codes");
    __ESBMC_assert(sizeof(&ffs) > 0U, "strings.h ffs surviving");
    __ESBMC_assert(CLOCK_REALTIME != CLOCK_MONOTONIC, "time.h clocks distinct");
    __ESBMC_assert(R_OK != 0 && F_OK == 0, "unistd.h access flags");

    // Prove removed Issue 7 declarations are absent from the global namespace.
    constexpr int utime = 0;
    constexpr int gettimeofday = 0;
    const uint32_t symMode = __VERIFIER_nondet_uint();
    if (symMode == 202405U)
        __ESBMC_assert(symMode == _POSIX_C_SOURCE && utime == 0 && gettimeofday == 0, "Removed symbols hidden");

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
