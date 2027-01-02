#include "temeraire/Picking3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Test whether two translucent entries overlap in depth range and screen bounds.
/// @param a First entry.
/// @param b Second entry.
/// @return True when splitting can improve back-to-front ordering.
/// @satisfies TEM-006-02
static bool entriesPotentiallyIntersect(const TranslucentEntry& a, const TranslucentEntry& b) noexcept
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

/// @brief Compute midpoint between two screen vertices for deterministic triangle subdivision.
/// @param a First triangle vertex.
/// @param b Second triangle vertex.
/// @return Midpoint interpolated `ClipVertex3D`.
/// @satisfies TEM-006-02
static ClipVertex3D midpointAttr(const ClipVertex3D& a, const ClipVertex3D& b) noexcept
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

/// @brief Subdivide one translucent entry along edge `0 -> 1` into two halves.
/// @param src Entry to subdivide.
/// @param outA First half output.
/// @param outB Second half output.
/// @satisfies TEM-006-02
static void splitEntryInHalf(const TranslucentEntry& src, TranslucentEntry& outA, TranslucentEntry& outB) noexcept
{
    const ScreenTriangle3D& t { src.triangle };
    const Vec2 midPt { (t.screenPos[0].x + t.screenPos[1].x) * 0.5F, (t.screenPos[0].y + t.screenPos[1].y) * 0.5F };
    const float midD { (t.ndcDepth[0] + t.ndcDepth[1]) * 0.5F };
    const float midInvW { (t.invW[0] + t.invW[1]) * 0.5F };
    const ClipVertex3D midA { midpointAttr(t.attrs[0], t.attrs[1]) };
    outA                       = src;
    outA.triangle.screenPos[1] = midPt;
    outA.triangle.ndcDepth[1]  = midD;
    outA.triangle.invW[1]      = midInvW;
    outA.triangle.attrs[1]     = midA;
    outA.centreDepthM          = (midA.worldPos.z + t.attrs[0].worldPos.z + t.attrs[2].worldPos.z) / 3.0F;

    outB                       = src;
    outB.triangle.screenPos[0] = midPt;
    outB.triangle.ndcDepth[0]  = midD;
    outB.triangle.invW[0]      = midInvW;
    outB.triangle.attrs[0]     = midA;
    outB.centreDepthM          = (midA.worldPos.z + t.attrs[1].worldPos.z + t.attrs[2].worldPos.z) / 3.0F;
}

/// @brief Split the first overlapping pair of entries inside `outBatch` when space permits.
/// @param outBatch Translucent batch updated in place.
/// @satisfies TEM-006-02
static void trySplitFirstIntersection(TranslucentBatch& outBatch) noexcept
{
    const size_t initialCount { outBatch.count };
    for (size_t i { 0U }; (i < initialCount) && (outBatch.count < kMaxTranslucentSplits); ++i) {
        for (size_t j { i + 1U }; j < initialCount; ++j) {
            if (entriesPotentiallyIntersect(outBatch.entries[i], outBatch.entries[j])) {
                TranslucentEntry a {};
                TranslucentEntry b {};
                splitEntryInHalf(outBatch.entries[i], a, b);
                outBatch.entries[i]              = a;
                outBatch.entries[outBatch.count] = b;
                ++outBatch.count;
                return;
            }
        }
    }
}
/// @brief Implement `buildSortedTranslucentBatch`.

Status buildSortedTranslucentBatch(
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
    trySplitFirstIntersection(outBatch);
    for (size_t i { 1U }; i < outBatch.count; ++i) {
        const TranslucentEntry key { outBatch.entries[i] };
        size_t j { i };
        while ((j > 0U) && (outBatch.entries[j - 1U].centreDepthM < key.centreDepthM)) {
            outBatch.entries[j] = outBatch.entries[j - 1U];
            --j;
        }
        outBatch.entries[j] = key;
    }
    outBatch.drawCount = outBatch.count;
    return st;
}

} // namespace temeraire
