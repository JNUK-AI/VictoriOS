// @esbmc-extra-flags: --unwind 6
#include "victorios/hal/Vt100Terminal.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);

using victorios::hal::ansiPaletteRgb;
using victorios::hal::kMaxCsiParams;
using victorios::hal::kMaxCsiParamValue;
using victorios::hal::kMaxFbCols;
using victorios::hal::kMaxFbRows;
using victorios::hal::kTermAttrBold;
using victorios::hal::kTermAttrReverse;
using victorios::hal::RgbColor;
using victorios::hal::TermCell;
using victorios::hal::Vt100Terminal;

int main()
{
    static_assert(sizeof(TermCell) == 4U);
    static_assert(kMaxFbCols == 160U);
    static_assert(kMaxFbRows == 60U);
    static_assert(kMaxCsiParams == 4U);
    static_assert(kMaxCsiParamValue == 999U);
    static_assert((kTermAttrBold & kTermAttrReverse) == 0U);
    static_assert(sizeof(Vt100Terminal) <= 65536U);

    // 1. ANSI 16-colour palette lookup is defined for all 256 byte indices.
    const uint8_t idx  = __VERIFIER_nondet_uchar();
    const RgbColor rgb = ansiPaletteRgb(idx);
    const RgbColor ref = ansiPaletteRgb(static_cast<uint8_t>(idx & 0x0FU));
    assert(rgb.r == ref.r && rgb.g == ref.g && rgb.b == ref.b);

    // 2. TermCell default invariants remain printable and non-attributed.
    const TermCell cell {};
    assert(cell.ch == ' ');
    assert(cell.fg == 7U);
    assert(cell.bg == 0U);
    assert(cell.attr == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
