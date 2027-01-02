#include "temeraire/MaterialLibrary.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Directional sun and omnidirectional point-light shadow projection and caster rasteriser.
/// @satisfies TEM-007-03
class ShadowRasteriser final {
public:
    /// @brief Build orthonormal light-space basis `(right, up, forward)` aligned to `sunDir`.
    /// @param sunDir Direction toward the sun.
    /// @param right Output horizontal basis vector.
    /// @param up Output vertical basis vector.
    /// @param forward Output unit direction toward the sun.
    static void buildSunBasis(const Vec3& sunDir, Vec3& right, Vec3& up, Vec3& forward) noexcept
    {
        const Vec3 dir { normaliseVec3(sunDir) };
        if ((__builtin_fabsf(dir.x) <= 1.0e-5F) && (__builtin_fabsf(dir.z) <= 1.0e-5F)) {
            right   = Vec3 { 1.0F, 0.0F, 0.0F };
            up      = Vec3 { 0.0F, 0.0F, 1.0F };
            forward = Vec3 { 0.0F, (dir.y < 0.0F) ? -1.0F : 1.0F, 0.0F };
            return;
        }
        forward = dir;
        const Vec3 refUp { (__builtin_fabsf(dir.y) < 0.99F) ? Vec3 { 0.0F, 1.0F, 0.0F } : Vec3 { 0.0F, 0.0F, 1.0F } };
        right = normaliseVec3(crossVec3(refUp, forward));
        up    = crossVec3(forward, right);
    }

    /// @brief Rasterise all opaque mesh triangles into sun and point-light shadow maps.
    /// @param shadows Destination shadow map set.
    /// @param draws Scene draw submissions.
    /// @param drawCount Number of entries in `draws`.
    /// @param lights Active point lights.
    /// @param lightCount Number of active point lights.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status rasteriseAll(ShadowMapSet& shadows, const DrawSubmission3D* draws, size_t drawCount,
        const PointLightInput* lights, size_t lightCount) noexcept
    {
        const Status prepSt { clearAndPrepareShadows(shadows, lights, lightCount) };
        if (prepSt != Status::Ok) {
            return prepSt;
        }
        if (drawCount == 0U) {
            return Status::Ok;
        }
        if (draws == nullptr) {
            return Status::InvalidArgument;
        }
        for (size_t d { 0U }; d < drawCount; ++d) {
            const DrawSubmission3D& sub { draws[d] };
            if (validateMeshAndTransform(sub, nullptr) != Status::Ok) {
                return Status::InvalidArgument;
            }
            rasteriseSubmission(shadows, sub, lights, lightCount);
        }
        return Status::Ok;
    }

    /// @brief Select cube-map face `[0..5]` and normalised `(u, v)` coordinates for direction `d`.
    /// @param d Vector from point light to receiver.
    /// @param outFace Output face index in `[0, 5]`.
    /// @param outU Output horizontal coordinate in `[0, 1]`.
    /// @param outV Output vertical coordinate in `[0, 1]`.
    /// @param outMajor Output major axis magnitude.
    static void selectCubeFace(const Vec3& d, size_t& outFace, float& outU, float& outV, float& outMajor) noexcept
    {
        const float ax { __builtin_fabsf(d.x) };
        const float ay { __builtin_fabsf(d.y) };
        const float az { __builtin_fabsf(d.z) };
        float uRaw { 0.0F };
        float vRaw { 0.0F };
        if ((ax >= ay) && (ax >= az)) {
            outMajor = ax;
            outFace  = (d.x >= 0.0F) ? 0U : 1U;
            uRaw     = (d.x >= 0.0F) ? -d.z : d.z;
            vRaw     = -d.y;
        } else if (ay >= az) {
            outMajor = ay;
            outFace  = (d.y >= 0.0F) ? 2U : 3U;
            uRaw     = d.x;
            vRaw     = (d.y >= 0.0F) ? d.z : -d.z;
        } else {
            outMajor = az;
            outFace  = (d.z >= 0.0F) ? 4U : 5U;
            uRaw     = (d.z >= 0.0F) ? d.x : -d.x;
            vRaw     = -d.y;
        }
        const float invM { (outMajor > 1.0e-6F) ? (1.0F / outMajor) : 0.0F };
        outU = ((uRaw * invM) * 0.5F) + 0.5F;
        outV = ((vRaw * invM) * 0.5F) + 0.5F;
    }

    /// @brief Return whether `(u, v)` coordinates are finite and inside `[0, 1)`.
    /// @param u Horizontal coordinate.
    /// @param v Vertical coordinate.
    /// @return True when valid.
    [[nodiscard]] static bool isValidUnitUv(float u, float v) noexcept
    {
        return (__builtin_isfinite(u) != 0) && (__builtin_isfinite(v) != 0) && (u >= 0.0F) && (u < 1.0F) && (v >= 0.0F)
            && (v < 1.0F);
    }

private:
    /// @brief Edge function `(b - a) x (p - a)`.
    /// @param a Edge start.
    /// @param b Edge end.
    /// @param p Test point.
    /// @return Signed double area.
    [[nodiscard]] static float edge2d(const Vec2& a, const Vec2& b, const Vec2& p) noexcept
    {
        return ((b.x - a.x) * (p.y - a.y)) - ((b.y - a.y) * (p.x - a.x));
    }

    /// @brief Clamp floating texel coordinate into `[0, maxCoord]`.
    /// @param v Raw texel coordinate.
    /// @param maxCoord Maximum valid integer index.
    /// @return Clamped integer coordinate.
    [[nodiscard]] static int32_t clampTexel(float v, int32_t maxCoord) noexcept
    {
        if ((!(__builtin_isfinite(v) != 0)) || (v <= 0.0F)) {
            return 0;
        }
        return (v >= static_cast<float>(maxCoord)) ? maxCoord : static_cast<int32_t>(v);
    }

    /// @brief Return minimum of three scalars.
    /// @param a First scalar.
    /// @param b Second scalar.
    /// @param c Third scalar.
    /// @return Minimum value.
    [[nodiscard]] static float min3(float a, float b, float c) noexcept
    {
        const float ab { (a < b) ? a : b };
        return (ab < c) ? ab : c;
    }

    /// @brief Return maximum of three scalars.
    /// @param a First scalar.
    /// @param b Second scalar.
    /// @param c Third scalar.
    /// @return Maximum value.
    [[nodiscard]] static float max3(float a, float b, float c) noexcept
    {
        const float ab { (a > b) ? a : b };
        return (ab > c) ? ab : c;
    }

    /// @brief Prepared wound depth triangle corners and depth scale.
    /// @satisfies TEM-007-03
    struct WoundDepthTri final {
        /// @brief First corner.
        Vec2 p0 {};
        /// @brief Second corner (wound counter-clockwise).
        Vec2 p1 {};
        /// @brief Third corner (wound counter-clockwise).
        Vec2 p2 {};
        /// @brief Corner depths matching `(p0, p1, p2)`.
        float depths[3] {};
        /// @brief Inverse double area.
        float invArea { 0.0F };
    };

    /// @brief Rasterise one scanline row of a wound depth triangle into `depthBuf`.
    /// @param depthBuf Target depth buffer.
    /// @param size Square buffer edge length in texels.
    /// @param tri Prepared wound triangle.
    /// @param py Integer row index.
    /// @param xSpan Inclusive `[x0, x1]` texel range.
    static void rasteriseDepthRow(
        float* depthBuf, uint32_t size, const WoundDepthTri& tri, int32_t py, const int32_t* xSpan) noexcept
    {
        for (int32_t px { xSpan[0] }; px <= xSpan[1]; ++px) {
            const Vec2 pt { static_cast<float>(px) + 0.5F, static_cast<float>(py) + 0.5F };
            const float e0 { edge2d(tri.p1, tri.p2, pt) };
            const float e1 { edge2d(tri.p2, tri.p0, pt) };
            const float e2 { edge2d(tri.p0, tri.p1, pt) };
            if ((e0 < 0.0F) || (e1 < 0.0F) || (e2 < 0.0F)) {
                continue;
            }
            const float z { clampLinearUnit(
                ((e0 * tri.depths[0]) + (e1 * tri.depths[1]) + (e2 * tri.depths[2])) * tri.invArea) };
            const size_t idx { (static_cast<size_t>(py) * static_cast<size_t>(size)) + static_cast<size_t>(px) };
            if (z < depthBuf[idx]) {
                depthBuf[idx] = z;
            }
        }
    }

    /// @brief Write one depth triangle into a square depth buffer using min-depth testing.
    /// @param depthBuf Target depth buffer (`size * size`).
    /// @param size Edge resolution in texels.
    /// @param pts Three projected texel-space corners.
    /// @param depths Three normalised depth values in `[0, 1]`.
    static void rasteriseDepthTri(float* depthBuf, uint32_t size, const Vec2* pts, const float* depths) noexcept
    {
        const float rawArea { edge2d(pts[0], pts[1], pts[2]) };
        if ((!(__builtin_isfinite(rawArea) != 0)) || (__builtin_fabsf(rawArea) <= 1.0e-6F)) {
            return;
        }
        const bool flip { rawArea < 0.0F };
        const WoundDepthTri tri {
            pts[0],
            flip ? pts[2] : pts[1],
            flip ? pts[1] : pts[2],
            { depths[0], flip ? depths[2] : depths[1], flip ? depths[1] : depths[2] },
            1.0F / (flip ? -rawArea : rawArea),
        };
        const int32_t maxC { static_cast<int32_t>(size) - 1 };
        const int32_t xSpan[2] { clampTexel(min3(tri.p0.x, tri.p1.x, tri.p2.x), maxC),
            clampTexel(max3(tri.p0.x, tri.p1.x, tri.p2.x), maxC) };
        const int32_t y0 { clampTexel(min3(tri.p0.y, tri.p1.y, tri.p2.y), maxC) };
        const int32_t y1 { clampTexel(max3(tri.p0.y, tri.p1.y, tri.p2.y), maxC) };
        for (int32_t py { y0 }; py <= y1; ++py) {
            rasteriseDepthRow(depthBuf, size, tri, py, xSpan);
        }
    }

    /// @brief Rasterise all opaque triangles of one draw submission into sun and point shadow maps.
    /// @param shadows Destination shadow map set.
    /// @param sub Validated draw submission.
    /// @param lights Active point lights.
    /// @param lightCount Number of active point lights.
    static void rasteriseSubmission(
        ShadowMapSet& shadows, const DrawSubmission3D& sub, const PointLightInput* lights, size_t lightCount) noexcept
    {
        Vec3 right {};
        Vec3 up {};
        Vec3 forward {};
        buildSunBasis(shadows.sunDir, right, up, forward);
        const float span { (shadows.sunExtentM > 0.0F) ? (shadows.sunExtentM * 2.0F) : 1.0F };
        for (size_t i { 0U }; i < sub.mesh.vertexCount; i += 3U) {
            const Vertex3D& v0 { sub.mesh.vertices[i] };
            const Vertex3D& v1 { sub.mesh.vertices[i + 1U] };
            const Vertex3D& v2 { sub.mesh.vertices[i + 2U] };
            if ((v0.opacity < 0.999F) && (v1.opacity < 0.999F) && (v2.opacity < 0.999F)) {
                continue;
            }
            const Vec3 wp[3] {
                sub.model.transformPoint(v0.position),
                sub.model.transformPoint(v1.position),
                sub.model.transformPoint(v2.position),
            };
            if ((shadows.sunSize > 0U) && (shadows.sunDepth != nullptr) && (shadows.sunExtentM > 0.0F)) {
                Vec2 sp[3] {};
                float dz[3] {};
                const float fSize { static_cast<float>(shadows.sunSize) };
                for (size_t k { 0U }; k < 3U; ++k) {
                    const Vec3 rel { wp[k] - shadows.sunOriginM };
                    sp[k] = Vec2 { ((dotVec3(rel, right) / span) + 0.5F) * fSize,
                        ((dotVec3(rel, up) / span) + 0.5F) * fSize };
                    dz[k] = 0.5F - (dotVec3(rel, forward) / span);
                }
                rasteriseDepthTri(shadows.sunDepth, shadows.sunSize, sp, dz);
            }
            splatPointShadowTriangle(shadows, wp, lights, lightCount);
        }
    }

    /// @brief Record conservative point-light cube-map depth for one world triangle across active lights.
    /// @param shadows Target shadow map set.
    /// @param wp Three world-space triangle corners.
    /// @param lights Active point lights.
    /// @param lightCount Number of active point lights.
    static void splatPointShadowTriangle(
        ShadowMapSet& shadows, const Vec3* wp, const PointLightInput* lights, size_t lightCount) noexcept
    {
        if ((shadows.pointFaceSize == 0U) || (shadows.pointDepths == nullptr) || (lights == nullptr)) {
            return;
        }
        const size_t facePixels { static_cast<size_t>(shadows.pointFaceSize)
            * static_cast<size_t>(shadows.pointFaceSize) };
        const float fSize { static_cast<float>(shadows.pointFaceSize) };
        const Vec3 samples[4] { wp[0], wp[1], wp[2], (wp[0] + wp[1] + wp[2]) * (1.0F / 3.0F) };
        for (size_t li { 0U }; li < lightCount; ++li) {
            const float range { (lights[li].rangeM > 0.1F) ? lights[li].rangeM : 0.1F };
            for (size_t s { 0U }; s < 4U; ++s) {
                const Vec3 d { samples[s] - lights[li].position };
                size_t face {};
                float u {};
                float v {};
                float major {};
                selectCubeFace(d, face, u, v, major);
                if ((u < 0.0F) || (u >= 1.0F) || (v < 0.0F) || (v >= 1.0F)) {
                    continue;
                }
                const float normD { clampLinearUnit(__builtin_sqrtf(dotVec3(d, d)) / range) };
                const uint32_t tx { static_cast<uint32_t>(u * fSize) };
                const uint32_t ty { static_cast<uint32_t>(v * fSize) };
                const size_t idx { (((li * 6U) + face) * facePixels)
                    + (static_cast<size_t>(ty) * static_cast<size_t>(shadows.pointFaceSize)) + tx };
                if (normD < shadows.pointDepths[idx]) {
                    shadows.pointDepths[idx] = normD;
                }
            }
        }
    }
};

/// @brief Implement `snapSunShadowOrigin`.
Vec3 snapSunShadowOrigin(const Vec3& targetPos, uint32_t sunSize, float extentM) noexcept
{
    if ((sunSize == 0U) || (!(__builtin_isfinite(extentM) != 0)) || (extentM <= 0.0F)) {
        return targetPos;
    }
    const float texelSizeM { (extentM * 2.0F) / static_cast<float>(sunSize) };
    return Vec3 {
        __builtin_floorf(targetPos.x / texelSizeM) * texelSizeM,
        __builtin_floorf(targetPos.y / texelSizeM) * texelSizeM,
        __builtin_floorf(targetPos.z / texelSizeM) * texelSizeM,
    };
}

/// @brief Implement `clearAndPrepareShadows`.
Status clearAndPrepareShadows(ShadowMapSet& shadows, const PointLightInput* lights, size_t lightCount) noexcept
{
    if (lightCount > kMaxShadowPointLights) {
        return Status::OutOfBounds;
    }
    if ((shadows.sunSize > 0U) && (shadows.sunDepth == nullptr)) {
        return Status::InvalidArgument;
    }
    if (shadows.sunSize > 0U) {
        const size_t sunPixels { static_cast<size_t>(shadows.sunSize) * static_cast<size_t>(shadows.sunSize) };
        for (size_t i { 0U }; i < sunPixels; ++i) {
            shadows.sunDepth[i] = 1.0F;
        }
    }
    if ((shadows.pointFaceSize > 0U) && (lightCount > 0U)) {
        if ((shadows.pointDepths == nullptr) || (lights == nullptr)) {
            return Status::InvalidArgument;
        }
        const size_t facePixels { static_cast<size_t>(shadows.pointFaceSize)
            * static_cast<size_t>(shadows.pointFaceSize) };
        const size_t total { lightCount * 6U * facePixels };
        for (size_t i { 0U }; i < total; ++i) {
            shadows.pointDepths[i] = 1.0F;
        }
    }
    shadows.downlightCount = static_cast<uint32_t>(lightCount);
    return Status::Ok;
}

/// @brief Implement `sampleSunShadowVisibility`.
float sampleSunShadowVisibility(const ShadowMapSet& shadows, const Vec3& worldPos, float receiverDepth) noexcept
{
    if ((shadows.sunSize == 0U) || (shadows.sunDepth == nullptr) || (shadows.sunExtentM <= 0.0F)) {
        return 1.0F;
    }
    Vec3 right {};
    Vec3 up {};
    Vec3 forward {};
    ShadowRasteriser::buildSunBasis(shadows.sunDir, right, up, forward);
    const Vec3 rel { worldPos - shadows.sunOriginM };
    const float span { shadows.sunExtentM * 2.0F };
    const float u { (dotVec3(rel, right) / span) + 0.5F };
    const float v { (dotVec3(rel, up) / span) + 0.5F };
    if (!ShadowRasteriser::isValidUnitUv(u, v)) {
        return 1.0F;
    }
    const uint32_t tx { static_cast<uint32_t>(u * static_cast<float>(shadows.sunSize)) };
    const uint32_t ty { static_cast<uint32_t>(v * static_cast<float>(shadows.sunSize)) };
    const size_t idx { (static_cast<size_t>(ty) * static_cast<size_t>(shadows.sunSize)) + static_cast<size_t>(tx) };
    return (receiverDepth <= (shadows.sunDepth[idx] + 0.002F)) ? 1.0F : 0.0F;
}

/// @brief Implement `rasteriseShadowCasters`.
Status rasteriseShadowCasters(ShadowMapSet& shadows, const DrawSubmission3D* draws, size_t drawCount,
    const PointLightInput* lights, size_t lightCount) noexcept
{
    return ShadowRasteriser::rasteriseAll(shadows, draws, drawCount, lights, lightCount);
}

/// @brief Implement `samplePointShadowVisibility`.
float samplePointShadowVisibility(
    const ShadowMapSet& shadows, size_t lightIndex, const PointLightInput& light, const Vec3& worldPos) noexcept
{
    if ((shadows.pointFaceSize == 0U) || (shadows.pointDepths == nullptr) || (lightIndex >= kMaxShadowPointLights)
        || (lightIndex >= shadows.downlightCount)) {
        return 1.0F;
    }
    const Vec3 d { worldPos - light.position };
    const float range { (light.rangeM > 0.1F) ? light.rangeM : 0.1F };
    size_t face {};
    float u {};
    float v {};
    float major {};
    ShadowRasteriser::selectCubeFace(d, face, u, v, major);
    if (!ShadowRasteriser::isValidUnitUv(u, v)) {
        return 1.0F;
    }
    const float recD { clampLinearUnit(__builtin_sqrtf(dotVec3(d, d)) / range) };
    const size_t facePixels { static_cast<size_t>(shadows.pointFaceSize) * static_cast<size_t>(shadows.pointFaceSize) };
    const uint32_t tx { static_cast<uint32_t>(u * static_cast<float>(shadows.pointFaceSize)) };
    const uint32_t ty { static_cast<uint32_t>(v * static_cast<float>(shadows.pointFaceSize)) };
    const size_t idx { (((lightIndex * 6U) + face) * facePixels)
        + (static_cast<size_t>(ty) * static_cast<size_t>(shadows.pointFaceSize)) + tx };
    return (recD <= (shadows.pointDepths[idx] + 0.015F)) ? 1.0F : 0.0F;
}

} // namespace temeraire
