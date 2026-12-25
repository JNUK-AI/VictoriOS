// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 4 --no-unwinding-assertions
#include "../../include/victorios/xcu/ShellCore.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern char nondet_char();

int main()
{
    using victorios::xcu::isPosixSpecialBuiltin;
    using victorios::xcu::lexShellLine;
    using victorios::xcu::ShellToken;

    char line[4] { };
    for (int i = 0; i < 3; ++i)
        line[i] = nondet_char();
    line[3] = '\0';

    ShellToken toks[4] { };
    const size_t nToks = lexShellLine(line, 3U, toks, 4U);
    assert(nToks <= 4U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
