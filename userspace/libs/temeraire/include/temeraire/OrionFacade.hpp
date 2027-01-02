#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/InteriorProbe.hpp"
#include "temeraire/MaterialLibrary.hpp"
#include "temeraire/Math.hpp"
#include "temeraire/Mesh3D.hpp"
#include "temeraire/Picking3D.hpp"
#include "temeraire/RenderTarget.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Header-clean scene frame submission mirroring `Orion` `Frame` semantics.
/// @satisfies TEM-010-02
struct SceneFrame3D final {
    /// @brief Active perspective camera view.
    CameraView view {};
    /// @brief Submitted opaque and translucent object draws.
    const DrawSubmission3D* draws { nullptr };
    /// @brief Number of entries in `draws`.
    size_t drawCount { 0U };
    /// @brief Shading and lighting context.
    ShadingContext shading {};
    /// @brief Optional sky and atmosphere configuration.
    SkyAtmosphereConfig sky {};
    /// @brief Optional through-scene inspection layer.
    InspectionLayerView inspection {};
    /// @brief Optional editor ground grid and selection highlight settings.
    EditorOverlayConfig overlay {};
};

/// @brief Header-clean offscreen `Orion` renderer facade with zero external graphics dependencies.
/// @satisfies TEM-010-02
class RendererFacade final {
public:
    /// @brief Default multisample count matching `Orion` `Renderer::defaultSamples`.
    static constexpr uint32_t kDefaultSamples { 4U };

    /// @brief Construct an unbound renderer facade requesting `4x` multisampling.
    RendererFacade() noexcept = default;

    /// @brief Bind caller-provided target attachment storage for offscreen rendering.
    /// @param viewport Desired viewport bounds.
    /// @param arena Non-owning backing attachment buffers.
    /// @return `Status::Ok` when bound cleanly, otherwise error status.
    [[nodiscard]] Status bindTarget(const ViewportBounds& viewport, const AttachmentArena& arena) noexcept
    {
        return m_target.bind(viewport, m_samples, arena);
    }

    /// @brief Select `MSAA` sample count (`2`, `4`, or `8`, capped at `maxSamples()`).
    /// @param count Requested samples per pixel.
    /// @return `Status::Ok` when updated, or `Status::InvalidArgument` leaving prior setting intact.
    [[nodiscard]] Status setSamples(uint32_t count) noexcept
    {
        if ((count != 2U) && (count != 4U) && (count != 8U)) {
            return Status::InvalidArgument;
        }
        const uint32_t effective { (count > m_maxSamples) ? m_maxSamples : count };
        if (m_target.isBound()) {
            const Status st { m_target.setSamples(effective) };
            if (st != Status::Ok) {
                return st;
            }
        }
        m_samples = effective;
        return Status::Ok;
    }

    /// @brief Query active multisample count.
    /// @return Samples per pixel.
    [[nodiscard]] uint32_t samples() const noexcept
    {
        return m_samples;
    }

    /// @brief Query highest supported multisample count (`2`, `4`, or `8`, or `1`).
    /// @return Device sample cap.
    [[nodiscard]] uint32_t maxSamples() const noexcept
    {
        return m_maxSamples;
    }

    /// @brief Render one `SceneFrame3D` into colour and `R32UI` identity attachments.
    /// @param frame Borrowed scene submission.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status render(const SceneFrame3D& frame) noexcept
    {
        if (!m_target.isBound()) {
            return Status::InvalidState;
        }
        const float aspect { static_cast<float>(m_target.width()) / static_cast<float>(m_target.height()) };
        if (validateCameraAxes(frame.view, aspect) != Status::Ok) {
            return Status::InvalidArgument;
        }
        m_translucentDraws = 0U;
        if ((frame.drawCount > 0U) && (frame.draws == nullptr)) {
            return Status::InvalidArgument;
        }
        const Vec3 skyBg { evaluateSkyRadiance(frame.sky, Vec3 { 0.0F, 0.2F, -1.0F }) };
        m_target.clear(LinearRgba { skyBg.x, skyBg.y, skyBg.z, 1.0F });
        const Mat4 vp { frame.view.reversedZProjection(aspect) * frame.view.viewMatrix() };
        TranslucentEntry staging[kMaxTranslucentSplits] {};
        size_t stagingCount { 0U };
        for (size_t i { 0U }; i < frame.drawCount; ++i) {
            const Status st { renderSubmission(frame.draws[i], vp, frame.shading, staging, stagingCount) };
            if (st != Status::Ok) {
                return st;
            }
        }
        if (stagingCount > 0U) {
            TranslucentBatch batch {};
            const Status batchSt { buildSortedTranslucentBatch(staging, stagingCount, batch) };
            if (batchSt != Status::Ok) {
                return batchSt;
            }
            m_translucentDraws = batch.drawCount;
            const TileRect fullRect { 0U, 0U, m_target.width(), m_target.height() };
            for (size_t i { 0U }; i < batch.count; ++i) {
                rasteriseTranslucentTriangleInBin16x16(
                    batch.entries[i].triangle, fullRect, m_target, &RendererFacade::shaderCallback, &frame.shading);
            }
        }
        m_target.resolve();
        applyEditorOverlayPass(m_target, frame.overlay);
        if (frame.inspection.count > 0U) {
            return renderInspectionPass(frame.inspection, m_target);
        }
        return Status::Ok;
    }

    /// @brief Return translucent draw count recorded in the last frame.
    /// @return Translucent draw count.
    [[nodiscard]] size_t translucentDraws() const noexcept
    {
        return m_translucentDraws;
    }

    /// @brief Read the nearest visible entity ID at top-left pixel `(x, y)`.
    /// @param x Column in device pixels.
    /// @param y Row in device pixels.
    /// @return Entity ID, or zero for background, grid, or out-of-range coordinates.
    [[nodiscard]] uint32_t pick(int32_t x, int32_t y) const noexcept
    {
        return queryPickedEntity(m_target, x, y);
    }

    /// @brief Read one display-encoded `RGBA8` pixel from the resolved frame.
    /// @param x Column in device pixels.
    /// @param y Row in device pixels.
    /// @return `RGBA8` pixel, or zero outside bounds.
    [[nodiscard]] Rgba8 pixel(int32_t x, int32_t y) const noexcept
    {
        return readResolvedPixel(m_target, x, y);
    }

    /// @brief Scale the resolved colour attachment bilinearly into `destination`.
    /// @param destination Validated segmented destination surface.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status present(MultiRegionSurface& destination) const noexcept
    {
        return blitTargetLinearScaled(m_target, destination);
    }

    /// @brief Access the internal bound render target for diagnostics or inspection.
    /// @return Const reference to `RenderTarget`.
    [[nodiscard]] const RenderTarget& target() const noexcept
    {
        return m_target;
    }

private:
    /// @brief Typed fragment shader trampoline calling `shadeSurfaceSample`.
    /// @param input Interpolated fragment attributes.
    /// @param userData Pointer to `ShadingContext`.
    /// @return Shaded linear `RGBA` colour.
    static LinearRgba shaderCallback(const FragmentInput3D& input, const void* userData) noexcept
    {
        const ShadingContext* ctx { static_cast<const ShadingContext*>(userData) };
        return (ctx != nullptr) ? shadeSurfaceSample(input, *ctx)
                                : LinearRgba { input.tint.x, input.tint.y, input.tint.z, input.opacity };
    }

    /// @brief Project one clipped vertex into screen coordinates and bounds.
    /// @param cv Homogeneous clip-space vertex.
    /// @param w Target width in pixels.
    /// @param h Target height in pixels.
    /// @param outScreen Receives projected `(x, y)` coordinates.
    /// @param outDepth Receives reversed-Z `NDC` depth.
    /// @return Reciprocal clip `W`.
    [[nodiscard]] static float projectClipVertex(
        const ClipVertex3D& cv, uint32_t w, uint32_t h, Vec2& outScreen, float& outDepth) noexcept
    {
        const float invW { (cv.clip.w > 1.0e-6F) ? (1.0F / cv.clip.w) : 0.0F };
        const float ndcX { cv.clip.x * invW };
        const float ndcY { cv.clip.y * invW };
        outDepth    = cv.clip.z * invW;
        outScreen.x = (ndcX * 0.5F + 0.5F) * static_cast<float>(w);
        outScreen.y = (0.5F - (ndcY * 0.5F)) * static_cast<float>(h);
        return invW;
    }

    /// @brief Transform, clip, rasterise opaque triangles, and stage translucent triangles.
    /// @param sub Draw submission.
    /// @param vp Combined view-projection matrix.
    /// @param shading Active shading context.
    /// @param staging Output buffer for translucent triangles.
    /// @param stagingCount In/out count of staged translucent triangles.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status renderSubmission(const DrawSubmission3D& sub, const Mat4& vp, const ShadingContext& shading,
        TranslucentEntry* staging, size_t& stagingCount) noexcept
    {
        Mat4 normalMat {};
        const Status valSt { validateMeshAndTransform(sub, &normalMat) };
        if (valSt != Status::Ok) {
            return valSt;
        }
        const Mat4 mvp { vp * sub.model };
        const TileRect fullRect { 0U, 0U, m_target.width(), m_target.height() };
        for (size_t i { 0U }; i < sub.mesh.vertexCount; i += 3U) {
            ClipVertex3D cvs[3] {};
            bool anyTranslucent { false };
            for (size_t k { 0U }; k < 3U; ++k) {
                const Vertex3D& v { sub.mesh.vertices[i + k] };
                cvs[k].clip            = mvp.multiply(Vec4 { v.position.x, v.position.y, v.position.z, 1.0F });
                cvs[k].worldPos        = sub.model.transformPoint(v.position);
                cvs[k].normal          = normaliseVec3(normalMat.transformPoint(v.normal));
                cvs[k].tint            = v.tint;
                cvs[k].unlit           = v.unlit;
                cvs[k].opacity         = v.opacity;
                cvs[k].uv              = v.uv;
                cvs[k].detailLayer     = v.detailLayer;
                cvs[k].retroreflection = v.retroreflection;
                cvs[k].switched        = v.switched;
                if (v.opacity < 0.999F) {
                    anyTranslucent = true;
                }
            }
            ClippedTriangleFan fan {};
            const Status clipSt { clipTriangleToFrustum(cvs[0], cvs[1], cvs[2], fan) };
            if (clipSt != Status::Ok) {
                return clipSt;
            }
            for (size_t t { 0U }; t < fan.count; ++t) {
                const ScreenTriangle3D st { projectClippedTri(sub, fan, t) };
                if (anyTranslucent) {
                    if (stagingCount >= kMaxTranslucentSplits) {
                        return Status::OutOfBounds;
                    }
                    const float avgW { (st.attrs[0].clip.w + st.attrs[1].clip.w + st.attrs[2].clip.w) / 3.0F };
                    staging[stagingCount] = TranslucentEntry { st, avgW };
                    ++stagingCount;
                } else {
                    rasteriseTriangleInBin16x16(st, fullRect, m_target, &RendererFacade::shaderCallback, &shading);
                }
            }
        }
        return Status::Ok;
    }

    /// @brief Clamp a float coordinate safely into `[-16384, 16384]` before `int32_t` cast.
    /// @param v Candidate floating coordinate.
    /// @return Clamped integer coordinate.
    [[nodiscard]] static constexpr int32_t clampScreenCoord(float v) noexcept
    {
        if (!((v >= -16384.0F) && (v <= 16384.0F))) {
            return (v > 16384.0F) ? 16384 : ((v < -16384.0F) ? -16384 : 0);
        }
        return static_cast<int32_t>(v);
    }

    /// @brief Project one clipped triangle into screen space with clamped integer bounds.
    /// @param sub Owning draw submission.
    /// @param fan Clipped triangle fan.
    /// @param triIndex Triangle index in `fan`.
    /// @return Projected `ScreenTriangle3D`.
    [[nodiscard]] ScreenTriangle3D projectClippedTri(
        const DrawSubmission3D& sub, const ClippedTriangleFan& fan, size_t triIndex) const noexcept
    {
        ScreenTriangle3D st {};
        st.entityId     = sub.entityId;
        st.coverageBand = sub.coverageBand;
        float loX { 1.0e9F };
        float loY { 1.0e9F };
        float hiX { -1.0e9F };
        float hiY { -1.0e9F };
        for (size_t k { 0U }; k < 3U; ++k) {
            st.attrs[k] = fan.vertices[(triIndex * 3U) + k];
            st.invW[k]
                = projectClipVertex(st.attrs[k], m_target.width(), m_target.height(), st.screenPos[k], st.ndcDepth[k]);
            loX = (st.screenPos[k].x < loX) ? st.screenPos[k].x : loX;
            loY = (st.screenPos[k].y < loY) ? st.screenPos[k].y : loY;
            hiX = (st.screenPos[k].x > hiX) ? st.screenPos[k].x : hiX;
            hiY = (st.screenPos[k].y > hiY) ? st.screenPos[k].y : hiY;
        }
        st.minX = clampScreenCoord(loX) - 1;
        st.minY = clampScreenCoord(loY) - 1;
        st.maxX = clampScreenCoord(hiX) + 1;
        st.maxY = clampScreenCoord(hiY) + 1;
        return st;
    }

    RenderTarget m_target {}; ///< Bound offscreen multisample target.
    uint32_t m_samples { kDefaultSamples }; ///< Selected samples per pixel.
    uint32_t m_maxSamples { 8U }; ///< Highest supported sample count.
    size_t m_translucentDraws { 0U }; ///< Translucent draws counted in the last frame.
};

} // namespace temeraire
