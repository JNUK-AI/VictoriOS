#include "temeraire/MaterialLibrary.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Typed physically based rendering surface shader applying tangent normals, wetness, shadows, and probes.
/// @satisfies TEM-007-02
class SurfaceShader final {
public:
    /// @brief Evaluate the surface shader for one fragment.
    /// @param input Interpolated fragment attributes.
    /// @param ctx Active shading context.
    /// @return Premultiplied linear-light `RGBA` colour.
    [[nodiscard]] static LinearRgba shade(const FragmentInput3D& input, const ShadingContext& ctx) noexcept
    {
        MaterialSample mat {};
        uint32_t layerBit { 0U };
        bool isFoliage { false };
        if (ctx.materials != nullptr) {
            mat = sampleDetailLayer(*ctx.materials, input.detailLayer, input.uv);
            if ((input.detailLayer > 0U) && (input.detailLayer <= 32U)) {
                layerBit  = 1U << (input.detailLayer - 1U);
                isFoliage = (ctx.materials->foliageMask & layerBit) != 0U;
            }
        }
        if (isFoliage && (input.opacity < 0.5F)) {
            return LinearRgba { 0.0F, 0.0F, 0.0F, 0.0F };
        }
        Vec3 base { input.tint.x * mat.albedo.x, input.tint.y * mat.albedo.y, input.tint.z * mat.albedo.z };
        applyWetAndPuddleResponse(input.worldPos, ctx, layerBit, base, mat.roughness);
        const Vec3 normal { perturbNormal(input.normal, mat.tangentSlope) };
        const Vec3 viewDir { normaliseVec3(ctx.cameraPos - input.worldPos) };
        const Vec3 sunDir { normaliseVec3(ctx.sunDir) };
        const Vec3 halfVec { normaliseVec3(sunDir + viewDir) };
        const float nDotL { clampedDot(normal, sunDir) };
        const float nDotH { clampedDot(normal, halfVec) };
        const float spec { evaluateMicrofacetSpec(nDotH, mat.roughness) * (0.04F + (0.96F * mat.metallic)) };
        const float sunVis { evaluateSunVisibility(input.worldPos, ctx, sunDir) };
        const float ao { clampLinearUnit(ctx.ambientOcclusion) * clampLinearUnit(mat.visibility) };
        const Vec3 ambient { computeAmbientIrradiance(input.worldPos, normal, ctx, ao) };
        const float diffWeight { (1.0F - mat.metallic) * nDotL * sunVis };
        const Vec3 ptLight { accumulatePointLights(input, mat, normal, ctx, viewDir) };
        const Vec3 shaded {
            (base.x * (ambient.x + (ctx.sunRadiance.x * (diffWeight + (spec * sunVis))))) + ptLight.x,
            (base.y * (ambient.y + (ctx.sunRadiance.y * (diffWeight + (spec * sunVis))))) + ptLight.y,
            (base.z * (ambient.z + (ctx.sunRadiance.z * (diffWeight + (spec * sunVis))))) + ptLight.z,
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

private:
    /// @brief Evaluate `GGX`-like specular microfacet lobe bounded against energy blow-up.
    /// @param nDotH Clamped cosine between normal and half-vector.
    /// @param roughness Surface roughness in `[0.04, 1]`.
    /// @return Bounded non-negative specular intensity.
    [[nodiscard]] static float evaluateMicrofacetSpec(float nDotH, float roughness) noexcept
    {
        const float a { roughness * roughness };
        const float a2 { a * a };
        const float denom { (nDotH * nDotH * (a2 - 1.0F)) + 1.0F };
        const float raw { a2 / ((kPiF * denom * denom) + 1.0e-5F) };
        if (!(__builtin_isfinite(raw) != 0)) {
            return 0.0F;
        }
        return (raw > 8.0F) ? 8.0F : raw;
    }

    /// @brief Compute non-negative clamped dot product of two vectors.
    /// @param a First vector.
    /// @param b Second vector.
    /// @return Clamped dot product in `[0, 1]`.
    [[nodiscard]] static float clampedDot(const Vec3& a, const Vec3& b) noexcept
    {
        const float d { dotVec3(a, b) };
        return (d < 0.0F) ? 0.0F : ((d > 1.0F) ? 1.0F : d);
    }

    /// @brief Perturb geometric normal `baseN` with tangent-space slope via orthonormal `TBN`.
    /// @param baseN Interpolated surface normal.
    /// @param tangentSlope Decoded tangent-space slope (`{0, 0, 1}` is neutral).
    /// @return Normalised perturbed world-space normal.
    [[nodiscard]] static Vec3 perturbNormal(const Vec3& baseN, const Vec3& tangentSlope) noexcept
    {
        const Vec3 n { normaliseVec3(baseN) };
        if ((__builtin_fabsf(tangentSlope.x) <= 1.0e-4F) && (__builtin_fabsf(tangentSlope.y) <= 1.0e-4F)) {
            return n;
        }
        const Vec3 refUp { (__builtin_fabsf(n.y) < 0.99F) ? Vec3 { 0.0F, 1.0F, 0.0F } : Vec3 { 1.0F, 0.0F, 0.0F } };
        const Vec3 t { normaliseVec3(crossVec3(refUp, n)) };
        const Vec3 b { crossVec3(n, t) };
        return normaliseVec3((t * tangentSlope.x) + (b * tangentSlope.y) + (n * tangentSlope.z));
    }

    /// @brief Look up local `RainCell` from grid or synthesise uniform wetness.
    /// @param worldPos World receiver position in metres.
    /// @param ctx Active shading context.
    /// @param isPuddle True when puddle mask bit is set.
    /// @return Resolved `RainCell`.
    [[nodiscard]] static RainCell lookupRainCell(
        const Vec3& worldPos, const ShadingContext& ctx, bool isPuddle) noexcept
    {
        RainCell cell {};
        if (ctx.rainGrid == nullptr) {
            cell.waterMm = clampLinearUnit(ctx.wetness) * (isPuddle ? 8.0F : 4.0F);
            return cell;
        }
        const float gx { (worldPos.x - ctx.rainGridOriginM.x) * 2.0F };
        const float gz { (worldPos.z - ctx.rainGridOriginM.y) * 2.0F };
        if ((!(__builtin_isfinite(gx) != 0)) || (!(__builtin_isfinite(gz) != 0)) || (gx < 0.0F) || (gz < 0.0F)) {
            return cell;
        }
        const uint32_t cx { (gx >= static_cast<float>(kRainGridSide)) ? (kRainGridSide - 1U)
                                                                      : static_cast<uint32_t>(gx) };
        const uint32_t cz { (gz >= static_cast<float>(kRainGridSide)) ? (kRainGridSide - 1U)
                                                                      : static_cast<uint32_t>(gz) };
        return ctx.rainGrid[(static_cast<size_t>(cz) * static_cast<size_t>(kRainGridSide)) + cx];
    }

    /// @brief Darken albedo and lower roughness when `wetMask` or `puddleMask` applies.
    /// @param worldPos World receiver position in metres.
    /// @param ctx Shading context with material masks and rain state.
    /// @param layerBit One-hot detail-layer mask bit.
    /// @param base In/out base linear albedo.
    /// @param roughness In/out surface roughness.
    static void applyWetAndPuddleResponse(
        const Vec3& worldPos, const ShadingContext& ctx, uint32_t layerBit, Vec3& base, float& roughness) noexcept
    {
        if ((ctx.materials == nullptr) || (layerBit == 0U)) {
            return;
        }
        const bool isWet { (ctx.materials->wetMask & layerBit) != 0U };
        const bool isPuddle { (ctx.materials->puddleMask & layerBit) != 0U };
        if ((!isWet) && (!isPuddle)) {
            return;
        }
        const RainCell cell { lookupRainCell(worldPos, ctx, isPuddle) };
        if (cell.waterMm > 0.0F) {
            base = evaluateWetAndPuddle(cell, base);
            const float wetFrac { clampLinearUnit(cell.waterMm / 4.0F) };
            const float targetR { isPuddle ? 0.06F : 0.20F };
            roughness = (roughness * (1.0F - wetFrac)) + (targetR * wetFrac);
        }
    }

    /// @brief Combine pre-evaluated sun shadow factor with optional shadow map lookup.
    /// @param worldPos Receiver position in metres.
    /// @param ctx Shading context.
    /// @param sunDir Unit direction toward sun.
    /// @return Combined sun visibility factor in `[0, 1]`.
    [[nodiscard]] static float evaluateSunVisibility(
        const Vec3& worldPos, const ShadingContext& ctx, const Vec3& sunDir) noexcept
    {
        float sunVis { clampLinearUnit(ctx.shadowFactor) };
        if ((ctx.shadows != nullptr) && (ctx.shadows->sunDepth != nullptr) && (ctx.shadows->sunExtentM > 0.0F)) {
            const Vec3 rel { worldPos - ctx.shadows->sunOriginM };
            const float recD { 0.5F - (dotVec3(rel, sunDir) / (ctx.shadows->sunExtentM * 2.0F)) };
            sunVis *= sampleSunShadowVisibility(*ctx.shadows, worldPos, clampLinearUnit(recD));
        }
        return sunVis;
    }

    /// @brief Compute ambient irradiance combining base ambient occlusion term and optional interior probes.
    /// @param worldPos Receiver world position.
    /// @param normal Perturbed surface normal.
    /// @param ctx Shading context.
    /// @param ao Combined ambient occlusion factor.
    /// @return Ambient linear `RGB` irradiance.
    [[nodiscard]] static Vec3 computeAmbientIrradiance(
        const Vec3& worldPos, const Vec3& normal, const ShadingContext& ctx, float ao) noexcept
    {
        Vec3 amb { 0.18F * ao, 0.18F * ao, 0.18F * ao };
        if ((ctx.probes != nullptr) && (ctx.probeCount > 0U)) {
            const Vec3 probeRad { sampleInteriorRadianceDirectional(
                ctx.probes, ctx.probeCount, worldPos, normal, ctx.probeApertures) };
            amb = amb + (probeRad * ao);
        }
        return amb;
    }

    /// @brief Accumulate point-light diffuse, specular, retroreflection, and cube-shadow terms.
    /// @param input Fragment attributes.
    /// @param sample Decoded material sample.
    /// @param normal Perturbed world-space normal.
    /// @param ctx Shading context with lights.
    /// @param viewDir Unit vector from fragment toward camera.
    /// @return Accumulated point-light linear `RGB` contribution.
    [[nodiscard]] static Vec3 accumulatePointLights(const FragmentInput3D& input, const MaterialSample& sample,
        const Vec3& normal, const ShadingContext& ctx, const Vec3& viewDir) noexcept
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
            const float vis {
                (ctx.shadows != nullptr) ? samplePointShadowVisibility(*ctx.shadows, i, light, input.worldPos) : 1.0F
            };
            if (vis <= 0.0F) {
                continue;
            }
            const Vec3 lightDir { normaliseVec3(toLight) };
            const float atten { vis / (1.0F + distSq) };
            const float nDotL { clampedDot(normal, lightDir) };
            const float retro { clampedDot(viewDir, lightDir) * input.retroreflection };
            const float gain { (nDotL + retro) * atten };
            sum.x += light.radiance.x * sample.albedo.x * gain;
            sum.y += light.radiance.y * sample.albedo.y * gain;
            sum.z += light.radiance.z * sample.albedo.z * gain;
        }
        return sum;
    }
};

/// @brief Implement `shadeSurfaceSample`.
LinearRgba shadeSurfaceSample(const FragmentInput3D& input, const ShadingContext& ctx) noexcept
{
    return SurfaceShader::shade(input, ctx);
}

} // namespace temeraire
