#include "temeraire/InteriorProbe.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Compute Hottel crossed-string form factor between two parallel unit strips.
/// @param widthM Room width in metres.
/// @param heightM Ceiling height in metres.
/// @return Symmetric diffuse view factor in `[0, 1]`.
/// @satisfies TEM-008-02
static float crossedStringFormFactor(float widthM, float heightM) noexcept
{
    const float diag { __builtin_sqrtf((widthM * widthM) + (heightM * heightM)) };
    const float factor { (diag - heightM) / (widthM + 1.0e-5F) };
    return clampLinearUnit(factor);
}

/// @brief Average `RGB` radiance across one baked square room face.
/// @param faces Full six-face buffer.
/// @param faceIndex Face index in `[0, 5]`.
/// @param faceTexels Number of texels per face (`res * res`).
/// @return Mean linear `RGB` radiance on that face.
/// @satisfies TEM-008-02
static Vec3 meanFaceRadiance(const Vec3* faces, size_t faceIndex, size_t faceTexels) noexcept
{
    Vec3 sum {};
    const size_t base { faceIndex * faceTexels };
    for (size_t i { 0U }; i < faceTexels; ++i) {
        sum.x += faces[base + i].x;
        sum.y += faces[base + i].y;
        sum.z += faces[base + i].z;
    }
    const float inv { 1.0F / static_cast<float>(faceTexels) };
    return Vec3 { sum.x * inv, sum.y * inv, sum.z * inv };
}

/// @brief Perform one crossed-string diffuse radiosity exchange across all six faces.
/// @param config Room bake configuration.
/// @param directInput Original direct irradiance buffer.
/// @param outFaces Output radiance buffer updated in place.
/// @param ff Symmetric crossed-string form factor.
/// @satisfies TEM-008-02
static void applyBouncePass(const LightBakeConfig& config, const Vec3* directInput, Vec3* outFaces, float ff) noexcept
{
    const size_t faceTexels { static_cast<size_t>(config.resolution) * static_cast<size_t>(config.resolution) };
    Vec3 means[6] {};
    Vec3 sum {};
    for (size_t f { 0U }; f < 6U; ++f) {
        means[f] = meanFaceRadiance(outFaces, f, faceTexels);
        sum.x += means[f].x;
        sum.y += means[f].y;
        sum.z += means[f].z;
    }
    const float scale { ff / 6.0F };
    const Vec3 avgBounce { sum.x * scale, sum.y * scale, sum.z * scale };
    for (size_t f { 0U }; f < 6U; ++f) {
        const Vec3 refl { (f == 2U) ? config.floorReflectance : config.wallReflectance };
        const size_t base { f * faceTexels };
        for (size_t i { 0U }; i < faceTexels; ++i) {
            outFaces[base + i].x = directInput[base + i].x + (avgBounce.x * refl.x);
            outFaces[base + i].y = directInput[base + i].y + (avgBounce.y * refl.y);
            outFaces[base + i].z = directInput[base + i].z + (avgBounce.z * refl.z);
        }
    }
}
/// @brief Compute area-weighted 3D crossed-string form factor for a rectangular room.
/// @param widthM Room floor width in metres.
/// @param depthM Room floor depth in metres.
/// @param heightM Ceiling height in metres.
/// @return Symmetric diffuse view factor in `[0, 1]`.
/// @satisfies TEM-008-02
static float roomFormFactor3D(float widthM, float depthM, float heightM) noexcept
{
    const float fx { crossedStringFormFactor(depthM, widthM) };
    const float fy { crossedStringFormFactor(widthM, heightM) };
    const float fz { crossedStringFormFactor(heightM, depthM) };
    const float aX { depthM * heightM };
    const float aY { widthM * depthM };
    const float aZ { widthM * heightM };
    const float totalA { aX + aY + aZ };
    return (totalA > 1.0e-5F) ? clampLinearUnit(((fx * aX) + (fy * aY) + (fz * aZ)) / totalA) : 0.0F;
}

/// @brief Implement `bakeInteriorFaces`.
Status bakeInteriorFaces(
    const LightBakeConfig& config, const Vec3* directInput, Vec3* outFaces, size_t capacity) noexcept
{
    const bool validDims { (config.widthM > 0.0F) && (config.depthM > 0.0F) && (config.heightM > 0.0F)
        && (config.resolution >= 1U) && (config.resolution <= kMaxBakeResolution) };
    if ((!validDims) || (directInput == nullptr) || (outFaces == nullptr) || (config.bounces > 8U)) {
        return Status::InvalidArgument;
    }
    const uint64_t total64 { static_cast<uint64_t>(config.resolution) * static_cast<uint64_t>(config.resolution)
        * 6ULL };
    if (static_cast<uint64_t>(capacity) < total64) {
        return Status::OutOfBounds;
    }
    const size_t total { static_cast<size_t>(total64) };
    for (size_t i { 0U }; i < total; ++i) {
        outFaces[i] = directInput[i];
    }
    const float ff { roomFormFactor3D(config.widthM, config.depthM, config.heightM) };
    for (uint32_t bounce { 0U }; bounce < config.bounces; ++bounce) {
        applyBouncePass(config, directInput, outFaces, ff);
    }
    return Status::Ok;
}

} // namespace temeraire
