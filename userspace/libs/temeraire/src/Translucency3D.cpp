#include "temeraire/Picking3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Perspective-consistent translucent triangle splitting and back-to-front sorting helper.
/// @satisfies TEM-006-02
class TranslucentBatchBuilder final {
public:
    /// @brief Build a split and back-to-front sorted translucent triangle batch.
    /// @param input Borrowed translucent input entries.
    /// @param inputCount Entry count in `input`.
    /// @param outBatch Destination bounded batch.
    /// @return `Status::Ok`, `Status::InvalidArgument`, or `Status::OutOfBounds`.
    [[nodiscard]] static Status build(
        const TranslucentEntry* input, size_t inputCount, TranslucentBatch& outBatch) noexcept
    {
        outBatch.count     = 0U;
        outBatch.drawCount = 0U;
        if ((input == nullptr) && (inputCount > 0U)) {
            return Status::InvalidArgument;
        }
        Status st { Status::Ok };
        for (size_t i { 0U }; i < inputCount; ++i) {
            if (outBatch.count >= kMaxTranslucentSplits) {
                st = Status::OutOfBounds;
                break;
            }
            outBatch.entries[outBatch.count] = input[i];
            ++outBatch.count;
        }
        outBatch.drawCount = outBatch.count;
        const Status sortSt { sortAndSplitInPlace(outBatch) };
        return (st == Status::Ok) ? sortSt : st;
    }

    /// @brief Split intersecting entries across bounded passes and sort back-to-front in place.
    /// @param outBatch Pre-populated translucent batch updated in place.
    /// @return `Status::Ok` on success, or `Status::OutOfBounds` when batch count exceeds ceiling.
    [[nodiscard]] static Status sortAndSplitInPlace(TranslucentBatch& outBatch) noexcept
    {
        if (outBatch.count > kMaxTranslucentSplits) {
            return Status::OutOfBounds;
        }
        outBatch.drawCount = outBatch.count;
        splitIntersectingEntries(outBatch);
        for (size_t i { 1U }; i < outBatch.count; ++i) {
            const TranslucentEntry key { outBatch.entries[i] };
            size_t j { i };
            while ((j > 0U) && (outBatch.entries[j - 1U].centreDepthM < key.centreDepthM)) {
                outBatch.entries[j] = outBatch.entries[j - 1U];
                --j;
            }
            outBatch.entries[j] = key;
        }
        return Status::Ok;
    }

private:
    /// @brief Clamp a float coordinate safely into `[-16384, 16384]` before `int32_t` cast.
    /// @param v Candidate floating coordinate.
    /// @return Clamped integer coordinate.
    [[nodiscard]] static constexpr int32_t clampTriCoord(float v) noexcept
    {
        if (!((v >= -16384.0F) && (v <= 16384.0F))) {
            return (v > 16384.0F) ? 16384 : ((v < -16384.0F) ? -16384 : 0);
        }
        return static_cast<int32_t>(v);
    }

    /// @brief Recompute tight integer screen bounds on a triangle record.
    /// @param tri Screen triangle updated in place.
    static void recomputeTriangleBounds(ScreenTriangle3D& tri) noexcept
    {
        float loX { tri.screenPos[0].x };
        float hiX { loX };
        float loY { tri.screenPos[0].y };
        float hiY { loY };
        for (size_t i { 1U }; i < 3U; ++i) {
            loX = (tri.screenPos[i].x < loX) ? tri.screenPos[i].x : loX;
            hiX = (tri.screenPos[i].x > hiX) ? tri.screenPos[i].x : hiX;
            loY = (tri.screenPos[i].y < loY) ? tri.screenPos[i].y : loY;
            hiY = (tri.screenPos[i].y > hiY) ? tri.screenPos[i].y : hiY;
        }
        tri.minX = clampTriCoord(loX) - 1;
        tri.minY = clampTriCoord(loY) - 1;
        tri.maxX = clampTriCoord(hiX) + 1;
        tri.maxY = clampTriCoord(hiY) + 1;
    }

    /// @brief Test whether two translucent entries overlap in depth range and screen bounds.
    /// @param a First entry.
    /// @param b Second entry.
    /// @return True when splitting can improve back-to-front ordering.
    [[nodiscard]] static bool entriesPotentiallyIntersect(const TranslucentEntry& a, const TranslucentEntry& b) noexcept
    {
        const bool overlapXY { (a.triangle.maxX >= b.triangle.minX) && (a.triangle.minX <= b.triangle.maxX)
            && (a.triangle.maxY >= b.triangle.minY) && (a.triangle.minY <= b.triangle.maxY) };
        if (!overlapXY) {
            return false;
        }
        float aMin { a.triangle.ndcDepth[0] };
        float aMax { aMin };
        float bMin { b.triangle.ndcDepth[0] };
        float bMax { bMin };
        for (size_t i { 1U }; i < 3U; ++i) {
            aMin = (a.triangle.ndcDepth[i] < aMin) ? a.triangle.ndcDepth[i] : aMin;
            aMax = (a.triangle.ndcDepth[i] > aMax) ? a.triangle.ndcDepth[i] : aMax;
            bMin = (b.triangle.ndcDepth[i] < bMin) ? b.triangle.ndcDepth[i] : bMin;
            bMax = (b.triangle.ndcDepth[i] > bMax) ? b.triangle.ndcDepth[i] : bMax;
        }
        return (aMax > bMin) && (bMax > aMin);
    }

    /// @brief Compute midpoint between two clip vertices for deterministic triangle subdivision.
    /// @param a First triangle vertex.
    /// @param b Second triangle vertex.
    /// @return Midpoint interpolated `ClipVertex3D`.
    [[nodiscard]] static ClipVertex3D midpointAttr(const ClipVertex3D& a, const ClipVertex3D& b) noexcept
    {
        return ClipVertex3D {
            Vec4 { (a.clip.x + b.clip.x) * 0.5F, (a.clip.y + b.clip.y) * 0.5F, (a.clip.z + b.clip.z) * 0.5F,
                (a.clip.w + b.clip.w) * 0.5F },
            normaliseVec3((a.normal + b.normal) * 0.5F),
            (a.worldPos + b.worldPos) * 0.5F,
            (a.tint + b.tint) * 0.5F,
            (a.unlit + b.unlit) * 0.5F,
            (a.opacity + b.opacity) * 0.5F,
            Vec2 { (a.uv.x + b.uv.x) * 0.5F, (a.uv.y + b.uv.y) * 0.5F },
            a.detailLayer,
            (a.retroreflection + b.retroreflection) * 0.5F,
            (a.switched + b.switched) * 0.5F,
        };
    }

    /// @brief Select the triangle edge with the largest depth span, tie-breaking by screen length.
    /// @param tri Screen triangle.
    /// @return Edge index `u` representing `(u, (u + 1) % 3)`.
    [[nodiscard]] static size_t pickSplitEdge(const ScreenTriangle3D& tri) noexcept
    {
        size_t best { 0U };
        float bestSpan { -1.0F };
        float bestLen { -1.0F };
        for (size_t u { 0U }; u < 3U; ++u) {
            const size_t v { (u + 1U) % 3U };
            const float span { __builtin_fabsf(tri.ndcDepth[u] - tri.ndcDepth[v]) };
            const float dx { tri.screenPos[u].x - tri.screenPos[v].x };
            const float dy { tri.screenPos[u].y - tri.screenPos[v].y };
            const float lenSq { (dx * dx) + (dy * dy) };
            if ((span > (bestSpan + 1.0e-6F)) || ((__builtin_fabsf(span - bestSpan) <= 1.0e-6F) && (lenSq > bestLen))) {
                best     = u;
                bestSpan = span;
                bestLen  = lenSq;
            }
        }
        return best;
    }

    /// @brief Update `entry.centreDepthM` from camera-space `clip.w` or reversed-Z depth delta.
    /// @param src Original unsplit entry.
    /// @param entry Split half updated in place.
    static void updateHalfCentreDepth(const TranslucentEntry& src, TranslucentEntry& entry) noexcept
    {
        const ScreenTriangle3D& t { entry.triangle };
        const bool hasClipW { (t.attrs[0].clip.w > 1.0e-6F) && (t.attrs[1].clip.w > 1.0e-6F)
            && (t.attrs[2].clip.w > 1.0e-6F) };
        const bool nonUnitW { (__builtin_fabsf(t.attrs[0].clip.w - 1.0F) > 1.0e-4F)
            || (__builtin_fabsf(t.attrs[1].clip.w - 1.0F) > 1.0e-4F)
            || (__builtin_fabsf(t.attrs[2].clip.w - 1.0F) > 1.0e-4F) };
        if (hasClipW && nonUnitW) {
            entry.centreDepthM = (t.attrs[0].clip.w + t.attrs[1].clip.w + t.attrs[2].clip.w) / 3.0F;
            return;
        }
        const ScreenTriangle3D& s { src.triangle };
        const float srcAvgD { (s.ndcDepth[0] + s.ndcDepth[1] + s.ndcDepth[2]) / 3.0F };
        const float halfAvgD { (t.ndcDepth[0] + t.ndcDepth[1] + t.ndcDepth[2]) / 3.0F };
        entry.centreDepthM = src.centreDepthM + (srcAvgD - halfAvgD);
    }

    /// @brief Subdivide one translucent entry using perspective-consistent clip-`W` screen projection.
    /// @param src Entry to subdivide.
    /// @param outA First half output.
    /// @param outB Second half output.
    static void splitEntryInHalf(const TranslucentEntry& src, TranslucentEntry& outA, TranslucentEntry& outB) noexcept
    {
        const ScreenTriangle3D& t { src.triangle };
        const size_t u { pickSplitEdge(t) };
        const size_t v { (u + 1U) % 3U };
        const ClipVertex3D midA { midpointAttr(t.attrs[u], t.attrs[v]) };
        const float wu { t.attrs[u].clip.w };
        const float wv { t.attrs[v].clip.w };
        const bool perspective { (wu > 1.0e-6F) && (wv > 1.0e-6F) };
        const float alpha { perspective ? (wu / (wu + wv)) : 0.5F };
        const float beta { 1.0F - alpha };
        const Vec2 midPt { (t.screenPos[u].x * alpha) + (t.screenPos[v].x * beta),
            (t.screenPos[u].y * alpha) + (t.screenPos[v].y * beta) };
        const float midD { (t.ndcDepth[u] * alpha) + (t.ndcDepth[v] * beta) };
        const float midInvW { perspective ? (2.0F / (wu + wv)) : ((t.invW[u] + t.invW[v]) * 0.5F) };

        outA                       = src;
        outA.triangle.screenPos[v] = midPt;
        outA.triangle.ndcDepth[v]  = midD;
        outA.triangle.invW[v]      = midInvW;
        outA.triangle.attrs[v]     = midA;
        recomputeTriangleBounds(outA.triangle);
        updateHalfCentreDepth(src, outA);

        outB                       = src;
        outB.triangle.screenPos[u] = midPt;
        outB.triangle.ndcDepth[u]  = midD;
        outB.triangle.invW[u]      = midInvW;
        outB.triangle.attrs[u]     = midA;
        recomputeTriangleBounds(outB.triangle);
        updateHalfCentreDepth(src, outB);
    }

    /// @brief Check whether entry `i` intersects any non-sibling entry and split once when found.
    /// @param outBatch Batch updated in place.
    /// @param i Candidate entry index.
    /// @param groups Array tracking original parent group IDs so sibling halves are skipped.
    /// @param wasSplit Per-entry split counter array.
    static void trySplitAgainstOthers(TranslucentBatch& outBatch, size_t i, uint8_t* groups, uint8_t* wasSplit) noexcept
    {
        for (size_t j { 0U }; (j < outBatch.count) && (outBatch.count < kMaxTranslucentSplits); ++j) {
            if ((j == i) || (groups[j] == groups[i])) {
                continue;
            }
            if (!entriesPotentiallyIntersect(outBatch.entries[i], outBatch.entries[j])) {
                continue;
            }
            TranslucentEntry a {};
            TranslucentEntry b {};
            splitEntryInHalf(outBatch.entries[i], a, b);
            const size_t newIdx { outBatch.count };
            outBatch.entries[i]      = a;
            outBatch.entries[newIdx] = b;
            groups[newIdx]           = groups[i];
            wasSplit[i]              = static_cast<uint8_t>(wasSplit[i] + 1U);
            wasSplit[newIdx]         = wasSplit[i];
            ++outBatch.count;
            break;
        }
    }

    /// @brief Split intersecting translucent entries across two bounded symmetric passes.
    /// @param outBatch Translucent batch updated in place.
    static void splitIntersectingEntries(TranslucentBatch& outBatch) noexcept
    {
        uint8_t groups[kMaxTranslucentSplits] {};
        uint8_t wasSplit[kMaxTranslucentSplits] {};
        for (size_t i { 0U }; i < outBatch.count; ++i) {
            groups[i] = static_cast<uint8_t>(i);
        }
        for (uint8_t pass { 0U }; (pass < 2U) && (outBatch.count < kMaxTranslucentSplits); ++pass) {
            const size_t passLimit { outBatch.count };
            for (size_t i { 0U }; (i < passLimit) && (outBatch.count < kMaxTranslucentSplits); ++i) {
                if (wasSplit[i] > pass) {
                    continue;
                }
                trySplitAgainstOthers(outBatch, i, groups, wasSplit);
            }
        }
    }
};

/// @brief Implement `buildSortedTranslucentBatch`.
Status buildSortedTranslucentBatch(
    const TranslucentEntry* input, size_t inputCount, TranslucentBatch& outBatch) noexcept
{
    return TranslucentBatchBuilder::build(input, inputCount, outBatch);
}

/// @brief Implement `sortAndSplitTranslucentBatch`.
Status sortAndSplitTranslucentBatch(TranslucentBatch& batch) noexcept
{
    return TranslucentBatchBuilder::sortAndSplitInPlace(batch);
}

} // namespace temeraire
