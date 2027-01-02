#include "temeraire/MaterialLibrary.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Read maximum resolved depth around one full-resolution sample coordinate.
/// @param target Bound render target.
/// @param x Pixel column index.
/// @param y Pixel row index.
/// @return Reversed-Z depth in `[0, 1]`.
/// @satisfies TEM-007-04
static float loadDepthAt(const RenderTarget& target, uint32_t x, uint32_t y) noexcept
{
    const uint32_t cx { (x >= target.width()) ? (target.width() - 1U) : x };
    const uint32_t cy { (y >= target.height()) ? (target.height() - 1U) : y };
    const size_t pIdx { (static_cast<size_t>(cy) * static_cast<size_t>(target.width())) + static_cast<size_t>(cx) };
    if (target.arena().resolvedDepth != nullptr) {
        return target.arena().resolvedDepth[pIdx];
    }
    if (target.isTileScratch()) {
        return 0.0F;
    }
    const uint32_t samples { target.samples() };
    const size_t base { pIdx * static_cast<size_t>(samples) };
    float maxDepth { 0.0F };
    for (uint32_t s { 0U }; s < samples; ++s) {
        const float d { target.arena().msaaDepth[base + static_cast<size_t>(s)] };
        if (d > maxDepth) {
            maxDepth = d;
        }
    }
    return maxDepth;
}

/// @brief Estimate ambient visibility and bounced colour tint for one half-resolution texel.
/// @param target Bound render target.
/// @param hx Half-res column index.
/// @param hy Half-res row index.
/// @param outBounce Receives short-range bounced colour tint.
/// @return Estimated visibility factor in `[0.15, 1]`.
/// @satisfies TEM-007-04
static float estimateHalfTexel(const RenderTarget& target, uint32_t hx, uint32_t hy, Vec3& outBounce) noexcept
{
    const uint32_t fx { hx * 2U };
    const uint32_t fy { hy * 2U };
    const float centreD { loadDepthAt(target, fx, fy) };
    if (centreD <= 0.0F) {
        outBounce = Vec3 {};
        return 1.0F;
    }
    const int32_t offsX[4] { -2, 2, 0, 0 };
    const int32_t offsY[4] { 0, 0, -2, 2 };
    float occluded { 0.0F };
    Vec3 bounce {};
    for (size_t i { 0U }; i < 4U; ++i) {
        const int32_t nx { static_cast<int32_t>(fx) + offsX[i] };
        const int32_t ny { static_cast<int32_t>(fy) + offsY[i] };
        const uint32_t cx { (nx < 0) ? 0U : static_cast<uint32_t>(nx) };
        const uint32_t cy { (ny < 0) ? 0U : static_cast<uint32_t>(ny) };
        const float nDepth { loadDepthAt(target, cx, cy) };
        if (nDepth > (centreD + 0.005F)) {
            occluded += 0.2125F;
            const uint32_t colX { (cx >= target.width()) ? (target.width() - 1U) : cx };
            const uint32_t colY { (cy >= target.height()) ? (target.height() - 1U) : cy };
            const size_t cIdx { (static_cast<size_t>(colY) * static_cast<size_t>(target.width())) + colX };
            const LinearRgba c { target.arena().resolvedColour[cIdx] };
            bounce.x += c.r * 0.25F;
            bounce.y += c.g * 0.25F;
            bounce.z += c.b * 0.25F;
        }
    }
    outBounce = bounce;
    const float vis { 1.0F - occluded };
    return (vis < 0.15F) ? 0.15F : vis;
}
/// @brief Implement `evaluateHalfResOcclusion`.

Status evaluateHalfResOcclusion(const RenderTarget& target, OcclusionOutput& out) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    const uint32_t hw { (target.width() / 2U) + (((target.width() % 2U) != 0U) ? 1U : 0U) };
    const uint32_t hh { (target.height() / 2U) + (((target.height() % 2U) != 0U) ? 1U : 0U) };
    const size_t needed { static_cast<size_t>(hw) * static_cast<size_t>(hh) };
    if ((out.visibility == nullptr) || (out.bounceTint == nullptr) || (out.capacity < needed)) {
        return Status::OutOfBounds;
    }
    out.width  = hw;
    out.height = hh;
    for (uint32_t hy { 0U }; hy < hh; ++hy) {
        const size_t rowBase { static_cast<size_t>(hy) * static_cast<size_t>(hw) };
        for (uint32_t hx { 0U }; hx < hw; ++hx) {
            Vec3 bounce {};
            out.visibility[rowBase + hx] = estimateHalfTexel(target, hx, hy, bounce);
            out.bounceTint[rowBase + hx] = bounce;
        }
    }
    return Status::Ok;
}

} // namespace temeraire
