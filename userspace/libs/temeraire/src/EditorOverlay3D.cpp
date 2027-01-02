#include "temeraire/Picking3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Test whether `(x, y)` lies on a `1`-pixel boundary of `selectedEntityId`.
/// @param target Bound render target.
/// @param x Pixel column.
/// @param y Pixel row.
/// @param selectedId Target entity identifier.
/// @return True when pixel sits outside `selectedId` next to a covered neighbour.
/// @satisfies TEM-006-03
static bool isSelectionEdge(const RenderTarget& target, uint32_t x, uint32_t y, uint32_t selectedId) noexcept
{
    const uint32_t w { target.width() };
    const uint32_t h { target.height() };
    const uint32_t* picks { target.arena().resolvedPickId };
    const size_t idx { (static_cast<size_t>(y) * static_cast<size_t>(w)) + static_cast<size_t>(x) };
    if (picks[idx] == selectedId) {
        return false;
    }
    if ((x > 0U) && (picks[idx - 1U] == selectedId)) {
        return true;
    }
    if (((x + 1U) < w) && (picks[idx + 1U] == selectedId)) {
        return true;
    }
    if ((y > 0U) && (picks[idx - w] == selectedId)) {
        return true;
    }
    if (((y + 1U) < h) && (picks[idx + w] == selectedId)) {
        return true;
    }
    return false;
}
/// @brief Implement `applyEditorOverlayPass`.

void applyEditorOverlayPass(RenderTarget& target, const EditorOverlayConfig& config) noexcept
{
    if (!target.isBound()) {
        return;
    }
    const uint32_t w { target.width() };
    const uint32_t h { target.height() };
    LinearRgba* colour { target.arena().resolvedColour };
    const LinearRgba gridCol { 0.30F, 0.34F, 0.40F, 0.35F };
    for (uint32_t y { 0U }; y < h; ++y) {
        const size_t rowBase { static_cast<size_t>(y) * static_cast<size_t>(w) };
        for (uint32_t x { 0U }; x < w; ++x) {
            const size_t idx { rowBase + static_cast<size_t>(x) };
            if (config.showGrid && (((x % 32U) == 0U) || ((y % 32U) == 0U))) {
                const LinearRgba blended { blendLinearOver(gridCol, colour[idx]) };
                LinearRgba& dst { colour[idx] };
                dst.r = blended.r;
                dst.g = blended.g;
                dst.b = blended.b;
                dst.a = blended.a;
            }
            if ((config.selectedEntityId != 0U) && isSelectionEdge(target, x, y, config.selectedEntityId)) {
                LinearRgba& dst { colour[idx] };
                dst.r = config.highlightColour.r;
                dst.g = config.highlightColour.g;
                dst.b = config.highlightColour.b;
                dst.a = config.highlightColour.a;
            }
        }
    }
}

} // namespace temeraire
