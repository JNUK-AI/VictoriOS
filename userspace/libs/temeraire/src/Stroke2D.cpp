#include "temeraire/Path2D.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Compute unit normal perpendicular to edge `p0 -> p1`.
/// @param edge Directed edge segment.
/// @param outNorm Destination unit left-hand normal.
/// @return True when edge has non-degenerate length.
/// @satisfies TEM-003-02
static bool edgeLeftNormal(const Edge2D& edge, Vec2& outNorm) noexcept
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

/// @brief Append a closed quad outline covering one offset segment plus optional square extension.
/// @param edge Source directed segment.
/// @param style Stroke parameters.
/// @param halfW Half stroke width.
/// @param out Destination path.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-003-02
static Status emitSegmentQuad(const Edge2D& edge, const StrokeStyle& style, float halfW, Path2D& out) noexcept
{
    Vec2 n {};
    if (!edgeLeftNormal(edge, n)) {
        return Status::Ok;
    }
    Vec2 p0 { edge.p0 };
    Vec2 p1 { edge.p1 };
    if (style.cap == LineCap::Square) {
        const Vec2 dir { n.y * halfW, -n.x * halfW };
        p0 = Vec2 { p0.x - dir.x, p0.y - dir.y };
        p1 = Vec2 { p1.x + dir.x, p1.y + dir.y };
    }
    const Vec2 off { n.x * halfW, n.y * halfW };
    Status st { out.moveTo(p0.x + off.x, p0.y + off.y) };
    if (st == Status::Ok) {
        st = out.lineTo(p1.x + off.x, p1.y + off.y);
    }
    if (st == Status::Ok) {
        st = out.lineTo(p1.x - off.x, p1.y - off.y);
    }
    if (st == Status::Ok) {
        st = out.lineTo(p0.x - off.x, p0.y - off.y);
    }
    if (st == Status::Ok) {
        st = out.close();
    }
    return st;
}

/// @brief Emit a bounded octagon approximation of a circular disk for round caps and joins.
/// @param centre Disk centre.
/// @param radius Disk radius (`halfW`).
/// @param out Destination path.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-003-02
static Status emitRoundDisk(const Vec2& centre, float radius, Path2D& out) noexcept
{
    static constexpr size_t kSteps { 8U };
    Status st { Status::Ok };
    for (size_t i { 0U }; i < kSteps; ++i) {
        const float angle { (static_cast<float>(i) * 2.0F * kPiF) / static_cast<float>(kSteps) };
        const float px { centre.x + (__builtin_cosf(angle) * radius) };
        const float py { centre.y + (__builtin_sinf(angle) * radius) };
        st = (i == 0U) ? out.moveTo(px, py) : out.lineTo(px, py);
        if (st != Status::Ok) {
            return st;
        }
    }
    return out.close();
}

/// @brief Emit a bevel or mitre-clamped join triangle between two consecutive edges.
/// @param prev First edge.
/// @param next Second edge sharing endpoint `prev.p1`.
/// @param style Stroke style with `mitreLimit`.
/// @param out Destination path.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-003-02
static Status emitJoinOutline(const Edge2D& prev, const Edge2D& next, const StrokeStyle& style, Path2D& out) noexcept
{
    const float halfW { style.width * 0.5F };
    Vec2 n0 {};
    Vec2 n1 {};
    if ((!edgeLeftNormal(prev, n0)) || (!edgeLeftNormal(next, n1))) {
        return Status::Ok;
    }
    if (style.join == LineJoin::Round) {
        return emitRoundDisk(prev.p1, halfW, out);
    }
    const float cross { (n0.x * n1.y) - (n0.y * n1.x) };
    const float side { (cross >= 0.0F) ? 1.0F : -1.0F };
    const Vec2 a { prev.p1.x + (n0.x * halfW * side), prev.p1.y + (n0.y * halfW * side) };
    const Vec2 b { prev.p1.x + (n1.x * halfW * side), prev.p1.y + (n1.y * halfW * side) };
    Status st { out.moveTo(prev.p1.x, prev.p1.y) };
    if (st == Status::Ok) {
        st = out.lineTo(a.x, a.y);
    }
    if ((st == Status::Ok) && (style.join == LineJoin::Mitre)) {
        const Vec3 avg3 { normaliseVec3(Vec3 { n0.x + n1.x, n0.y + n1.y, 0.0F }) };
        const Vec2 avg { avg3.x, avg3.y };
        const float cosHalf { (avg.x * n0.x) + (avg.y * n0.y) };
        if (cosHalf > 1.0e-3F) {
            const float ratio { 1.0F / cosHalf };
            if (ratio <= style.mitreLimit) {
                const float mx { prev.p1.x + (avg.x * halfW * ratio * side) };
                const float my { prev.p1.y + (avg.y * halfW * ratio * side) };
                st = out.lineTo(mx, my);
            }
        }
    }
    if (st == Status::Ok) {
        st = out.lineTo(b.x, b.y);
    }
    if (st == Status::Ok) {
        st = out.close();
    }
    return st;
}

/// @brief Check whether stroke width and mitre limit are finite and valid.
/// @param style Stroke parameters.
/// @return True when valid.
/// @satisfies TEM-003-02
static bool isValidStrokeStyle(const StrokeStyle& style) noexcept
{
    return (__builtin_isfinite(style.width) != 0) && (style.width > 0.0F) && (__builtin_isfinite(style.mitreLimit) != 0)
        && (style.mitreLimit >= 1.0F);
}
/// @brief Implement `expandStrokePath`.

Status expandStrokePath(const Path2D& source, const StrokeStyle& style, Path2D& out) noexcept
{
    if (!isValidStrokeStyle(style)) {
        return Status::InvalidArgument;
    }
    out.clear();
    const float halfW { style.width * 0.5F };
    const size_t count { source.edgeCount() };
    for (size_t i { 0U }; i < count; ++i) {
        const Edge2D& cur { source.edges()[i] };
        Status st { emitSegmentQuad(cur, style, halfW, out) };
        if ((st == Status::Ok) && (style.cap == LineCap::Round)) {
            st = emitRoundDisk(cur.p0, halfW, out);
            if (st == Status::Ok) {
                st = emitRoundDisk(cur.p1, halfW, out);
            }
        }
        if ((st == Status::Ok) && (i > 0U)) {
            const Edge2D& prev { source.edges()[i - 1U] };
            const float dx { prev.p1.x - cur.p0.x };
            const float dy { prev.p1.y - cur.p0.y };
            if (((dx * dx) + (dy * dy)) <= 1.0e-6F) {
                st = emitJoinOutline(prev, cur, style, out);
            }
        }
        if (st != Status::Ok) {
            return st;
        }
    }
    return Status::Ok;
}

} // namespace temeraire
