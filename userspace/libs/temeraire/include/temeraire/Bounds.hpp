#pragma once

#include "temeraire/Math.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum supported horizontal canvas dimension in pixels (`4K` width).
/// @satisfies TEM-001-02
inline constexpr uint32_t kMaxCanvasWidth { 3840U };

/// @brief Maximum supported vertical canvas dimension in pixels (`4K` height).
/// @satisfies TEM-001-02
inline constexpr uint32_t kMaxCanvasHeight { 2160U };

/// @brief Deterministic status codes returned across all `Temeraire` operations.
/// @satisfies TEM-001-02
enum class Status : uint8_t {
    Ok = 0U, ///< Operation succeeded cleanly.
    InvalidArgument, ///< Parameter failed range, alignment, or finiteness validation.
    InvalidState, ///< Object or stack state disallowed the requested operation.
    OutOfBounds, ///< Coordinate, segment offset, or capacity limit exceeded.
    DeviceUnavailable, ///< Optional accelerator runtime or hardware device is absent.
    AllocationFailed, ///< Scratch or device buffer allocation failed cleanly.
};

/// @brief Validated drawable viewport dimensions in device pixels.
/// @satisfies TEM-001-02
struct ViewportBounds final {
    /// @brief Width in pixels in `[1, 3840]`.
    uint32_t width { 0U };
    /// @brief Height in pixels in `[1, 2160]`.
    uint32_t height { 0U };
};

/// @brief Compare two floats for exact numeric equality without direct equality operators.
/// @param a First scalar value.
/// @param b Second scalar value.
/// @return True when both values are equal and neither is `NaN`.
/// @satisfies TEM-001-02
[[nodiscard]] constexpr bool exactEqualFloat(float a, float b) noexcept
{
    return (a <= b) && (b <= a);
}

/// @brief Check whether every component of a `Vec3` is finite.
/// @param vec Vector to check.
/// @return True when X, Y, and Z are finite numbers.
/// @satisfies TEM-001-02
[[nodiscard]] inline bool isFiniteVec3(const Vec3& vec) noexcept
{
    return (__builtin_isfinite(vec.x) != 0) && (__builtin_isfinite(vec.y) != 0) && (__builtin_isfinite(vec.z) != 0);
}

/// @brief Check whether every element of a `Mat4` is finite.
/// @param mat Matrix to check.
/// @return True when all sixteen entries are finite numbers.
/// @satisfies TEM-001-02
[[nodiscard]] inline bool isFiniteMat4(const Mat4& mat) noexcept
{
    for (size_t i { 0U }; i < 16U; ++i) {
        if (!(__builtin_isfinite(mat.m[i]) != 0)) {
            return false;
        }
    }
    return true;
}

/// @brief Validate viewport width and height against `[1, 3840] x [1, 2160]`.
/// @param width Requested width in pixels.
/// @param height Requested height in pixels.
/// @param out Optional output receiving validated dimensions on success.
/// @return `Status::Ok` when valid, otherwise `Status::InvalidArgument` or `Status::OutOfBounds`.
/// @satisfies TEM-001-02
[[nodiscard]] inline Status validateViewport(int32_t width, int32_t height, ViewportBounds* out = nullptr) noexcept
{
    if ((width <= 0) || (height <= 0)) {
        return Status::InvalidArgument;
    }
    const uint32_t w { static_cast<uint32_t>(width) };
    const uint32_t h { static_cast<uint32_t>(height) };
    if ((w > kMaxCanvasWidth) || (h > kMaxCanvasHeight)) {
        return Status::OutOfBounds;
    }
    if (out != nullptr) {
        out->width  = w;
        out->height = h;
    }
    return Status::Ok;
}

/// @brief Check whether camera scalar fields (`verticalFovDeg`, near/far planes, aspect) are valid.
/// @param camera Candidate camera view.
/// @param aspect Drawable aspect ratio.
/// @return True when all scalars are finite and within valid ranges.
/// @satisfies TEM-001-02
[[nodiscard]] inline bool hasValidCameraScalars(const CameraView& camera, float aspect) noexcept
{
    const bool finite { (__builtin_isfinite(camera.verticalFovDeg) != 0) && (__builtin_isfinite(camera.nearPlaneM) != 0)
        && (__builtin_isfinite(camera.farPlaneM) != 0) && (__builtin_isfinite(aspect) != 0) };
    return finite && (aspect > 0.0F) && (camera.verticalFovDeg > 0.0F) && (camera.verticalFovDeg < 180.0F)
        && (camera.nearPlaneM > 0.0F) && (camera.farPlaneM > camera.nearPlaneM);
}

/// @brief Validate camera positions, up independence, field of view, and clipping distances.
/// @param camera Candidate camera view.
/// @param aspect Drawable aspect ratio (`width / height`).
/// @return `Status::Ok` when valid, otherwise `Status::InvalidArgument`.
/// @satisfies TEM-001-02
[[nodiscard]] inline Status validateCameraAxes(const CameraView& camera, float aspect) noexcept
{
    if (!isFiniteVec3(camera.eye) || !isFiniteVec3(camera.target) || !isFiniteVec3(camera.up)) {
        return Status::InvalidArgument;
    }
    if (!hasValidCameraScalars(camera, aspect)) {
        return Status::InvalidArgument;
    }
    const Vec3 forward { camera.target - camera.eye };
    const Vec3 right { crossVec3(forward, camera.up) };
    if ((dotVec3(forward, forward) <= 1.0e-12F) || (dotVec3(right, right) <= 1.0e-12F)) {
        return Status::InvalidArgument;
    }
    return Status::Ok;
}

} // namespace temeraire
