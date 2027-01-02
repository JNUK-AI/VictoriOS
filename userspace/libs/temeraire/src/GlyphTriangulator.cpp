#include "temeraire/Glyph2D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Compute twice the signed area of triangle `(a, b, c)`.
/// @param a First vertex.
/// @param b Second vertex.
/// @param c Third vertex.
/// @return Positive for counter-clockwise orientation.
/// @satisfies TEM-003-04
static float signedDoubleArea(const Vec2& a, const Vec2& b, const Vec2& c) noexcept
{
    return ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x));
}

/// @brief Check whether point `p` lies strictly inside or on triangle `(a, b, c)`.
/// @param p Test point.
/// @param a First triangle corner.
/// @param b Second triangle corner.
/// @param c Third triangle corner.
/// @return True when `p` is inside `(a, b, c)`.
/// @satisfies TEM-003-04
static bool pointInTriangle(const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) noexcept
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
/// @satisfies TEM-003-04
static float polygonSignedArea(const Vec2* pts, size_t count) noexcept
{
    float area { 0.0F };
    for (size_t i { 0U }; i < count; ++i) {
        const size_t next { (i + 1U) % count };
        area += (pts[i].x * pts[next].y) - (pts[next].x * pts[i].y);
    }
    return area * 0.5F;
}

/// @brief Check whether vertex `i` forms a valid convex ear containing no other ring vertices.
/// @param pts Active polygon ring vertices.
/// @param remaining Active ring vertex count.
/// @param idx Candidate corner index.
/// @return True when vertex `idx` forms a valid clippable ear.
/// @satisfies TEM-003-04
static bool isValidEar(const Vec2* pts, size_t remaining, size_t idx) noexcept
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
        if ((j != idx) && (j != prevIdx) && (j != nextIdx) && pointInTriangle(pts[j], a, b, c)) {
            return false;
        }
    }
    return true;
}

/// @brief Attempt to clip one ear triangle from `pts` and compact the remaining ring.
/// @param pts Active polygon ring vertices.
/// @param remaining In/out active ring vertex count.
/// @param outTris Destination triangle buffer.
/// @param maxTris Capacity of `outTris`.
/// @param outCount In/out triangle counter.
/// @return `Status::Ok` on success, `Status::OutOfBounds` when full, or `Status::InvalidArgument` without a valid ear.
/// @satisfies TEM-003-04
static Status clipOneEar(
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

/// @brief Ear-clip a simple counter-clockwise polygon into planar triangles.
/// @param pts Polygon vertex array (modified in place as ears are removed).
/// @param count Initial vertex count.
/// @param outTris Destination triangle buffer.
/// @param maxTris Capacity of `outTris`.
/// @param outCount In/out triangle counter.
/// @return `Status::Ok` on success, otherwise `Status::OutOfBounds` or `Status::InvalidArgument`.
/// @satisfies TEM-003-04
static Status earClipRing(
    Vec2* pts, size_t count, PlanarGlyphTriangle* outTris, size_t maxTris, size_t& outCount) noexcept
{
    if (polygonSignedArea(pts, count) < 0.0F) {
        for (size_t i { 0U }; i < (count / 2U); ++i) {
            const Vec2 tmp { pts[i] };
            pts[i]              = pts[count - 1U - i];
            pts[count - 1U - i] = tmp;
        }
    }
    size_t remaining { count };
    for (size_t guard { 0U }; (guard < (kMaxGlyphPoints * kMaxGlyphPoints)) && (remaining >= 3U); ++guard) {
        if (remaining == 3U) {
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
    return Status::Ok;
}

/// @brief Sample a glyph contour into flattened polyline vertices.
/// @param contour Source contour.
/// @param outPts Destination vertex array.
/// @param maxPts Capacity of `outPts`.
/// @return Number of vertices written.
/// @satisfies TEM-003-04
static size_t flattenContourPoints(const GlyphContour& contour, Vec2* outPts, size_t maxPts) noexcept
{
    size_t n { 0U };
    for (size_t i { 0U }; (i < contour.count) && (n < maxPts); ++i) {
        const GlyphControlPoint& pt { contour.points[i] };
        outPts[n] = Vec2 { pt.x, pt.y };
        ++n;
    }
    return n;
}
/// @brief Implement `triangulateGlyphContours`.

Status triangulateGlyphContours(
    const GlyphOutline& outline, PlanarGlyphTriangle* outTris, size_t maxTris, size_t* outCount) noexcept
{
    if ((outTris == nullptr) || (outCount == nullptr) || (validateGlyphOutline(outline) != Status::Ok)) {
        return Status::InvalidArgument;
    }
    *outCount = 0U;
    size_t emitted { 0U };
    for (size_t c { 0U }; c < outline.contourCount; ++c) {
        Vec2 ring[kMaxGlyphPoints] {};
        const size_t n { flattenContourPoints(outline.contours[c], ring, kMaxGlyphPoints) };
        if (n < 3U) {
            continue;
        }
        const Status st { earClipRing(ring, n, outTris, maxTris, emitted) };
        if (st != Status::Ok) {
            return st;
        }
    }
    *outCount = emitted;
    return Status::Ok;
}

} // namespace temeraire
