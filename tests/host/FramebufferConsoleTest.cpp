#include "victorios/hal/FramebufferConsole.hpp"
#include "victorios/hal/Font8x16.hpp"

#include <gtest/gtest.h>
#include <vector>

using victorios::hal::FramebufferConsole;
using victorios::hal::FramebufferSurface;
using victorios::hal::Glyph8x16;
using victorios::hal::kFallbackGlyph8x16;
using victorios::hal::kGlyphHeight;
using victorios::hal::kGlyphWidth;
using victorios::hal::kMaxFbCols;
using victorios::hal::kMaxFbPixels;
using victorios::hal::kMaxFbRows;
using victorios::hal::lookupGlyph8x16;
using victorios::hal::packPixelColor;
using victorios::hal::PixelOrder;

TEST(FramebufferConsoleTest, FontLookupReturnsGlyphsAndFallback)
{
    volatile char chA      = 'A';
    volatile char chLow    = '\x01';
    volatile char chHigh   = static_cast<char>(0xFF);
    const Glyph8x16 glyphA = lookupGlyph8x16(chA);
    bool anySet            = false;
    for (uint32_t r = 0U; r < kGlyphHeight; ++r)
        anySet = anySet || (glyphA.rows[r] != 0U);
    EXPECT_TRUE(anySet);

    const Glyph8x16 low  = lookupGlyph8x16(chLow);
    const Glyph8x16 high = lookupGlyph8x16(chHigh);
    for (uint32_t r = 0U; r < kGlyphHeight; ++r) {
        EXPECT_EQ(low.rows[r], kFallbackGlyph8x16.rows[r]);
        EXPECT_EQ(high.rows[r], kFallbackGlyph8x16.rows[r]);
    }
}

TEST(FramebufferConsoleTest, PackPixelColorMatchesChannelOrder)
{
    EXPECT_EQ(packPixelColor(0x11U, 0x22U, 0x33U, PixelOrder::Rgbx32), 0x00332211U);
    EXPECT_EQ(packPixelColor(0x11U, 0x22U, 0x33U, PixelOrder::Bgrx32), 0x00112233U);
}

TEST(FramebufferConsoleTest, InitializeRejectsInvalidSurfaces)
{
    std::vector<uint32_t> pixels(16U * 32U, 0U);
    FramebufferConsole fb;

    EXPECT_FALSE(fb.initialize(FramebufferSurface {}));
    EXPECT_FALSE(fb.initialize(FramebufferSurface { pixels.data(), 4U, 32U, 16U, PixelOrder::Bgrx32 }));
    EXPECT_FALSE(fb.initialize(FramebufferSurface { pixels.data(), 16U, 8U, 16U, PixelOrder::Bgrx32 }));
    EXPECT_FALSE(fb.initialize(FramebufferSurface { pixels.data(), 16U, 32U, 8U, PixelOrder::Bgrx32 }));
    EXPECT_FALSE(fb.initialize(
        FramebufferSurface { pixels.data(), 64U, static_cast<uint32_t>(kMaxFbPixels), 64U, PixelOrder::Bgrx32 }));
    EXPECT_FALSE(fb.isActive());

    fb.clear(0x123456U);
    fb.drawGlyphCell(0U, 0U, 'A', 0xFFFFFFU, 0U);
    fb.fillCellRect(0U, 0U, 1U, 1U, 0xFFFFFFU);
    fb.drawDirectText(0U, 0U, "hi", 0xFFFFFFU, 0U);
}

TEST(FramebufferConsoleTest, ClearDrawAndClipWithinSurfaceBounds)
{
    constexpr uint32_t kW = 32U;
    constexpr uint32_t kH = 32U;
    constexpr uint32_t kP = 40U;
    std::vector<uint32_t> pixels(kP * kH, 0xAAAAAAAAU);
    FramebufferConsole fb;
    ASSERT_TRUE(fb.initialize(FramebufferSurface { pixels.data(), kW, kH, kP, PixelOrder::Bgrx32 }));
    EXPECT_TRUE(fb.isActive());
    EXPECT_EQ(fb.cols(), kW / kGlyphWidth);
    EXPECT_EQ(fb.rows(), kH / kGlyphHeight);
    EXPECT_EQ(fb.width(), kW);
    EXPECT_EQ(fb.height(), kH);
    EXPECT_EQ(fb.pitchPixels(), kP);
    EXPECT_EQ(fb.order(), PixelOrder::Bgrx32);

    const uint32_t bg = packPixelColor(0x00U, 0x10U, 0x20U, PixelOrder::Bgrx32);
    const uint32_t fg = packPixelColor(0xFFU, 0xFFU, 0xFFU, PixelOrder::Bgrx32);
    fb.clear(bg);
    EXPECT_EQ(pixels[0], bg);
    EXPECT_EQ(pixels[kW], 0xAAAAAAAAU);

    fb.drawGlyphCell(0U, 0U, 'X', fg, bg);
    bool drewFg = false;
    for (uint32_t y = 0U; y < kGlyphHeight; ++y) {
        for (uint32_t x = 0U; x < kGlyphWidth; ++x)
            drewFg = drewFg || (pixels[(y * kP) + x] == fg);
    }
    EXPECT_TRUE(drewFg);

    // Out-of-bounds draws clip safely without modifying pitch padding.
    fb.drawGlyphCell(fb.cols(), 0U, 'Z', fg, bg);
    fb.drawGlyphCell(0U, fb.rows(), 'Z', fg, bg);
    fb.fillCellRect(2U, 1U, 100U, 100U, fg);
    fb.fillCellRect(fb.cols(), 0U, 1U, 1U, bg);
    fb.fillCellRect(0U, 0U, 0U, 1U, bg);
    fb.drawDirectText(1U, 1U, "ABCDEFGH", fg, bg);
    fb.drawDirectText(0U, fb.rows(), "NOPE", fg, bg);
    EXPECT_EQ(pixels[kW], 0xAAAAAAAAU);

    std::vector<uint32_t> tiny(16U * 16U, 0U);
    EXPECT_LE(kMaxFbCols, 160U);
    EXPECT_LE(kMaxFbRows, 60U);
    EXPECT_TRUE(fb.initialize(FramebufferSurface { tiny.data(), 16U, 16U, 16U, PixelOrder::Rgbx32 }));
    EXPECT_EQ(fb.cols(), 2U);
    EXPECT_EQ(fb.rows(), 1U);

    // 4K UHD with 4096-pixel AMD DCE pitch fits inside the 16M-pixel ceiling.
    EXPECT_TRUE(fb.initialize(FramebufferSurface { tiny.data(), 3840U, 2160U, 4096U, PixelOrder::Bgrx32 }));
    EXPECT_EQ(fb.cols(), kMaxFbCols);
    EXPECT_EQ(fb.rows(), kMaxFbRows);
}
