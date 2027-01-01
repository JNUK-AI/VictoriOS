#include "tui/GraphWidgets.hpp"

#include <algorithm>
#include <cmath>

namespace tui {

namespace {

/// @brief Map a normalised ratio in `[0.0, 1.0]` to one of 8 sparkline glyph levels.
/// @param ratio Value clamped into `[0.0, 1.0]`.
/// @return Semantic `GlyphKind` between `Spark0` and `Spark7`.
/// @satisfies TUI-002-02
GlyphKind sparkGlyphForRatio(double ratio) noexcept
{
    const double clamped = std::clamp(ratio, 0.0, 1.0);
    const auto bucket    = static_cast<std::uint8_t>(std::lround(clamped * 7.0));
    const auto offset    = std::min<std::uint8_t>(bucket, 7U);
    return static_cast<GlyphKind>(static_cast<std::uint8_t>(GlyphKind::Spark0) + offset);
}

} // namespace

/// @brief Draw one titled border box.
Rect drawBox(
    Canvas& canvas, const Rect& bounds, std::string_view title, const StyleEncoder& encoder, const CellStyle& style)
{
    if ((bounds.width < 2) || (bounds.height < 2))
        return Rect { bounds.x, bounds.y, 0, 0 };

    const int right  = bounds.x + bounds.width - 1;
    const int bottom = bounds.y + bounds.height - 1;

    canvas.putCell(bounds.x, bounds.y, encoder.glyphFor(GlyphKind::BoxTopLeft), style);
    canvas.putCell(right, bounds.y, encoder.glyphFor(GlyphKind::BoxTopRight), style);
    canvas.putCell(bounds.x, bottom, encoder.glyphFor(GlyphKind::BoxBottomLeft), style);
    canvas.putCell(right, bottom, encoder.glyphFor(GlyphKind::BoxBottomRight), style);

    const std::string_view horiz = encoder.glyphFor(GlyphKind::BoxHorizontal);
    const std::string_view vert  = encoder.glyphFor(GlyphKind::BoxVertical);
    for (int x = bounds.x + 1; x < right; ++x) {
        canvas.putCell(x, bounds.y, horiz, style);
        canvas.putCell(x, bottom, horiz, style);
    }
    for (int y = bounds.y + 1; y < bottom; ++y) {
        canvas.putCell(bounds.x, y, vert, style);
        canvas.putCell(right, y, vert, style);
    }

    if (!title.empty() && (bounds.width > 4)) {
        CellStyle titleStyle = style;
        titleStyle.bold      = true;
        canvas.putClippedText(bounds.x + 2, bounds.y, bounds.width - 4, title, titleStyle);
    }
    return Layout::inset(bounds, 1);
}

/// @brief Draw one horizontal utilisation bar.
void drawBar(
    Canvas& canvas, const Rect& bounds, double percent, const StyleEncoder& encoder, const CellStyle& filledStyle)
{
    if (bounds.empty())
        return;

    const double clamped  = std::clamp(std::isfinite(percent) ? percent : 0.0, 0.0, 100.0);
    const int filled      = static_cast<int>(std::lround((clamped / 100.0) * static_cast<double>(bounds.width)));
    const int clampedFill = std::clamp(filled, 0, bounds.width);

    const std::string_view filledGlyph = encoder.glyphFor(GlyphKind::BarFilled);
    const std::string_view emptyGlyph  = encoder.glyphFor(GlyphKind::BarEmpty);
    CellStyle emptyStyle {};
    emptyStyle.foreground = Colour::BrightBlack;

    for (int i = 0; i < bounds.width; ++i) {
        const bool isFilled = i < clampedFill;
        canvas.putCell(
            bounds.x + i, bounds.y, isFilled ? filledGlyph : emptyGlyph, isFilled ? filledStyle : emptyStyle);
    }
}

/// @brief Draw one single-row sparkline graph.
void drawSparkline(
    Canvas& canvas, const Rect& bounds, std::span<const double> samples, double maxValue, const StyleEncoder& encoder)
{
    if (bounds.empty() || samples.empty())
        return;

    const double ceiling       = (std::isfinite(maxValue) && (maxValue > 0.0)) ? maxValue : 1.0;
    const auto width           = static_cast<std::size_t>(bounds.width);
    const std::size_t startIdx = samples.size() > width ? (samples.size() - width) : 0U;
    const std::size_t count    = samples.size() - startIdx;
    const int padLeft          = bounds.width - static_cast<int>(count);

    CellStyle style {};
    style.foreground = Colour::Cyan;
    for (std::size_t i = 0U; i < count; ++i) {
        const double raw             = samples[startIdx + i];
        const double ratio           = std::isfinite(raw) ? (raw / ceiling) : 0.0;
        const std::string_view glyph = encoder.glyphFor(sparkGlyphForRatio(ratio));
        canvas.putCell(bounds.x + padLeft + static_cast<int>(i), bounds.y, glyph, style);
    }
}

/// @brief Draw one clipped text label.
void drawLabel(Canvas& canvas, const Rect& bounds, std::string_view text, const CellStyle& style) noexcept
{
    if (bounds.empty())
        return;
    canvas.putClippedText(bounds.x, bounds.y, bounds.width, text, style);
}

} // namespace tui
