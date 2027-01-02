#include "temeraire/Glyph2D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum flattened vertices held in a merged hole-bridged glyph ring.
/// @satisfies TEM-003-04
inline constexpr size_t kMaxMergedGlyphVerts { 256U };

/// @brief Distinct ASCII vector glyph outline builder.
/// @satisfies TEM-003-04
class BuiltinGlyphFactory final {
public:
    /// @brief Construct a deterministic vector outline for printable ASCII character `ch`.
    /// @param ch ASCII character code.
    /// @return Validated `GlyphOutline` with cap height `100` units.
    [[nodiscard]] static GlyphOutline make(char ch) noexcept
    {
        GlyphOutline out {};
        return tryMakePunctOrHoleGlyph(ch, out) ? out : makeLetterOrFallbackGlyph(ch);
    }

private:
    /// @brief Populate space, punctuation, and holed glyph outlines when `ch` matches.
    /// @param ch ASCII character code.
    /// @param out Destination outline populated on match.
    /// @return True when `ch` matched a special or holed glyph.
    [[nodiscard]] static bool tryMakePunctOrHoleGlyph(char ch, GlyphOutline& out) noexcept
    {
        if (ch == ' ') {
            out.advanceWidth = 34.0F;
            return true;
        }
        if ((ch == 'O') || (ch == '0') || (ch == 'D')) {
            out = makeBoxWithHole(4.0F, 62.0F, 20.0F, 46.0F);
            return true;
        }
        if ((ch == 'B') || (ch == '8')) {
            out = makeDoubleHoleGlyph();
            return true;
        }
        if (ch == '%') {
            out = makePercentGlyph();
            return true;
        }
        if ((ch == '-') || (ch == '_')) {
            const float y0 { (ch == '_') ? 0.0F : 42.0F };
            out = makeSingleBox(8.0F, y0, 56.0F, y0 + 14.0F, 64.0F);
            return true;
        }
        if (ch == '.') {
            out = makeSingleBox(22.0F, 0.0F, 38.0F, 16.0F, 44.0F);
            return true;
        }
        return false;
    }

    /// @brief Build named capital-letter outlines or a character-keyed notched fallback.
    /// @param ch ASCII character code.
    /// @return Validated `GlyphOutline`.
    [[nodiscard]] static GlyphOutline makeLetterOrFallbackGlyph(char ch) noexcept
    {
        switch (ch) {
        case 'I':
            return makeSingleBox(24.0F, 0.0F, 40.0F, 100.0F, 48.0F);
        case 'L':
            return makeLShape();
        case 'T':
            return makeTShape();
        case 'E':
            return makeEShape(true);
        case 'F':
            return makeEShape(false);
        case 'H':
            return makeHShape();
        case 'A':
            return makeAShape();
        default:
            return makeDistinctFallback(ch);
        }
    }

    /// @brief Append a four-point straight rectangle contour.
    /// @param x0 Left X coordinate.
    /// @param y0 Bottom Y coordinate.
    /// @param x1 Right X coordinate.
    /// @param y1 Top Y coordinate.
    /// @return Four-corner `GlyphContour`.
    [[nodiscard]] static GlyphContour rectContour(float x0, float y0, float x1, float y1) noexcept
    {
        return GlyphContour { 4U,
            { { x0, y0, -1.0F, 0.0F }, { x1, y0, -1.0F, 0.0F }, { x1, y1, -1.0F, 0.0F }, { x0, y1, -1.0F, 0.0F } } };
    }

    /// @brief Build a single-box glyph outline.
    /// @param x0 Left X.
    /// @param y0 Bottom Y.
    /// @param x1 Right X.
    /// @param y1 Top Y.
    /// @param adv Advance width.
    /// @return Built glyph outline.
    [[nodiscard]] static GlyphOutline makeSingleBox(float x0, float y0, float x1, float y1, float adv) noexcept
    {
        return GlyphOutline { adv, 1U, { rectContour(x0, y0, x1, y1) } };
    }

    /// @brief Build an outer box contour enclosing one inner rectangular hole.
    /// @param ox0 Outer left X.
    /// @param ox1 Outer right X.
    /// @param hx0 Hole left X.
    /// @param hx1 Hole right X.
    /// @return Two-contour glyph outline (`O`/`0`/`D`).
    [[nodiscard]] static GlyphOutline makeBoxWithHole(float ox0, float ox1, float hx0, float hx1) noexcept
    {
        return GlyphOutline { 68.0F, 2U, { rectContour(ox0, 0.0F, ox1, 100.0F), rectContour(hx0, 20.0F, hx1, 80.0F) } };
    }

    /// @brief Build a two-hole glyph outline (`B`/`8`).
    /// @return Three-contour glyph outline.
    [[nodiscard]] static GlyphOutline makeDoubleHoleGlyph() noexcept
    {
        return GlyphOutline { 68.0F, 3U,
            { rectContour(6.0F, 0.0F, 60.0F, 100.0F), rectContour(20.0F, 14.0F, 46.0F, 42.0F),
                rectContour(20.0F, 58.0F, 46.0F, 86.0F) } };
    }

    /// @brief Build a multi-island two-hole glyph outline (`%`).
    /// @return Four-contour glyph outline with two outer bowls each containing a hole.
    [[nodiscard]] static GlyphOutline makePercentGlyph() noexcept
    {
        return GlyphOutline { 84.0F, 4U,
            { rectContour(4.0F, 56.0F, 36.0F, 96.0F), rectContour(12.0F, 66.0F, 28.0F, 86.0F),
                rectContour(44.0F, 4.0F, 76.0F, 44.0F), rectContour(52.0F, 14.0F, 68.0F, 34.0F) } };
    }

    /// @brief Build capital `L` glyph outline.
    /// @return Built outline.
    [[nodiscard]] static GlyphOutline makeLShape() noexcept
    {
        return GlyphOutline {
            60.0F, 1U,
            { GlyphContour { 6U,
                { { 8.0F, 0.0F, -1.0F, 0.0F }, { 54.0F, 0.0F, -1.0F, 0.0F }, { 54.0F, 18.0F, -1.0F, 0.0F },
                    { 24.0F, 18.0F, -1.0F, 0.0F }, { 24.0F, 100.0F, -1.0F, 0.0F }, { 8.0F, 100.0F, -1.0F, 0.0F } } } }
        };
    }

    /// @brief Build capital `T` glyph outline.
    /// @return Built outline.
    [[nodiscard]] static GlyphOutline makeTShape() noexcept
    {
        return GlyphOutline { 68.0F, 1U,
            { GlyphContour { 8U,
                { { 24.0F, 0.0F, -1.0F, 0.0F }, { 42.0F, 0.0F, -1.0F, 0.0F }, { 42.0F, 82.0F, -1.0F, 0.0F },
                    { 62.0F, 82.0F, -1.0F, 0.0F }, { 62.0F, 100.0F, -1.0F, 0.0F }, { 4.0F, 100.0F, -1.0F, 0.0F },
                    { 4.0F, 82.0F, -1.0F, 0.0F }, { 24.0F, 82.0F, -1.0F, 0.0F } } } } };
    }

    /// @brief Build capital `E` or `F` glyph outline.
    /// @param bottomBar True for `E`, false for `F`.
    /// @return Built outline.
    [[nodiscard]] static GlyphOutline makeEShape(bool bottomBar) noexcept
    {
        if (bottomBar) {
            return GlyphOutline { 62.0F, 1U,
                { GlyphContour { 12U,
                    { { 8.0F, 0.0F, -1.0F, 0.0F }, { 56.0F, 0.0F, -1.0F, 0.0F }, { 56.0F, 16.0F, -1.0F, 0.0F },
                        { 24.0F, 16.0F, -1.0F, 0.0F }, { 24.0F, 42.0F, -1.0F, 0.0F }, { 48.0F, 42.0F, -1.0F, 0.0F },
                        { 48.0F, 58.0F, -1.0F, 0.0F }, { 24.0F, 58.0F, -1.0F, 0.0F }, { 24.0F, 84.0F, -1.0F, 0.0F },
                        { 56.0F, 84.0F, -1.0F, 0.0F }, { 56.0F, 100.0F, -1.0F, 0.0F },
                        { 8.0F, 100.0F, -1.0F, 0.0F } } } } };
        }
        return GlyphOutline { 62.0F, 1U,
            { GlyphContour { 10U,
                { { 8.0F, 0.0F, -1.0F, 0.0F }, { 24.0F, 0.0F, -1.0F, 0.0F }, { 24.0F, 42.0F, -1.0F, 0.0F },
                    { 48.0F, 42.0F, -1.0F, 0.0F }, { 48.0F, 58.0F, -1.0F, 0.0F }, { 24.0F, 58.0F, -1.0F, 0.0F },
                    { 24.0F, 84.0F, -1.0F, 0.0F }, { 56.0F, 84.0F, -1.0F, 0.0F }, { 56.0F, 100.0F, -1.0F, 0.0F },
                    { 8.0F, 100.0F, -1.0F, 0.0F } } } } };
    }

    /// @brief Build capital `H` glyph outline.
    /// @return Built outline.
    [[nodiscard]] static GlyphOutline makeHShape() noexcept
    {
        return GlyphOutline {
            68.0F, 1U,
            { GlyphContour { 12U,
                { { 6.0F, 0.0F, -1.0F, 0.0F }, { 22.0F, 0.0F, -1.0F, 0.0F }, { 22.0F, 42.0F, -1.0F, 0.0F },
                    { 46.0F, 42.0F, -1.0F, 0.0F }, { 46.0F, 0.0F, -1.0F, 0.0F }, { 62.0F, 0.0F, -1.0F, 0.0F },
                    { 62.0F, 100.0F, -1.0F, 0.0F }, { 46.0F, 100.0F, -1.0F, 0.0F }, { 46.0F, 58.0F, -1.0F, 0.0F },
                    { 22.0F, 58.0F, -1.0F, 0.0F }, { 22.0F, 100.0F, -1.0F, 0.0F }, { 6.0F, 100.0F, -1.0F, 0.0F } } } }
        };
    }

    /// @brief Build capital `A` glyph outline with triangular counter hole.
    /// @return Two-contour outline.
    [[nodiscard]] static GlyphOutline makeAShape() noexcept
    {
        return GlyphOutline {
            68.0F, 2U,
            { GlyphContour {
                  3U, { { 4.0F, 0.0F, -1.0F, 0.0F }, { 64.0F, 0.0F, -1.0F, 0.0F }, { 34.0F, 100.0F, -1.0F, 0.0F } } },
                GlyphContour { 3U,
                    { { 24.0F, 32.0F, -1.0F, 0.0F }, { 34.0F, 68.0F, -1.0F, 0.0F }, { 44.0F, 32.0F, -1.0F, 0.0F } } } }
        };
    }

    /// @brief Build a deterministic character-keyed notched outline for unenumerated ASCII codes.
    /// @param ch Character code.
    /// @return Unique outline keyed to `ch`.
    [[nodiscard]] static GlyphOutline makeDistinctFallback(char ch) noexcept
    {
        const uint32_t code { static_cast<uint32_t>(static_cast<unsigned char>(ch)) };
        const float topW { 44.0F + static_cast<float>((code & 7U) * 2U) };
        const float notchY { 24.0F + static_cast<float>(((code >> 3U) & 7U) * 8U) };
        const float notchX { 18.0F + static_cast<float>((code & 3U) * 4U) };
        return GlyphOutline { 68.0F, 1U,
            { GlyphContour { 6U,
                { { 6.0F, 0.0F, -1.0F, 0.0F }, { 56.0F, 0.0F, -1.0F, 0.0F }, { 56.0F, notchY, -1.0F, 0.0F },
                    { notchX, notchY + 8.0F, -1.0F, 0.0F }, { topW, 100.0F, -1.0F, 0.0F },
                    { 6.0F, 100.0F, -1.0F, 0.0F } } } } };
    }
};

/// @brief Multi-island curve flattening, hole-bridging, and ear-clipping glyph triangulator.
/// @satisfies TEM-003-04
class GlyphEarClipper final {
public:
    /// @brief Tessellate validated glyph contours (including multi-island holes and index-`0` curves).
    /// @param outline Validated source glyph outline.
    /// @param outTris Destination triangle buffer.
    /// @param maxTris Capacity of `outTris`.
    /// @param outCount Output emitted triangle count.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status triangulate(
        const GlyphOutline& outline, PlanarGlyphTriangle* outTris, size_t maxTris, size_t* outCount) noexcept
    {
        RingSet set {};
        for (size_t c { 0U }; (c < outline.contourCount) && (set.validCount < kMaxGlyphContours); ++c) {
            const size_t n { flattenContour(outline.contours[c], set.rings[set.validCount], kMaxMergedGlyphVerts) };
            if (n >= 3U) {
                set.counts[set.validCount]   = n;
                set.absAreas[set.validCount] = __builtin_fabsf(polygonSignedArea(set.rings[set.validCount], n));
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
    /// @brief Flattened contour rings, cached areas, and nesting classification.
    /// @satisfies TEM-003-04
    struct RingSet final {
        /// @brief Flattened vertex arrays per contour.
        Vec2 rings[kMaxGlyphContours][kMaxMergedGlyphVerts] {};
        /// @brief Active vertex count per contour.
        size_t counts[kMaxGlyphContours] {};
        /// @brief Absolute polygon area per contour.
        float absAreas[kMaxGlyphContours] {};
        /// @brief Jordan nesting depth per contour (even = outer island, odd = hole).
        size_t depths[kMaxGlyphContours] {};
        /// @brief Immediate smallest-area containing ring index or `kMaxGlyphContours`.
        size_t parents[kMaxGlyphContours] {};
        /// @brief Number of valid contours stored in `rings`.
        size_t validCount { 0U };
    };

    /// @brief Compute twice signed area of `(a, b, c)`. @param a First. @param b Second. @param c Third. @return Double
    /// area.
    [[nodiscard]] static float signedDoubleArea(const Vec2& a, const Vec2& b, const Vec2& c) noexcept
    {
        return ((b.x - a.x) * (c.y - a.y)) - ((b.y - a.y) * (c.x - a.x));
    }

    /// @brief Squared Euclidean distance. @param a First. @param b Second. @return Squared distance.
    [[nodiscard]] static float distSq(const Vec2& a, const Vec2& b) noexcept
    {
        const float dx { a.x - b.x };
        const float dy { a.y - b.y };
        return (dx * dx) + (dy * dy);
    }

    /// @brief Test point in triangle. @param p Point. @param a Corner A. @param b Corner B. @param c Corner C. @return
    /// True inside.
    [[nodiscard]] static bool pointInTriangle(const Vec2& p, const Vec2& a, const Vec2& b, const Vec2& c) noexcept
    {
        return (signedDoubleArea(a, b, p) >= -1.0e-5F) && (signedDoubleArea(b, c, p) >= -1.0e-5F)
            && (signedDoubleArea(c, a, p) >= -1.0e-5F);
    }

    /// @brief Signed area of a closed ring. @param pts Ring. @param count Length. @return Signed area.
    [[nodiscard]] static float polygonSignedArea(const Vec2* pts, size_t count) noexcept
    {
        float area { 0.0F };
        for (size_t i { 0U }; i < count; ++i) {
            const size_t next { (i + 1U) % count };
            area += (pts[i].x * pts[next].y) - (pts[next].x * pts[i].y);
        }
        return area * 0.5F;
    }

    /// @brief Reverse a vertex ring in place. @param pts Ring. @param count Length.
    static void reverseRing(Vec2* pts, size_t count) noexcept
    {
        for (size_t i { 0U }; i < (count / 2U); ++i) {
            const Vec2 tmp { pts[i] };
            pts[i]              = pts[count - 1U - i];
            pts[count - 1U - i] = tmp;
        }
    }

    /// @brief Append distinct vertex. @param pt Vertex. @param outPts Buffer. @param maxPts Cap. @param count In/out
    /// count.
    static void pushUniqueVertex(const Vec2& pt, Vec2* outPts, size_t maxPts, size_t& count) noexcept
    {
        if ((count >= maxPts) || ((count > 0U) && (distSq(outPts[count - 1U], pt) <= 1.0e-8F))) {
            return;
        }
        outPts[count] = pt;
        ++count;
    }

    /// @brief Flatten quadratic Bezier. @param p0 Start. @param ctrl Control. @param end End. @param outPts Out. @param
    /// outCount Count.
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
            pushUniqueVertex(Vec2 { (u * u * p0.x) + (2.0F * u * t * ctrl.x) + (t * t * end.x),
                                 (u * u * p0.y) + (2.0F * u * t * ctrl.y) + (t * t * end.y) },
                outPts, kMaxMergedGlyphVerts, outCount);
        }
    }

    /// @brief Flatten straight and quadratic segments of one glyph contour including index `0`.
    /// @param contour Source contour.
    /// @param outPts Destination vertex array.
    /// @param maxPts Capacity of `outPts`.
    /// @return Number of flattened ring vertices.
    [[nodiscard]] static size_t flattenContour(const GlyphContour& contour, Vec2* outPts, size_t maxPts) noexcept
    {
        if (contour.count == 0U) {
            return 0U;
        }
        size_t n { 0U };
        const GlyphControlPoint& tail { contour.points[contour.count - 1U] };
        Vec2 prev { (tail.endX >= 0.0F) ? Vec2 { tail.endX, tail.endY } : Vec2 { tail.x, tail.y } };
        for (size_t i { 0U }; (i < contour.count) && (n < maxPts); ++i) {
            const GlyphControlPoint& pt { contour.points[i] };
            const Vec2 ctrl { pt.x, pt.y };
            if (pt.endX < 0.0F) {
                pushUniqueVertex(ctrl, outPts, maxPts, n);
                prev = ctrl;
            } else {
                const Vec2 end { pt.endX, pt.endY };
                flattenQuadratic(prev, ctrl, end, outPts, n);
                prev = end;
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
    /// @return True when `pt` lies inside `poly`.
    [[nodiscard]] static bool pointInPolygon(const Vec2& pt, const Vec2* poly, size_t count) noexcept
    {
        bool inside { false };
        for (size_t i { 0U }; i < count; ++i) {
            const Vec2& a { poly[i] };
            const Vec2& b { poly[(i + 1U) % count] };
            if ((a.y > pt.y) != (b.y > pt.y)) {
                const float hitX { a.x + (((pt.y - a.y) * (b.x - a.x)) / (b.y - a.y)) };
                if (pt.x < hitX) {
                    inside = !inside;
                }
            }
        }
        return inside;
    }

    /// @brief Test whether `pt` lies within `1.0e-4` units of any polygon edge.
    /// @param pt Test point.
    /// @param poly Closed polygon vertices.
    /// @param count Polygon vertex count.
    /// @return True when `pt` touches the boundary.
    [[nodiscard]] static bool pointOnBoundary(const Vec2& pt, const Vec2* poly, size_t count) noexcept
    {
        for (size_t i { 0U }; i < count; ++i) {
            const Vec2& a { poly[i] };
            const Vec2& b { poly[(i + 1U) % count] };
            const float dx { b.x - a.x };
            const float dy { b.y - a.y };
            const float lenSq { (dx * dx) + (dy * dy) };
            const float t { (lenSq > 1.0e-8F) ? (((pt.x - a.x) * dx) + ((pt.y - a.y) * dy)) / lenSq : 0.0F };
            const float tc { (t < 0.0F) ? 0.0F : ((t > 1.0F) ? 1.0F : t) };
            const Vec2 proj { a.x + (dx * tc), a.y + (dy * tc) };
            if (distSq(pt, proj) <= 1.0e-6F) {
                return true;
            }
        }
        return false;
    }

    /// @brief Return index of the rightmost vertex in a ring.
    /// @param pts Ring vertices.
    /// @param count Vertex count.
    /// @return Rightmost vertex index.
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

    /// @brief Test nearest rightward horizontal ray intersection against outer ring edges.
    /// @param outer Active outer ring vertices.
    /// @param outerCount Active outer ring length.
    /// @param mPt Rightmost vertex of the clockwise hole.
    /// @param outBestX Output closest intersection X coordinate.
    /// @param outIdx Output candidate outer endpoint index.
    /// @return True when an intersection was found.
    [[nodiscard]] static bool findNearestRayHit(
        const Vec2* outer, size_t outerCount, const Vec2& mPt, float& outBestX, size_t& outIdx) noexcept
    {
        bool found { false };
        float bestX { 1.0e30F };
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
                found = true;
                bestX = hitX;
                pIdx  = (a.x >= b.x) ? i : ((i + 1U) % outerCount);
            }
        }
        outBestX = bestX;
        outIdx   = pIdx;
        return found;
    }

    /// @brief Find a mutually visible outer vertex index for hole vertex `mPt` via Eberly's ray test.
    /// @param outer Active outer ring vertices.
    /// @param outerCount Active outer ring length.
    /// @param mPt Rightmost vertex of the clockwise hole.
    /// @param outIdx Output mutually visible outer vertex index.
    /// @return True when a valid bridge target was found.
    [[nodiscard]] static bool findBridgeTarget(
        const Vec2* outer, size_t outerCount, const Vec2& mPt, size_t& outIdx) noexcept
    {
        float bestX { 0.0F };
        size_t pIdx { 0U };
        if (!findNearestRayHit(outer, outerCount, mPt, bestX, pIdx)) {
            return false;
        }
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
        outIdx = pIdx;
        return true;
    }

    /// @brief Splice one clockwise hole ring into `outer` in place along bridge `(pIdx, mIdx)`.
    /// @param outer Active outer ring buffer.
    /// @param outerCount In/out outer vertex count.
    /// @param hole Clockwise hole ring.
    /// @param holeCount Hole vertex count.
    /// @return `Status::Ok` on success, `Status::OutOfBounds` on overflow, or `Status::InvalidArgument` on ray miss.
    [[nodiscard]] static Status spliceHoleIntoOuter(
        Vec2* outer, size_t& outerCount, const Vec2* hole, size_t holeCount) noexcept
    {
        const size_t insertCount { holeCount + 2U };
        if ((outerCount + insertCount) > kMaxMergedGlyphVerts) {
            return Status::OutOfBounds;
        }
        const size_t mIdx { rightmostVertex(hole, holeCount) };
        size_t pIdx { 0U };
        if (!findBridgeTarget(outer, outerCount, hole[mIdx], pIdx)) {
            return Status::InvalidArgument;
        }
        for (size_t i { outerCount }; i > pIdx; --i) {
            outer[i + insertCount - 1U] = outer[i - 1U];
        }
        for (size_t k { 0U }; k <= holeCount; ++k) {
            outer[pIdx + 1U + k] = hole[(mIdx + k) % holeCount];
        }
        outerCount += insertCount;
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

    /// @brief Test strict containment of ring `child` inside larger ring `parent`.
    /// @param set Ring set.
    /// @param child Candidate inner ring index.
    /// @param parent Candidate outer ring index.
    /// @param outPartial Set true if vertices straddle inside and outside `parent`.
    /// @return True when every non-boundary vertex of `child` lies inside `parent`.
    [[nodiscard]] static bool ringInsideRing(const RingSet& set, size_t child, size_t parent, bool& outPartial) noexcept
    {
        size_t inCount { 0U };
        size_t outCount { 0U };
        for (size_t v { 0U }; v < set.counts[child]; ++v) {
            const Vec2& pt { set.rings[child][v] };
            if (pointOnBoundary(pt, set.rings[parent], set.counts[parent])) {
                continue;
            }
            if (pointInPolygon(pt, set.rings[parent], set.counts[parent])) {
                ++inCount;
            } else {
                ++outCount;
            }
        }
        outPartial = (inCount > 0U) && (outCount > 0U);
        return (inCount > 0U) && (outCount == 0U);
    }

    /// @brief Compute Jordan nesting depth and immediate containing parent for every contour.
    /// @param set Flattened contour ring set whose `depths` and `parents` arrays are populated.
    /// @return `Status::Ok` on success, or `Status::InvalidArgument` for crossing contours.
    [[nodiscard]] static Status computeContourNesting(RingSet& set) noexcept
    {
        for (size_t c { 0U }; c < set.validCount; ++c) {
            set.depths[c]  = 0U;
            set.parents[c] = kMaxGlyphContours;
            float bestArea { 1.0e30F };
            for (size_t p { 0U }; p < set.validCount; ++p) {
                if ((p == c) || (set.absAreas[p] <= (set.absAreas[c] + 1.0e-5F))) {
                    continue;
                }
                bool partial { false };
                const bool inside { ringInsideRing(set, c, p, partial) };
                if (partial) {
                    return Status::InvalidArgument;
                }
                if (inside) {
                    ++set.depths[c];
                    if (set.absAreas[p] < bestArea) {
                        bestArea       = set.absAreas[p];
                        set.parents[c] = p;
                    }
                }
            }
        }
        return Status::Ok;
    }

    /// @brief Sort hole indices for one outer island by descending rightmost X coordinate.
    /// @param set Ring set.
    /// @param holeIdx Hole index list sorted in place.
    /// @param holeCount Active hole count.
    static void sortHolesRightToLeft(const RingSet& set, size_t* holeIdx, size_t holeCount) noexcept
    {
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

    /// @brief Splice every direct hole into one outer island and ear-clip the result.
    /// @param set Flattened contour ring set with precomputed nesting.
    /// @param outerIdx Outer island ring index.
    /// @param outTris Destination triangle buffer.
    /// @param maxTris Capacity of `outTris`.
    /// @param emitted In/out emitted triangle count.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status triangulateOuterIsland(
        RingSet& set, size_t outerIdx, PlanarGlyphTriangle* outTris, size_t maxTris, size_t& emitted) noexcept
    {
        if (polygonSignedArea(set.rings[outerIdx], set.counts[outerIdx]) < 0.0F) {
            reverseRing(set.rings[outerIdx], set.counts[outerIdx]);
        }
        size_t holeIdx[kMaxGlyphContours] {};
        size_t holeCount { 0U };
        for (size_t h { 0U }; h < set.validCount; ++h) {
            if (((set.depths[h] % 2U) == 1U) && (set.parents[h] == outerIdx)) {
                if (polygonSignedArea(set.rings[h], set.counts[h]) > 0.0F) {
                    reverseRing(set.rings[h], set.counts[h]);
                }
                holeIdx[holeCount] = h;
                ++holeCount;
            }
        }
        sortHolesRightToLeft(set, holeIdx, holeCount);
        Status st { Status::Ok };
        for (size_t i { 0U }; (i < holeCount) && (st == Status::Ok); ++i) {
            st = spliceHoleIntoOuter(
                set.rings[outerIdx], set.counts[outerIdx], set.rings[holeIdx[i]], set.counts[holeIdx[i]]);
        }
        if (st == Status::Ok) {
            st = earClipRing(set.rings[outerIdx], set.counts[outerIdx], outTris, maxTris, emitted);
        }
        return st;
    }

    /// @brief Merge holes into each containing outer island and ear-clip every island.
    /// @param set Flattened contour ring set.
    /// @param outTris Destination triangle buffer.
    /// @param maxTris Capacity of `outTris`.
    /// @param outCount Output emitted triangle count.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status triangulateClassifiedRings(
        RingSet& set, PlanarGlyphTriangle* outTris, size_t maxTris, size_t* outCount) noexcept
    {
        Status st { computeContourNesting(set) };
        if (st != Status::Ok) {
            return st;
        }
        size_t emitted { 0U };
        for (size_t o { 0U }; (o < set.validCount) && (st == Status::Ok); ++o) {
            if ((set.depths[o] % 2U) == 0U) {
                st = triangulateOuterIsland(set, o, outTris, maxTris, emitted);
            }
        }
        if (st == Status::Ok) {
            *outCount = emitted;
        }
        return st;
    }
};

/// @brief Implement `makeBuiltinGlyph`.
GlyphOutline makeBuiltinGlyph(char ch) noexcept
{
    return BuiltinGlyphFactory::make(ch);
}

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
