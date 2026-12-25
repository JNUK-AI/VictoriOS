// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 10
#include "../../include/victorios/xcu/XcuParsers.hpp"

#include <assert.h>
#include <stdint.h>

extern char nondet_char();

int main()
{
    char line[6] { };
    for (int i = 0; i < 5; ++i)
        line[i] = nondet_char();
    line[5] = '\0';

    const char* start = nullptr;
    size_t len = 0U;
    const victorios::xcu::JoinFieldSpec spec { line, 1U, ':', true };
    const bool found = victorios::xcu::extractJoinField(spec, start, len);
    if (found) {
        assert(start != nullptr);
        assert(len <= 5U);
    }

    int file = 0;
    size_t field = 0U;
    const bool tokOk = victorios::xcu::parseJoinOutToken("1.2", file, field);
    assert(tokOk && file == 1 && field == 2U);

    int firstPage = 1;
    int cols = 1;
    assert(victorios::xcu::parsePrPageSpec("+3", firstPage, cols) && firstPage == 3);
    assert(victorios::xcu::parsePrPageSpec("-2", firstPage, cols) && cols == 2);
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
