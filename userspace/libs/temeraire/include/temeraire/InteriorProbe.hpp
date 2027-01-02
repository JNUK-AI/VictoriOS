#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/Math.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum interior lighting probes supported simultaneously.
/// @satisfies TEM-008-01
inline constexpr size_t kMaxInteriorProbes { 8U };

/// @brief Maximum baked face resolution per room wall edge (`4096` texels).
/// @satisfies TEM-008-02
inline constexpr uint32_t kMaxBakeResolution { 4096U };

/// @brief Rain-catchment grid edge length in cells (`128x128` at `0.5 m` spacing).
/// @satisfies TEM-008-04
inline constexpr uint32_t kRainGridSide { 128U };

/// @brief Rectangular six-face linear `HDR` interior lighting probe box.
/// @satisfies TEM-008-01
struct InteriorProbeBox final {
    /// @brief Minimum world corner in metres.
    Vec3 low {};
    /// @brief Maximum world corner in metres.
    Vec3 high { 1.0F, 1.0F, 1.0F };
    /// @brief Exponential interior extinction in inverse metres.
    float extinction { 0.0F };
    /// @brief Texels per square face edge.
    uint32_t resolution { 1U };
    /// @brief Six square face radiance arrays (`-X, +X, -Y, +Y, -Z, +Z`).
    const Vec3* faces { nullptr };
    /// @brief Optional three-aperture daylight gain multiplier per texel.
    const Vec3* daylightGains { nullptr };
    /// @brief Optional one-based index of a lower overlapping box for vertical blending.
    uint32_t blendBelow { 0U };
};

/// @brief Configuration for crossed-string diffuse room lightmap baking.
/// @satisfies TEM-008-02
struct LightBakeConfig final {
    /// @brief Room floor width in metres.
    float widthM { 4.0F };
    /// @brief Room floor depth in metres.
    float depthM { 4.0F };
    /// @brief Positive ceiling height in metres.
    float heightM { 3.0F };
    /// @brief Texels per face edge in `[1, 4096]`.
    uint32_t resolution { 4U };
    /// @brief Diffuse wall and ceiling reflectance in `[0, 1]`.
    Vec3 wallReflectance { 0.5F, 0.5F, 0.5F };
    /// @brief Diffuse floor reflectance in `[0, 1]`.
    Vec3 floorReflectance { 0.35F, 0.35F, 0.35F };
    /// @brief Number of diffuse bounce exchanges (`0` for direct only).
    uint32_t bounces { 1U };
};

/// @brief Sky, sun disc, reflection, and exponential haze parameters.
/// @satisfies TEM-008-03
struct SkyAtmosphereConfig final {
    /// @brief Unit vector pointing toward the directional sun.
    Vec3 sunDirection { 0.3F, 0.85F, 0.4F };
    /// @brief Sky cloud cover fraction in `[0, 1]`.
    float cloudCover { 0.25F };
    /// @brief Exponential overcast attenuation length in metres (`680 m` default).
    float hazeDistanceM { 680.0F };
    /// @brief Clear zenith linear sky radiance.
    Vec3 zenithColour { 0.14F, 0.32F, 0.68F };
    /// @brief Horizon linear sky radiance.
    Vec3 horizonColour { 0.55F, 0.66F, 0.78F };
};

/// @brief One horizontal rain-catchment cell covering `0.5 m x 0.5 m`.
/// @satisfies TEM-008-04
struct RainCell final {
    /// @brief Receiving surface elevation in metres.
    float elevationM { 0.0F };
    /// @brief Overhead barrier height in metres (negative sentinel when unobstructed).
    float coverM { -10000.0F };
    /// @brief Retained water depth in millimetres.
    float waterMm { 0.0F };
    /// @brief Drainage loss rate in millimetres per second.
    float lossMmPerS { 0.0F };
};

/// @brief Validate probe count, bounds, face pointer, and positive resolution.
/// @param boxes Probe array.
/// @param count Active probe count (`<= 8`).
/// @return `Status::Ok` when valid, otherwise error status.
/// @satisfies TEM-008-01
[[nodiscard]] inline Status validateInteriorProbes(const InteriorProbeBox* boxes, size_t count) noexcept
{
    if (count > kMaxInteriorProbes) {
        return Status::OutOfBounds;
    }
    if ((count > 0U) && (boxes == nullptr)) {
        return Status::InvalidArgument;
    }
    for (size_t i { 0U }; i < count; ++i) {
        const InteriorProbeBox& b { boxes[i] };
        const bool validSpan { (b.high.x > b.low.x) && (b.high.y > b.low.y) && (b.high.z > b.low.z) };
        if ((!validSpan) || (b.resolution == 0U) || (b.faces == nullptr)) {
            return Status::InvalidArgument;
        }
    }
    return Status::Ok;
}

/// @brief Six-face multi-texel interior probe sampler with extinction and aperture daylight gains.
/// @satisfies TEM-008-01
class InteriorProbeSampler final {
public:
    /// @brief Sample a single cube face texel clamped into `[0, resolution - 1]`.
    /// @param box Validated probe box.
    /// @param faceIndex Face index in `[0, 5]` (`-X, +X, -Y, +Y, -Z, +Z`).
    /// @param u Normalised horizontal texel coordinate in `[0, 1]`.
    /// @param v Normalised vertical texel coordinate in `[0, 1]`.
    /// @return Sampled linear `RGB` radiance.
    [[nodiscard]] static Vec3 sampleFaceTexel(const InteriorProbeBox& box, size_t faceIndex, float u, float v) noexcept
    {
        const uint32_t res { box.resolution };
        const float maxC { static_cast<float>(res - 1U) };
        const uint32_t tx { static_cast<uint32_t>(clampLinearUnit(u) * maxC) };
        const uint32_t ty { static_cast<uint32_t>(clampLinearUnit(v) * maxC) };
        const size_t faceTexels { static_cast<size_t>(res) * static_cast<size_t>(res) };
        const size_t idx { (faceIndex * faceTexels) + (static_cast<size_t>(ty) * static_cast<size_t>(res))
            + static_cast<size_t>(tx) };
        return box.faces[idx];
    }

    /// @brief Sample `box` at `worldPos` combining all six faces, extinction, and daylight gains.
    /// @param box Probe box to evaluate.
    /// @param worldPos World-space query position in metres.
    /// @param normal Optional unit normal for directional weighting (zero uses proximity weights).
    /// @param apertures Three daylight aperture opening fractions in `[0, 1]`.
    /// @param outRad Output linear `RGB` radiance.
    /// @return True when `worldPos` lies inside `box`.
    [[nodiscard]] static bool trySample(const InteriorProbeBox& box, const Vec3& worldPos, const Vec3& normal,
        const Vec3& apertures, Vec3& outRad) noexcept
    {
        if ((!containsPoint(box, worldPos)) || (box.faces == nullptr) || (box.resolution == 0U)) {
            return false;
        }
        const Vec3 span { box.high.x - box.low.x, box.high.y - box.low.y, box.high.z - box.low.z };
        const Vec3 rel {
            clampLinearUnit((worldPos.x - box.low.x) / safeSpan(span.x)),
            clampLinearUnit((worldPos.y - box.low.y) / safeSpan(span.y)),
            clampLinearUnit((worldPos.z - box.low.z) / safeSpan(span.z)),
        };
        Vec3 rad { blendSixFaces(box, rel, normal) };
        applyExtinction(box, worldPos, span, rad);
        applyDaylightGains(box, apertures, rad);
        outRad = rad;
        return true;
    }

private:
    /// @brief Return positive span or `1.0F` fallback for degenerate boxes.
    /// @param v Raw span length.
    /// @return Safe positive divisor.
    [[nodiscard]] static constexpr float safeSpan(float v) noexcept
    {
        return (v > 1.0e-5F) ? v : 1.0F;
    }

    /// @brief Return whether `worldPos` lies within `[box.low, box.high]`.
    /// @param box Probe box.
    /// @param worldPos Query point.
    /// @return True when contained.
    [[nodiscard]] static constexpr bool containsPoint(const InteriorProbeBox& box, const Vec3& worldPos) noexcept
    {
        return (worldPos.x >= box.low.x) && (worldPos.x <= box.high.x) && (worldPos.y >= box.low.y)
            && (worldPos.y <= box.high.y) && (worldPos.z >= box.low.z) && (worldPos.z <= box.high.z);
    }

    /// @brief Blend all six probe faces by directional normal squared weights or spatial proximity.
    /// @param box Probe box.
    /// @param rel Normalised position inside box `[0, 1]^3`.
    /// @param normal Optional unit normal.
    /// @return Blended linear `RGB` radiance.
    [[nodiscard]] static Vec3 blendSixFaces(const InteriorProbeBox& box, const Vec3& rel, const Vec3& normal) noexcept
    {
        const Vec3 fNX { sampleFaceTexel(box, 0U, rel.z, rel.y) };
        const Vec3 fPX { sampleFaceTexel(box, 1U, 1.0F - rel.z, rel.y) };
        const Vec3 fNY { sampleFaceTexel(box, 2U, rel.x, rel.z) };
        const Vec3 fPY { sampleFaceTexel(box, 3U, rel.x, 1.0F - rel.z) };
        const Vec3 fNZ { sampleFaceTexel(box, 4U, 1.0F - rel.x, rel.y) };
        const Vec3 fPZ { sampleFaceTexel(box, 5U, rel.x, rel.y) };
        if (dotVec3(normal, normal) > 1.0e-6F) {
            const Vec3 un { normaliseVec3(normal) };
            const Vec3 xFace { (un.x < 0.0F) ? fNX : fPX };
            const Vec3 yFace { (un.y < 0.0F) ? fNY : fPY };
            const Vec3 zFace { (un.z < 0.0F) ? fNZ : fPZ };
            return (xFace * (un.x * un.x)) + (yFace * (un.y * un.y)) + (zFace * (un.z * un.z));
        }
        return ((fNX * (1.0F - rel.x)) + (fPX * rel.x) + (fNY * (1.0F - rel.y)) + (fPY * rel.y) + (fNZ * (1.0F - rel.z))
                   + (fPZ * rel.z))
            * (1.0F / 3.0F);
    }

    /// @brief Apply exponential interior extinction relative to box centre.
    /// @param box Probe box.
    /// @param worldPos Query position.
    /// @param span Box dimensions.
    /// @param rad Radiance attenuated in place.
    static void applyExtinction(const InteriorProbeBox& box, const Vec3& worldPos, const Vec3& span, Vec3& rad) noexcept
    {
        if ((box.extinction <= 0.0F) || (__builtin_isfinite(box.extinction) == 0)) {
            return;
        }
        const Vec3 d { worldPos - (box.low + (span * 0.5F)) };
        rad = rad * __builtin_expf(-box.extinction * __builtin_sqrtf(dotVec3(d, d)));
    }

    /// @brief Add optional three-aperture daylight gain contribution.
    /// @param box Probe box.
    /// @param apertures Aperture fractions in `[0, 1]`.
    /// @param rad Radiance updated in place.
    static void applyDaylightGains(const InteriorProbeBox& box, const Vec3& apertures, Vec3& rad) noexcept
    {
        if (box.daylightGains == nullptr) {
            return;
        }
        rad.x += box.daylightGains[0].x * clampLinearUnit(apertures.x);
        rad.y += box.daylightGains[0].y * clampLinearUnit(apertures.y);
        rad.z += box.daylightGains[0].z * clampLinearUnit(apertures.z);
    }
};

/// @brief Test whether a world point falls inside an interior box and return base radiance.
/// @param box Probe box to check.
/// @param worldPos Query position in metres.
/// @param apertures Three daylight aperture opening fractions.
/// @param outRad Output linear radiance when contained.
/// @return True when `worldPos` lies inside `box`.
/// @satisfies TEM-008-01
[[nodiscard]] inline bool trySampleBox(
    const InteriorProbeBox& box, const Vec3& worldPos, const Vec3& apertures, Vec3& outRad) noexcept
{
    return InteriorProbeSampler::trySample(box, worldPos, Vec3 {}, apertures, outRad);
}

/// @brief Sample the first containing interior probe with directional normal weights and vertical blending.
/// @param boxes Array of validated probe boxes.
/// @param count Number of boxes (`<= 8`).
/// @param worldPos Query position in metres.
/// @param normal Unit surface normal (zero selects proximity weighting).
/// @param apertures Opening fractions for three independent daylight apertures in `[0, 1]`.
/// @return Linear `RGB` radiance sample (zero when outside all boxes).
/// @satisfies TEM-008-01
[[nodiscard]] inline Vec3 sampleInteriorRadianceDirectional(const InteriorProbeBox* boxes, size_t count,
    const Vec3& worldPos, const Vec3& normal, const Vec3& apertures) noexcept
{
    if (boxes == nullptr) {
        return Vec3 {};
    }
    const size_t safeCount { (count > kMaxInteriorProbes) ? kMaxInteriorProbes : count };
    for (size_t i { 0U }; i < safeCount; ++i) {
        Vec3 rad {};
        if (!InteriorProbeSampler::trySample(boxes[i], worldPos, normal, apertures, rad)) {
            continue;
        }
        const uint32_t below { boxes[i].blendBelow };
        if ((below > 0U) && (below <= safeCount) && (boxes[below - 1U].faces != nullptr)) {
            const float spanY { boxes[i].high.y - boxes[i].low.y };
            const float hFrac { (spanY > 1.0e-5F) ? clampLinearUnit((worldPos.y - boxes[i].low.y) / spanY) : 1.0F };
            const float keep { 0.5F + (0.5F * hFrac) };
            const float take { 1.0F - keep };
            Vec3 lower {};
            if (!InteriorProbeSampler::trySample(boxes[below - 1U], worldPos, normal, apertures, lower)) {
                lower = InteriorProbeSampler::sampleFaceTexel(boxes[below - 1U], 0U, 0.5F, 0.5F);
            }
            rad = (rad * keep) + (lower * take);
        }
        return rad;
    }
    return Vec3 {};
}

/// @brief Sample the first containing interior probe with aperture daylight and vertical gap blending.
/// @param boxes Array of validated probe boxes.
/// @param count Number of boxes (`<= 8`).
/// @param worldPos Query position in metres.
/// @param apertures Opening fractions for three independent daylight apertures in `[0, 1]`.
/// @return Linear `RGB` radiance sample (zero when outside all boxes).
/// @satisfies TEM-008-01
[[nodiscard]] inline Vec3 sampleInteriorRadiance(
    const InteriorProbeBox* boxes, size_t count, const Vec3& worldPos, const Vec3& apertures) noexcept
{
    return sampleInteriorRadianceDirectional(boxes, count, worldPos, Vec3 {}, apertures);
}

/// @brief Bake six-face room diffuse transport using crossed-string form factors.
/// @param config Room geometry, resolution (`<= 4096`), reflectance, and bounce count.
/// @param directInput Direct irradiance per face (`6 * res * res`).
/// @param outFaces Output radiance buffer (`6 * res * res`).
/// @param capacity Element count of `directInput` and `outFaces`.
/// @return `Status::Ok` on success, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-008-02
[[nodiscard]] Status bakeInteriorFaces(
    const LightBakeConfig& config, const Vec3* directInput, Vec3* outFaces, size_t capacity) noexcept;

/// @brief Evaluate sky gradient, directional sun disc, and cloud cover along unit direction `dir`.
/// @param config Atmosphere settings.
/// @param dir Viewing direction vector.
/// @return Linear sky `RGB` radiance.
/// @satisfies TEM-008-03
[[nodiscard]] Vec3 evaluateSkyRadiance(const SkyAtmosphereConfig& config, const Vec3& dir) noexcept;

/// @brief Apply exponential distance haze to linear `RGB` radiance.
/// @param radiance Input scene radiance.
/// @param distanceM Distance from camera in metres.
/// @param config Atmosphere haze settings.
/// @return Hazed linear `RGB` radiance.
/// @satisfies TEM-008-03
[[nodiscard]] Vec3 applyDistanceHaze(const Vec3& radiance, float distanceM, const SkyAtmosphereConfig& config) noexcept;

/// @brief Shade multiscale water wave surface with shore-depth contact fade.
/// @param worldPos Surface world coordinates in metres.
/// @param timeS Simulation time in seconds.
/// @param waterDepthM Local water depth in metres.
/// @param shoreDepthM Shore contact fade distance in metres.
/// @return Linear-light water surface `RGBA` colour.
/// @satisfies TEM-008-04
[[nodiscard]] LinearRgba sampleWaterSurface(
    const Vec3& worldPos, float timeS, float waterDepthM, float shoreDepthM) noexcept;

/// @brief Evaluate wet-surface darkening and puddle reflectivity for a `RainCell`.
/// @param cell Local rain-catchment cell.
/// @param baseAlbedo Dry linear surface albedo.
/// @return Modified linear surface albedo after wetness and puddles.
/// @satisfies TEM-008-04
[[nodiscard]] Vec3 evaluateWetAndPuddle(const RainCell& cell, const Vec3& baseAlbedo) noexcept;

} // namespace temeraire
