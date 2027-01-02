#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/InteriorProbe.hpp"
#include "temeraire/MaterialLibrary.hpp"
#include "temeraire/Math.hpp"
#include "temeraire/Mesh3D.hpp"
#include "temeraire/Picking3D.hpp"
#include "temeraire/RenderTarget.hpp"

#include <math.h>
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
    /// @brief Optional shadow map buffers populated before main scene rasterisation.
    ShadowMapSet* shadowTarget { nullptr };
    /// @brief Optional half-resolution ambient occlusion output buffers.
    OcclusionOutput* occlusionOut { nullptr };
};

/// @brief Header-clean offscreen `Orion` renderer facade with tile-binned `MSAA` execution.
/// @satisfies TEM-010-02
class RendererFacade final {
public:
    /// @brief Default multisample count matching `Orion` `Renderer::defaultSamples`.
    static constexpr uint32_t kDefaultSamples { 4U };
    /// @brief Maximum opaque triangles cached per binned pass chunk.
    static constexpr size_t kMaxOpaqueChunk { 64U };

    /// @brief Construct an unbound renderer facade requesting `4x` multisampling.
    RendererFacade() noexcept = default;

    /// @brief Bind caller-provided full-frame target attachment storage for offscreen rendering.
    /// @param viewport Desired viewport bounds.
    /// @param arena Non-owning backing attachment buffers.
    /// @return `Status::Ok` when bound cleanly, otherwise error status.
    [[nodiscard]] Status bindTarget(const ViewportBounds& viewport, const AttachmentArena& arena) noexcept
    {
        return m_target.bind(viewport, m_samples, arena);
    }

    /// @brief Bind caller-provided `64x64` tile-local `MSAA` scratch buffers for low-memory rendering.
    /// @param viewport Desired viewport bounds.
    /// @param arena Backing arena (`sampleCapacity >= min(pixels, 4096) * samples`).
    /// @return `Status::Ok` when bound cleanly, otherwise error status.
    [[nodiscard]] Status bindTileScratchTarget(const ViewportBounds& viewport, const AttachmentArena& arena) noexcept
    {
        return m_target.bindTileScratch(viewport, m_samples, arena);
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

    /// @brief Render one `SceneFrame3D` fail-closed via tile-binned `MSAA` passes.
    /// @param frame Borrowed scene submission.
    /// @return `Status::Ok` on success, otherwise error leaving `m_target` untouched on pre-check failure.
    [[nodiscard]] Status render(const SceneFrame3D& frame) noexcept
    {
        const float aspect {
            m_target.isBound() ? (static_cast<float>(m_target.width()) / static_cast<float>(m_target.height())) : 1.0F
        };
        const Status preSt { prevalidateFrame(frame, aspect) };
        if (preSt != Status::Ok) {
            return preSt;
        }
        const Mat4 vp { frame.view.reversedZProjection(aspect) * frame.view.viewMatrix() };
        const Status shadowSt { runOptionalShadows(frame) };
        if (shadowSt != Status::Ok) {
            return shadowSt;
        }
        m_translucentDraws = 0U;
        ScreenTriangle3D opaqueTris[kMaxOpaqueChunk] {};
        size_t opaqueCount { 0U };
        TranslucentBatch translucentBatch {};
        ProjectedLists lists { opaqueTris, &opaqueCount, &translucentBatch };
        const Status collectSt { collectSceneTriangles(frame, vp, lists) };
        if (collectSt != Status::Ok) {
            return collectSt;
        }
        const Status sortSt { sortAndSplitTranslucentBatch(translucentBatch) };
        if (sortSt != Status::Ok) {
            return sortSt;
        }
        m_translucentDraws = translucentBatch.drawCount;
        ShadingContext effectiveShading { frame.shading };
        if ((frame.shadowTarget != nullptr) && (effectiveShading.shadows == nullptr)) {
            effectiveShading.shadows = frame.shadowTarget;
        }
        renderSkyBackground(frame.view, frame.sky, aspect);
        const BinnedSceneData sceneData { opaqueTris, opaqueCount, translucentBatch, effectiveShading };
        renderBinnedTiles(sceneData);
        if (frame.occlusionOut != nullptr) {
            applyOptionalOcclusion(*frame.occlusionOut);
        }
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
    /// @brief Camera ray basis for per-pixel sky radiance evaluation.
    /// @satisfies TEM-010-02
    struct SkyBasis final {
        /// @brief Unit forward view axis.
        Vec3 forward {};
        /// @brief Scaled right axis (`tan(fov/2) * aspect`).
        Vec3 rightScaled {};
        /// @brief Scaled up axis (`tan(fov/2)`).
        Vec3 upScaled {};
    };

    /// @brief Build orthonormal sky-ray basis from camera settings.
    /// @param view Camera configuration.
    /// @param aspect Viewport width/height aspect ratio.
    /// @return Pre-scaled `SkyBasis`.
    [[nodiscard]] static SkyBasis buildSkyBasis(const CameraView& view, float aspect) noexcept
    {
        const Vec3 fwd { normaliseVec3(view.target - view.eye) };
        const Vec3 right { normaliseVec3(crossVec3(fwd, view.up)) };
        const Vec3 up { crossVec3(right, fwd) };
        const float halfRad { (view.verticalFovDeg * kPiF) / 360.0F };
        const float tanHalf { __builtin_tanf(halfRad) };
        return SkyBasis { fwd, right * (tanHalf * aspect), up * tanHalf };
    }

    /// @brief Typed fragment shader trampoline calling `shadeSurfaceSample` with premultiplied fallback.
    /// @param input Interpolated fragment attributes.
    /// @param userData Pointer to `ShadingContext`.
    /// @return Premultiplied linear `RGBA` colour.
    static LinearRgba shaderCallback(const FragmentInput3D& input, const void* userData) noexcept
    {
        const ShadingContext* ctx { static_cast<const ShadingContext*>(userData) };
        if (ctx != nullptr) {
            return shadeSurfaceSample(input, *ctx);
        }
        const float opA { clampLinearUnit(input.opacity) };
        return LinearRgba { input.tint.x * opA, input.tint.y * opA, input.tint.z * opA, opA };
    }

    /// @brief Validate target, camera, submissions, optional passes, and translucent capacity before mutating target.
    /// @param frame Scene submission.
    /// @param aspect Viewport aspect ratio.
    /// @return `Status::Ok` when frame can render cleanly.
    [[nodiscard]] Status prevalidateFrame(const SceneFrame3D& frame, float aspect) const noexcept
    {
        if (!m_target.isBound()) {
            return Status::InvalidState;
        }
        if (validateCameraAxes(frame.view, aspect) != Status::Ok) {
            return Status::InvalidArgument;
        }
        if ((frame.drawCount > 0U) && (frame.draws == nullptr)) {
            return Status::InvalidArgument;
        }
        if (frame.inspection.count > 0U) {
            if (frame.inspection.triangles == nullptr) {
                return Status::InvalidArgument;
            }
            const size_t pxCount { static_cast<size_t>(m_target.width()) * static_cast<size_t>(m_target.height()) };
            if ((frame.inspection.isolatedDepth == nullptr) || (frame.inspection.depthCapacity < pxCount)) {
                return Status::OutOfBounds;
            }
        }
        const Mat4 vp { frame.view.reversedZProjection(aspect) * frame.view.viewMatrix() };
        size_t estTranslucent { 0U };
        for (size_t i { 0U }; i < frame.drawCount; ++i) {
            Mat4 normalMat {};
            const Status st { validateMeshAndTransform(frame.draws[i], &normalMat) };
            if (st != Status::Ok) {
                return st;
            }
            const Status cntSt { countTranslucentClipped(frame.draws[i], vp, normalMat, estTranslucent) };
            if (cntSt != Status::Ok) {
                return cntSt;
            }
        }
        return Status::Ok;
    }

    /// @brief Count post-clip translucent triangles for fail-closed overflow detection before clearing target.
    /// @param sub Draw submission.
    /// @param vp Combined view-projection matrix.
    /// @param normalMat Inverse-transpose normal matrix.
    /// @param estTranslucent Running translucent triangle counter.
    /// @return `Status::Ok` or `Status::OutOfBounds` when exceeding `kMaxTranslucentSplits`.
    [[nodiscard]] Status countTranslucentClipped(
        const DrawSubmission3D& sub, const Mat4& vp, const Mat4& normalMat, size_t& estTranslucent) const noexcept
    {
        const Mat4 mvp { vp * sub.model };
        for (size_t i { 0U }; i < sub.mesh.vertexCount; i += 3U) {
            bool anyTrans { false };
            ClipVertex3D cvs[3] {};
            for (size_t k { 0U }; k < 3U; ++k) {
                const Vertex3D& v { sub.mesh.vertices[i + k] };
                cvs[k].clip   = mvp.multiply(Vec4 { v.position.x, v.position.y, v.position.z, 1.0F });
                cvs[k].normal = normaliseVec3(normalMat.transformPoint(v.normal));
                if (v.opacity < 0.999F) {
                    anyTrans = true;
                }
            }
            if (!anyTrans) {
                continue;
            }
            ClippedTriangleFan fan {};
            const Status clipSt { clipTriangleToFrustum(cvs[0], cvs[1], cvs[2], fan) };
            if (clipSt != Status::Ok) {
                return clipSt;
            }
            for (size_t t { 0U }; t < fan.count; ++t) {
                const ScreenTriangle3D st { projectClippedTri(sub, fan, t) };
                if (isCulled(st, sub.cullMode)) {
                    continue;
                }
                ++estTranslucent;
                if (estTranslucent > kMaxTranslucentSplits) {
                    return Status::OutOfBounds;
                }
            }
        }
        return Status::Ok;
    }

    /// @brief Rasterise optional directional and point-light shadow maps.
    /// @param frame Scene submission.
    /// @return `Status::Ok` when unused or rasterised cleanly.
    [[nodiscard]] static Status runOptionalShadows(const SceneFrame3D& frame) noexcept
    {
        if (frame.shadowTarget == nullptr) {
            return Status::Ok;
        }
        return rasteriseShadowCasters(
            *frame.shadowTarget, frame.draws, frame.drawCount, frame.shading.lights, frame.shading.lightCount);
    }

    /// @brief Return whether projected triangle `tri` is discarded by `cullMode` in Y-down screen space.
    /// @param tri Projected screen triangle.
    /// @param cullMode Active face-culling mode.
    /// @return True when discarded.
    [[nodiscard]] static bool isCulled(const ScreenTriangle3D& tri, CullMode cullMode) noexcept
    {
        if (cullMode == CullMode::None) {
            return false;
        }
        const float area { ((tri.screenPos[1].x - tri.screenPos[0].x) * (tri.screenPos[2].y - tri.screenPos[0].y))
            - ((tri.screenPos[1].y - tri.screenPos[0].y) * (tri.screenPos[2].x - tri.screenPos[0].x)) };
        if (cullMode == CullMode::Back) {
            return area >= -1.0e-6F;
        }
        return area <= 1.0e-6F;
    }

    /// @brief Output container pair for opaque and translucent projected triangles.
    /// @satisfies TEM-010-02
    struct ProjectedLists final {
        /// @brief Opaque triangle buffer.
        ScreenTriangle3D* opaqueTris { nullptr };
        /// @brief In/out opaque count.
        size_t* opaqueCount { nullptr };
        /// @brief In/out translucent batch.
        TranslucentBatch* translucentBatch { nullptr };
    };

    /// @brief Project, cull, and partition scene triangles into opaque and translucent arrays.
    /// @param frame Scene submission.
    /// @param vp Combined view-projection matrix.
    /// @param lists Destination opaque and translucent triangle containers.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status collectSceneTriangles(
        const SceneFrame3D& frame, const Mat4& vp, ProjectedLists& lists) const noexcept
    {
        *lists.opaqueCount            = 0U;
        lists.translucentBatch->count = 0U;
        for (size_t i { 0U }; i < frame.drawCount; ++i) {
            const Status st { collectSubmissionTriangles(frame.draws[i], vp, lists) };
            if (st != Status::Ok) {
                return st;
            }
        }
        return Status::Ok;
    }

    /// @brief Transform, clip, cull, and append one submission's triangles.
    /// @param sub Validated draw submission.
    /// @param vp Combined view-projection matrix.
    /// @param lists Destination opaque and translucent triangle containers.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status collectSubmissionTriangles(
        const DrawSubmission3D& sub, const Mat4& vp, ProjectedLists& lists) const noexcept
    {
        Mat4 normalMat {};
        const Status valSt { validateMeshAndTransform(sub, &normalMat) };
        if (valSt != Status::Ok) {
            return valSt;
        }
        const Mat4 mvp { vp * sub.model };
        for (size_t vi { 0U }; vi < sub.mesh.vertexCount; vi += 3U) {
            ClipVertex3D cvs[3] {};
            bool anyTranslucent { false };
            for (size_t k { 0U }; k < 3U; ++k) {
                const Vertex3D& v { sub.mesh.vertices[vi + k] };
                cvs[k]         = ClipVertex3D { mvp.multiply(Vec4 { v.position.x, v.position.y, v.position.z, 1.0F }),
                    normaliseVec3(normalMat.transformPoint(v.normal)), sub.model.transformPoint(v.position), v.tint,
                    v.unlit, v.opacity, v.uv, v.detailLayer, v.retroreflection, v.switched };
                anyTranslucent = anyTranslucent || (v.opacity < 0.999F);
            }
            ClippedTriangleFan fan {};
            const Status clipSt { clipTriangleToFrustum(cvs[0], cvs[1], cvs[2], fan) };
            if (clipSt != Status::Ok) {
                return clipSt;
            }
            const Status pushSt { appendFanTriangles(sub, fan, anyTranslucent, lists) };
            if (pushSt != Status::Ok) {
                return pushSt;
            }
        }
        return Status::Ok;
    }

    /// @brief Project, cull, and store every triangle inside a clipped fan.
    /// @param sub Owning draw submission.
    /// @param fan Clipped triangle fan.
    /// @param anyTranslucent True when the source triangle has opacity below `0.999F`.
    /// @param lists Destination opaque and translucent triangle containers.
    /// @return `Status::Ok` on success, or `Status::OutOfBounds`.
    [[nodiscard]] Status appendFanTriangles(const DrawSubmission3D& sub, const ClippedTriangleFan& fan,
        bool anyTranslucent, ProjectedLists& lists) const noexcept
    {
        for (size_t t { 0U }; t < fan.count; ++t) {
            const ScreenTriangle3D st { projectClippedTri(sub, fan, t) };
            if (isCulled(st, sub.cullMode)) {
                continue;
            }
            if (anyTranslucent) {
                if (lists.translucentBatch->count >= kMaxTranslucentSplits) {
                    return Status::OutOfBounds;
                }
                const float avgW { (st.attrs[0].clip.w + st.attrs[1].clip.w + st.attrs[2].clip.w) / 3.0F };
                lists.translucentBatch->entries[lists.translucentBatch->count] = TranslucentEntry { st, avgW };
                ++lists.translucentBatch->count;
            } else if (*lists.opaqueCount < kMaxOpaqueChunk) {
                lists.opaqueTris[*lists.opaqueCount] = st;
                ++(*lists.opaqueCount);
            } else {
                return Status::OutOfBounds;
            }
        }
        return Status::Ok;
    }

    /// @brief Fill resolved colour with camera-ray sky radiance and clear pick/depth attachments.
    /// @param view Camera parameters.
    /// @param sky Atmosphere parameters.
    /// @param aspect Viewport width/height aspect ratio.
    void renderSkyBackground(const CameraView& view, const SkyAtmosphereConfig& sky, float aspect) noexcept
    {
        const Vec3 horizon { evaluateSkyRadiance(sky, Vec3 { 0.0F, 0.2F, -1.0F }) };
        m_target.clear(LinearRgba { horizon.x, horizon.y, horizon.z, 1.0F });
        const SkyBasis basis { buildSkyBasis(view, aspect) };
        const uint32_t w { m_target.width() };
        const uint32_t h { m_target.height() };
        const float invW { 1.0F / static_cast<float>(w) };
        const float invH { 1.0F / static_cast<float>(h) };
        LinearRgba* resolved { m_target.arena().resolvedColour };
        for (uint32_t y { 0U }; y < h; ++y) {
            const float ndcY { 1.0F - (2.0F * (static_cast<float>(y) + 0.5F) * invH) };
            const size_t rowBase { static_cast<size_t>(y) * static_cast<size_t>(w) };
            for (uint32_t x { 0U }; x < w; ++x) {
                const float ndcX { (2.0F * (static_cast<float>(x) + 0.5F) * invW) - 1.0F };
                const Vec3 ray { basis.forward + (basis.rightScaled * ndcX) + (basis.upScaled * ndcY) };
                const Vec3 col { evaluateSkyRadiance(sky, ray) };
                resolved[rowBase + x] = LinearRgba { col.x, col.y, col.z, 1.0F };
            }
        }
    }

    /// @brief Seed one coarse tile's `MSAA` scratch samples with the pre-rendered sky background.
    /// @param tile Coarse tile rectangle.
    void seedTileMsaaFromSky(const TileRect& tile) noexcept
    {
        const uint32_t samples { m_target.samples() };
        const uint32_t w { m_target.width() };
        const LinearRgba* resolved { m_target.arena().resolvedColour };
        LinearRgba* msaaCol { m_target.arena().msaaColour };
        uint32_t* msaaPick { m_target.arena().msaaPickId };
        float* msaaDepth { m_target.arena().msaaDepth };
        float* msaaPickDepth { m_target.arena().msaaPickDepth };
        for (uint32_t py { tile.y }; py < (tile.y + tile.height); ++py) {
            const size_t rBase { static_cast<size_t>(py) * static_cast<size_t>(w) };
            for (uint32_t px { tile.x }; px < (tile.x + tile.width); ++px) {
                const LinearRgba skyCol { resolved[rBase + px] };
                const size_t local { m_target.isTileScratch()
                        ? ((static_cast<size_t>(py - tile.y) * static_cast<size_t>(tile.width)) + (px - tile.x))
                        : (rBase + px) };
                const size_t base { local * static_cast<size_t>(samples) };
                for (uint32_t s { 0U }; s < samples; ++s) {
                    msaaCol[base + s]   = skyCol;
                    msaaPick[base + s]  = 0U;
                    msaaDepth[base + s] = 0.0F;
                    if (msaaPickDepth != nullptr) {
                        msaaPickDepth[base + s] = 0.0F;
                    }
                }
            }
        }
    }

    /// @brief Grouped projected opaque and sorted translucent scene triangles for tile binning.
    /// @satisfies TEM-010-02
    struct BinnedSceneData final {
        /// @brief Projected opaque triangle array.
        const ScreenTriangle3D* opaqueTris { nullptr };
        /// @brief Active opaque triangle count.
        size_t opaqueCount { 0U };
        /// @brief Sorted translucent batch.
        const TranslucentBatch& translucentBatch;
        /// @brief Active shading context.
        const ShadingContext& shading;
    };

    /// @brief Bin and rasterise opaque and translucent triangles per `64x64` coarse and `16x16` fine tile.
    /// @param data Projected opaque, sorted translucent, and shading inputs.
    void renderBinnedTiles(const BinnedSceneData& data) noexcept
    {
        ScreenTriangle3D transTris[kMaxTranslucentSplits] {};
        for (size_t i { 0U }; i < data.translucentBatch.count; ++i) {
            transTris[i] = data.translucentBatch.entries[i].triangle;
        }
        const uint32_t w { m_target.width() };
        const uint32_t h { m_target.height() };
        float finePickDepth[kFineBinSize * kFineBinSize * 8U] {};
        for (uint32_t ty { 0U }; ty < h; ty += kTileSize) {
            const uint32_t th { ((ty + kTileSize) > h) ? (h - ty) : kTileSize };
            for (uint32_t tx { 0U }; tx < w; tx += kTileSize) {
                const uint32_t tw { ((tx + kTileSize) > w) ? (w - tx) : kTileSize };
                const TileRect coarse { tx, ty, tw, th };
                TileBinList opBin {};
                TileBinList trBin {};
                if ((binTrianglesToTileIfAny(data.opaqueTris, data.opaqueCount, coarse, opBin) == Status::Ok)
                    && (binTrianglesToTileIfAny(transTris, data.translucentBatch.count, coarse, trBin) == Status::Ok)
                    && ((opBin.count > 0U) || (trBin.count > 0U))) {
                    rasteriseCoarseTileBins(coarse, data, transTris, finePickDepth);
                }
            }
        }
    }

    /// @brief Bin triangles when `count > 0`, returning `Status::Ok` for empty lists.
    /// @param tris Triangle array.
    /// @param count Active triangle count.
    /// @param rect Target tile rectangle.
    /// @param outBin Output bin list.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] static Status binTrianglesToTileIfAny(
        const ScreenTriangle3D* tris, size_t count, const TileRect& rect, TileBinList& outBin) noexcept
    {
        outBin.count = 0U;
        if (count == 0U) {
            return Status::Ok;
        }
        return binTrianglesToTile(tris, count, rect, outBin);
    }

    /// @brief Rasterise one `16x16` fine bin when overlapped by opaque or translucent triangles.
    /// @param fine Fine micro-tile bounds.
    /// @param data Projected opaque, sorted translucent, and shading inputs.
    /// @param transTris Flattened sorted translucent triangles.
    /// @param finePickDepth Fine-bin pick-depth scratch array (`256 * 8` floats).
    void rasteriseFineBin(const TileRect& fine, const BinnedSceneData& data, const ScreenTriangle3D* transTris,
        float* finePickDepth) noexcept
    {
        TileBinList opBin {};
        TileBinList trBin {};
        const Status opSt { binTrianglesToTileIfAny(data.opaqueTris, data.opaqueCount, fine, opBin) };
        const Status trSt { binTrianglesToTileIfAny(transTris, data.translucentBatch.count, fine, trBin) };
        if ((opSt != Status::Ok) || (trSt != Status::Ok) || ((opBin.count == 0U) && (trBin.count == 0U))) {
            return;
        }
        seedTileMsaaFromSky(fine);
        const size_t scratchCount { static_cast<size_t>(fine.width) * static_cast<size_t>(fine.height)
            * m_target.samples() };
        for (size_t k { 0U }; k < scratchCount; ++k) {
            finePickDepth[k] = 0.0F;
        }
        const bool useFullPick { (!m_target.isTileScratch()) && (m_target.arena().msaaPickDepth != nullptr) };
        float* pickPtr { useFullPick ? m_target.arena().msaaPickDepth : finePickDepth };
        const TileBinRasterPass opPass { fine, fine, pickPtr, &RendererFacade::shaderCallback, &data.shading, false,
            !useFullPick };
        for (size_t i { 0U }; i < opBin.count; ++i) {
            rasteriseTriangleInTileBin(data.opaqueTris[opBin.indices[i]], m_target, opPass);
        }
        const TileBinRasterPass trPass { fine, fine, pickPtr, &RendererFacade::shaderCallback, &data.shading, true,
            !useFullPick };
        for (size_t i { 0U }; i < trBin.count; ++i) {
            rasteriseTriangleInTileBin(transTris[trBin.indices[i]], m_target, trPass);
        }
        m_target.resolveTileRect(fine, pickPtr, !useFullPick);
    }

    /// @brief Rasterise all `16x16` fine bins inside one active `64x64` coarse tile (`8 kB` pick-depth scratch).
    /// @param coarse Active coarse tile bounds.
    /// @param data Projected opaque, sorted translucent, and shading inputs.
    /// @param transTris Flattened sorted translucent triangles.
    /// @param finePickDepth Fine-bin pick-depth scratch array (`256 * 8` floats).
    void rasteriseCoarseTileBins(const TileRect& coarse, const BinnedSceneData& data, const ScreenTriangle3D* transTris,
        float* finePickDepth) noexcept
    {
        for (uint32_t by { 0U }; by < coarse.height; by += kFineBinSize) {
            const uint32_t bh { ((by + kFineBinSize) > coarse.height) ? (coarse.height - by) : kFineBinSize };
            for (uint32_t bx { 0U }; bx < coarse.width; bx += kFineBinSize) {
                const uint32_t bw { ((bx + kFineBinSize) > coarse.width) ? (coarse.width - bx) : kFineBinSize };
                rasteriseFineBin(TileRect { coarse.x + bx, coarse.y + by, bw, bh }, data, transTris, finePickDepth);
            }
        }
    }

    /// @brief Evaluate half-resolution `SSAO` and apply ambient visibility and bounce tint.
    /// @param occlusionOut Destination occlusion buffers.
    void applyOptionalOcclusion(OcclusionOutput& occlusionOut) noexcept
    {
        if (evaluateHalfResOcclusion(m_target, occlusionOut) != Status::Ok) {
            return;
        }
        const uint32_t w { m_target.width() };
        const uint32_t h { m_target.height() };
        LinearRgba* resolved { m_target.arena().resolvedColour };
        for (uint32_t y { 0U }; y < h; ++y) {
            const uint32_t hy { y / 2U };
            const size_t rBase { static_cast<size_t>(y) * static_cast<size_t>(w) };
            for (uint32_t x { 0U }; x < w; ++x) {
                const size_t hIdx { (static_cast<size_t>(hy) * static_cast<size_t>(occlusionOut.width)) + (x / 2U) };
                const float vis { occlusionOut.visibility[hIdx] };
                const Vec3 tint { occlusionOut.bounceTint[hIdx] };
                LinearRgba& dst { resolved[rBase + x] };
                dst.r = (dst.r * vis) + (tint.x * (1.0F - vis));
                dst.g = (dst.g * vis) + (tint.y * (1.0F - vis));
                dst.b = (dst.b * vis) + (tint.z * (1.0F - vis));
            }
        }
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
