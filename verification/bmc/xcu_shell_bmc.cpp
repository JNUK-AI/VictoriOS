// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 12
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

    char line[3] {};
    line[0] = nondet_char();
    line[1] = nondet_char();
    line[2] = '\0';

    ShellToken toks[3] {};
    const size_t nToks = lexShellLine(line, 2U, toks, 3U);
    assert(nToks <= 3U);
    static_assert(sizeof(victorios::xcu::ParamSpec) > 0U);
    static_assert(victorios::xcu::ParamOp::Plain != victorios::xcu::ParamOp::Length);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
