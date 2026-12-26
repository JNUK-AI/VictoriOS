// @esbmc-extra-flags: --unwind 20
#include "victorios/boot/BootInfo.hpp"
#include "victorios/hal/Font8x16.hpp"
#include "victorios/hal/FramebufferConsole.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);
extern "C" unsigned long long __VERIFIER_nondet_ulonglong(void);

using victorios::boot::FramebufferInfo;
using victorios::boot::FramebufferPixelFormat;
using victorios::boot::kMaxFramebufferBytes;
using victorios::hal::FramebufferConsole;
using victorios::hal::FramebufferSurface;
using victorios::hal::kGlyphHeight;
using victorios::hal::kGlyphWidth;
using victorios::hal::lookupGlyph8x16;
using victorios::hal::packPixelColor;
using victorios::hal::PixelOrder;

static uint32_t g_fbPixels[16U * 16U] {};

int main()
{
    static_assert(sizeof(FramebufferInfo) == 32U);

    // 1. Validate FramebufferInfo invariants for arbitrary fields.
    FramebufferInfo info {};
    info.physicalBase      = __VERIFIER_nondet_ulonglong();
    info.sizeBytes         = __VERIFIER_nondet_ulonglong();
    info.width             = __VERIFIER_nondet_uint();
    info.height            = __VERIFIER_nondet_uint();
    info.pixelsPerScanLine = __VERIFIER_nondet_uint();
    const uint32_t rawFmt  = __VERIFIER_nondet_uint();
    info.pixelFormat       = static_cast<FramebufferPixelFormat>(rawFmt <= 2U ? rawFmt : 3U);
    if (info.isValid() && info.isPresent()) {
        assert((info.physicalBase & 0xFFFULL) == 0ULL);
        assert(info.width >= 8U);
        assert(info.height >= 16U);
        assert(info.pixelsPerScanLine >= info.width);
        assert(info.sizeBytes <= kMaxFramebufferBytes);
    }

    // 2. Font lookup is defined for all 256 byte values.
    const char ch = static_cast<char>(__VERIFIER_nondet_uchar());
    (void)lookupGlyph8x16(ch);

    // 3. Pixel packing preserves all three 8-bit channels.
    const uint8_t r    = __VERIFIER_nondet_uchar();
    const uint8_t g    = __VERIFIER_nondet_uchar();
    const uint8_t b    = __VERIFIER_nondet_uchar();
    const uint32_t rgb = packPixelColor(r, g, b, PixelOrder::Rgbx32);
    assert((rgb & 0xFFU) == r);
    assert(((rgb >> 8U) & 0xFFU) == g);
    assert(((rgb >> 16U) & 0xFFU) == b);

    // 4. Renderer clips draws safely inside mapped surface bounds.
    FramebufferConsole fb;
    assert(fb.initialize(FramebufferSurface { g_fbPixels, 16U, 16U, 16U, PixelOrder::Bgrx32 }));
    assert(fb.cols() == 16U / kGlyphWidth);
    assert(fb.rows() == 16U / kGlyphHeight);
    const uint32_t col = __VERIFIER_nondet_uint();
    const uint32_t row = __VERIFIER_nondet_uint();
    fb.drawGlyphCell(col, row, ch, 0x00FFFFFFU, 0x00000000U);
    fb.fillCellRect(col, row, 2U, 1U, 0x00000000U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
