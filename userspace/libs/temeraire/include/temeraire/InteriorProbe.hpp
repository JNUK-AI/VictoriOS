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
    const bool inside { (worldPos.x >= box.low.x) && (worldPos.x <= box.high.x) && (worldPos.y >= box.low.y)
        && (worldPos.y <= box.high.y) && (worldPos.z >= box.low.z) && (worldPos.z <= box.high.z) };
    if ((!inside) || (box.faces == nullptr) || (box.resolution == 0U)) {
        return false;
    }
    Vec3 rad { box.faces[0] };
    if (box.daylightGains != nullptr) {
        rad.x += box.daylightGains[0].x * clampLinearUnit(apertures.x);
        rad.y += box.daylightGains[0].y * clampLinearUnit(apertures.y);
        rad.z += box.daylightGains[0].z * clampLinearUnit(apertures.z);
    }
    outRad = rad;
    return true;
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
    const size_t safeCount { (count > kMaxInteriorProbes) ? kMaxInteriorProbes : count };
    for (size_t i { 0U }; i < safeCount; ++i) {
        Vec3 rad {};
        if (!trySampleBox(boxes[i], worldPos, apertures, rad)) {
            continue;
        }
        const uint32_t below { boxes[i].blendBelow };
        if ((below > 0U) && (below <= safeCount) && (boxes[below - 1U].faces != nullptr)) {
            const float hFrac { clampLinearUnit((worldPos.y - boxes[i].low.y) / (boxes[i].high.y - boxes[i].low.y)) };
            const float keep { 0.5F + (0.5F * hFrac) };
            const float take { 1.0F - keep };
            const Vec3 lower { boxes[below - 1U].faces[0] };
            rad = Vec3 { (rad.x * keep) + (lower.x * take), (rad.y * keep) + (lower.y * take),
                (rad.z * keep) + (lower.z * take) };
        }
        return rad;
    }
    return Vec3 {};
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
