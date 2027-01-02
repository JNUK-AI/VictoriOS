#include "temeraire/Mesh3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Bounded triangle rasteriser with hoisted edge setup and once-per-pixel centroid shading.
/// @satisfies TEM-005-04
class TriangleRasteriser final {
public:
    /// @brief Rasterise `tri` using explicit tile-bin bounds, optional pick depth, and blend mode.
    /// @param tri Projected triangle.
    /// @param target Bound render target.
    /// @param pass Tile bin bounds, pick-depth pointer, shader callback, and blend mode.
    static void rasterise(const ScreenTriangle3D& tri, RenderTarget& target, const TileBinRasterPass& pass) noexcept
    {
        if (!target.isBound()) {
            return;
        }
        PreparedTriangle prep {};
        if (!prepareTriangle(tri, prep)) {
            return;
        }
        int32_t bounds[4] {};
        if (!computeClippedBounds(tri, pass.binOrigin, target, bounds)) {
            return;
        }
        if (!target.isTileScratch()) {
            target.markMsaaDirty();
        }
        const RasterDrawCtx drawCtx { &tri, &prep, &pass };
        for (int32_t py { bounds[1] }; py < bounds[3]; ++py) {
            for (int32_t px { bounds[0] }; px < bounds[2]; ++px) {
                shadePixelCentroid(drawCtx, px, py, target);
            }
        }
    }

private:
    /// @brief Hoisted triangle edge setup invariants computed once per triangle.
    /// @satisfies TEM-005-04
    struct PreparedTriangle final {
        /// @brief Oriented corner 0.
        Vec2 p0 {};
        /// @brief Oriented corner 1.
        Vec2 p1 {};
        /// @brief Oriented corner 2.
        Vec2 p2 {};
        /// @brief Reciprocal positive double area.
        float invArea { 0.0F };
        /// @brief True when input corners 1 and 2 were swapped for counter-clockwise orientation.
        bool flip { false };
        /// @brief Top-left fill classification for edges `(p1,p2)`, `(p2,p0)`, `(p0,p1)`.
        bool topLeft[3] {};
    };

    /// @brief Compute signed edge function value `(b - a) x (p - a)`.
    /// @param a Edge start point.
    /// @param b Edge end point.
    /// @param p Sample point.
    /// @return Positive inside a counter-clockwise triangle.
    [[nodiscard]] static float edgeFunction(const Vec2& a, const Vec2& b, const Vec2& p) noexcept
    {
        return ((b.x - a.x) * (p.y - a.y)) - ((b.y - a.y) * (p.x - a.x));
    }

    /// @brief Return whether directed edge `a -> b` follows the top-left fill convention.
    /// @param a Edge start point.
    /// @param b Edge end point.
    /// @return True for top-left edges.
    [[nodiscard]] static bool isTopLeftEdge(const Vec2& a, const Vec2& b) noexcept
    {
        const float dy { b.y - a.y };
        const float dx { b.x - a.x };
        return (dy < -1.0e-6F) || ((__builtin_fabsf(dy) <= 1.0e-6F) && (dx > 0.0F));
    }

    /// @brief Precompute oriented edges, reciprocal area, and top-left flags once per triangle.
    /// @param tri Source screen triangle.
    /// @param out Output prepared triangle setup.
    /// @return True when triangle has finite non-degenerate area.
    [[nodiscard]] static bool prepareTriangle(const ScreenTriangle3D& tri, PreparedTriangle& out) noexcept
    {
        const float rawArea { edgeFunction(tri.screenPos[0], tri.screenPos[1], tri.screenPos[2]) };
        if ((!(__builtin_isfinite(rawArea) != 0)) || (__builtin_fabsf(rawArea) <= 1.0e-6F)) {
            return false;
        }
        out.flip       = rawArea < 0.0F;
        out.p0         = tri.screenPos[0];
        out.p1         = out.flip ? tri.screenPos[2] : tri.screenPos[1];
        out.p2         = out.flip ? tri.screenPos[1] : tri.screenPos[2];
        out.invArea    = 1.0F / (out.flip ? -rawArea : rawArea);
        out.topLeft[0] = isTopLeftEdge(out.p1, out.p2);
        out.topLeft[1] = isTopLeftEdge(out.p2, out.p0);
        out.topLeft[2] = isTopLeftEdge(out.p0, out.p1);
        return true;
    }

    /// @brief Grouped triangle, edge setup, and pass settings for pixel shading.
    /// @satisfies TEM-005-04
    struct RasterDrawCtx final {
        /// @brief Source projected triangle.
        const ScreenTriangle3D* tri { nullptr };
        /// @brief Precomputed edge setup.
        const PreparedTriangle* prep { nullptr };
        /// @brief Active tile bin and shader pass.
        const TileBinRasterPass* pass { nullptr };
    };

    /// @brief Covered sample mask and centroid barycentric accumulator.
    /// @satisfies TEM-005-04
    struct SampleCoverage final {
        /// @brief Bitmask of covered passing samples.
        uint32_t mask { 0U };
        /// @brief Count of covered passing samples.
        uint32_t count { 0U };
        /// @brief Sample buffer base index for the active pixel.
        size_t base { 0U };
        /// @brief Pick-depth buffer base index for the active pixel.
        size_t pickBase { 0U };
        /// @brief Per-sample reversed-Z depths.
        float depths[8] {};
        /// @brief Sum of barycentric weights across covered samples.
        Vec3 barySum {};
    };

    /// @brief Intersect triangle bounding box, fine bin bounds, and viewport dimensions.
    /// @param tri Projected triangle.
    /// @param binOrigin Micro-tile rectangle.
    /// @param target Bound render target.
    /// @param out Output `[x0, y0, x1, y1]` clipped integer bounds.
    /// @return True when intersection is non-empty.
    [[nodiscard]] static bool computeClippedBounds(
        const ScreenTriangle3D& tri, const TileRect& binOrigin, const RenderTarget& target, int32_t* out) noexcept
    {
        const int32_t binX0 { static_cast<int32_t>(binOrigin.x) };
        const int32_t binY0 { static_cast<int32_t>(binOrigin.y) };
        const int32_t binX1 { binX0 + static_cast<int32_t>(binOrigin.width) };
        const int32_t binY1 { binY0 + static_cast<int32_t>(binOrigin.height) };
        const int32_t loY { (binY0 > tri.minY) ? binY0 : tri.minY };
        const int32_t loX { (binX0 > tri.minX) ? binX0 : tri.minX };
        const int32_t hiY { (binY1 < (tri.maxY + 1)) ? binY1 : (tri.maxY + 1) };
        const int32_t hiX { (binX1 < (tri.maxX + 1)) ? binX1 : (tri.maxX + 1) };
        const int32_t maxW { static_cast<int32_t>(target.width()) };
        const int32_t maxH { static_cast<int32_t>(target.height()) };
        out[0] = (loX < 0) ? 0 : loX;
        out[1] = (loY < 0) ? 0 : loY;
        out[2] = (hiX > maxW) ? maxW : hiX;
        out[3] = (hiY > maxH) ? maxH : hiY;
        return (out[0] < out[2]) && (out[1] < out[3]);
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
    /// @param bary Centroid barycentric weights `(w0, w1, w2)`.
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

    /// @brief Test one sample point against hoisted edge equations.
    /// @param prep Hoisted triangle setup.
    /// @param pt Sample coordinate in device pixels.
    /// @param outBary Receives normalised barycentric weights when covered.
    /// @return True when sample lies inside or on a top-left edge.
    [[nodiscard]] static bool testSample(const PreparedTriangle& prep, const Vec2& pt, Vec3& outBary) noexcept
    {
        const float e0 { edgeFunction(prep.p1, prep.p2, pt) };
        const float e1 { edgeFunction(prep.p2, prep.p0, pt) };
        const float e2 { edgeFunction(prep.p0, prep.p1, pt) };
        const bool in0 { prep.topLeft[0] ? (e0 >= 0.0F) : (e0 > 0.0F) };
        const bool in1 { prep.topLeft[1] ? (e1 >= 0.0F) : (e1 > 0.0F) };
        const bool in2 { prep.topLeft[2] ? (e2 >= 0.0F) : (e2 > 0.0F) };
        if ((!in0) || (!in1) || (!in2)) {
            return false;
        }
        outBary = prep.flip ? Vec3 { e0 * prep.invArea, e2 * prep.invArea, e1 * prep.invArea }
                            : Vec3 { e0 * prep.invArea, e1 * prep.invArea, e2 * prep.invArea };
        return true;
    }

    /// @brief Compute sample buffer base index for pixel `(px, py)` in full-frame or tile-scratch mode.
    /// @param px Pixel column index.
    /// @param py Pixel row index.
    /// @param target Bound render target.
    /// @param coarse Coarse tile origin used for tile-scratch indexing.
    /// @return Starting sample index for `(px, py)`.
    [[nodiscard]] static size_t sampleBase(
        int32_t px, int32_t py, const RenderTarget& target, const TileRect& coarse) noexcept
    {
        const size_t localIdx { target.isTileScratch()
                ? ((static_cast<size_t>(static_cast<uint32_t>(py) - coarse.y) * static_cast<size_t>(coarse.width))
                      + static_cast<size_t>(static_cast<uint32_t>(px) - coarse.x))
                : ((static_cast<size_t>(py) * static_cast<size_t>(target.width())) + static_cast<size_t>(px)) };
        return localIdx * static_cast<size_t>(target.samples());
    }

    /// @brief Commit one covered sample colour, depth, pick ID, and pick depth.
    /// @param target Bound render target.
    /// @param drawCtx Triangle, hoisted edge setup, and pass config.
    /// @param cov Pixel coverage and base sample indices.
    /// @param sampleIdx Sample index within the pixel.
    /// @param col Premultiplied linear shaded colour.
    static void writeSample(RenderTarget& target, const RasterDrawCtx& drawCtx, const SampleCoverage& cov,
        uint32_t sampleIdx, const LinearRgba& col) noexcept
    {
        const TileBinRasterPass& pass { *drawCtx.pass };
        const size_t idx { cov.base + static_cast<size_t>(sampleIdx) };
        const size_t pickIdx { cov.pickBase + static_cast<size_t>(sampleIdx) };
        const float sampleDepth { cov.depths[sampleIdx] };
        const uint32_t entityId { drawCtx.tri->entityId };
        float* pickDepthPtr { (pass.pickDepth != nullptr) ? pass.pickDepth : target.arena().msaaPickDepth };
        if (pass.translucent || (col.a < 0.999F)) {
            target.arena().msaaColour[idx] = blendLinearOver(col, target.arena().msaaColour[idx]);
            if ((entityId != 0U) && ((pickDepthPtr == nullptr) || (sampleDepth >= pickDepthPtr[pickIdx]))) {
                target.arena().msaaPickId[idx] = entityId;
                if (pickDepthPtr != nullptr) {
                    pickDepthPtr[pickIdx] = sampleDepth;
                }
            }
            return;
        }
        target.arena().msaaDepth[idx]  = sampleDepth;
        target.arena().msaaColour[idx] = col;
        target.arena().msaaPickId[idx] = entityId;
        if (pickDepthPtr != nullptr) {
            pickDepthPtr[pickIdx] = sampleDepth;
        }
    }

    /// @brief Test every `MSAA` sample of pixel `(px, py)` and build coverage mask and centroid sum.
    /// @param drawCtx Triangle, hoisted edge setup, and pass config.
    /// @param px Pixel column index.
    /// @param py Pixel row index.
    /// @param target Bound render target.
    /// @param base Sample buffer base index.
    /// @return Populated `SampleCoverage`.
    [[nodiscard]] static SampleCoverage collectSampleCoverage(
        const RasterDrawCtx& drawCtx, int32_t px, int32_t py, const RenderTarget& target, size_t base) noexcept
    {
        const uint32_t samples { target.samples() };
        SampleCoverage cov {};
        for (uint32_t s { 0U }; s < samples; ++s) {
            const Vec2 off { msaaSampleOffset(s, samples) };
            Vec3 bary {};
            if (!testSample(*drawCtx.prep,
                    Vec2 { static_cast<float>(px) + 0.5F + off.x, static_cast<float>(py) + 0.5F + off.y }, bary)) {
                continue;
            }
            const float depth { (bary.x * drawCtx.tri->ndcDepth[0]) + (bary.y * drawCtx.tri->ndcDepth[1])
                + (bary.z * drawCtx.tri->ndcDepth[2]) };
            if (depth <= target.arena().msaaDepth[base + static_cast<size_t>(s)]) {
                continue;
            }
            cov.mask |= (1U << s);
            cov.depths[s] = depth;
            cov.barySum   = cov.barySum + bary;
            ++cov.count;
        }
        return cov;
    }

    /// @brief Shade pixel `(px, py)` once at its covered sample centroid and broadcast to covered samples.
    /// @param drawCtx Triangle, hoisted edge setup, and pass config.
    /// @param px Pixel column index.
    /// @param py Pixel row index.
    /// @param target Bound render target.
    static void shadePixelCentroid(const RasterDrawCtx& drawCtx, int32_t px, int32_t py, RenderTarget& target) noexcept
    {
        const uint32_t samples { target.samples() };
        const TileBinRasterPass* pass { drawCtx.pass };
        const size_t base { sampleBase(px, py, target, pass->coarseTileOrigin) };
        SampleCoverage cov { collectSampleCoverage(drawCtx, px, py, target, base) };
        if (cov.count == 0U) {
            return;
        }
        const FragmentInput3D fin { buildFragmentInput(
            *drawCtx.tri, cov.barySum * (1.0F / static_cast<float>(cov.count)), px, py) };
        if ((fin.opacity <= 0.0F) || (fin.opacity < drawCtx.tri->coverageBand.x)
            || (fin.opacity > drawCtx.tri->coverageBand.y)) {
            return;
        }
        const float opA { clampLinearUnit(fin.opacity) };
        LinearRgba col { fin.tint.x * opA, fin.tint.y * opA, fin.tint.z * opA, opA };
        if (pass->shader != nullptr) {
            col = pass->shader(fin, pass->userData);
        }
        if (col.a <= 0.0F) {
            return;
        }
        cov.base     = base;
        cov.pickBase = pass->pickDepthTileLocal
            ? (((static_cast<size_t>(static_cast<uint32_t>(py) - pass->coarseTileOrigin.y)
                    * static_cast<size_t>(pass->coarseTileOrigin.width))
                   + static_cast<size_t>(static_cast<uint32_t>(px) - pass->coarseTileOrigin.x))
                  * static_cast<size_t>(samples))
            : base;
        for (uint32_t s { 0U }; s < samples; ++s) {
            if ((cov.mask & (1U << s)) != 0U) {
                writeSample(target, drawCtx, cov, s, col);
            }
        }
    }
};

/// @brief Implement `rasteriseTriangleInTileBin`.
void rasteriseTriangleInTileBin(
    const ScreenTriangle3D& tri, RenderTarget& target, const TileBinRasterPass& pass) noexcept
{
    TriangleRasteriser::rasterise(tri, target, pass);
}

/// @brief Implement `rasteriseTriangleInBin16x16`.
void rasteriseTriangleInBin16x16(const ScreenTriangle3D& tri, const TileRect& binOrigin, RenderTarget& target,
    FragmentShaderFn shader, const void* userData) noexcept
{
    const TileRect coarse { 0U, 0U, target.width(), target.height() };
    TriangleRasteriser::rasterise(
        tri, target, TileBinRasterPass { binOrigin, coarse, nullptr, shader, userData, false, false });
}

/// @brief Implement `rasteriseTranslucentTriangleInBin16x16`.
void rasteriseTranslucentTriangleInBin16x16(const ScreenTriangle3D& tri, const TileRect& binOrigin,
    RenderTarget& target, FragmentShaderFn shader, const void* userData) noexcept
{
    const TileRect coarse { 0U, 0U, target.width(), target.height() };
    TriangleRasteriser::rasterise(
        tri, target, TileBinRasterPass { binOrigin, coarse, nullptr, shader, userData, true, false });
}

} // namespace temeraire
