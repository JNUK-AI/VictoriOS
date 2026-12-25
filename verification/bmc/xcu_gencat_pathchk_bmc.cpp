// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 10
#include "../../include/victorios/xcu/XcuParsers.hpp"

#include <assert.h>
#include <stdint.h>

extern char nondet_char();
extern bool nondet_bool();

int main()
{
    char path[6] { };
    for (int i = 0; i < 5; ++i)
        path[i] = nondet_char();
    path[5] = '\0';

    const bool portable = nondet_bool();
    const bool extra = nondet_bool();
    const bool ok = victorios::xcu::validatePathName(path, portable, extra, 6U, 4U);
    if (extra && path[0] == '\0')
        assert(!ok);

    char quote = '\0';
    int id = 0;
    const char* text = nullptr;
    size_t textLen = 0U;
    const auto kind = victorios::xcu::parseGencatLine(path, quote, id, text, textLen);
    assert(static_cast<uint8_t>(kind) <= static_cast<uint8_t>(victorios::xcu::GencatLineKind::Invalid));
    assert(textLen <= 6U);

    assert(victorios::xcu::validatePathName("a/b_1.c", true, true, 16U, 8U));
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
