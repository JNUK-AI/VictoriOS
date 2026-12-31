#pragma once

#include "tui/Canvas.hpp"
#include "tui/Layout.hpp"
#include "tui/StyleEncoder.hpp"

#include <span>
#include <string_view>

/// @brief Reusable zero-dependency C++23 VT100 terminal user interface library.
namespace tui {

/// @brief Draw a titled rectangular border inside `bounds` and return the inner content area.
/// @param canvas Destination cell buffer.
/// @param bounds Outer box coordinates.
/// @param title Panel title painted on the top border.
/// @param encoder Style encoder selecting Unicode or ASCII border glyphs.
/// @param style Border and title cell style.
/// @return Inner content rectangle inset by 1 cell.
/// @satisfies TUI-002-02
Rect drawBox(Canvas& canvas, const Rect& bounds, std::string_view title, const StyleEncoder& encoder,
    const CellStyle& style = {});

/// @brief Draw a horizontal utilisation bar scaled to `[0.0, 100.0]` percent.
/// @param canvas Destination cell buffer.
/// @param bounds Target bar rectangle (uses the first row).
/// @param percent Utilisation value clamped into `[0.0, 100.0]`.
/// @param encoder Style encoder selecting Unicode or ASCII bar glyphs.
/// @param filledStyle Style applied to filled segments.
/// @satisfies TUI-002-02
void drawBar(
    Canvas& canvas, const Rect& bounds, double percent, const StyleEncoder& encoder, const CellStyle& filledStyle = {});

/// @brief Draw a single-row time-series sparkline scaled to `[0.0, maxValue]`.
/// @param canvas Destination cell buffer.
/// @param bounds Target sparkline rectangle (uses the first row).
/// @param samples Ordered series values (oldest to newest).
/// @param maxValue Positive vertical scale ceiling (clamped to `1.0` when `<= 0.0`).
/// @param encoder Style encoder selecting Unicode or ASCII sparkline glyphs.
/// @satisfies TUI-002-02
void drawSparkline(
    Canvas& canvas, const Rect& bounds, std::span<const double> samples, double maxValue, const StyleEncoder& encoder);

/// @brief Draw a clipped single-line text label inside `bounds`.
/// @param canvas Destination cell buffer.
/// @param bounds Target label area.
/// @param text Label content to draw.
/// @param style Cell style attributes.
/// @satisfies TUI-002-02
void drawLabel(Canvas& canvas, const Rect& bounds, std::string_view text, const CellStyle& style = {}) noexcept;

} // namespace tui
