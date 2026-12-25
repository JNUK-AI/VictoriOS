// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 8 --no-unwinding-assertions
#include "../../include/victorios/xcu/XcuSearchCore.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern char nondet_char();
extern int nondet_int();

int main()
{
    using victorios::xcu::DiffHunkHeader;
    using victorios::xcu::matchSimpleRegex;
    using victorios::xcu::parseEdAddress;
    using victorios::xcu::parseSedCommandHeader;
    using victorios::xcu::parseUnifiedHunkHeader;
    using victorios::xcu::SedRange;

    char sym[4] { };
    for (int i = 0; i < 3; ++i)
        sym[i] = nondet_char();
    sym[3] = '\0';

    (void)matchSimpleRegex("a.c", sym, false);
    assert(matchSimpleRegex("^abc$", "abc", false));
    assert(!matchSimpleRegex(nullptr, sym, false));

    SedRange sed { };
    (void)parseSedCommandHeader(sym, sed);
    assert(parseSedCommandHeader("1,3p", sed) && sed.cmd == 'p');

    DiffHunkHeader hunk { };
    (void)parseUnifiedHunkHeader(sym, hunk);
    assert(parseUnifiedHunkHeader("@@ -1,2 +3,4 @@", hunk) && hunk.newCount == 4U);

    int32_t outLine = 0;
    const int32_t cur = nondet_int();
    if (parseEdAddress(sym, cur, 100, outLine))
        assert(outLine >= 0 && outLine <= 100);
    assert(!parseEdAddress(nullptr, 1, 10, outLine));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
