#include "temeraire/InteriorProbe.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {
/// @brief Implement `evaluateSkyRadiance`.

Vec3 evaluateSkyRadiance(const SkyAtmosphereConfig& config, const Vec3& dir) noexcept
{
    const Vec3 unitDir { normaliseVec3(dir) };
    const Vec3 sunDir { normaliseVec3(config.sunDirection) };
    const float upFactor { clampLinearUnit(unitDir.y) };
    const float invUp { 1.0F - upFactor };
    const float cloud { clampLinearUnit(config.cloudCover) };
    Vec3 sky {
        (config.horizonColour.x * invUp) + (config.zenithColour.x * upFactor),
        (config.horizonColour.y * invUp) + (config.zenithColour.y * upFactor),
        (config.horizonColour.z * invUp) + (config.zenithColour.z * upFactor),
    };
    const float cloudLum { (sky.x + sky.y + sky.z) * 0.333333F };
    sky.x = (sky.x * (1.0F - cloud)) + (cloudLum * cloud);
    sky.y = (sky.y * (1.0F - cloud)) + (cloudLum * cloud);
    sky.z = (sky.z * (1.0F - cloud)) + (cloudLum * cloud);
    const float sunCos { dotVec3(unitDir, sunDir) };
    if (sunCos > 0.995F) {
        const float disc { ((sunCos - 0.995F) / 0.005F) * (1.0F - (cloud * 0.8F)) };
        sky.x += disc * 4.0F;
        sky.y += disc * 3.7F;
        sky.z += disc * 3.0F;
    }
    return sky;
}
/// @brief Implement `applyDistanceHaze`.

Vec3 applyDistanceHaze(const Vec3& radiance, float distanceM, const SkyAtmosphereConfig& config) noexcept
{
    if ((!(__builtin_isfinite(distanceM) != 0)) || (distanceM <= 0.0F) || (config.hazeDistanceM <= 1.0F)) {
        return radiance;
    }
    const float transmit { __builtin_expf(-distanceM / config.hazeDistanceM) };
    const float haze { 1.0F - clampLinearUnit(transmit) };
    return Vec3 {
        (radiance.x * transmit) + (config.horizonColour.x * haze),
        (radiance.y * transmit) + (config.horizonColour.y * haze),
        (radiance.z * transmit) + (config.horizonColour.z * haze),
    };
}

} // namespace temeraire
