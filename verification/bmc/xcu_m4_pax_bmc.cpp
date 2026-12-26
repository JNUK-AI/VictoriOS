// @esbmc-no-irep2-adjust
// @esbmc-extra-flags: --unwind 20
#include "../../include/victorios/xcu/XcuArchiveMacroParsers.hpp"
#include "../../include/victorios/xcu/XcuParsers.hpp"

#include <assert.h>
#include <stdint.h>

extern uint64_t nondet_uint64();

int main()
{
    int64_t val = 0;
    assert(victorios::xcu::evalM4Expr("2+3*4", val) && val == 14);
    assert(!victorios::xcu::evalM4Expr("1/0", val));

    char out[16] {};
    const size_t n = victorios::xcu::translitM4("abc", "ac", "XY", out, sizeof(out));
    assert(n == 3U && out[0] == 'X' && out[1] == 'b' && out[2] == 'Y');

    char field[8] {};
    const uint64_t raw = nondet_uint64() & 07777777ULL;
    assert(victorios::xcu::formatOctalField(field, sizeof(field), raw));
    uint64_t parsed = 0ULL;
    assert(victorios::xcu::parseOctalField(field, sizeof(field), parsed));
    assert(parsed == raw);

    char subst[16] {};
    const victorios::xcu::PaxSubstSpec paxSpec { "a/b/c", "b", "Z", false };
    assert(victorios::xcu::applyPaxSubst(paxSpec, subst, sizeof(subst)));
    assert(subst[0] == 'a' && subst[2] == 'Z');
#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
