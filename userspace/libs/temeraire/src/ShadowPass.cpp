#include "temeraire/MaterialLibrary.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {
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
    const float u { ((worldPos.x - shadows.sunOriginM.x) / (shadows.sunExtentM * 2.0F)) + 0.5F };
    const float v { ((worldPos.z - shadows.sunOriginM.z) / (shadows.sunExtentM * 2.0F)) + 0.5F };
    if ((!(__builtin_isfinite(u) != 0)) || (!(__builtin_isfinite(v) != 0)) || (u < 0.0F) || (u >= 1.0F) || (v < 0.0F)
        || (v >= 1.0F)) {
        return 1.0F;
    }
    const uint32_t tx { static_cast<uint32_t>(u * static_cast<float>(shadows.sunSize)) };
    const uint32_t ty { static_cast<uint32_t>(v * static_cast<float>(shadows.sunSize)) };
    const size_t idx { (static_cast<size_t>(ty) * static_cast<size_t>(shadows.sunSize)) + static_cast<size_t>(tx) };
    return (receiverDepth <= (shadows.sunDepth[idx] + 0.002F)) ? 1.0F : 0.0F;
}

} // namespace temeraire
