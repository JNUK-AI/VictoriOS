#pragma once

#include "victorios/hal/Font8x16.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stdint.h>

namespace victorios::hal {

/// @brief Maximum supported character grid columns for a bounded `VTY` surface.
inline constexpr uint32_t kMaxFbCols = 160U;

/// @brief Maximum supported character grid rows for a bounded `VTY` surface.
inline constexpr uint32_t kMaxFbRows = 60U;

/// @brief Maximum accepted linear framebuffer pixel count (16M pixels = 64 MB at 32 bpp).
inline constexpr uint64_t kMaxFbPixels = 16ULL * 1024ULL * 1024ULL;

/// @brief Channel byte ordering for 32-bit linear framebuffer pixels.
/// @satisfies VICTORIOS-VTY-003-02
enum class PixelOrder : uint8_t {
    /// @brief Red in byte 0, green in byte 1, blue in byte 2 (`RGBX32`).
    Rgbx32 = 0U,
    /// @brief Blue in byte 0, green in byte 1, red in byte 2 (`BGRX32`).
    Bgrx32 = 1U
};

/// @brief Descriptor binding a mapped 32-bit linear framebuffer aperture to its geometry.
/// @satisfies VICTORIOS-VTY-003-02
struct FramebufferSurface {
    /// @brief Base pointer to mapped 32-bit little-endian pixel memory.
    uint32_t* pixels { nullptr };
    /// @brief Visible horizontal width in pixels.
    uint32_t width { 0U };
    /// @brief Visible vertical height in pixels.
    uint32_t height { 0U };
    /// @brief Stride of one scan line in 32-bit pixels.
    uint32_t pitchPixels { 0U };
    /// @brief Channel layout for pixel writes.
    PixelOrder order { PixelOrder::Bgrx32 };
};

/// @brief Pack 8-bit red, green, and blue channels into a 32-bit pixel word.
/// @param red Red channel intensity (`0..255`).
/// @param green Green channel intensity (`0..255`).
/// @param blue Blue channel intensity (`0..255`).
/// @param order Target linear framebuffer channel order.
/// @return Packed little-endian 32-bit pixel value.
/// @satisfies VICTORIOS-VTY-003-02
constexpr uint32_t packPixelColor(uint8_t red, uint8_t green, uint8_t blue, PixelOrder order) noexcept
{
    if (order == PixelOrder::Rgbx32) {
        return static_cast<uint32_t>(red) | (static_cast<uint32_t>(green) << 8U) | (static_cast<uint32_t>(blue) << 16U);
    }
    return static_cast<uint32_t>(blue) | (static_cast<uint32_t>(green) << 8U) | (static_cast<uint32_t>(red) << 16U);
}

/// @brief Bounds-checked write-only 8x16 glyph renderer for 32-bit linear framebuffers.
/// @satisfies VICTORIOS-VTY-003-02
class FramebufferConsole {
public:
    /// @brief Validate and bind a mapped linear framebuffer surface.
    /// @param surface Pixel buffer pointer, dimensions, pitch, and channel order.
    /// @return True when surface bounds pass validation and the console activates.
    bool initialize(const FramebufferSurface& surface) noexcept
    {
        reset();
        if ((surface.pixels == nullptr) || (surface.width < kGlyphWidth) || (surface.height < kGlyphHeight)
            || (surface.pitchPixels < surface.width)) {
            return false;
        }
        const uint64_t totalPixels = static_cast<uint64_t>(surface.pitchPixels) * static_cast<uint64_t>(surface.height);
        if ((totalPixels == 0ULL) || (totalPixels > kMaxFbPixels))
            return false;

        m_surface        = surface;
        const uint32_t c = surface.width / kGlyphWidth;
        const uint32_t r = surface.height / kGlyphHeight;
        m_cols           = c < kMaxFbCols ? c : kMaxFbCols;
        m_rows           = r < kMaxFbRows ? r : kMaxFbRows;
        m_active         = (m_cols > 0U) && (m_rows > 0U);
        return m_active;
    }

    /// @brief Fill the entire visible framebuffer surface with one background pixel value.
    /// @param bgPixel Pre-packed 32-bit background pixel.
    void clear(uint32_t bgPixel) noexcept
    {
        if (!m_active)
            return;
        for (uint32_t y = 0U; y < m_surface.height; ++y) {
            uint32_t* const rowPtr = m_surface.pixels + (static_cast<size_t>(y) * m_surface.pitchPixels);
            for (uint32_t x = 0U; x < m_surface.width; ++x)
                rowPtr[x] = bgPixel;
        }
    }

    /// @brief Render one 8x16 glyph into cell `(col, row)` using write-only stores.
    /// @param col Zero-based character column.
    /// @param row Zero-based character row.
    /// @param ch ASCII character to render.
    /// @param fgPixel Pre-packed 32-bit foreground pixel.
    /// @param bgPixel Pre-packed 32-bit background pixel.
    void drawGlyphCell(uint32_t col, uint32_t row, char ch, uint32_t fgPixel, uint32_t bgPixel) noexcept
    {
        if (!m_active || (col >= m_cols) || (row >= m_rows))
            return;
        const Glyph8x16 glyph = lookupGlyph8x16(ch);
        const uint32_t baseX  = col * kGlyphWidth;
        const uint32_t baseY  = row * kGlyphHeight;
        for (uint32_t gy = 0U; gy < kGlyphHeight; ++gy) {
            uint32_t* const dst = m_surface.pixels + (static_cast<size_t>(baseY + gy) * m_surface.pitchPixels) + baseX;
            const uint8_t bits  = glyph.rows[gy];
            for (uint32_t gx = 0U; gx < kGlyphWidth; ++gx) {
                const bool set = (bits & (0x80U >> gx)) != 0U;
                dst[gx]        = set ? fgPixel : bgPixel;
            }
        }
    }

    /// @brief Fill a clipped rectangle of character cells with one background colour.
    /// @param col Starting character column.
    /// @param row Starting character row.
    /// @param widthCols Rectangle width in character cells.
    /// @param heightRows Rectangle height in character cells.
    /// @param bgPixel Pre-packed 32-bit fill pixel.
    void fillCellRect(uint32_t col, uint32_t row, uint32_t widthCols, uint32_t heightRows, uint32_t bgPixel) noexcept
    {
        if (!m_active || (col >= m_cols) || (row >= m_rows) || (widthCols == 0U) || (heightRows == 0U))
            return;
        const uint32_t maxCols = m_cols - col;
        const uint32_t maxRows = m_rows - row;
        const uint32_t spanC   = widthCols < maxCols ? widthCols : maxCols;
        const uint32_t spanR   = heightRows < maxRows ? heightRows : maxRows;
        const uint32_t x0      = col * kGlyphWidth;
        const uint32_t xLen    = spanC * kGlyphWidth;
        const uint32_t y0      = row * kGlyphHeight;
        const uint32_t yLen    = spanR * kGlyphHeight;
        for (uint32_t dy = 0U; dy < yLen; ++dy) {
            uint32_t* const rowPtr = m_surface.pixels + (static_cast<size_t>(y0 + dy) * m_surface.pitchPixels) + x0;
            for (uint32_t dx = 0U; dx < xLen; ++dx)
                rowPtr[dx] = bgPixel;
        }
    }

    /// @brief Draw ASCII text directly onto cell coordinates without altering any shadow buffer.
    /// @param col Starting zero-based column.
    /// @param row Zero-based row.
    /// @param text ASCII string slice to draw; clipped at right surface edge.
    /// @param fgPixel Pre-packed 32-bit foreground pixel.
    /// @param bgPixel Pre-packed 32-bit background pixel.
    void drawDirectText(
        uint32_t col, uint32_t row, victorios::types::StringView text, uint32_t fgPixel, uint32_t bgPixel) noexcept
    {
        if (!m_active || (row >= m_rows))
            return;
        uint32_t curCol = col;
        for (char ch : text) {
            if (curCol >= m_cols)
                break;
            drawGlyphCell(curCol, row, ch, fgPixel, bgPixel);
            ++curCol;
        }
    }

    /// @brief Return true when a valid linear framebuffer surface is bound.
    /// @return Active rendering state.
    bool isActive() const noexcept
    {
        return m_active;
    }

    /// @brief Return visible character column capacity.
    /// @return Column count in `[0, kMaxFbCols]`.
    uint32_t cols() const noexcept
    {
        return m_cols;
    }

    /// @brief Return visible character row capacity.
    /// @return Row count in `[0, kMaxFbRows]`.
    uint32_t rows() const noexcept
    {
        return m_rows;
    }

    /// @brief Return visible surface width in pixels.
    /// @return Horizontal pixel count.
    uint32_t width() const noexcept
    {
        return m_surface.width;
    }

    /// @brief Return visible surface height in pixels.
    /// @return Vertical pixel count.
    uint32_t height() const noexcept
    {
        return m_surface.height;
    }

    /// @brief Return scan-line pitch in pixels.
    /// @return Stride in 32-bit pixels.
    uint32_t pitchPixels() const noexcept
    {
        return m_surface.pitchPixels;
    }

    /// @brief Return configured 32-bit pixel channel ordering.
    /// @return Channel order enum value.
    PixelOrder order() const noexcept
    {
        return m_surface.order;
    }

private:
    /// @brief Reset renderer state to inactive.
    void reset() noexcept
    {
        m_surface = FramebufferSurface {};
        m_cols    = 0U;
        m_rows    = 0U;
        m_active  = false;
    }

    /// @brief Bound linear framebuffer surface descriptor.
    FramebufferSurface m_surface {};
    /// @brief Visible text columns computed from surface width.
    uint32_t m_cols { 0U };
    /// @brief Visible text rows computed from surface height.
    uint32_t m_rows { 0U };
    /// @brief Flag set true once `initialize()` succeeds.
    bool m_active { false };
};

} // namespace victorios::hal