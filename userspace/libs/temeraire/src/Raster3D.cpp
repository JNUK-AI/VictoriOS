#include "temeraire/Mesh3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Bounded triangle rasteriser helpers for `16x16` micro-tile `MSAA` passes.
/// @satisfies TEM-005-04
class TriangleRasteriser final {
public:
    /// @brief Rasterise `tri` inside `binOrigin` using opaque or translucent blending mode.
    /// @param tri Projected triangle.
    /// @param binOrigin Micro-tile rectangle.
    /// @param target Bound render target.
    /// @param shader Optional typed fragment shader callback.
    /// @param userData Opaque shader parameter pointer.
    static void rasteriseOpaque(const ScreenTriangle3D& tri, const TileRect& binOrigin, RenderTarget& target,
        FragmentShaderFn shader, const void* userData) noexcept
    {
        rasteriseInBinWithMode(tri, binOrigin, target, PassState { shader, userData, false });
    }

    /// @brief Rasterise `tri` inside `binOrigin` blending premultiplied linear over without depth writes.
    /// @param tri Projected translucent triangle.
    /// @param binOrigin Micro-tile rectangle.
    /// @param target Bound render target.
    /// @param shader Optional typed fragment shader callback.
    /// @param userData Opaque shader parameter pointer.
    static void rasteriseTranslucent(const ScreenTriangle3D& tri, const TileRect& binOrigin, RenderTarget& target,
        FragmentShaderFn shader, const void* userData) noexcept
    {
        rasteriseInBinWithMode(tri, binOrigin, target, PassState { shader, userData, true });
    }

private:
    /// @brief Compute signed edge function value `(b - a) x (p - a)`.
    /// @param a Edge start point.
    /// @param b Edge end point.
    /// @param p Sample point.
    /// @return Positive inside a counter-clockwise triangle.
    [[nodiscard]] static float edgeFunction(const Vec2& a, const Vec2& b, const Vec2& p) noexcept
    {
        return ((b.x - a.x) * (p.y - a.y)) - ((b.y - a.y) * (p.x - a.x));
    }

    /// @brief Return deterministic sub-pixel offset for sample `s` of `count` (`1`, `2`, `4`, or `8`).
    /// @param s Sample index in `[0, count - 1]`.
    /// @param count Total samples per pixel.
    /// @return Sub-pixel `(dx, dy)` offset relative to pixel centre.
    [[nodiscard]] static Vec2 msaaSampleOffset(uint32_t s, uint32_t count) noexcept
    {
        static constexpr Vec2 kOffsets2[2] { { -0.25F, -0.25F }, { 0.25F, 0.25F } };
        static constexpr Vec2 kOffsets4[4] {
            { -0.125F, -0.375F },
            { 0.375F, -0.125F },
            { -0.375F, 0.125F },
            { 0.125F, 0.375F },
        };
        static constexpr Vec2 kOffsets8[8] {
            { 0.0625F, -0.1875F },
            { -0.0625F, 0.1875F },
            { 0.3125F, 0.0625F },
            { -0.1875F, -0.3125F },
            { -0.3125F, 0.3125F },
            { -0.4375F, -0.0625F },
            { 0.1875F, 0.4375F },
            { 0.4375F, -0.4375F },
        };
        if (count == 2U) {
            return kOffsets2[s % 2U];
        }
        if (count == 4U) {
            return kOffsets4[s % 4U];
        }
        if (count == 8U) {
            return kOffsets8[s % 8U];
        }
        return Vec2 { 0.0F, 0.0F };
    }

    /// @brief Build perspective-corrected fragment attributes from barycentric weights.
    /// @param tri Source triangle.
    /// @param bary Barycentric weights `(w0, w1, w2)`.
    /// @param px Pixel X coordinate.
    /// @param py Pixel Y coordinate.
    /// @return Interpolated `FragmentInput3D`.
    [[nodiscard]] static FragmentInput3D buildFragmentInput(
        const ScreenTriangle3D& tri, const Vec3& bary, int32_t px, int32_t py) noexcept
    {
        const float q0 { bary.x * tri.invW[0] };
        const float q1 { bary.y * tri.invW[1] };
        const float q2 { bary.z * tri.invW[2] };
        const float invSum { 1.0F / (q0 + q1 + q2) };
        const float p0 { q0 * invSum };
        const float p1 { q1 * invSum };
        const float p2 { q2 * invSum };
        const ClipVertex3D& a0 { tri.attrs[0] };
        const ClipVertex3D& a1 { tri.attrs[1] };
        const ClipVertex3D& a2 { tri.attrs[2] };
        return FragmentInput3D {
            px,
            py,
            (bary.x * tri.ndcDepth[0]) + (bary.y * tri.ndcDepth[1]) + (bary.z * tri.ndcDepth[2]),
            (a0.worldPos * p0) + (a1.worldPos * p1) + (a2.worldPos * p2),
            normaliseVec3((a0.normal * p0) + (a1.normal * p1) + (a2.normal * p2)),
            (a0.tint * p0) + (a1.tint * p1) + (a2.tint * p2),
            (a0.unlit * p0) + (a1.unlit * p1) + (a2.unlit * p2),
            (a0.opacity * p0) + (a1.opacity * p1) + (a2.opacity * p2),
            Vec2 { (a0.uv.x * p0) + (a1.uv.x * p1) + (a2.uv.x * p2), (a0.uv.y * p0) + (a1.uv.y * p1) + (a2.uv.y * p2) },
            a0.detailLayer,
            (a0.retroreflection * p0) + (a1.retroreflection * p1) + (a2.retroreflection * p2),
            (a0.switched * p0) + (a1.switched * p1) + (a2.switched * p2),
        };
    }

    /// @brief Return whether directed edge `a -> b` passes top-left tie-breaking for edge value `val`.
    /// @param a Edge start point.
    /// @param b Edge end point.
    /// @param val Signed edge function value.
    /// @return True when sample lies inside or on a top-left edge.
    [[nodiscard]] static bool insideOrientedEdge(const Vec2& a, const Vec2& b, float val) noexcept
    {
        const float dy { b.y - a.y };
        const float dx { b.x - a.x };
        const bool topLeft { (dy < -1.0e-6F) || ((__builtin_fabsf(dy) <= 1.0e-6F) && (dx > 0.0F)) };
        return topLeft ? (val >= 0.0F) : (val > 0.0F);
    }

    /// @brief Test one sample against top-left edge rules, depth, and opacity coverage band.
    /// @param tri Screen triangle.
    /// @param samplePt Sample coordinate in device pixels.
    /// @param outBary Destination receiving normalised barycentric weights.
    /// @return True when sample is covered.
    [[nodiscard]] static bool testTriangleSample(
        const ScreenTriangle3D& tri, const Vec2& samplePt, Vec3& outBary) noexcept
    {
        const float rawArea { edgeFunction(tri.screenPos[0], tri.screenPos[1], tri.screenPos[2]) };
        if ((!(__builtin_isfinite(rawArea) != 0)) || (__builtin_fabsf(rawArea) <= 1.0e-6F)) {
            return false;
        }
        const bool flip { rawArea < 0.0F };
        const Vec2& p0 { tri.screenPos[0] };
        const Vec2& p1 { flip ? tri.screenPos[2] : tri.screenPos[1] };
        const Vec2& p2 { flip ? tri.screenPos[1] : tri.screenPos[2] };
        const float e0 { edgeFunction(p1, p2, samplePt) };
        const float e1 { edgeFunction(p2, p0, samplePt) };
        const float e2 { edgeFunction(p0, p1, samplePt) };
        if ((!insideOrientedEdge(p1, p2, e0)) || (!insideOrientedEdge(p2, p0, e1))
            || (!insideOrientedEdge(p0, p1, e2))) {
            return false;
        }
        const float invArea { 1.0F / (flip ? -rawArea : rawArea) };
        outBary = flip ? Vec3 { e0 * invArea, e2 * invArea, e1 * invArea }
                       : Vec3 { e0 * invArea, e1 * invArea, e2 * invArea };
        return true;
    }

    /// @brief Rasterisation pass parameters grouped inside `TriangleRasteriser`.
    /// @satisfies TEM-005-04
    struct PassState final {
        /// @brief Typed fragment shader callback or `nullptr`.
        FragmentShaderFn shader { nullptr };
        /// @brief Opaque shader parameter pointer.
        const void* userData { nullptr };
        /// @brief True for translucent back-to-front blending without depth writes.
        bool translucent { false };
    };

    /// @brief Rasterise all `MSAA` samples belonging to one pixel `(px, py)` inside a bin.
    /// @param tri Projected triangle.
    /// @param px Pixel column index.
    /// @param py Pixel row index.
    /// @param target Bound render target.
    /// @param pass Shading callback and translucent blend flag.
    static void shadePixelSamples(
        const ScreenTriangle3D& tri, int32_t px, int32_t py, RenderTarget& target, const PassState& pass) noexcept
    {
        const uint32_t samples { target.samples() };
        const size_t base { ((static_cast<size_t>(py) * static_cast<size_t>(target.width())) + static_cast<size_t>(px))
            * static_cast<size_t>(samples) };
        for (uint32_t s { 0U }; s < samples; ++s) {
            const Vec2 off { msaaSampleOffset(s, samples) };
            const Vec2 pt { static_cast<float>(px) + 0.5F + off.x, static_cast<float>(py) + 0.5F + off.y };
            Vec3 bary {};
            if (!testTriangleSample(tri, pt, bary)) {
                continue;
            }
            const FragmentInput3D fin { buildFragmentInput(tri, bary, px, py) };
            if ((fin.opacity <= 0.0F) || (fin.opacity < tri.coverageBand.x) || (fin.opacity > tri.coverageBand.y)) {
                continue;
            }
            const size_t idx { base + static_cast<size_t>(s) };
            if (fin.depth <= target.arena().msaaDepth[idx]) {
                continue;
            }
            const float opA { clampLinearUnit(fin.opacity) };
            const LinearRgba col { (pass.shader != nullptr)
                    ? pass.shader(fin, pass.userData)
                    : LinearRgba { fin.tint.x * opA, fin.tint.y * opA, fin.tint.z * opA, opA } };
            if (col.a <= 0.0F) {
                continue;
            }
            if (pass.translucent || (col.a < 0.999F)) {
                target.arena().msaaColour[idx] = blendLinearOver(col, target.arena().msaaColour[idx]);
                if (tri.entityId != 0U) {
                    target.arena().msaaPickId[idx] = tri.entityId;
                }
            } else {
                target.arena().msaaDepth[idx]  = fin.depth;
                target.arena().msaaColour[idx] = col;
                target.arena().msaaPickId[idx] = tri.entityId;
            }
        }
    }

    /// @brief Shared bounded loop rasterising `tri` inside `binOrigin`.
    /// @param tri Projected triangle.
    /// @param binOrigin Micro-tile rectangle.
    /// @param target Bound render target.
    /// @param pass Shading callback and translucent blend flag.
    static void rasteriseInBinWithMode(
        const ScreenTriangle3D& tri, const TileRect& binOrigin, RenderTarget& target, const PassState& pass) noexcept
    {
        if (!target.isBound()) {
            return;
        }
        const int32_t binX0 { static_cast<int32_t>(binOrigin.x) };
        const int32_t binY0 { static_cast<int32_t>(binOrigin.y) };
        const int32_t binX1 { binX0 + static_cast<int32_t>(binOrigin.width) };
        const int32_t binY1 { binY0 + static_cast<int32_t>(binOrigin.height) };
        const int32_t y0 { (binY0 > tri.minY) ? binY0 : tri.minY };
        const int32_t x0 { (binX0 > tri.minX) ? binX0 : tri.minX };
        const int32_t y1 { (binY1 < (tri.maxY + 1)) ? binY1 : (tri.maxY + 1) };
        const int32_t x1 { (binX1 < (tri.maxX + 1)) ? binX1 : (tri.maxX + 1) };
        const int32_t maxW { static_cast<int32_t>(target.width()) };
        const int32_t maxH { static_cast<int32_t>(target.height()) };
        const int32_t clampedY0 { (y0 < 0) ? 0 : y0 };
        const int32_t clampedX0 { (x0 < 0) ? 0 : x0 };
        const int32_t clampedY1 { (y1 > maxH) ? maxH : y1 };
        const int32_t clampedX1 { (x1 > maxW) ? maxW : x1 };
        for (int32_t py { clampedY0 }; py < clampedY1; ++py) {
            for (int32_t px { clampedX0 }; px < clampedX1; ++px) {
                shadePixelSamples(tri, px, py, target, pass);
            }
        }
    }
};

/// @brief Implement `rasteriseTriangleInBin16x16`.
void rasteriseTriangleInBin16x16(const ScreenTriangle3D& tri, const TileRect& binOrigin, RenderTarget& target,
    FragmentShaderFn shader, const void* userData) noexcept
{
    TriangleRasteriser::rasteriseOpaque(tri, binOrigin, target, shader, userData);
}

/// @brief Implement `rasteriseTranslucentTriangleInBin16x16`.
void rasteriseTranslucentTriangleInBin16x16(const ScreenTriangle3D& tri, const TileRect& binOrigin,
    RenderTarget& target, FragmentShaderFn shader, const void* userData) noexcept
{
    TriangleRasteriser::rasteriseTranslucent(tri, binOrigin, target, shader, userData);
}

} // namespace temeraire
