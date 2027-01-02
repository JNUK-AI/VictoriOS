#include "temeraire/Picking3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Top-left edge-ruled, perspective-interpolated through-scene inspection rasteriser.
/// @satisfies TEM-006-04
class InspectionRasteriser final {
public:
    /// @brief Rasterise one through-scene inspection triangle into colour and isolated depth.
    /// @param tri Projected inspection triangle.
    /// @param isolatedDepth Dedicated depth buffer matching target resolution.
    /// @param target Bound render target.
    static void rasteriseTriangle(const ScreenTriangle3D& tri, float* isolatedDepth, RenderTarget& target) noexcept
    {
        TriangleSetup setup {};
        if (!buildSetup(tri, target, setup)) {
            return;
        }
        for (int32_t py { setup.y0 }; py <= setup.y1; ++py) {
            for (int32_t px { setup.x0 }; px <= setup.x1; ++px) {
                Vec3 bary {};
                if (!testPoint(setup, Vec2 { static_cast<float>(px) + 0.5F, static_cast<float>(py) + 0.5F }, bary)) {
                    continue;
                }
                const PixelSample sample { px, py, bary };
                shadePixel(tri, sample, isolatedDepth, target);
            }
        }
    }

private:
    /// @brief Precomputed inspection triangle bounds and edge flags.
    /// @satisfies TEM-006-04
    struct TriangleSetup final {
        /// @brief Oriented corner 0.
        Vec2 p0 {};
        /// @brief Oriented corner 1.
        Vec2 p1 {};
        /// @brief Oriented corner 2.
        Vec2 p2 {};
        /// @brief Reciprocal double area.
        float invArea { 0.0F };
        /// @brief True when corners 1 and 2 were swapped.
        bool flip { false };
        /// @brief Top-left edge classifications.
        bool tl[3] {};
        /// @brief Clamped minimum X pixel.
        int32_t x0 { 0 };
        /// @brief Clamped minimum Y pixel.
        int32_t y0 { 0 };
        /// @brief Clamped maximum X pixel.
        int32_t x1 { 0 };
        /// @brief Clamped maximum Y pixel.
        int32_t y1 { 0 };
    };

    /// @brief Pixel coordinate and barycentric weights for shading.
    /// @satisfies TEM-006-04
    struct PixelSample final {
        /// @brief Column coordinate.
        int32_t px { 0 };
        /// @brief Row coordinate.
        int32_t py { 0 };
        /// @brief Normalised barycentric weights `(w0, w1, w2)`.
        Vec3 bary {};
    };

    /// @brief Evaluate signed triangle edge function in screen pixels.
    /// @param a Edge start point.
    /// @param b Edge end point.
    /// @param p Pixel centre point.
    /// @return Positive inside counter-clockwise triangle.
    [[nodiscard]] static float inspectionEdge(const Vec2& a, const Vec2& b, const Vec2& p) noexcept
    {
        return ((b.x - a.x) * (p.y - a.y)) - ((b.y - a.y) * (p.x - a.x));
    }

    /// @brief Return whether directed edge `a -> b` follows the top-left fill convention.
    /// @param a Edge start point.
    /// @param b Edge end point.
    /// @return True for top-left edges.
    [[nodiscard]] static bool isTopLeft(const Vec2& a, const Vec2& b) noexcept
    {
        const float dy { b.y - a.y };
        const float dx { b.x - a.x };
        return (dy < -1.0e-6F) || ((__builtin_fabsf(dy) <= 1.0e-6F) && (dx > 0.0F));
    }

    /// @brief Build oriented setup and clamped pixel bounds for `tri`.
    /// @param tri Source triangle.
    /// @param target Bound render target.
    /// @param out Output setup struct.
    /// @return True when triangle is non-degenerate.
    [[nodiscard]] static bool buildSetup(
        const ScreenTriangle3D& tri, const RenderTarget& target, TriangleSetup& out) noexcept
    {
        const float rawArea { inspectionEdge(tri.screenPos[0], tri.screenPos[1], tri.screenPos[2]) };
        if ((!(__builtin_isfinite(rawArea) != 0)) || (__builtin_fabsf(rawArea) <= 1.0e-6F)) {
            return false;
        }
        out.flip    = rawArea < 0.0F;
        out.p0      = tri.screenPos[0];
        out.p1      = out.flip ? tri.screenPos[2] : tri.screenPos[1];
        out.p2      = out.flip ? tri.screenPos[1] : tri.screenPos[2];
        out.invArea = 1.0F / (out.flip ? -rawArea : rawArea);
        out.tl[0]   = isTopLeft(out.p1, out.p2);
        out.tl[1]   = isTopLeft(out.p2, out.p0);
        out.tl[2]   = isTopLeft(out.p0, out.p1);
        const int32_t maxW { static_cast<int32_t>(target.width()) - 1 };
        const int32_t maxH { static_cast<int32_t>(target.height()) - 1 };
        out.x0 = (tri.minX < 0) ? 0 : tri.minX;
        out.y0 = (tri.minY < 0) ? 0 : tri.minY;
        out.x1 = (tri.maxX > maxW) ? maxW : tri.maxX;
        out.y1 = (tri.maxY > maxH) ? maxH : tri.maxY;
        return (out.x0 <= out.x1) && (out.y0 <= out.y1);
    }

    /// @brief Test one pixel centre against top-left edge rules.
    /// @param s Precomputed triangle setup.
    /// @param pt Pixel centre coordinate.
    /// @param outBary Receives barycentric weights when covered.
    /// @return True when covered.
    [[nodiscard]] static bool testPoint(const TriangleSetup& s, const Vec2& pt, Vec3& outBary) noexcept
    {
        const float e0 { inspectionEdge(s.p1, s.p2, pt) };
        const float e1 { inspectionEdge(s.p2, s.p0, pt) };
        const float e2 { inspectionEdge(s.p0, s.p1, pt) };
        const bool in0 { s.tl[0] ? (e0 >= 0.0F) : (e0 > 0.0F) };
        const bool in1 { s.tl[1] ? (e1 >= 0.0F) : (e1 > 0.0F) };
        const bool in2 { s.tl[2] ? (e2 >= 0.0F) : (e2 > 0.0F) };
        if ((!in0) || (!in1) || (!in2)) {
            return false;
        }
        outBary = s.flip ? Vec3 { e0 * s.invArea, e2 * s.invArea, e1 * s.invArea }
                         : Vec3 { e0 * s.invArea, e1 * s.invArea, e2 * s.invArea };
        return true;
    }

    /// @brief Shade one covered inspection pixel with perspective-interpolated tint and opacity.
    /// @param tri Source inspection triangle.
    /// @param sample Pixel coordinate and barycentric weights.
    /// @param isolatedDepth Dedicated depth buffer.
    /// @param target Bound render target.
    static void shadePixel(
        const ScreenTriangle3D& tri, const PixelSample& sample, float* isolatedDepth, RenderTarget& target) noexcept
    {
        const Vec3& bary { sample.bary };
        const float depth { (bary.x * tri.ndcDepth[0]) + (bary.y * tri.ndcDepth[1]) + (bary.z * tri.ndcDepth[2]) };
        const size_t idx { (static_cast<size_t>(sample.py) * static_cast<size_t>(target.width()))
            + static_cast<size_t>(sample.px) };
        if (depth <= isolatedDepth[idx]) {
            return;
        }
        const float q0 { bary.x * tri.invW[0] };
        const float q1 { bary.y * tri.invW[1] };
        const float q2 { bary.z * tri.invW[2] };
        const float qSum { q0 + q1 + q2 };
        const bool persp { (__builtin_isfinite(qSum) != 0) && (qSum > 1.0e-8F) };
        const float p0 { persp ? (q0 / qSum) : bary.x };
        const float p1 { persp ? (q1 / qSum) : bary.y };
        const float p2 { persp ? (q2 / qSum) : bary.z };
        const float op { clampLinearUnit(
            (tri.attrs[0].opacity * p0) + (tri.attrs[1].opacity * p1) + (tri.attrs[2].opacity * p2)) };
        if (op <= 0.0F) {
            return;
        }
        const Vec3 tint { (tri.attrs[0].tint * p0) + (tri.attrs[1].tint * p1) + (tri.attrs[2].tint * p2) };
        isolatedDepth[idx] = depth;
        const LinearRgba src { tint.x * op, tint.y * op, tint.z * op, op };
        target.arena().resolvedColour[idx] = blendLinearOver(src, target.arena().resolvedColour[idx]);
    }
};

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
        InspectionRasteriser::rasteriseTriangle(layer.triangles[t], layer.isolatedDepth, target);
    }
    return Status::Ok;
}

} // namespace temeraire
