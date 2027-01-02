#include "temeraire/Mesh3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum polygon vertices generated across six sequential plane clips (`3 + 6 = 9`).
/// @satisfies TEM-005-02
static constexpr size_t kMaxClipPolyVerts { 10U };

/// @brief Signed half-space distance for one reversed-Z homogeneous frustum plane.
/// @param c Clip-space coordinate.
/// @param plane Plane index in `[0, 5]`.
/// @return Non-negative when inside the frustum half-space.
/// @satisfies TEM-005-02
static float frustumPlaneDistance(const Vec4& c, uint32_t plane) noexcept
{
    if (plane == 0U) {
        return c.x + c.w;
    }
    if (plane == 1U) {
        return c.w - c.x;
    }
    if (plane == 2U) {
        return c.y + c.w;
    }
    if (plane == 3U) {
        return c.w - c.y;
    }
    if (plane == 4U) {
        return c.z;
    }
    return c.w - c.z;
}

/// @brief Linearly interpolate all attributes between two clip vertices at parameter `t`.
/// @param a First clip vertex.
/// @param b Second clip vertex.
/// @param t Interpolation factor in `[0, 1]`.
/// @return Interpolated `ClipVertex3D`.
/// @satisfies TEM-005-02
static ClipVertex3D lerpClipVertex(const ClipVertex3D& a, const ClipVertex3D& b, float t) noexcept
{
    const float u { 1.0F - t };
    return ClipVertex3D {
        Vec4 { (a.clip.x * u) + (b.clip.x * t), (a.clip.y * u) + (b.clip.y * t), (a.clip.z * u) + (b.clip.z * t),
            (a.clip.w * u) + (b.clip.w * t) },
        normaliseVec3((a.normal * u) + (b.normal * t)),
        (a.worldPos * u) + (b.worldPos * t),
        (a.tint * u) + (b.tint * t),
        (a.unlit * u) + (b.unlit * t),
        (a.opacity * u) + (b.opacity * t),
        Vec2 { (a.uv.x * u) + (b.uv.x * t), (a.uv.y * u) + (b.uv.y * t) },
        a.detailLayer,
        (a.retroreflection * u) + (b.retroreflection * t),
        (a.switched * u) + (b.switched * t),
    };
}

/// @brief Clip one convex polygon against a single homogeneous plane.
/// @param inVerts Input polygon vertices.
/// @param inCount Input vertex count.
/// @param outVerts Output polygon vertices buffer (`kMaxClipPolyVerts`).
/// @param plane Frustum plane index in `[0, 5]`.
/// @return Output polygon vertex count.
/// @satisfies TEM-005-02
static size_t clipPolygonPlane(
    const ClipVertex3D* inVerts, size_t inCount, ClipVertex3D* outVerts, uint32_t plane) noexcept
{
    size_t outCount { 0U };
    if (inCount < 3U) {
        return 0U;
    }
    ClipVertex3D prev { inVerts[inCount - 1U] };
    float prevD { frustumPlaneDistance(prev.clip, plane) };
    bool prevIn { prevD >= 0.0F };
    for (size_t i { 0U }; i < inCount; ++i) {
        const ClipVertex3D& cur { inVerts[i] };
        const float curD { frustumPlaneDistance(cur.clip, plane) };
        const bool curIn { curD >= 0.0F };
        if (curIn != prevIn) {
            const float denom { prevD - curD };
            const float t { (__builtin_fabsf(denom) <= 1.0e-8F) ? 0.0F : (prevD / denom) };
            if (outCount < kMaxClipPolyVerts) {
                outVerts[outCount] = lerpClipVertex(prev, cur, t);
                ++outCount;
            }
        }
        if (curIn && (outCount < kMaxClipPolyVerts)) {
            outVerts[outCount] = cur;
            ++outCount;
        }
        prev   = cur;
        prevD  = curD;
        prevIn = curIn;
    }
    return outCount;
}
/// @brief Implement `clipTriangleToFrustum`.

Status clipTriangleToFrustum(
    const ClipVertex3D& v0, const ClipVertex3D& v1, const ClipVertex3D& v2, ClippedTriangleFan& outFan) noexcept
{
    outFan.count = 0U;
    ClipVertex3D bufA[kMaxClipPolyVerts] { v0, v1, v2 };
    ClipVertex3D bufB[kMaxClipPolyVerts] {};
    size_t count { 3U };
    for (uint32_t plane { 0U }; plane < 6U; ++plane) {
        if ((plane % 2U) == 0U) {
            count = clipPolygonPlane(bufA, count, bufB, plane);
        } else {
            count = clipPolygonPlane(bufB, count, bufA, plane);
        }
        if (count < 3U) {
            return Status::Ok;
        }
    }
    const size_t triCount { count - 2U };
    if (triCount > kMaxClippedTriangles) {
        return Status::OutOfBounds;
    }
    for (size_t i { 0U }; i < triCount; ++i) {
        outFan.vertices[i * 3U]        = bufA[0];
        outFan.vertices[(i * 3U) + 1U] = bufA[i + 1U];
        outFan.vertices[(i * 3U) + 2U] = bufA[i + 2U];
    }
    outFan.count = triCount;
    return Status::Ok;
}

} // namespace temeraire
