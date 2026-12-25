// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 20
#include "../../include/victorios/xcu/XcuSystemUtils.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern char nondet_char();
extern int nondet_int();

int main()
{
    using victorios::xcu::clampLpCopies;
    using victorios::xcu::formatLpJobPath;
    using victorios::xcu::kDefaultLoggerSeverity;
    using victorios::xcu::kMaxLpCopies;
    using victorios::xcu::parseLoggerSeverity;

    char pri[8] {};
    for (int i = 0; i < 7; ++i)
        pri[i] = nondet_char();
    pri[7] = '\0';

    const int sev = parseLoggerSeverity(pri);
    assert(sev >= 0 && sev <= 7);
    assert(parseLoggerSeverity(nullptr) == kDefaultLoggerSeverity);
    assert(parseLoggerSeverity("user.err") == 3);

    const int rawCopies = nondet_int();
    const int copies = clampLpCopies(rawCopies);
    assert(copies >= 1 && copies <= kMaxLpCopies);
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(copies > kMaxLpCopies, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(copies > kMaxLpCopies, "VANGUARD_VACUITY_PROBE");
#endif
    return 0;
#endif

    const int jobId = nondet_int();
    char path[32] {};
    const bool ok = formatLpJobPath(jobId, path, sizeof(path));
    assert(ok);
    assert(path[sizeof(path) - 1U] == '\0' || path[0] == '/');

    char tiny[8] {};
    assert(!formatLpJobPath(jobId, tiny, sizeof(tiny)));
    assert(tiny[0] == '\0');
    assert(!formatLpJobPath(jobId, nullptr, 0U));

    return 0;
}
