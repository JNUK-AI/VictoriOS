#include "temeraire/Path2D.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Non-overlapping offset-contour stroke expander supporting aliasing (`&source == &out`).
/// @satisfies TEM-003-02
class StrokeExpander final {
public:
    /// @brief Expand all open and closed sub-paths of `source` into non-overlapping offset outlines.
    /// @param source Source flattened path.
    /// @param style Stroke width, cap, join, and mitre-limit configuration.
    /// @param out Destination path receiving closed outline contours.
    /// @return `Status::Ok` on success, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
    [[nodiscard]] static Status expand(const Path2D& source, const StrokeStyle& style, Path2D& out) noexcept
    {
        if (!isValidStyle(style)) {
            return Status::InvalidArgument;
        }
        const size_t srcCount { source.edgeCount() };
        const size_t safeCount { (srcCount > kMaxPathEdges) ? kMaxPathEdges : srcCount };
        Edge2D snapshot[kMaxPathEdges] {};
        uint8_t closedFlags[kMaxPathEdges] {};
        for (size_t i { 0U }; i < safeCount; ++i) {
            snapshot[i]    = source.edges()[i];
            closedFlags[i] = source.isEdgeClosingContour(i) ? static_cast<uint8_t>(1U) : static_cast<uint8_t>(0U);
        }
        out.clear();
        size_t pos { 0U };
        while (pos < safeCount) {
            size_t end { pos + 1U };
            while ((end < safeCount) && (closedFlags[end - 1U] == 0U)
                && (distSq(snapshot[end - 1U].p1, snapshot[end].p0) <= 1.0e-6F)) {
                ++end;
            }
            const bool isClosed { closedFlags[end - 1U] != 0U };
            const EdgeChain chain { buildEdgeChain(snapshot + pos, end - pos, isClosed) };
            if (chain.count > 0U) {
                const Status st { isClosed ? emitClosedRings(chain, style, out) : emitOpenBand(chain, style, out) };
                if (st != Status::Ok) {
                    return st;
                }
            }
            pos = end;
        }
        return Status::Ok;
    }

private:
    /// @brief Compact point-emission helper keeping open/closed boundary loops simple.
    /// @satisfies TEM-003-02
    struct RingWriter final {
        /// @brief Destination path.
        Path2D* out { nullptr };
        /// @brief True until the first vertex of the active contour is emitted.
        bool first { true };

        /// @brief Emit the next contour vertex via `moveTo` or `lineTo`.
        /// @param pt Finite vertex coordinate.
        /// @return `Status::Ok` on success, otherwise error status.
        [[nodiscard]] Status push(const Vec2& pt) noexcept
        {
            if (first) {
                first = false;
                return out->moveTo(pt.x, pt.y);
            }
            return out->lineTo(pt.x, pt.y);
        }
    };

    /// @brief Check stroke style finiteness and range invariants.
    /// @param style Stroke parameters.
    /// @return True when style is valid.
    [[nodiscard]] static bool isValidStyle(const StrokeStyle& style) noexcept
    {
        return (__builtin_isfinite(style.width) != 0) && (style.width > 0.0F)
            && (__builtin_isfinite(style.mitreLimit) != 0) && (style.mitreLimit >= 1.0F);
    }

    /// @brief Compute squared distance between two points.
    /// @param a First point.
    /// @param b Second point.
    /// @return Squared Euclidean distance.
    [[nodiscard]] static float distSq(const Vec2& a, const Vec2& b) noexcept
    {
        const float dx { a.x - b.x };
        const float dy { a.y - b.y };
        return (dx * dx) + (dy * dy);
    }

    /// @brief Compute unit left-hand normal for directed edge `edge`.
    /// @param edge Source directed segment.
    /// @param outNorm Output unit normal.
    /// @return True when edge length is non-degenerate.
    [[nodiscard]] static bool edgeLeftNormal(const Edge2D& edge, Vec2& outNorm) noexcept
    {
        const float dx { edge.p1.x - edge.p0.x };
        const float dy { edge.p1.y - edge.p0.y };
        const float lenSq { (dx * dx) + (dy * dy) };
        if ((!(__builtin_isfinite(lenSq) != 0)) || (lenSq <= 1.0e-8F)) {
            return false;
        }
        const float invLen { 1.0F / __builtin_sqrtf(lenSq) };
        outNorm = Vec2 { -dy * invLen, dx * invLen };
        return true;
    }

    /// @brief Return unit vector rotated by angle delta from `a` toward `b` using bounded arc steps.
    /// @param centre Corner pivot point.
    /// @param startOff Starting offset vector from `centre`.
    /// @param endOff Ending offset vector from `centre`.
    /// @param steps Arc segment count in `[1, 6]`.
    /// @param writer Active ring writer.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status emitArc(
        const Vec2& centre, const Vec2& startOff, const Vec2& endOff, uint32_t steps, RingWriter& writer) noexcept
    {
        const float a0 { __builtin_atan2f(startOff.y, startOff.x) };
        float delta { __builtin_atan2f(endOff.y, endOff.x) - a0 };
        while (delta > kPiF) {
            delta -= 2.0F * kPiF;
        }
        while (delta < -kPiF) {
            delta += 2.0F * kPiF;
        }
        const float radius { __builtin_sqrtf((startOff.x * startOff.x) + (startOff.y * startOff.y)) };
        for (uint32_t s { 1U }; s <= steps; ++s) {
            const float ang { a0 + ((delta * static_cast<float>(s)) / static_cast<float>(steps)) };
            const Vec2 pt { centre.x + (__builtin_cosf(ang) * radius), centre.y + (__builtin_sinf(ang) * radius) };
            const Status st { writer.push(pt) };
            if (st != Status::Ok) {
                return st;
            }
        }
        return Status::Ok;
    }

    /// @brief Emit outer bevel, mitre-clamped apex, or round arc at a convex corner.
    /// @param pivot Corner point.
    /// @param n0 Previous edge left normal.
    /// @param n1 Next edge left normal.
    /// @param style Stroke style parameters.
    /// @param writer Active ring writer.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status emitOuterJoin(
        const Vec2& pivot, const Vec2& n0, const Vec2& n1, const StrokeStyle& style, RingWriter& writer) noexcept
    {
        const float halfW { style.width * 0.5F };
        const float dot { (n0.x * n1.x) + (n0.y * n1.y) };
        if (style.join == LineJoin::Round) {
            const float angle { __builtin_acosf((dot < -1.0F) ? -1.0F : ((dot > 1.0F) ? 1.0F : dot)) };
            const uint32_t est { static_cast<uint32_t>((angle / 0.55F) + 0.999F) };
            const uint32_t steps { (est < 1U) ? 1U : ((est > 6U) ? 6U : est) };
            return emitArc(
                pivot, Vec2 { n0.x * halfW, n0.y * halfW }, Vec2 { n1.x * halfW, n1.y * halfW }, steps, writer);
        }
        if (style.join == LineJoin::Mitre) {
            const Vec3 avg3 { normaliseVec3(Vec3 { n0.x + n1.x, n0.y + n1.y, 0.0F }) };
            const float cosHalf { (avg3.x * n0.x) + (avg3.y * n0.y) };
            if ((cosHalf > 1.0e-3F) && ((1.0F / cosHalf) <= style.mitreLimit)) {
                const float mLen { halfW / cosHalf };
                const Status st { writer.push(Vec2 { pivot.x + (avg3.x * mLen), pivot.y + (avg3.y * mLen) }) };
                if (st != Status::Ok) {
                    return st;
                }
            }
        }
        return writer.push(Vec2 { pivot.x + (n1.x * halfW), pivot.y + (n1.y * halfW) });
    }

    /// @brief Emit one corner join on offset side `side` (`+1` left, `-1` right).
    /// @param pivot Corner point `prev.p1`.
    /// @param n0 Previous edge unit left normal.
    /// @param n1 Next edge unit left normal.
    /// @param style Stroke style with join mode and mitre limit.
    /// @param writer Active ring writer.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status emitCorner(
        const Vec2& pivot, const Vec2& n0, const Vec2& n1, const StrokeStyle& style, RingWriter& writer) noexcept
    {
        const float halfW { style.width * 0.5F };
        if (((n0.x * n1.x) + (n0.y * n1.y)) > 0.999F) {
            return writer.push(Vec2 { pivot.x + (n1.x * halfW), pivot.y + (n1.y * halfW) });
        }
        const Status st { writer.push(Vec2 { pivot.x + (n0.x * halfW), pivot.y + (n0.y * halfW) }) };
        if (st != Status::Ok) {
            return st;
        }
        if (((n0.x * n1.y) - (n0.y * n1.x)) > 1.0e-4F) {
            return emitOuterJoin(pivot, n0, n1, style, writer);
        }
        return writer.push(Vec2 { pivot.x + (n1.x * halfW), pivot.y + (n1.y * halfW) });
    }

    /// @brief Emit one open-endpoint cap transitioning from `startOff` to `-startOff`.
    /// @param endPt Endpoint position.
    /// @param outDir Unit outward tangent pointing away from the segment.
    /// @param startOff Offset vector at the cap start corner.
    /// @param style Stroke style containing cap mode and width.
    /// @param writer Active ring writer.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status emitCap(const Vec2& endPt, const Vec2& outDir, const Vec2& startOff,
        const StrokeStyle& style, RingWriter& writer) noexcept
    {
        const float halfW { style.width * 0.5F };
        const Vec2 endOff { -startOff.x, -startOff.y };
        if (style.cap == LineCap::Square) {
            const Vec2 ext { endPt.x + (outDir.x * halfW), endPt.y + (outDir.y * halfW) };
            Status st { writer.push(Vec2 { ext.x + startOff.x, ext.y + startOff.y }) };
            if (st == Status::Ok) {
                st = writer.push(Vec2 { ext.x + endOff.x, ext.y + endOff.y });
            }
            return st;
        }
        if (style.cap == LineCap::Round) {
            const Vec2 midOff { outDir.x * halfW, outDir.y * halfW };
            Status st { writer.push(Vec2 { endPt.x + startOff.x, endPt.y + startOff.y }) };
            if (st == Status::Ok) {
                st = emitArc(endPt, startOff, midOff, 3U, writer);
            }
            if (st == Status::Ok) {
                st = emitArc(endPt, midOff, endOff, 3U, writer);
            }
            return st;
        }
        Status st { writer.push(Vec2 { endPt.x + startOff.x, endPt.y + startOff.y }) };
        if (st == Status::Ok) {
            st = writer.push(Vec2 { endPt.x + endOff.x, endPt.y + endOff.y });
        }
        return st;
    }

    /// @brief Validated non-degenerate edge sequence and unit left normals for one sub-path.
    /// @satisfies TEM-003-02
    struct EdgeChain final {
        /// @brief Filtered non-degenerate edges.
        Edge2D edges[kMaxPathEdges] {};
        /// @brief Unit left-hand normals matching `edges`.
        Vec2 norms[kMaxPathEdges] {};
        /// @brief Active valid edge count.
        size_t count { 0U };
        /// @brief True when terminated by `Path2D::close()`.
        bool closed { false };
    };

    /// @brief Trace one side of a non-degenerate edge sequence with optional closed wrap-around join.
    /// @param chain Validated edge chain.
    /// @param style Stroke style parameters.
    /// @param writer Active ring writer.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status emitOffsetChain(
        const EdgeChain& chain, const StrokeStyle& style, RingWriter& writer) noexcept
    {
        for (size_t i { 0U }; (i + 1U) < chain.count; ++i) {
            const Status st { emitCorner(chain.edges[i].p1, chain.norms[i], chain.norms[i + 1U], style, writer) };
            if (st != Status::Ok) {
                return st;
            }
        }
        if (chain.closed) {
            return emitCorner(
                chain.edges[chain.count - 1U].p1, chain.norms[chain.count - 1U], chain.norms[0], style, writer);
        }
        return Status::Ok;
    }

    /// @brief Filter non-degenerate directed segments and unit normals for one sub-path.
    /// @param rawEdges Contiguous raw sub-path edges.
    /// @param rawCount Number of raw edges.
    /// @param isClosed True when closed by `Path2D::close()`.
    /// @return Filtered `EdgeChain` ready for offset emission.
    [[nodiscard]] static EdgeChain buildEdgeChain(const Edge2D* rawEdges, size_t rawCount, bool isClosed) noexcept
    {
        EdgeChain chain {};
        chain.closed = isClosed;
        for (size_t i { 0U }; i < rawCount; ++i) {
            Vec2 n {};
            if (edgeLeftNormal(rawEdges[i], n)) {
                chain.edges[chain.count] = rawEdges[i];
                chain.norms[chain.count] = n;
                ++chain.count;
            }
        }
        return chain;
    }

    /// @brief Emit two opposite-winding offset rings for a closed sub-path (zero end caps).
    /// @param chain Validated closed edge chain.
    /// @param style Stroke style parameters.
    /// @param out Destination path.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status emitClosedRings(const EdgeChain& chain, const StrokeStyle& style, Path2D& out) noexcept
    {
        RingWriter leftW { &out, true };
        Status st { emitOffsetChain(chain, style, leftW) };
        if (st == Status::Ok) {
            st = out.close();
        }
        if (st != Status::Ok) {
            return st;
        }
        RingWriter rightW { &out, true };
        st = emitReversedChain(chain, style, rightW);
        return (st == Status::Ok) ? out.close() : st;
    }

    /// @brief Emit one closed non-overlapping offset polygon for an open sub-path.
    /// @param chain Validated open edge chain.
    /// @param style Stroke style parameters.
    /// @param out Destination path.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status emitOpenBand(const EdgeChain& chain, const StrokeStyle& style, Path2D& out) noexcept
    {
        const float halfW { style.width * 0.5F };
        RingWriter writer { &out, true };
        const Vec2 nStart { chain.norms[0] };
        const Vec2 startDir { nStart.y, -nStart.x };
        const Vec2 startPt { (style.cap == LineCap::Square)
                ? Vec2 { chain.edges[0].p0.x - (startDir.x * halfW) + (nStart.x * halfW),
                      chain.edges[0].p0.y - (startDir.y * halfW) + (nStart.y * halfW) }
                : Vec2 { chain.edges[0].p0.x + (nStart.x * halfW), chain.edges[0].p0.y + (nStart.y * halfW) } };
        Status st { writer.push(startPt) };
        if (st == Status::Ok) {
            st = emitOffsetChain(chain, style, writer);
        }
        if (st == Status::Ok) {
            const Vec2 nEnd { chain.norms[chain.count - 1U] };
            st = emitCap(chain.edges[chain.count - 1U].p1, Vec2 { nEnd.y, -nEnd.x },
                Vec2 { nEnd.x * halfW, nEnd.y * halfW }, style, writer);
        }
        if (st == Status::Ok) {
            st = emitReversedChain(chain, style, writer);
        }
        if (st == Status::Ok) {
            st = emitCap(chain.edges[0].p0, Vec2 { -startDir.x, -startDir.y },
                Vec2 { -nStart.x * halfW, -nStart.y * halfW }, style, writer);
        }
        return (st == Status::Ok) ? out.close() : st;
    }

    /// @brief Reverse edges/normals and emit the return offset chain.
    /// @param chain Forward valid edge chain.
    /// @param style Stroke style parameters.
    /// @param writer Active ring writer.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status emitReversedChain(
        const EdgeChain& chain, const StrokeStyle& style, RingWriter& writer) noexcept
    {
        EdgeChain rev {};
        rev.count  = chain.count;
        rev.closed = chain.closed;
        for (size_t i { 0U }; i < chain.count; ++i) {
            const size_t src { chain.count - 1U - i };
            rev.edges[i] = Edge2D { chain.edges[src].p1, chain.edges[src].p0 };
            rev.norms[i] = Vec2 { -chain.norms[src].x, -chain.norms[src].y };
        }
        return emitOffsetChain(rev, style, writer);
    }
};

/// @brief Implement `expandStrokePath`.
Status expandStrokePath(const Path2D& source, const StrokeStyle& style, Path2D& out) noexcept
{
    return StrokeExpander::expand(source, style, out);
}

} // namespace temeraire
