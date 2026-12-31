#include "tui/Layout.hpp"

#include <algorithm>
#include <cstdint>

namespace tui {

/// @brief Report whether the rectangle has positive area.
bool Rect::empty() const noexcept
{
    return (width <= 0) || (height <= 0);
}

/// @brief Partition one integer span without remainder loss.
std::vector<int> Layout::partitionSpan(int totalSpan, std::span<const std::uint32_t> weights)
{
    std::vector<int> spans(weights.size(), 0);
    if ((totalSpan <= 0) || weights.empty())
        return spans;

    std::uint64_t totalWeight = 0ULL;
    for (const std::uint32_t weight : weights)
        totalWeight += weight > 0U ? static_cast<std::uint64_t>(weight) : 1ULL;

    int assigned = 0;
    for (std::size_t i = 0U; i < weights.size(); ++i) {
        const std::uint64_t w = weights[i] > 0U ? static_cast<std::uint64_t>(weights[i]) : 1ULL;
        const auto share      = static_cast<int>((static_cast<std::uint64_t>(totalSpan) * w) / totalWeight);
        spans[i]              = share;
        assigned += share;
    }

    int remainder = totalSpan - assigned;
    for (std::size_t i = 0U; (remainder > 0) && (i < spans.size()); ++i) {
        spans[i] += 1;
        --remainder;
    }
    return spans;
}

/// @brief Split a rectangle horizontally by weights.
std::vector<Rect> Layout::splitHorizontal(const Rect& area, std::span<const std::uint32_t> weights)
{
    const std::vector<int> widths = partitionSpan(std::max(0, area.width), weights);
    std::vector<Rect> slices {};
    slices.reserve(widths.size());

    int cursorX = area.x;
    for (const int sliceWidth : widths) {
        slices.push_back(Rect { cursorX, area.y, sliceWidth, std::max(0, area.height) });
        cursorX += sliceWidth;
    }
    return slices;
}

/// @brief Split a rectangle vertically by weights.
std::vector<Rect> Layout::splitVertical(const Rect& area, std::span<const std::uint32_t> weights)
{
    const std::vector<int> heights = partitionSpan(std::max(0, area.height), weights);
    std::vector<Rect> slices {};
    slices.reserve(heights.size());

    int cursorY = area.y;
    for (const int sliceHeight : heights) {
        slices.push_back(Rect { area.x, cursorY, std::max(0, area.width), sliceHeight });
        cursorY += sliceHeight;
    }
    return slices;
}

/// @brief Shrink a rectangle inward by margin cells.
Rect Layout::inset(const Rect& area, int margin) noexcept
{
    if (margin <= 0)
        return area;
    const int shrunkWidth  = std::max(0, area.width - (2 * margin));
    const int shrunkHeight = std::max(0, area.height - (2 * margin));
    return Rect { area.x + margin, area.y + margin, shrunkWidth, shrunkHeight };
}

} // namespace tui
