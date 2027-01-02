#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Mesh3D.hpp"
#include "temeraire/RenderTarget.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Hard ceiling on split fragments emitted while resolving intersecting translucent triangles.
/// @satisfies TEM-006-02
inline constexpr size_t kMaxTranslucentSplits { 64U };

/// @brief Translucent triangle entry carrying camera-space centre depth for back-to-front sorting.
/// @satisfies TEM-006-02
struct TranslucentEntry final {
    /// @brief Screen-space triangle record.
    ScreenTriangle3D triangle {};
    /// @brief Camera-space centre depth (larger values are farther from camera).
    float centreDepthM { 0.0F };
};

/// @brief Sorted batch of translucent triangles and draw count matching `Orion` `translucentDraws()`.
/// @satisfies TEM-006-02
struct TranslucentBatch final {
    /// @brief Active sorted entries (`<= 64`).
    size_t count { 0U };
    /// @brief Individual translucent draws recorded in this frame.
    size_t drawCount { 0U };
    /// @brief Back-to-front sorted translucent triangles.
    TranslucentEntry entries[kMaxTranslucentSplits] {};
};

/// @brief Configuration for optional editor ground grid and selected-entity highlight overlays.
/// @satisfies TEM-006-03
struct EditorOverlayConfig final {
    /// @brief Show the analytic ground grid overlay when true.
    bool showGrid { false };
    /// @brief Entity identifier to highlight, or zero for none.
    uint32_t selectedEntityId { 0U };
    /// @brief Highlight outline linear colour.
    LinearRgba highlightColour { 1.0F, 0.72F, 0.15F, 1.0F };
};

/// @brief Optional isolated through-scene inspection layer that never casts shadows.
/// @satisfies TEM-006-04
struct InspectionLayerView final {
    /// @brief Array of projected inspection triangles.
    const ScreenTriangle3D* triangles { nullptr };
    /// @brief Number of triangles in `triangles`.
    size_t count { 0U };
    /// @brief Dedicated caller-provided depth buffer (`width * height`).
    float* isolatedDepth { nullptr };
    /// @brief Element count of `isolatedDepth`.
    size_t depthCapacity { 0U };
};

/// @brief Scan unresolved full-frame `MSAA` samples for the nearest visible entity ID.
/// @param target Bound render target.
/// @param ux Clamped pixel column.
/// @param uy Clamped pixel row.
/// @return Nearest visible entity ID or zero.
/// @satisfies TEM-006-01
[[nodiscard]] inline uint32_t scanMsaaPickId(const RenderTarget& target, uint32_t ux, uint32_t uy) noexcept
{
    const uint32_t samples { target.samples() };
    const size_t base { ((static_cast<size_t>(uy) * static_cast<size_t>(target.width())) + static_cast<size_t>(ux))
        * static_cast<size_t>(samples) };
    const float* pickDepthPtr { (target.arena().msaaPickDepth != nullptr) ? target.arena().msaaPickDepth
                                                                          : target.arena().msaaDepth };
    float bestDepth { -1.0F };
    uint32_t bestId { 0U };
    for (uint32_t s { 0U }; s < samples; ++s) {
        const size_t idx { base + static_cast<size_t>(s) };
        const uint32_t sid { target.arena().msaaPickId[idx] };
        const float opacity { target.arena().msaaColour[idx].a };
        const float sd { pickDepthPtr[idx] };
        if ((sid != 0U) && (opacity > 0.0F) && (sd > bestDepth)) {
            bestDepth = sd;
            bestId    = sid;
        }
    }
    return bestId;
}

/// @brief Return the nearest covered non-zero-opacity entity identifier at top-left pixel `(x, y)`.
/// @param target Bound render target containing multisample depth and pick buffers.
/// @param x Column in device pixels from left.
/// @param y Row in device pixels from top.
/// @return Nearest visible entity ID, or zero for background, grid, or out-of-range coordinates.
/// @satisfies TEM-006-01
[[nodiscard]] inline uint32_t queryPickedEntity(const RenderTarget& target, int32_t x, int32_t y) noexcept
{
    if ((!target.isBound()) || (x < 0) || (y < 0)) {
        return 0U;
    }
    const uint32_t ux { static_cast<uint32_t>(x) };
    const uint32_t uy { static_cast<uint32_t>(y) };
    if ((ux >= target.width()) || (uy >= target.height())) {
        return 0U;
    }
    if (target.isTileScratch() || target.isResolvedValid()) {
        const size_t pIdx { (static_cast<size_t>(uy) * static_cast<size_t>(target.width())) + static_cast<size_t>(ux) };
        return target.arena().resolvedPickId[pIdx];
    }
    return scanMsaaPickId(target, ux, uy);
}

/// @brief Split intersecting translucent triangles in place and sort `batch` back-to-front by centre depth.
/// @param batch Pre-populated translucent batch (`count <= 64`).
/// @return `Status::Ok` on success, or `Status::OutOfBounds` when `count` exceeds ceiling.
/// @satisfies TEM-006-02
[[nodiscard]] Status sortAndSplitTranslucentBatch(TranslucentBatch& batch) noexcept;

/// @brief Split intersecting translucent triangles up to the static bound and sort back-to-front.
/// @param input Source translucent entries.
/// @param inputCount Entry count in `input`.
/// @param outBatch Destination sorted batch and draw counter.
/// @return `Status::Ok` on success, or `Status::OutOfBounds` when split ceiling reached.
/// @satisfies TEM-006-02
[[nodiscard]] Status buildSortedTranslucentBatch(
    const TranslucentEntry* input, size_t inputCount, TranslucentBatch& outBatch) noexcept;

/// @brief Draw optional ground grid and selected-entity silhouette outline without altering picking IDs.
/// @param target Bound render target.
/// @param config Overlay toggle and selection identifier.
/// @satisfies TEM-006-03
void applyEditorOverlayPass(RenderTarget& target, const EditorOverlayConfig& config) noexcept;

/// @brief Composite optional through-scene inspection geometry using an isolated depth buffer.
/// @param layer Non-owning inspection triangles and isolated depth storage.
/// @param target Bound render target receiving colour overlay only.
/// @return `Status::Ok` on success, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-006-04
[[nodiscard]] Status renderInspectionPass(const InspectionLayerView& layer, RenderTarget& target) noexcept;

} // namespace temeraire
