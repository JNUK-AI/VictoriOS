#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Math.hpp"
#include "temeraire/Path2D.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum control points permitted in one glyph contour.
/// @satisfies TEM-003-03
inline constexpr size_t kMaxGlyphPoints { 32U };

/// @brief Maximum contours permitted in one character glyph outline.
/// @satisfies TEM-003-03
inline constexpr size_t kMaxGlyphContours { 3U };

/// @brief Maximum planar triangles emitted when triangulating one glyph.
/// @satisfies TEM-003-04
inline constexpr size_t kMaxGlyphTriangles { 128U };

/// @brief One validated contour control point for a line or quadratic Bezier segment.
/// @satisfies TEM-003-03
struct GlyphControlPoint final {
    /// @brief Control or endpoint X coordinate in glyph units.
    float x { 0.0F };
    /// @brief Control or endpoint Y coordinate in glyph units.
    float y { 0.0F };
    /// @brief Optional quadratic curve endpoint X coordinate (negative denotes a straight segment).
    float endX { -1.0F };
    /// @brief Optional quadratic curve endpoint Y coordinate.
    float endY { 0.0F };
};

/// @brief Single closed contour belonging to a character glyph outline.
/// @satisfies TEM-003-03
struct GlyphContour final {
    /// @brief Active control point count in `[0, 32]`.
    size_t count { 0U };
    /// @brief Ordered contour control points.
    GlyphControlPoint points[kMaxGlyphPoints] {};
};

/// @brief Multi-contour character outline with horizontal advance width.
/// @satisfies TEM-003-03
struct GlyphOutline final {
    /// @brief Positive advance width in `100`-unit cap-height design space.
    float advanceWidth { 60.0F };
    /// @brief Active closed contour count in `[0, 3]`.
    size_t contourCount { 0U };
    /// @brief Outer boundary followed by optional inner hole contours.
    GlyphContour contours[kMaxGlyphContours] {};
};

/// @brief Planar triangle emitted from vector glyph contours for three-dimensional signage.
/// @satisfies TEM-003-04
struct PlanarGlyphTriangle final {
    /// @brief First corner in glyph or signage space.
    Vec2 a {};
    /// @brief Second corner in glyph or signage space.
    Vec2 b {};
    /// @brief Third corner in glyph or signage space.
    Vec2 c {};
};

/// @brief Validate finiteness and positive advance width of a glyph outline.
/// @param outline Glyph outline to check.
/// @return `Status::Ok` when every control point and advance is finite and bounded.
/// @satisfies TEM-003-03
[[nodiscard]] inline Status validateGlyphOutline(const GlyphOutline& outline) noexcept
{
    if ((!(__builtin_isfinite(outline.advanceWidth) != 0)) || (outline.advanceWidth <= 0.0F)
        || (outline.contourCount > kMaxGlyphContours)) {
        return Status::InvalidArgument;
    }
    for (size_t c { 0U }; c < outline.contourCount; ++c) {
        const GlyphContour& contour { outline.contours[c] };
        if (contour.count > kMaxGlyphPoints) {
            return Status::OutOfBounds;
        }
        for (size_t i { 0U }; i < contour.count; ++i) {
            const GlyphControlPoint& pt { contour.points[i] };
            const bool ok { (__builtin_isfinite(pt.x) != 0) && (__builtin_isfinite(pt.y) != 0)
                && (__builtin_isfinite(pt.endX) != 0) && (__builtin_isfinite(pt.endY) != 0) };
            if (!ok) {
                return Status::InvalidArgument;
            }
        }
    }
    return Status::Ok;
}

/// @brief Build a deterministic built-in vector outline for basic ASCII symbols.
/// @param ch Character code to shape.
/// @return Validated `GlyphOutline` with cap height `100` units.
/// @satisfies TEM-003-03
[[nodiscard]] inline GlyphOutline makeBuiltinGlyph(char ch) noexcept
{
    GlyphOutline g {};
    g.advanceWidth = 68.0F;
    if ((ch == 'O') || (ch == '0') || (ch == 'D')) {
        g.contourCount = 2U;
        g.contours[0]  = GlyphContour {
            4U,
            {
                GlyphControlPoint { 4.0F, 0.0F, -1.0F, 0.0F },
                GlyphControlPoint { 62.0F, 0.0F, -1.0F, 0.0F },
                GlyphControlPoint { 62.0F, 100.0F, -1.0F, 0.0F },
                GlyphControlPoint { 4.0F, 100.0F, -1.0F, 0.0F },
            },
        };
        g.contours[1] = GlyphContour {
            4U,
            {
                GlyphControlPoint { 20.0F, 20.0F, -1.0F, 0.0F },
                GlyphControlPoint { 20.0F, 80.0F, -1.0F, 0.0F },
                GlyphControlPoint { 46.0F, 80.0F, -1.0F, 0.0F },
                GlyphControlPoint { 46.0F, 20.0F, -1.0F, 0.0F },
            },
        };
        return g;
    }
    if (ch == ' ') {
        g.advanceWidth = 34.0F;
        g.contourCount = 0U;
        return g;
    }
    g.contourCount = 1U;
    g.contours[0]  = GlyphContour {
        4U,
        {
            GlyphControlPoint { 6.0F, 0.0F, -1.0F, 0.0F },
            GlyphControlPoint { 58.0F, 0.0F, -1.0F, 0.0F },
            GlyphControlPoint { 58.0F, 100.0F, -1.0F, 0.0F },
            GlyphControlPoint { 6.0F, 100.0F, -1.0F, 0.0F },
        },
    };
    return g;
}

/// @brief Append one scaled and translated glyph outline into a flattened `Path2D`.
/// @param outline Validated glyph outline.
/// @param origin Baseline left origin in pixels.
/// @param scale Uniform scale from `100`-unit cap height.
/// @param out Destination vector path.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-003-03
[[nodiscard]] inline Status appendGlyphToPath(
    const GlyphOutline& outline, const Vec2& origin, float scale, Path2D& out) noexcept
{
    if ((validateGlyphOutline(outline) != Status::Ok) || (!(__builtin_isfinite(scale) != 0)) || (scale <= 0.0F)) {
        return Status::InvalidArgument;
    }
    for (size_t c { 0U }; c < outline.contourCount; ++c) {
        const GlyphContour& contour { outline.contours[c] };
        if (contour.count < 3U) {
            continue;
        }
        Status st { out.moveTo(origin.x + (contour.points[0].x * scale), origin.y - (contour.points[0].y * scale)) };
        for (size_t i { 1U }; (i < contour.count) && (st == Status::Ok); ++i) {
            const GlyphControlPoint& pt { contour.points[i] };
            const Vec2 px { origin.x + (pt.x * scale), origin.y - (pt.y * scale) };
            if (pt.endX < 0.0F) {
                st = out.lineTo(px.x, px.y);
            } else {
                const Vec2 end { origin.x + (pt.endX * scale), origin.y - (pt.endY * scale) };
                st = out.quadTo(px, end, 0.5F);
            }
        }
        if (st == Status::Ok) {
            st = out.close();
        }
        if (st != Status::Ok) {
            return st;
        }
    }
    return Status::Ok;
}

/// @brief Lay out an ASCII text string as positioned outlines appended into `out`.
/// @param text Null-terminated ASCII text string.
/// @param origin Baseline origin of first character.
/// @param capHeightPx Desired cap height in pixels.
/// @param out Destination vector path.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-003-03
[[nodiscard]] inline Status layoutTextRunToPath(
    const char* text, const Vec2& origin, float capHeightPx, Path2D& out) noexcept
{
    if ((text == nullptr) || (!(__builtin_isfinite(capHeightPx) != 0)) || (capHeightPx <= 0.0F)) {
        return Status::InvalidArgument;
    }
    const float scale { capHeightPx / 100.0F };
    Vec2 cursor { origin };
    for (size_t i { 0U }; (i < 128U) && (text[i] != '\0'); ++i) {
        const GlyphOutline glyph { makeBuiltinGlyph(text[i]) };
        const Status st { appendGlyphToPath(glyph, cursor, scale, out) };
        if (st != Status::Ok) {
            return st;
        }
        cursor.x += glyph.advanceWidth * scale;
    }
    return Status::Ok;
}

/// @brief Tessellate closed vector glyph contours into planar triangles for 3D signage.
/// @param outline Validated glyph outline.
/// @param outTris Output triangle array with capacity `maxTris`.
/// @param maxTris Capacity of `outTris`.
/// @param outCount Destination receiving emitted triangle count.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-003-04
[[nodiscard]] Status triangulateGlyphContours(
    const GlyphOutline& outline, PlanarGlyphTriangle* outTris, size_t maxTris, size_t* outCount) noexcept;

} // namespace temeraire
