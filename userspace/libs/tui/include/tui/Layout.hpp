#pragma once

#include <cstdint>
#include <span>
#include <vector>

/// @brief Reusable zero-dependency C++23 VT100 terminal user interface library.
namespace tui {

/// @brief Axis-aligned terminal rectangle in cell coordinates.
/// @satisfies TUI-002-01
struct Rect final {
    /// @brief Zero-based left column.
    int x { 0 };
    /// @brief Zero-based top row.
    int y { 0 };
    /// @brief Width in columns (`>= 0`).
    int width { 0 };
    /// @brief Height in rows (`>= 0`).
    int height { 0 };

    /// @brief Report whether the rectangle covers at least one cell.
    /// @return True when width and height are strictly positive.
    [[nodiscard]] bool empty() const noexcept;
};

/// @brief Deterministic viewport rectangle splitter preserving exact parent area conservation.
/// @satisfies TUI-002-01
class Layout final {
public:
    /// @brief Split `area` horizontally (left to right) by positive integer weights.
    /// @param area Parent rectangle to partition.
    /// @param weights Relative weights for each child slice.
    /// @return Disjoint child rectangles whose widths sum exactly to `area.width`.
    [[nodiscard]] static std::vector<Rect> splitHorizontal(const Rect& area, std::span<const std::uint32_t> weights);

    /// @brief Split `area` vertically (top to bottom) by positive integer weights.
    /// @param area Parent rectangle to partition.
    /// @param weights Relative weights for each child slice.
    /// @return Disjoint child rectangles whose heights sum exactly to `area.height`.
    [[nodiscard]] static std::vector<Rect> splitVertical(const Rect& area, std::span<const std::uint32_t> weights);

    /// @brief Shrink `area` inward by `margin` cells on every edge without negative sizes.
    /// @param area Outer rectangle.
    /// @param margin Non-negative inset margin in cells.
    /// @return Inner rectangle clamped to non-negative width and height.
    [[nodiscard]] static Rect inset(const Rect& area, int margin) noexcept;

private:
    /// @brief Partition one integer span across positive weights with zero remainder loss.
    /// @param totalSpan Non-negative parent span.
    /// @param weights Relative weights for each child.
    /// @return Vector of child spans summing exactly to `totalSpan`.
    [[nodiscard]] static std::vector<int> partitionSpan(int totalSpan, std::span<const std::uint32_t> weights);
};

} // namespace tui
