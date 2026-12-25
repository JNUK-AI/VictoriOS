// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 16
#include "../../include/victorios/xcu/MdocParser.hpp"

#include <assert.h>
#include <stdint.h>

extern char nondet_char();

int main()
{
    char line[6] { };
    for (int i = 0; i < 5; ++i)
        line[i] = nondet_char();
    line[5] = '\0';

    victorios::xcu::MdocToken toks[4] { };
    const size_t count = victorios::xcu::splitMdocTokens(line, 5U, toks, 4U);
    assert(count <= 4U);
    for (size_t i = 0U; i < count; ++i) {
        assert(toks[i].start >= line);
        assert(static_cast<size_t>(toks[i].start - line) + toks[i].len <= 5U);
    }

    const size_t brk = victorios::xcu::computeWrapBreak(line, 5U, 3U);
    assert(brk <= 3U);

    assert(victorios::xcu::resolveMdocStandard("-p1003.1-2024", 13U) != nullptr);
    assert(victorios::xcu::isMdocInlineMacro("Nm", 2U));
    assert(victorios::xcu::isMdocPunct(".", 1U));
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
