#include "temeraire/Glyph2D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum flattened vertices held in a merged hole-bridged glyph ring.
/// @satisfies TEM-003-04
inline constexpr size_t kMaxMergedGlyphVerts { 256U };

/// @brief Curve flattening, hole-bridging, and ear-clipping triangulator for vector glyphs.
/// @satisfies TEM-003-04
class GlyphEarClipper final {
public:
    /// @brief Tessellate validated glyph contours (including holes and quadratic curves).
    /// @param outline Validated source glyph outline.
    /// @param outTris Destination triangle buffer.
    /// @param maxTris Capacity of `outTris`.
    /// @param outCount Output emitted triangle count.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status triangulate(
        const GlyphOutline& outline, PlanarGlyphTriangle* outTris, size_t maxTris, size_t* outCount) noexcept
    {
        RingSet set {};
        for (size_t c { 0U }; c < outline.contourCount; ++c) {
            const size_t n { flattenContour(outline.contours[c], set.rings[set.validCount], kMaxMergedGlyphVerts) };
            if (n >= 3U) {
                set.counts[set.validCount] = n;
                ++set.validCount;
            }
        }
        if (set.validCount == 0U) {
            *outCount = 0U;
            return Status::Ok;
        }
        return triangulateClassifiedRings(set, outTris, maxTris, outCount);
    }

private:
    /// @brief Compute twice the signed area of triangle `(a, b, c)`.
    /// @param a First vertex.
    /// @param b Second vertex.
    /// @param c Third vertex.
    /// @return Positive for counter-clockwise orientation.
    [[nodiscard]] static float signedDoubleArea(const Vec2& a, const Vec2& b, const Vec2& c) noexcept
    {
        return ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x));
    }

    /// @brief Return squared Euclidean distance between two vertices.
    /// @param a First vertex.
    /// @param b Second vertex.
    /// @return Squared distance.
    [[nodiscard]] static float distSq(const Vec2& a, const Vec2& b) noexcept
    {
        const float dx { a.x - b.x };
        const float dy { a.y - b.y };
        return (dx * dx) + (dy * dy);
    }

    /// @brief Check whether `p` lies strictly inside or on triangle `(a, b, c)`.
    /// @param p Test point.
    /// @param a First triangle corner.
    /// @param b Second triangle corner.
    /// @param c Third triangle corner.
    /// @return True when `p` lies in `(a, b, c)`.
    [[nodiscard]] static bool pointInTriangle(const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) noexcept
    {
        const float d1 { signedDoubleArea(a, b, p) };
        const float d2 { signedDoubleArea(b, c, p) };
        const float d3 { signedDoubleArea(c, a, p) };
        return (d1 >= -1.0e-5F) && (d2 >= -1.0e-5F) && (d3 >= -1.0e-5F);
    }

    /// @brief Compute signed area of a closed polygon vertex ring.
    /// @param pts Vertex array.
    /// @param count Vertex count.
    /// @return Signed area (positive for counter-clockwise).
    [[nodiscard]] static float polygonSignedArea(const Vec2* pts, size_t count) noexcept
    {
        float area { 0.0F };
        for (size_t i { 0U }; i < count; ++i) {
            const size_t next { (i + 1U) % count };
            area += (pts[i].x * pts[next].y) - (pts[next].x * pts[i].y);
        }
        return area * 0.5F;
    }

    /// @brief Reverse a vertex ring in place.
    /// @param pts Ring vertices.
    /// @param count Vertex count.
    static void reverseRing(Vec2* pts, size_t count) noexcept
    {
        for (size_t i { 0U }; i < (count / 2U); ++i) {
            const Vec2 tmp { pts[i] };
            pts[i]              = pts[count - 1U - i];
            pts[count - 1U - i] = tmp;
        }
    }

    /// @brief Append a distinct vertex to `outPts` when separated from the previous vertex.
    /// @param pt Candidate vertex.
    /// @param outPts Destination buffer.
    /// @param maxPts Capacity of `outPts`.
    /// @param count In/out emitted count.
    static void pushUniqueVertex(const Vec2& pt, Vec2* outPts, size_t maxPts, size_t& count) noexcept
    {
        if (count >= maxPts) {
            return;
        }
        if ((count > 0U) && (distSq(outPts[count - 1U], pt) <= 1.0e-8F)) {
            return;
        }
        outPts[count] = pt;
        ++count;
    }

    /// @brief Subdivide a quadratic Bezier segment into `[4, 16]` linear edges.
    /// @param p0 Segment start point.
    /// @param ctrl Control point.
    /// @param end Segment end point.
    /// @param outPts Destination vertex array.
    /// @param outCount In/out count bounded by `kMaxMergedGlyphVerts`.
    static void flattenQuadratic(
        const Vec2& p0, const Vec2& ctrl, const Vec2& end, Vec2* outPts, size_t& outCount) noexcept
    {
        const float devX { p0.x - (2.0F * ctrl.x) + end.x };
        const float devY { p0.y - (2.0F * ctrl.y) + end.y };
        const float dev { __builtin_sqrtf((devX * devX) + (devY * devY)) };
        const uint32_t est { static_cast<uint32_t>(__builtin_sqrtf(dev * 4.0F) + 0.999F) };
        const uint32_t segs { (est < 4U) ? 4U : ((est > 16U) ? 16U : est) };
        for (uint32_t s { 1U }; s <= segs; ++s) {
            const float t { static_cast<float>(s) / static_cast<float>(segs) };
            const float u { 1.0F - t };
            const Vec2 sample {
                (u * u * p0.x) + (2.0F * u * t * ctrl.x) + (t * t * end.x),
                (u * u * p0.y) + (2.0F * u * t * ctrl.y) + (t * t * end.y),
            };
            pushUniqueVertex(sample, outPts, kMaxMergedGlyphVerts, outCount);
        }
    }

    /// @brief Flatten straight and quadratic segments of one glyph contour.
    /// @param contour Source contour.
    /// @param outPts Destination vertex array.
    /// @param maxPts Capacity of `outPts`.
    /// @return Number of flattened ring vertices.
    [[nodiscard]] static size_t flattenContour(const GlyphContour& contour, Vec2* outPts, size_t maxPts) noexcept
    {
        size_t n { 0U };
        if (contour.count == 0U) {
            return 0U;
        }
        pushUniqueVertex(Vec2 { contour.points[0].x, contour.points[0].y }, outPts, maxPts, n);
        for (size_t i { 1U }; (i < contour.count) && (n < maxPts); ++i) {
            const GlyphControlPoint& pt { contour.points[i] };
            const Vec2 ctrl { pt.x, pt.y };
            if (pt.endX < 0.0F) {
                pushUniqueVertex(ctrl, outPts, maxPts, n);
            } else {
                const Vec2 prev { (n > 0U) ? outPts[n - 1U] : ctrl };
                flattenQuadratic(prev, ctrl, Vec2 { pt.endX, pt.endY }, outPts, n);
            }
        }
        while ((n > 1U) && (distSq(outPts[0], outPts[n - 1U]) <= 1.0e-8F)) {
            --n;
        }
        return n;
    }

    /// @brief Test whether `pt` lies inside polygon `poly` using an even-odd horizontal ray.
    /// @param pt Test point.
    /// @param poly Closed polygon vertices.
    /// @param count Polygon vertex count.
    /// @return True when `pt` is strictly inside `poly`.
    [[nodiscard]] static bool pointInPolygon(const Vec2& pt, const Vec2* poly, size_t count) noexcept
    {
        bool inside { false };
        for (size_t i { 0U }; i < count; ++i) {
            const Vec2& a { poly[i] };
            const Vec2& b { poly[(i + 1U) % count] };
            const bool straddles { ((a.y > pt.y) != (b.y > pt.y)) };
            if (!straddles) {
                continue;
            }
            const float hitX { a.x + (((pt.y - a.y) * (b.x - a.x)) / (b.y - a.y)) };
            if (pt.x < hitX) {
                inside = !inside;
            }
        }
        return inside;
    }

    /// @brief Return index of the rightmost vertex in a ring (highest `x`, tie-breaking by `y`).
    /// @param pts Ring vertices.
    /// @param count Vertex count.
    /// @return Index of rightmost vertex.
    [[nodiscard]] static size_t rightmostVertex(const Vec2* pts, size_t count) noexcept
    {
        size_t best { 0U };
        for (size_t i { 1U }; i < count; ++i) {
            if ((pts[i].x > pts[best].x) || ((pts[i].x >= pts[best].x) && (pts[i].y > pts[best].y))) {
                best = i;
            }
        }
        return best;
    }

    /// @brief Grouped flattened contour ring buffers and active count.
    /// @satisfies TEM-003-04
    struct RingSet final {
        /// @brief Flattened vertex arrays per contour.
        Vec2 rings[kMaxGlyphContours][kMaxMergedGlyphVerts] {};
        /// @brief Active vertex count per contour.
        size_t counts[kMaxGlyphContours] {};
        /// @brief Number of valid contours stored in `rings`.
        size_t validCount { 0U };
    };

    /// @brief Compute nearest rightward horizontal ray intersection against outer ring edges.
    /// @param outer Active outer ring vertices.
    /// @param outerCount Active outer ring length.
    /// @param mPt Rightmost vertex of the clockwise hole.
    /// @param outBestX Output closest intersection X coordinate.
    /// @return Candidate outer endpoint index on the intersected edge.
    [[nodiscard]] static size_t findNearestRayHit(
        const Vec2* outer, size_t outerCount, const Vec2& mPt, float& outBestX) noexcept
    {
        float bestX { 1.0e9F };
        size_t pIdx { 0U };
        for (size_t i { 0U }; i < outerCount; ++i) {
            const Vec2& a { outer[i] };
            const Vec2& b { outer[(i + 1U) % outerCount] };
            const bool straddles { (a.y <= mPt.y) != (b.y <= mPt.y) };
            const bool onEdge { (__builtin_fabsf(a.y - mPt.y) <= 1.0e-6F)
                || (__builtin_fabsf(b.y - mPt.y) <= 1.0e-6F) };
            if ((!straddles && !onEdge) || (__builtin_fabsf(b.y - a.y) <= 1.0e-6F)) {
                continue;
            }
            const float hitX { a.x + (((mPt.y - a.y) * (b.x - a.x)) / (b.y - a.y)) };
            if ((hitX >= mPt.x) && (hitX < bestX)) {
                bestX = hitX;
                pIdx  = (a.x >= b.x) ? i : ((i + 1U) % outerCount);
            }
        }
        outBestX = bestX;
        return pIdx;
    }

    /// @brief Find a mutually visible outer vertex index for hole vertex `mPt` via Eberly's ray test.
    /// @param outer Active outer ring vertices.
    /// @param outerCount Active outer ring length.
    /// @param mPt Rightmost vertex of the clockwise hole.
    /// @return Mutually visible vertex index in `outer`.
    [[nodiscard]] static size_t findBridgeTarget(const Vec2* outer, size_t outerCount, const Vec2& mPt) noexcept
    {
        float bestX { 1.0e9F };
        size_t pIdx { findNearestRayHit(outer, outerCount, mPt, bestX) };
        const Vec2 iPt { bestX, mPt.y };
        float bestDist { distSq(mPt, outer[pIdx]) };
        for (size_t i { 0U }; i < outerCount; ++i) {
            const Vec2& v { outer[i] };
            if ((v.x < mPt.x) || (v.x > bestX)) {
                continue;
            }
            const bool inside { pointInTriangle(v, mPt, iPt, outer[pIdx])
                || pointInTriangle(v, mPt, outer[pIdx], iPt) };
            if (inside && (distSq(mPt, v) < bestDist)) {
                bestDist = distSq(mPt, v);
                pIdx     = i;
            }
        }
        return pIdx;
    }

    /// @brief Splice one clockwise hole ring into `outer` along the bridge `(pIdx, mIdx)`.
    /// @param outer Active outer ring buffer.
    /// @param outerCount In/out outer vertex count.
    /// @param hole Clockwise hole ring.
    /// @param holeCount Hole vertex count.
    /// @return `Status::Ok` on success, or `Status::OutOfBounds` when merged ring overflows.
    [[nodiscard]] static Status spliceHoleIntoOuter(
        Vec2* outer, size_t& outerCount, const Vec2* hole, size_t holeCount) noexcept
    {
        if ((outerCount + holeCount + 2U) > kMaxMergedGlyphVerts) {
            return Status::OutOfBounds;
        }
        const size_t mIdx { rightmostVertex(hole, holeCount) };
        const size_t pIdx { findBridgeTarget(outer, outerCount, hole[mIdx]) };
        Vec2 merged[kMaxMergedGlyphVerts] {};
        size_t w { 0U };
        for (size_t i { 0U }; i <= pIdx; ++i) {
            merged[w] = outer[i];
            ++w;
        }
        for (size_t k { 0U }; k <= holeCount; ++k) {
            merged[w] = hole[(mIdx + k) % holeCount];
            ++w;
        }
        for (size_t i { pIdx }; i < outerCount; ++i) {
            merged[w] = outer[i];
            ++w;
        }
        for (size_t i { 0U }; i < w; ++i) {
            outer[i] = merged[i];
        }
        outerCount = w;
        return Status::Ok;
    }

    /// @brief Check whether vertex `idx` forms a valid convex ear ignoring coinciding bridge vertices.
    /// @param pts Active polygon ring vertices.
    /// @param remaining Active ring vertex count.
    /// @param idx Candidate corner index.
    /// @return True when `idx` forms a valid clippable ear.
    [[nodiscard]] static bool isValidEar(const Vec2* pts, size_t remaining, size_t idx) noexcept
    {
        const size_t prevIdx { (idx + remaining - 1U) % remaining };
        const size_t nextIdx { (idx + 1U) % remaining };
        const Vec2& a { pts[prevIdx] };
        const Vec2& b { pts[idx] };
        const Vec2& c { pts[nextIdx] };
        if (signedDoubleArea(a, b, c) <= 1.0e-5F) {
            return false;
        }
        for (size_t j { 0U }; j < remaining; ++j) {
            if ((j == idx) || (j == prevIdx) || (j == nextIdx)) {
                continue;
            }
            const bool coincides { (distSq(pts[j], a) <= 1.0e-8F) || (distSq(pts[j], b) <= 1.0e-8F)
                || (distSq(pts[j], c) <= 1.0e-8F) };
            if ((!coincides) && pointInTriangle(pts[j], a, b, c)) {
                return false;
            }
        }
        return true;
    }

    /// @brief Clip one ear triangle from `pts` and compact remaining vertices.
    /// @param pts Active ring buffer.
    /// @param remaining In/out vertex count.
    /// @param outTris Destination triangle buffer.
    /// @param maxTris Capacity of `outTris`.
    /// @param outCount In/out emitted count.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status clipOneEar(
        Vec2* pts, size_t& remaining, PlanarGlyphTriangle* outTris, size_t maxTris, size_t& outCount) noexcept
    {
        for (size_t i { 0U }; i < remaining; ++i) {
            if (!isValidEar(pts, remaining, i)) {
                continue;
            }
            if (outCount >= maxTris) {
                return Status::OutOfBounds;
            }
            const size_t prevIdx { (i + remaining - 1U) % remaining };
            const size_t nextIdx { (i + 1U) % remaining };
            outTris[outCount] = PlanarGlyphTriangle { pts[prevIdx], pts[i], pts[nextIdx] };
            ++outCount;
            for (size_t k { i }; (k + 1U) < remaining; ++k) {
                pts[k] = pts[k + 1U];
            }
            --remaining;
            return Status::Ok;
        }
        return Status::InvalidArgument;
    }

    /// @brief Ear-clip a simple (possibly hole-bridged) counter-clockwise polygon ring.
    /// @param pts Ring vertex buffer (mutated in place).
    /// @param count Initial vertex count.
    /// @param outTris Destination triangle buffer.
    /// @param maxTris Capacity of `outTris`.
    /// @param outCount In/out emitted count.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status earClipRing(
        Vec2* pts, size_t count, PlanarGlyphTriangle* outTris, size_t maxTris, size_t& outCount) noexcept
    {
        size_t remaining { count };
        const size_t maxSteps { kMaxMergedGlyphVerts * 2U };
        for (size_t guard { 0U }; (guard < maxSteps) && (remaining >= 3U); ++guard) {
            if (remaining == 3U) {
                if (signedDoubleArea(pts[0], pts[1], pts[2]) <= 1.0e-5F) {
                    return Status::Ok;
                }
                if (outCount >= maxTris) {
                    return Status::OutOfBounds;
                }
                outTris[outCount] = PlanarGlyphTriangle { pts[0], pts[1], pts[2] };
                ++outCount;
                return Status::Ok;
            }
            const Status st { clipOneEar(pts, remaining, outTris, maxTris, outCount) };
            if (st != Status::Ok) {
                return st;
            }
        }
        return (remaining < 3U) ? Status::Ok : Status::InvalidArgument;
    }

    /// @brief Classify contours into interior holes (sorted right-to-left) and disjoint outer rings.
    /// @param set Flattened contour ring set.
    /// @param holeIdx Output hole indices sorted by descending rightmost X.
    /// @param holeCount Output hole count.
    /// @param extraOuterIdx Output disjoint outer ring indices.
    /// @param extraCount Output disjoint outer ring count.
    static void classifyAndSortHoles(
        RingSet& set, size_t* holeIdx, size_t& holeCount, size_t* extraOuterIdx, size_t& extraCount) noexcept
    {
        if (polygonSignedArea(set.rings[0], set.counts[0]) < 0.0F) {
            reverseRing(set.rings[0], set.counts[0]);
        }
        holeCount  = 0U;
        extraCount = 0U;
        for (size_t c { 1U }; c < set.validCount; ++c) {
            const bool isHole { pointInPolygon(set.rings[c][0], set.rings[0], set.counts[0]) };
            const float area { polygonSignedArea(set.rings[c], set.counts[c]) };
            if (isHole) {
                if (area > 0.0F) {
                    reverseRing(set.rings[c], set.counts[c]);
                }
                holeIdx[holeCount] = c;
                ++holeCount;
            } else {
                if (area < 0.0F) {
                    reverseRing(set.rings[c], set.counts[c]);
                }
                extraOuterIdx[extraCount] = c;
                ++extraCount;
            }
        }
        for (size_t i { 1U }; i < holeCount; ++i) {
            const size_t key { holeIdx[i] };
            const float keyX { set.rings[key][rightmostVertex(set.rings[key], set.counts[key])].x };
            size_t j { i };
            while ((j > 0U)
                && (set.rings[holeIdx[j - 1U]][rightmostVertex(set.rings[holeIdx[j - 1U]], set.counts[holeIdx[j - 1U]])]
                        .x
                    < keyX)) {
                holeIdx[j] = holeIdx[j - 1U];
                --j;
            }
            holeIdx[j] = key;
        }
    }

    /// @brief Merge interior holes right-to-left into `set.rings[0]` and triangulate disjoint outer rings.
    /// @param set Flattened contour ring set.
    /// @param outTris Destination triangle buffer.
    /// @param maxTris Capacity of `outTris`.
    /// @param outCount Output emitted triangle count.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status triangulateClassifiedRings(
        RingSet& set, PlanarGlyphTriangle* outTris, size_t maxTris, size_t* outCount) noexcept
    {
        size_t holeIdx[kMaxGlyphContours] {};
        size_t holeCount { 0U };
        size_t extraOuterIdx[kMaxGlyphContours] {};
        size_t extraCount { 0U };
        classifyAndSortHoles(set, holeIdx, holeCount, extraOuterIdx, extraCount);
        for (size_t i { 0U }; i < holeCount; ++i) {
            const Status sp { spliceHoleIntoOuter(
                set.rings[0], set.counts[0], set.rings[holeIdx[i]], set.counts[holeIdx[i]]) };
            if (sp != Status::Ok) {
                return sp;
            }
        }
        size_t emitted { 0U };
        Status st { earClipRing(set.rings[0], set.counts[0], outTris, maxTris, emitted) };
        for (size_t i { 0U }; (i < extraCount) && (st == Status::Ok); ++i) {
            st = earClipRing(set.rings[extraOuterIdx[i]], set.counts[extraOuterIdx[i]], outTris, maxTris, emitted);
        }
        if (st == Status::Ok) {
            *outCount = emitted;
        }
        return st;
    }
};

/// @brief Implement `triangulateGlyphContours`.

Status triangulateGlyphContours(
    const GlyphOutline& outline, PlanarGlyphTriangle* outTris, size_t maxTris, size_t* outCount) noexcept
{
    if ((outTris == nullptr) || (outCount == nullptr) || (validateGlyphOutline(outline) != Status::Ok)) {
        return Status::InvalidArgument;
    }
    *outCount = 0U;
    return GlyphEarClipper::triangulate(outline, outTris, maxTris, outCount);
}

} // namespace temeraire
