#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/InteriorProbe.hpp"
#include "temeraire/Math.hpp"
#include "temeraire/Mesh3D.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum point lights tracked for omnidirectional shadows.
/// @satisfies TEM-007-03
inline constexpr size_t kMaxShadowPointLights { 8U };

/// @brief One repeating square physically based material detail tile (`Orion` layout).
/// @satisfies TEM-007-01
struct DetailLayerView final {
    /// @brief Display `RGB` multiplier (`128` neutral) and roughness (`255` neutral).
    const Rgba8* colour { nullptr };
    /// @brief Tangent slopes (`128` flat), metallic fraction, and visibility (`255` open).
    const Rgba8* response { nullptr };
};

/// @brief Sampled decoded material properties for one shading evaluation.
/// @satisfies TEM-007-01
struct MaterialSample final {
    /// @brief Linear albedo multiplier.
    Vec3 albedo { 1.0F, 1.0F, 1.0F };
    /// @brief Surface roughness in `[0.04, 1]`.
    float roughness { 1.0F };
    /// @brief Tangent-space perturbation normal `(x, y, z)`.
    Vec3 tangentSlope { 0.0F, 0.0F, 1.0F };
    /// @brief Metallic fraction in `[0, 1]`.
    float metallic { 0.0F };
    /// @brief Local ambient visibility in `[0, 1]`.
    float visibility { 1.0F };
};

/// @brief Immutable repeating material layer library view.
/// @satisfies TEM-007-01
struct MaterialLibraryView final {
    /// @brief Square texel edge length (`> 0`).
    uint32_t texelSize { 0U };
    /// @brief Number of detail layers.
    size_t layerCount { 0U };
    /// @brief Layer descriptors (`layer 1` is index `0`).
    const DetailLayerView* layers { nullptr };
    /// @brief Bitmask opting layers into masked foliage coverage.
    uint32_t foliageMask { 0U };
    /// @brief Bitmask opting layers into wet surface response.
    uint32_t wetMask { 0U };
    /// @brief Bitmask opting layers into rain puddle response.
    uint32_t puddleMask { 0U };
};

/// @brief Point light descriptor feeding shading and omnidirectional shadow maps.
/// @satisfies TEM-007-03
struct PointLightInput final {
    /// @brief World-space light position in metres.
    Vec3 position {};
    /// @brief Linear emitted `RGB` colour and intensity.
    Vec3 radiance { 1.0F, 1.0F, 1.0F };
    /// @brief Unit beam direction for spotlights.
    Vec3 direction { 0.0F, -1.0F, 0.0F };
    /// @brief Maximum illumination range in metres.
    float rangeM { 20.0F };
};

/// @brief Forward declaration of `ShadowMapSet` for `ShadingContext` pointer field.
struct ShadowMapSet;

/// @brief Complete shading context passed to the typed physically based surface shader.
/// @satisfies TEM-007-02
struct ShadingContext final {
    /// @brief Optional material library view.
    const MaterialLibraryView* materials { nullptr };
    /// @brief Unit vector toward the directional sun.
    Vec3 sunDir { 0.4F, 0.8F, 0.4F };
    /// @brief Linear directional sun radiance.
    Vec3 sunRadiance { 1.0F, 0.96F, 0.90F };
    /// @brief Camera optical centre in world metres.
    Vec3 cameraPos { 5.0F, 4.0F, 7.0F };
    /// @brief Shared lamp power multiplier for switched lenses.
    float lampPower { 1.0F };
    /// @brief Active point lights (`<= 8`).
    size_t lightCount { 0U };
    /// @brief Array of active point lights.
    PointLightInput lights[kMaxShadowPointLights] {};
    /// @brief Pre-evaluated directional sun shadow factor in `[0, 1]`.
    float shadowFactor { 1.0F };
    /// @brief Pre-evaluated ambient occlusion factor in `[0, 1]`.
    float ambientOcclusion { 1.0F };
    /// @brief Optional `128x128` rain-catchment grid at `0.5 m` cell spacing.
    const RainCell* rainGrid { nullptr };
    /// @brief World-space `(x, z)` origin of cell `(0, 0)` in `rainGrid`.
    Vec2 rainGridOriginM { -32.0F, -32.0F };
    /// @brief Uniform wetness fallback in `[0, 1]` when `rainGrid` is null.
    float wetness { 0.0F };
    /// @brief Optional shadow map set sampled dynamically per fragment.
    const ShadowMapSet* shadows { nullptr };
    /// @brief Optional interior irradiance probes.
    const InteriorProbeBox* probes { nullptr };
    /// @brief Active probe count (`<= 8`).
    size_t probeCount { 0U };
    /// @brief Daylight aperture opening fractions in `[0, 1]`.
    Vec3 probeApertures {};
};

/// @brief Directional and omnidirectional shadow-map buffer descriptors.
/// @satisfies TEM-007-03
struct ShadowMapSet final {
    /// @brief Sun shadow map square edge length in texels.
    uint32_t sunSize { 0U };
    /// @brief Sun shadow orthographic half-extent in metres.
    float sunExtentM { 20.0F };
    /// @brief Snapped texel-stabilised sun shadow centre in world metres.
    Vec3 sunOriginM {};
    /// @brief Directional sun depth buffer (`sunSize * sunSize`).
    float* sunDepth { nullptr };
    /// @brief Point-light face resolution in texels.
    uint32_t pointFaceSize { 0U };
    /// @brief Omnidirectional shadow depths (`lightCount * 6 * faceSize * faceSize`).
    float* pointDepths { nullptr };
    /// @brief Spatial downlight occupancy lookup cell count.
    uint32_t downlightCount { 0U };
    /// @brief Unit vector toward the directional sun (vertical default matches top-down projection).
    Vec3 sunDir { 0.0F, 1.0F, 0.0F };
};

/// @brief Half-resolution ambient occlusion and bounced colour output view.
/// @satisfies TEM-007-04
struct OcclusionOutput final {
    /// @brief Half-resolution width `(w + 1) / 2`.
    uint32_t width { 0U };
    /// @brief Half-resolution height `(h + 1) / 2`.
    uint32_t height { 0U };
    /// @brief Estimated visibility factor per half-res texel in `[0, 1]`.
    float* visibility { nullptr };
    /// @brief Estimated short-range bounced `RGB` tint per half-res texel.
    Vec3* bounceTint { nullptr };
    /// @brief Element capacity of `visibility` and `bounceTint`.
    size_t capacity { 0U };
};

/// @brief Validate square repeating detail layer buffers and non-null pointers.
/// @param library Material library view to check.
/// @return `Status::Ok` when valid, otherwise `Status::InvalidArgument`.
/// @satisfies TEM-007-01
[[nodiscard]] inline Status validateMaterialLibrary(const MaterialLibraryView& library) noexcept
{
    if ((library.layerCount == 0U) && (library.layers == nullptr)) {
        return Status::Ok;
    }
    if ((library.texelSize == 0U) || (library.texelSize > 4096U) || (library.layers == nullptr)) {
        return Status::InvalidArgument;
    }
    for (size_t i { 0U }; i < library.layerCount; ++i) {
        if ((library.layers[i].colour == nullptr) || (library.layers[i].response == nullptr)) {
            return Status::InvalidArgument;
        }
    }
    return Status::Ok;
}

/// @brief Sample a repeating detail layer with `128`-neutral colour/slope and `255`-neutral roughness.
/// @param library Material library view.
/// @param oneBasedLayer One-based layer index (zero returns neutral defaults).
/// @param uv Repeating `UV` coordinate in tiles.
/// @return Decoded `MaterialSample`.
/// @satisfies TEM-007-01
[[nodiscard]] inline MaterialSample sampleDetailLayer(
    const MaterialLibraryView& library, uint32_t oneBasedLayer, const Vec2& uv) noexcept
{
    MaterialSample out {};
    if ((oneBasedLayer == 0U) || (oneBasedLayer > library.layerCount) || (library.texelSize == 0U)
        || (library.layers == nullptr)) {
        return out;
    }
    const DetailLayerView& layer { library.layers[oneBasedLayer - 1U] };
    if ((layer.colour == nullptr) || (layer.response == nullptr)) {
        return out;
    }
    if ((!(__builtin_isfinite(uv.x) != 0)) || (!(__builtin_isfinite(uv.y) != 0))) {
        return out;
    }
    const float fu { uv.x - __builtin_floorf(uv.x) };
    const float fv { uv.y - __builtin_floorf(uv.y) };
    const float maxCoord { static_cast<float>(library.texelSize - 1U) };
    const uint32_t tx { static_cast<uint32_t>(clampLinearUnit(fu) * maxCoord) };
    const uint32_t ty { static_cast<uint32_t>(clampLinearUnit(fv) * maxCoord) };
    const size_t idx { (static_cast<size_t>(ty) * static_cast<size_t>(library.texelSize)) + static_cast<size_t>(tx) };
    const Rgba8 col { layer.colour[idx] };
    const Rgba8 resp { layer.response[idx] };
    out.albedo = Vec3 {
        static_cast<float>(col.r) / 128.0F,
        static_cast<float>(col.g) / 128.0F,
        static_cast<float>(col.b) / 128.0F,
    };
    const float roughRaw { static_cast<float>(col.a) / 255.0F };
    out.roughness    = (roughRaw < 0.04F) ? 0.04F : roughRaw;
    out.tangentSlope = normaliseVec3(Vec3 {
        (static_cast<float>(resp.r) - 128.0F) / 128.0F,
        (static_cast<float>(resp.g) - 128.0F) / 128.0F,
        1.0F,
    });
    out.metallic     = static_cast<float>(resp.b) / 255.0F;
    out.visibility   = static_cast<float>(resp.a) / 255.0F;
    return out;
}

/// @brief Evaluate the typed physically based surface shader for one fragment.
/// @param input Perspective-interpolated fragment attributes.
/// @param ctx Shading context with material library and active lights.
/// @return Linear-light `RGBA` colour.
/// @satisfies TEM-007-02
[[nodiscard]] LinearRgba shadeSurfaceSample(const FragmentInput3D& input, const ShadingContext& ctx) noexcept;

/// @brief Snap a directional shadow origin to exact shadow-map texel increments.
/// @param targetPos Unsnapped world focus point.
/// @param sunSize Shadow map width in texels.
/// @param extentM Orthographic half-extent in metres.
/// @return Texel-stabilised shadow origin in world metres.
/// @satisfies TEM-007-03
[[nodiscard]] Vec3 snapSunShadowOrigin(const Vec3& targetPos, uint32_t sunSize, float extentM) noexcept;

/// @brief Clear and populate directional sun and point-light shadow depths from casters.
/// @param shadows Shadow map buffers to populate.
/// @param lights Active point lights (`<= 8`).
/// @param lightCount Number of active point lights.
/// @return `Status::Ok` on success, otherwise `Status::InvalidArgument`.
/// @satisfies TEM-007-03
[[nodiscard]] Status clearAndPrepareShadows(
    ShadowMapSet& shadows, const PointLightInput* lights, size_t lightCount) noexcept;

/// @brief Query directional sun shadow visibility (`1` lit, `0` occluded) at `worldPos`.
/// @param shadows Prepared sun shadow map set.
/// @param worldPos World receiver position in metres.
/// @param receiverDepth Depth in shadow space `[0, 1]`.
/// @return Visibility factor in `[0, 1]`.
/// @satisfies TEM-007-03
[[nodiscard]] float sampleSunShadowVisibility(
    const ShadowMapSet& shadows, const Vec3& worldPos, float receiverDepth) noexcept;

/// @brief Clear shadow maps and rasterise opaque mesh casters into sun and point-light depth buffers.
/// @param shadows Target shadow map buffers.
/// @param draws Scene draw submissions.
/// @param drawCount Number of entries in `draws`.
/// @param lights Active point lights (`<= 8`).
/// @param lightCount Number of active point lights.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-007-03
[[nodiscard]] Status rasteriseShadowCasters(ShadowMapSet& shadows, const DrawSubmission3D* draws, size_t drawCount,
    const PointLightInput* lights, size_t lightCount) noexcept;

/// @brief Query omnidirectional cube-map shadow visibility (`1` lit, `0` occluded) for one point light.
/// @param shadows Prepared shadow map set.
/// @param lightIndex Light index in `[0, 7]`.
/// @param light Point light descriptor.
/// @param worldPos Receiver world position in metres.
/// @return Visibility factor in `[0, 1]`.
/// @satisfies TEM-007-03
[[nodiscard]] float samplePointShadowVisibility(
    const ShadowMapSet& shadows, size_t lightIndex, const PointLightInput& light, const Vec3& worldPos) noexcept;

/// @brief Compute half-resolution ambient visibility and short-range bounced colour.
/// @param target Bound render target providing depth and colour attachments.
/// @param out Half-resolution occlusion output buffers.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-007-04
[[nodiscard]] Status evaluateHalfResOcclusion(const RenderTarget& target, OcclusionOutput& out) noexcept;

} // namespace temeraire
