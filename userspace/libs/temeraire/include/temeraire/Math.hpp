#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>

/// @brief Sovereign hosted `C++23` two-dimensional and three-dimensional vector graphics library.
namespace temeraire {

/// @brief Mathematical ratio pi in single precision.
/// @satisfies TEM-001-01
inline constexpr float kPiF { 3.14159265358979323846F };

/// @brief Two-component single-precision vector.
/// @satisfies TEM-001-01
struct Vec2 final {
    /// @brief Horizontal component.
    float x { 0.0F };
    /// @brief Vertical component.
    float y { 0.0F };
};

/// @brief Three-component single-precision vector.
/// @satisfies TEM-001-01
struct Vec3 final {
    /// @brief X component in metres or normalised units.
    float x { 0.0F };
    /// @brief Y component in metres or normalised units.
    float y { 0.0F };
    /// @brief Z component in metres or normalised units.
    float z { 0.0F };

    /// @brief Add two vectors component-wise.
    /// @param other Right-hand vector operand.
    /// @return Component-wise sum.
    [[nodiscard]] constexpr Vec3 operator+(const Vec3& other) const noexcept
    {
        return Vec3 { x + other.x, y + other.y, z + other.z };
    }

    /// @brief Subtract another vector component-wise.
    /// @param other Right-hand vector operand.
    /// @return Component-wise difference.
    [[nodiscard]] constexpr Vec3 operator-(const Vec3& other) const noexcept
    {
        return Vec3 { x - other.x, y - other.y, z - other.z };
    }

    /// @brief Multiply all components by a scalar.
    /// @param scale Scalar factor.
    /// @return Scaled vector.
    [[nodiscard]] constexpr Vec3 operator*(float scale) const noexcept
    {
        return Vec3 { x * scale, y * scale, z * scale };
    }
};

/// @brief Four-component single-precision homogeneous vector.
/// @satisfies TEM-001-01
struct Vec4 final {
    /// @brief X component.
    float x { 0.0F };
    /// @brief Y component.
    float y { 0.0F };
    /// @brief Z component.
    float z { 0.0F };
    /// @brief Homogeneous W component.
    float w { 1.0F };
};

/// @brief Column-major four-by-four single-precision transformation matrix.
/// @satisfies TEM-001-01
struct Mat4 final {
    /// @brief Sixteen matrix entries stored column by column (`m[col * 4 + row]`).
    float m[16] {
        1.0F,
        0.0F,
        0.0F,
        0.0F,
        0.0F,
        1.0F,
        0.0F,
        0.0F,
        0.0F,
        0.0F,
        1.0F,
        0.0F,
        0.0F,
        0.0F,
        0.0F,
        1.0F,
    };

    /// @brief Construct the identity matrix.
    /// @return Identity four-by-four matrix.
    [[nodiscard]] static constexpr Mat4 identity() noexcept
    {
        return Mat4 {};
    }

    /// @brief Build a rotation matrix about the X axis from radians.
    /// @param rad Angle in radians.
    /// @return X-axis rotation matrix.
    [[nodiscard]] static inline Mat4 rotationX(float rad) noexcept
    {
        const float c { __builtin_cosf(rad) };
        const float s { __builtin_sinf(rad) };
        Mat4 r {};
        r.m[5]  = c;
        r.m[6]  = s;
        r.m[9]  = -s;
        r.m[10] = c;
        return r;
    }

    /// @brief Multiply this matrix by `rhs` using column-major composition.
    /// @param rhs Right-hand matrix operand.
    /// @return Matrix product `this * rhs`.
    [[nodiscard]] constexpr Mat4 operator*(const Mat4& rhs) const noexcept
    {
        Mat4 out {};
        for (size_t col { 0U }; col < 4U; ++col) {
            for (size_t row { 0U }; row < 4U; ++row) {
                float sum { 0.0F };
                for (size_t k { 0U }; k < 4U; ++k) {
                    sum += m[(k * 4U) + row] * rhs.m[(col * 4U) + k];
                }
                out.m[(col * 4U) + row] = sum;
            }
        }
        return out;
    }

    /// @brief Transform a homogeneous vector `vec`.
    /// @param vec Input homogeneous vector.
    /// @return Transformed vector `this * vec`.
    [[nodiscard]] constexpr Vec4 multiply(const Vec4& vec) const noexcept
    {
        return Vec4 {
            (m[0] * vec.x) + (m[4] * vec.y) + (m[8] * vec.z) + (m[12] * vec.w),
            (m[1] * vec.x) + (m[5] * vec.y) + (m[9] * vec.z) + (m[13] * vec.w),
            (m[2] * vec.x) + (m[6] * vec.y) + (m[10] * vec.z) + (m[14] * vec.w),
            (m[3] * vec.x) + (m[7] * vec.y) + (m[11] * vec.z) + (m[15] * vec.w),
        };
    }

    /// @brief Transform a three-dimensional point assuming `w = 1`.
    /// @param point Input point in local space.
    /// @return Transformed point.
    [[nodiscard]] constexpr Vec3 transformPoint(const Vec3& point) const noexcept
    {
        const Vec4 res { multiply(Vec4 { point.x, point.y, point.z, 1.0F }) };
        return Vec3 { res.x, res.y, res.z };
    }
};

/// @brief Compute the dot product of two three-component vectors.
/// @param a First vector operand.
/// @param b Second vector operand.
/// @return Scalar dot product.
/// @satisfies TEM-001-01
[[nodiscard]] constexpr float dotVec3(const Vec3& a, const Vec3& b) noexcept
{
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}

/// @brief Compute the cross product of two three-component vectors.
/// @param a First vector operand.
/// @param b Second vector operand.
/// @return Orthogonal vector `a x b`.
/// @satisfies TEM-001-01
[[nodiscard]] constexpr Vec3 crossVec3(const Vec3& a, const Vec3& b) noexcept
{
    return Vec3 {
        (a.y * b.z) - (a.z * b.y),
        (a.z * b.x) - (a.x * b.z),
        (a.x * b.y) - (a.y * b.x),
    };
}

/// @brief Normalise a vector safely, returning zero when length is tiny or non-finite.
/// @param vec Vector to normalise.
/// @return Unit-length vector or zero vector on degenerate input.
/// @satisfies TEM-001-01
[[nodiscard]] inline Vec3 normaliseVec3(const Vec3& vec) noexcept
{
    const float lenSq { dotVec3(vec, vec) };
    if ((!(__builtin_isfinite(lenSq) != 0)) || (lenSq <= 1.0e-12F)) {
        return Vec3 { 0.0F, 0.0F, 0.0F };
    }
    const float invLen { 1.0F / __builtin_sqrtf(lenSq) };
    return vec * invLen;
}

/// @brief Local pose describing translation, Euler angles, and positive per-axis scale.
/// @satisfies TEM-001-01
struct Transform3D final {
    /// @brief Local translation in metres.
    Vec3 position { 0.0F, 0.0F, 0.0F };
    /// @brief Euler angles in degrees applied in X, Y, Z order.
    Vec3 rotationDeg { 0.0F, 0.0F, 0.0F };
    /// @brief Per-axis scale multipliers.
    Vec3 scale { 1.0F, 1.0F, 1.0F };

    /// @brief Compose a model matrix applying scale, X/Y/Z Euler rotations, and translation.
    /// @return Object-to-world matrix.
    [[nodiscard]] inline Mat4 toMatrix() const noexcept
    {
        const float degToRad { kPiF / 180.0F };
        Mat4 s {};
        s.m[0]  = scale.x;
        s.m[5]  = scale.y;
        s.m[10] = scale.z;

        const float ry { rotationDeg.y * degToRad };
        const float cy { __builtin_cosf(ry) };
        const float sy { __builtin_sinf(ry) };
        Mat4 rY {};
        rY.m[0]  = cy;
        rY.m[2]  = -sy;
        rY.m[8]  = sy;
        rY.m[10] = cy;

        const float rz { rotationDeg.z * degToRad };
        const float cz { __builtin_cosf(rz) };
        const float sz { __builtin_sinf(rz) };
        Mat4 rZ {};
        rZ.m[0] = cz;
        rZ.m[1] = sz;
        rZ.m[4] = -sz;
        rZ.m[5] = cz;

        Mat4 t {};
        t.m[12] = position.x;
        t.m[13] = position.y;
        t.m[14] = position.z;
        return t * rZ * rY * Mat4::rotationX(rotationDeg.x * degToRad) * s;
    }
};

/// @brief Right-handed perspective camera parameters with positive Y pointing up.
/// @satisfies TEM-001-01
struct CameraView final {
    /// @brief Default near clipping distance in metres.
    static constexpr float kDefaultNearM { 0.03F };
    /// @brief Default far clipping distance in metres.
    static constexpr float kDefaultFarM { 2000.0F };

    /// @brief Camera optical centre in world metres.
    Vec3 eye { 5.0F, 4.0F, 7.0F };
    /// @brief Look-at target distinct from `eye`.
    Vec3 target { 0.0F, 0.0F, 0.0F };
    /// @brief Reference vertical vector independent of viewing direction.
    Vec3 up { 0.0F, 1.0F, 0.0F };
    /// @brief Vertical field of view in degrees.
    float verticalFovDeg { 55.0F };
    /// @brief Near clipping distance in metres.
    float nearPlaneM { kDefaultNearM };
    /// @brief Far clipping distance in metres.
    float farPlaneM { kDefaultFarM };

    /// @brief Build a right-handed world-to-eye view matrix from this camera.
    /// @return World-to-eye matrix.
    [[nodiscard]] inline Mat4 viewMatrix() const noexcept
    {
        const Vec3 forward { normaliseVec3(target - eye) };
        const Vec3 right { normaliseVec3(crossVec3(forward, up)) };
        const Vec3 trueUp { crossVec3(right, forward) };
        Mat4 view {};
        view.m[0]  = right.x;
        view.m[4]  = right.y;
        view.m[8]  = right.z;
        view.m[1]  = trueUp.x;
        view.m[5]  = trueUp.y;
        view.m[9]  = trueUp.z;
        view.m[2]  = -forward.x;
        view.m[6]  = -forward.y;
        view.m[10] = -forward.z;
        view.m[12] = -dotVec3(right, eye);
        view.m[13] = -dotVec3(trueUp, eye);
        view.m[14] = dotVec3(forward, eye);
        return view;
    }

    /// @brief Build a reversed-Z right-handed perspective projection mapping near to `1` and far to `0`.
    /// @param aspect Positive drawable width divided by height.
    /// @return Eye-to-clip matrix with reversed depth in `[0, w]`.
    [[nodiscard]] inline Mat4 reversedZProjection(float aspect) const noexcept
    {
        const float halfRad { (verticalFovDeg * kPiF) / 360.0F };
        const float focal { 1.0F / __builtin_tanf(halfRad) };
        const float nearM { nearPlaneM };
        const float farM { farPlaneM };
        const float invSpan { 1.0F / (farM - nearM) };
        Mat4 proj {};
        proj.m[0]  = focal / aspect;
        proj.m[5]  = focal;
        proj.m[10] = nearM * invSpan;
        proj.m[11] = -1.0F;
        proj.m[14] = (farM * nearM) * invSpan;
        proj.m[15] = 0.0F;
        return proj;
    }
};

} // namespace temeraire
