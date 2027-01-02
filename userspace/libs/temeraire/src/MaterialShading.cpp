#include "temeraire/MaterialLibrary.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Evaluate `GGX`-like specular microfacet lobe bounded against energy blow-up.
/// @param nDotH Clamped cosine between normal and half-vector.
/// @param roughness Surface roughness in `[0.04, 1]`.
/// @return Bounded non-negative specular intensity.
/// @satisfies TEM-007-02
static float evaluateMicrofacetSpec(float nDotH, float roughness) noexcept
{
    const float a { roughness * roughness };
    const float a2 { a * a };
    const float denom { (nDotH * nDotH * (a2 - 1.0F)) + 1.0F };
    const float raw { a2 / (kPiF * denom * denom + 1.0e-5F) };
    if (!(__builtin_isfinite(raw) != 0)) {
        return 0.0F;
    }
    return (raw > 8.0F) ? 8.0F : raw;
}

/// @brief Compute non-negative clamped dot product of two vectors.
/// @param a First vector.
/// @param b Second vector.
/// @return Clamped dot product in `[0, 1]`.
/// @satisfies TEM-007-02
static float clampedDot(const Vec3& a, const Vec3& b) noexcept
{
    const float d { dotVec3(a, b) };
    return (d < 0.0F) ? 0.0F : ((d > 1.0F) ? 1.0F : d);
}

/// @brief Accumulate point-light diffuse, specular, and retroreflection contributions.
/// @param input Fragment attributes.
/// @param sample Decoded material sample.
/// @param ctx Shading context with lights.
/// @param viewDir Unit vector from fragment toward camera.
/// @return Accumulated point-light linear `RGB` contribution.
/// @satisfies TEM-007-02
static Vec3 accumulatePointLights(
    const FragmentInput3D& input, const MaterialSample& sample, const ShadingContext& ctx, const Vec3& viewDir) noexcept
{
    Vec3 sum {};
    const size_t safeCount { (ctx.lightCount > kMaxShadowPointLights) ? kMaxShadowPointLights : ctx.lightCount };
    for (size_t i { 0U }; i < safeCount; ++i) {
        const PointLightInput& light { ctx.lights[i] };
        const Vec3 toLight { light.position - input.worldPos };
        const float distSq { dotVec3(toLight, toLight) };
        const float maxDist { (light.rangeM > 0.1F) ? light.rangeM : 0.1F };
        if (distSq >= (maxDist * maxDist)) {
            continue;
        }
        const Vec3 lightDir { normaliseVec3(toLight) };
        const float atten { 1.0F / (1.0F + distSq) };
        const float nDotL { clampedDot(input.normal, lightDir) };
        const float retro { clampedDot(viewDir, lightDir) * input.retroreflection };
        const float gain { (nDotL + retro) * atten };
        sum.x += light.radiance.x * sample.albedo.x * gain;
        sum.y += light.radiance.y * sample.albedo.y * gain;
        sum.z += light.radiance.z * sample.albedo.z * gain;
    }
    return sum;
}
/// @brief Implement `shadeSurfaceSample`.

LinearRgba shadeSurfaceSample(const FragmentInput3D& input, const ShadingContext& ctx) noexcept
{
    MaterialSample mat {};
    bool isFoliage { false };
    if (ctx.materials != nullptr) {
        mat = sampleDetailLayer(*ctx.materials, input.detailLayer, input.uv);
        if ((input.detailLayer > 0U) && (input.detailLayer <= 32U)) {
            const uint32_t bit { 1U << (input.detailLayer - 1U) };
            isFoliage = (ctx.materials->foliageMask & bit) != 0U;
        }
    }
    if (isFoliage && (input.opacity < 0.5F)) {
        return LinearRgba { 0.0F, 0.0F, 0.0F, 0.0F };
    }
    const Vec3 base { input.tint.x * mat.albedo.x, input.tint.y * mat.albedo.y, input.tint.z * mat.albedo.z };
    const Vec3 viewDir { normaliseVec3(ctx.cameraPos - input.worldPos) };
    const Vec3 sunDir { normaliseVec3(ctx.sunDir) };
    const Vec3 halfVec { normaliseVec3(sunDir + viewDir) };
    const float nDotL { clampedDot(input.normal, sunDir) };
    const float nDotH { clampedDot(input.normal, halfVec) };
    const float spec { evaluateMicrofacetSpec(nDotH, mat.roughness) * (0.04F + (0.96F * mat.metallic)) };
    const float sunVis { clampLinearUnit(ctx.shadowFactor) };
    const float ao { clampLinearUnit(ctx.ambientOcclusion) * clampLinearUnit(mat.visibility) };
    const float diffWeight { (1.0F - mat.metallic) * nDotL * sunVis };
    const Vec3 ptLight { accumulatePointLights(input, mat, ctx, viewDir) };
    const Vec3 shaded {
        (base.x * ((0.18F * ao) + (ctx.sunRadiance.x * (diffWeight + (spec * sunVis))))) + ptLight.x,
        (base.y * ((0.18F * ao) + (ctx.sunRadiance.y * (diffWeight + (spec * sunVis))))) + ptLight.y,
        (base.z * ((0.18F * ao) + (ctx.sunRadiance.z * (diffWeight + (spec * sunVis))))) + ptLight.z,
    };
    const float unlitBlend { clampLinearUnit(input.unlit + (input.switched * clampLinearUnit(ctx.lampPower))) };
    const float invUnlit { 1.0F - unlitBlend };
    const float alpha { clampLinearUnit(input.opacity) };
    return LinearRgba {
        ((shaded.x * invUnlit) + (base.x * unlitBlend)) * alpha,
        ((shaded.y * invUnlit) + (base.y * unlitBlend)) * alpha,
        ((shaded.z * invUnlit) + (base.z * unlitBlend)) * alpha,
        alpha,
    };
}

} // namespace temeraire
