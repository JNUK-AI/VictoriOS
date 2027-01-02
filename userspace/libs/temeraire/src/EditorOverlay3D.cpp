#include "temeraire/Picking3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Test whether pixel `(x, y)` lies on the exterior silhouette border of `selectedId`.
/// @param target Bound render target containing resolved identity buffer.
/// @param x Column index.
/// @param y Row index.
/// @param selectedId Entity identifier to outline.
/// @return True when pixel borders a selected pixel.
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

/// @brief Draw analytic `32`-pixel ground grid directly along grid rows and columns.
/// @param target Bound render target.
/// @satisfies TEM-006-03
static void drawGridOnly(RenderTarget& target) noexcept
{
    const uint32_t w { target.width() };
    const uint32_t h { target.height() };
    LinearRgba* colour { target.arena().resolvedColour };
    const LinearRgba gridCol { 0.30F, 0.34F, 0.40F, 0.35F };
    for (uint32_t y { 0U }; y < h; ++y) {
        const size_t rowBase { static_cast<size_t>(y) * static_cast<size_t>(w) };
        if ((y % 32U) == 0U) {
            for (uint32_t x { 0U }; x < w; ++x) {
                colour[rowBase + x] = blendLinearOver(gridCol, colour[rowBase + x]);
            }
            continue;
        }
        for (uint32_t x { 0U }; x < w; x += 32U) {
            colour[rowBase + x] = blendLinearOver(gridCol, colour[rowBase + x]);
        }
    }
}

/// @brief Implement `applyEditorOverlayPass`.
void applyEditorOverlayPass(RenderTarget& target, const EditorOverlayConfig& config) noexcept
{
    if ((!target.isBound()) || ((!config.showGrid) && (config.selectedEntityId == 0U))) {
        return;
    }
    if (config.selectedEntityId == 0U) {
        drawGridOnly(target);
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
                colour[idx] = blendLinearOver(gridCol, colour[idx]);
            }
            if (isSelectionEdge(target, x, y, config.selectedEntityId)) {
                colour[idx] = config.highlightColour;
            }
        }
    }
}

} // namespace temeraire
