#include "temeraire/InteriorProbe.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {
/// @brief Implement `sampleWaterSurface`.

LinearRgba sampleWaterSurface(const Vec3& worldPos, float timeS, float waterDepthM, float shoreDepthM) noexcept
{
    const float safeTime { (__builtin_isfinite(timeS) != 0) ? timeS : 0.0F };
    const float waveA { __builtin_sinf((worldPos.x * 1.3F) + (safeTime * 1.7F)) };
    const float waveB { __builtin_cosf((worldPos.z * 2.1F) - (safeTime * 1.2F)) };
    const float ripple { 0.5F + (0.25F * (waveA + waveB)) };
    float alpha { 0.85F };
    if ((shoreDepthM > 0.0F) && (__builtin_isfinite(waterDepthM) != 0)) {
        const float fade { clampLinearUnit(waterDepthM / shoreDepthM) };
        alpha = 0.25F + (0.60F * fade);
    }
    return LinearRgba {
        (0.03F + (0.04F * ripple)) * alpha,
        (0.14F + (0.08F * ripple)) * alpha,
        (0.24F + (0.12F * ripple)) * alpha,
        alpha,
    };
}
/// @brief Implement `evaluateWetAndPuddle`.

Vec3 evaluateWetAndPuddle(const RainCell& cell, const Vec3& baseAlbedo) noexcept
{
    if ((!(__builtin_isfinite(cell.waterMm) != 0)) || (cell.waterMm <= 0.0F)) {
        return baseAlbedo;
    }
    const bool sheltered { cell.coverM > cell.elevationM };
    if (sheltered) {
        return baseAlbedo;
    }
    const float wetness { clampLinearUnit(cell.waterMm / 4.0F) };
    const float darken { 1.0F - (0.35F * wetness) };
    const float puddle { (cell.waterMm >= 2.0F) ? clampLinearUnit((cell.waterMm - 2.0F) / 6.0F) : 0.0F };
    const Vec3 wetCol { baseAlbedo.x * darken, baseAlbedo.y * darken, baseAlbedo.z * darken };
    return Vec3 {
        (wetCol.x * (1.0F - (puddle * 0.25F))) + (0.18F * puddle * 0.25F),
        (wetCol.y * (1.0F - (puddle * 0.25F))) + (0.24F * puddle * 0.25F),
        (wetCol.z * (1.0F - (puddle * 0.25F))) + (0.32F * puddle * 0.25F),
    };
}

} // namespace temeraire
