#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Math.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Hard static ceiling on flattened segments emitted per curve.
/// @satisfies TEM-003-01
inline constexpr uint32_t kMaxCurveSegments { 64U };

/// @brief Hard static ceiling on flattened line edges stored in one `Path2D`.
/// @satisfies TEM-003-01
inline constexpr size_t kMaxPathEdges { 1024U };

/// @brief One flattened directed two-dimensional line edge.
/// @satisfies TEM-003-01
struct Edge2D final {
    /// @brief Edge start point in device or local pixels.
    Vec2 p0 {};
    /// @brief Edge end point in device or local pixels.
    Vec2 p1 {};
};

/// @brief Stroke cap styles for open path endpoints.
/// @satisfies TEM-003-02
enum class LineCap : uint8_t {
    Butt = 0U, ///< Flat flush end aligned with the endpoint.
    Square, ///< Flat end extended by half the stroke width.
    Round, ///< Semicircular cap approximated with bounded segments.
};

/// @brief Stroke join styles for consecutive polyline segments.
/// @satisfies TEM-003-02
enum class LineJoin : uint8_t {
    Bevel = 0U, ///< Flat chamfer connecting offset outer endpoints.
    Mitre, ///< Sharp corner falling back to bevel past `mitreLimit`.
    Round, ///< Circular arc connecting offset outer endpoints.
};

/// @brief Styling parameters for expanding stroked vector paths.
/// @satisfies TEM-003-02
struct StrokeStyle final {
    /// @brief Full stroke width in pixels.
    float width { 1.0F };
    /// @brief Maximum ratio of mitre length to half stroke width.
    float mitreLimit { 4.0F };
    /// @brief Endpoint cap style.
    LineCap cap { LineCap::Butt };
    /// @brief Corner join style.
    LineJoin join { LineJoin::Mitre };
    /// @brief Flattening tolerance for round caps and joins in pixels.
    float tolerance { 0.5F };
};

/// @brief Bounded flattened vector contour builder with adaptive curve subdivision.
/// @satisfies TEM-003-01
class Path2D final {
public:
    /// @brief Construct an empty vector path.
    Path2D() noexcept = default;

    /// @brief Clear all edges and reset the active contour pen.
    void clear() noexcept
    {
        m_edgeCount  = 0U;
        m_hasPen     = false;
        m_pen        = Vec2 {};
        m_contourBeg = Vec2 {};
    }

    /// @brief Start a new contour at finite coordinates `(x, y)`.
    /// @param x Horizontal coordinate.
    /// @param y Vertical coordinate.
    /// @return `Status::Ok` when finite, otherwise `Status::InvalidArgument`.
    [[nodiscard]] Status moveTo(float x, float y) noexcept
    {
        if ((!(__builtin_isfinite(x) != 0)) || (!(__builtin_isfinite(y) != 0))) {
            return Status::InvalidArgument;
        }
        m_pen        = Vec2 { x, y };
        m_contourBeg = m_pen;
        m_hasPen     = true;
        return Status::Ok;
    }

    /// @brief Append a straight segment from the current pen to `(x, y)`.
    /// @param x Destination X coordinate.
    /// @param y Destination Y coordinate.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status lineTo(float x, float y) noexcept
    {
        if (!m_hasPen) {
            return Status::InvalidState;
        }
        if ((!(__builtin_isfinite(x) != 0)) || (!(__builtin_isfinite(y) != 0))) {
            return Status::InvalidArgument;
        }
        if (m_edgeCount >= kMaxPathEdges) {
            return Status::OutOfBounds;
        }
        const Vec2 next { x, y };
        m_edges[m_edgeCount] = Edge2D { m_pen, next };
        m_closedFlags[m_edgeCount >> 3U]
            = static_cast<uint8_t>(m_closedFlags[m_edgeCount >> 3U] & ~(1U << (m_edgeCount & 7U)));
        ++m_edgeCount;
        m_pen = next;
        return Status::Ok;
    }

    /// @brief Close the active contour back to its initial `moveTo` point.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status close() noexcept
    {
        if (!m_hasPen) {
            return Status::InvalidState;
        }
        const float dx { m_contourBeg.x - m_pen.x };
        const float dy { m_contourBeg.y - m_pen.y };
        if (((dx * dx) + (dy * dy)) > 1.0e-8F) {
            const Status st { lineTo(m_contourBeg.x, m_contourBeg.y) };
            if (st != Status::Ok) {
                return st;
            }
        }
        if (m_edgeCount > 0U) {
            const size_t idx { m_edgeCount - 1U };
            m_closedFlags[idx >> 3U] = static_cast<uint8_t>(m_closedFlags[idx >> 3U] | (1U << (idx & 7U)));
        }
        return Status::Ok;
    }

    /// @brief Flatten a quadratic Bezier curve into `[1, 64]` line segments.
    /// @param ctrl Control point.
    /// @param end Curve endpoint.
    /// @param tolerance Maximum flatness deviation in pixels.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status quadTo(const Vec2& ctrl, const Vec2& end, float tolerance = 0.5F) noexcept
    {
        if (!m_hasPen) {
            return Status::InvalidState;
        }
        if ((!isFinitePoint(ctrl)) || (!isFinitePoint(end)) || (!(__builtin_isfinite(tolerance) != 0))) {
            return Status::InvalidArgument;
        }
        const Vec2 p0 { m_pen };
        const float devX { p0.x - (2.0F * ctrl.x) + end.x };
        const float devY { p0.y - (2.0F * ctrl.y) + end.y };
        const float dev { __builtin_sqrtf((devX * devX) + (devY * devY)) };
        const uint32_t segments { computeSegmentCount(dev, tolerance) };
        for (uint32_t i { 1U }; i <= segments; ++i) {
            const float t { static_cast<float>(i) / static_cast<float>(segments) };
            const float u { 1.0F - t };
            const Vec2 pt {
                (u * u * p0.x) + (2.0F * u * t * ctrl.x) + (t * t * end.x),
                (u * u * p0.y) + (2.0F * u * t * ctrl.y) + (t * t * end.y),
            };
            const Status st { lineTo(pt.x, pt.y) };
            if (st != Status::Ok) {
                return st;
            }
        }
        return Status::Ok;
    }

    /// @brief Flatten a cubic Bezier curve into `[1, 64]` line segments.
    /// @param c1 First control point.
    /// @param c2 Second control point.
    /// @param end Curve endpoint.
    /// @param tolerance Maximum flatness deviation in pixels.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status cubicTo(const Vec2& c1, const Vec2& c2, const Vec2& end, float tolerance = 0.5F) noexcept
    {
        if (!m_hasPen) {
            return Status::InvalidState;
        }
        if ((!isFinitePoint(c1)) || (!isFinitePoint(c2)) || (!isFinitePoint(end))
            || (!(__builtin_isfinite(tolerance) != 0))) {
            return Status::InvalidArgument;
        }
        const Vec2 p0 { m_pen };
        const float d1x { (3.0F * c1.x) - (2.0F * p0.x) - end.x };
        const float d1y { (3.0F * c1.y) - (2.0F * p0.y) - end.y };
        const float d2x { (3.0F * c2.x) - p0.x - (2.0F * end.x) };
        const float d2y { (3.0F * c2.y) - p0.y - (2.0F * end.y) };
        const float d1 { __builtin_sqrtf((d1x * d1x) + (d1y * d1y)) };
        const float d2 { __builtin_sqrtf((d2x * d2x) + (d2y * d2y)) };
        const uint32_t segments { computeSegmentCount((d1 > d2) ? d1 : d2, tolerance) };
        for (uint32_t i { 1U }; i <= segments; ++i) {
            const float t { static_cast<float>(i) / static_cast<float>(segments) };
            const float u { 1.0F - t };
            const Vec2 pt {
                (u * u * u * p0.x) + (3.0F * u * u * t * c1.x) + (3.0F * u * t * t * c2.x) + (t * t * t * end.x),
                (u * u * u * p0.y) + (3.0F * u * u * t * c1.y) + (3.0F * u * t * t * c2.y) + (t * t * t * end.y),
            };
            const Status st { lineTo(pt.x, pt.y) };
            if (st != Status::Ok) {
                return st;
            }
        }
        return Status::Ok;
    }

    /// @brief Append a closed axis-aligned rectangle.
    /// @param x Left coordinate.
    /// @param y Top coordinate.
    /// @param width Rectangle width.
    /// @param height Rectangle height.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status addRect(float x, float y, float width, float height) noexcept
    {
        if ((width <= 0.0F) || (height <= 0.0F)) {
            return Status::InvalidArgument;
        }
        Status st { moveTo(x, y) };
        if (st == Status::Ok) {
            st = lineTo(x + width, y);
        }
        if (st == Status::Ok) {
            st = lineTo(x + width, y + height);
        }
        if (st == Status::Ok) {
            st = lineTo(x, y + height);
        }
        if (st == Status::Ok) {
            st = close();
        }
        return st;
    }

    /// @brief Return flattened edge count.
    /// @return Number of edges stored.
    [[nodiscard]] size_t edgeCount() const noexcept
    {
        return m_edgeCount;
    }

    /// @brief Access flattened edge array.
    /// @return Pointer to first edge.
    [[nodiscard]] const Edge2D* edges() const noexcept
    {
        return m_edges;
    }

    /// @brief Return whether `edgeIndex` ends an explicitly closed sub-path.
    /// @param edgeIndex Zero-based edge index.
    /// @return True when `close()` closed the sub-path ending at `edgeIndex`.
    [[nodiscard]] bool isEdgeClosingContour(size_t edgeIndex) const noexcept
    {
        if (edgeIndex >= m_edgeCount) {
            return false;
        }
        return (m_closedFlags[edgeIndex >> 3U] & (1U << (edgeIndex & 7U))) != 0U;
    }

private:
    /// @brief Check finiteness of a two-dimensional point.
    /// @param p Point to test.
    /// @return True when X and Y are finite.
    [[nodiscard]] static bool isFinitePoint(const Vec2& p) noexcept
    {
        return (__builtin_isfinite(p.x) != 0) && (__builtin_isfinite(p.y) != 0);
    }

    /// @brief Clamp adaptive flatness segment count into `[1, 64]`.
    /// @param deviation Curve deviation metric.
    /// @param tolerance Target flatness tolerance.
    /// @return Bounded segment count in `[1, 64]`.
    [[nodiscard]] static uint32_t computeSegmentCount(float deviation, float tolerance) noexcept
    {
        const float safeTol { (tolerance <= 0.05F) ? 0.05F : tolerance };
        const float ratio { deviation / safeTol };
        if ((!(__builtin_isfinite(ratio) != 0)) || (ratio <= 1.0F)) {
            return 1U;
        }
        const float est { __builtin_sqrtf(ratio * 4.0F) };
        if (est >= static_cast<float>(kMaxCurveSegments)) {
            return kMaxCurveSegments;
        }
        const uint32_t count { static_cast<uint32_t>(est + 0.999F) };
        if (count < 1U) {
            return 1U;
        }
        if (count > kMaxCurveSegments) {
            return kMaxCurveSegments;
        }
        return count;
    }

    /// @brief Bitset size for closed-contour markers.
    static constexpr size_t kClosedFlagBytes { (kMaxPathEdges / 8U) + (((kMaxPathEdges % 8U) != 0U) ? 1U : 0U) };
    Edge2D m_edges[kMaxPathEdges] {}; ///< Stored flattened line segments.
    uint8_t m_closedFlags[kClosedFlagBytes] {}; ///< Per-edge flags marking `close()` boundaries.
    size_t m_edgeCount { 0U }; ///< Active flattened edge count.
    Vec2 m_pen {}; ///< Current contour pen position.
    Vec2 m_contourBeg {}; ///< First point of active contour.
    bool m_hasPen { false }; ///< True after `moveTo()`.
};

/// @brief Expand an open or closed polyline path into a filled closed stroke outline.
/// @param source Source flattened path.
/// @param style Stroke width, cap, join, and mitre-limit configuration.
/// @param out Destination path receiving closed stroke outline edges.
/// @return `Status::Ok` on success, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-003-02
[[nodiscard]] Status expandStrokePath(const Path2D& source, const StrokeStyle& style, Path2D& out) noexcept;

} // namespace temeraire
