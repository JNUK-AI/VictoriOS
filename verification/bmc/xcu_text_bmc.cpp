// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 8
#include "../../include/victorios/xcu/XcuTextCore.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern char nondet_char();

int main()
{
    using victorios::xcu::computeFoldBreak;
    using victorios::xcu::CutRange;
    using victorios::xcu::expandTabsLine;
    using victorios::xcu::expandTrSet;
    using victorios::xcu::finalizePosixCrc32;
    using victorios::xcu::parseCutRanges;

    char sym[3] { };
    sym[0] = nondet_char();
    sym[1] = nondet_char();
    sym[2] = '\0';

    assert(finalizePosixCrc32(0U, 0U) == 0xFFFFFFFFU);

    CutRange ranges[2] { };
    const size_t nRanges = parseCutRanges(sym, ranges, 2U);
    assert(nRanges <= 2U);
    for (size_t i = 0U; i < nRanges; ++i) {
        assert(ranges[i].start >= 1U);
        assert(ranges[i].end == 0U || ranges[i].end >= ranges[i].start);
    }

    uint8_t setBuf[6] { };
    const size_t nSet = expandTrSet(sym, setBuf, sizeof(setBuf));
    assert(nSet <= sizeof(setBuf));

    const size_t brk = computeFoldBreak(sym, 2U, 2U, true);
    assert(brk <= 2U);

    char tabOut[10] { };
    const size_t tabLen = expandTabsLine(sym, 2U, 4U, tabOut, sizeof(tabOut));
    assert(tabLen < sizeof(tabOut));
    assert(tabOut[tabLen] == '\0');

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
