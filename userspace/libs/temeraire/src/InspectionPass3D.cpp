#include "temeraire/Picking3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Evaluate signed triangle edge function in screen pixels.
/// @param a Edge start point.
/// @param b Edge end point.
/// @param p Pixel centre point.
/// @return Positive inside counter-clockwise triangle.
/// @satisfies TEM-006-04
static float inspectionEdge(const Vec2& a, const Vec2& b, const Vec2& p) noexcept
{
    return ((b.x - a.x) * (p.y - a.y)) - ((b.y - a.y) * (p.x - a.x));
}

/// @brief Shade one pixel of an inspection triangle into isolated depth and target colour.
/// @param tri Source inspection triangle.
/// @param px Column coordinate.
/// @param py Row coordinate.
/// @param isolatedDepth Dedicated depth buffer.
/// @param target Bound render target.
/// @satisfies TEM-006-04
static void shadeInspectionPixel(
    const ScreenTriangle3D& tri, int32_t px, int32_t py, float* isolatedDepth, RenderTarget& target) noexcept
{
    const float rawArea { inspectionEdge(tri.screenPos[0], tri.screenPos[1], tri.screenPos[2]) };
    const bool flip { rawArea < 0.0F };
    const Vec2& p0 { tri.screenPos[0] };
    const Vec2& p1 { flip ? tri.screenPos[2] : tri.screenPos[1] };
    const Vec2& p2 { flip ? tri.screenPos[1] : tri.screenPos[2] };
    const Vec2 pt { static_cast<float>(px) + 0.5F, static_cast<float>(py) + 0.5F };
    const float e0 { inspectionEdge(p1, p2, pt) };
    const float e1 { inspectionEdge(p2, p0, pt) };
    const float e2 { inspectionEdge(p0, p1, pt) };
    if ((e0 < 0.0F) || (e1 < 0.0F) || (e2 < 0.0F)) {
        return;
    }
    const float area { flip ? -rawArea : rawArea };
    const float d1 { flip ? tri.ndcDepth[2] : tri.ndcDepth[1] };
    const float d2 { flip ? tri.ndcDepth[1] : tri.ndcDepth[2] };
    const float depth { ((e0 * tri.ndcDepth[0]) + (e1 * d1) + (e2 * d2)) / area };
    const size_t idx { (static_cast<size_t>(py) * static_cast<size_t>(target.width())) + static_cast<size_t>(px) };
    if (depth > isolatedDepth[idx]) {
        isolatedDepth[idx] = depth;
        const float op { tri.attrs[0].opacity };
        const LinearRgba src { tri.attrs[0].tint.x * op, tri.attrs[0].tint.y * op, tri.attrs[0].tint.z * op, op };
        target.arena().resolvedColour[idx] = blendLinearOver(src, target.arena().resolvedColour[idx]);
    }
}

/// @brief Rasterise one through-scene inspection triangle into colour and isolated depth.
/// @param tri Projected inspection triangle.
/// @param isolatedDepth Dedicated depth buffer matching target resolution.
/// @param target Bound render target.
/// @satisfies TEM-006-04
static void rasteriseInspectionTriangle(
    const ScreenTriangle3D& tri, float* isolatedDepth, RenderTarget& target) noexcept
{
    const float rawArea { inspectionEdge(tri.screenPos[0], tri.screenPos[1], tri.screenPos[2]) };
    if ((!(__builtin_isfinite(rawArea) != 0)) || (__builtin_fabsf(rawArea) <= 1.0e-6F)) {
        return;
    }
    const int32_t w { static_cast<int32_t>(target.width()) };
    const int32_t h { static_cast<int32_t>(target.height()) };
    const int32_t y0 { (tri.minY < 0) ? 0 : tri.minY };
    const int32_t y1 { (tri.maxY >= h) ? (h - 1) : tri.maxY };
    const int32_t x0 { (tri.minX < 0) ? 0 : tri.minX };
    const int32_t x1 { (tri.maxX >= w) ? (w - 1) : tri.maxX };
    for (int32_t py { y0 }; py <= y1; ++py) {
        for (int32_t px { x0 }; px <= x1; ++px) {
            shadeInspectionPixel(tri, px, py, isolatedDepth, target);
        }
    }
}
/// @brief Implement `renderInspectionPass`.

Status renderInspectionPass(const InspectionLayerView& layer, RenderTarget& target) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    if (layer.count == 0U) {
        return Status::Ok;
    }
    if (layer.triangles == nullptr) {
        return Status::InvalidArgument;
    }
    const size_t pixelCount { static_cast<size_t>(target.width()) * static_cast<size_t>(target.height()) };
    if ((layer.isolatedDepth == nullptr) || (layer.depthCapacity < pixelCount)) {
        return Status::OutOfBounds;
    }
    for (size_t i { 0U }; i < pixelCount; ++i) {
        layer.isolatedDepth[i] = 0.0F;
    }
    for (size_t t { 0U }; t < layer.count; ++t) {
        rasteriseInspectionTriangle(layer.triangles[t], layer.isolatedDepth, target);
    }
    return Status::Ok;
}

} // namespace temeraire
