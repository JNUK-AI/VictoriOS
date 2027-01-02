// clang-format off
// @esbmc-sources: userspace/libs/temeraire/src/Clipper3D.cpp userspace/libs/temeraire/src/TileBinner3D.cpp userspace/libs/temeraire/src/Raster3D.cpp userspace/libs/temeraire/src/Translucency3D.cpp userspace/libs/temeraire/src/EditorOverlay3D.cpp userspace/libs/temeraire/src/InspectionPass3D.cpp
// @esbmc-extra-flags: --unwind 18
// clang-format on
#include "temeraire/Mesh3D.hpp"
#include "temeraire/Picking3D.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" int __VERIFIER_nondet_int();

int main()
{
    temeraire::Vertex3D verts[3] {
        { { 0.0F, 0.0F, 1.0F } },
        { { 1.0F, 0.0F, 1.0F } },
        { { 0.0F, 1.0F, 1.0F } },
    };
    temeraire::DrawSubmission3D sub {};
    sub.entityId         = 7U;
    sub.mesh.vertices    = verts;
    sub.mesh.vertexCount = 3U;
    temeraire::Mat4 nm {};
    sub.model.m[0] = 2.0F;
    assert(temeraire::validateMeshAndTransform(sub, &nm) == temeraire::Status::Ok);
    assert(nm.m[0] == 0.5F);
    temeraire::Vertex3D badVerts[3] {
        { { __builtin_nanf(""), 0.0F, 1.0F } },
        { { 1.0F, 0.0F, 1.0F } },
        { { 0.0F, 1.0F, 1.0F } },
    };
    temeraire::DrawSubmission3D badSub { 1U, temeraire::Mat4::identity(), { badVerts, 3U }, { 0.0F, 1.0F } };
    assert(temeraire::validateMeshAndTransform(badSub, &nm) == temeraire::Status::InvalidArgument);

    temeraire::ClipVertex3D c0 {};
    c0.clip = { -0.5F, -0.5F, 0.5F, 1.0F };
    temeraire::ClipVertex3D c1 {};
    c1.clip = { 0.5F, -0.5F, 0.5F, 1.0F };
    temeraire::ClipVertex3D c2 {};
    c2.clip = { 0.0F, 0.5F, 0.5F, 1.0F };
    temeraire::ClippedTriangleFan fan {};
    assert(temeraire::clipTriangleToFrustum(c0, c1, c2, fan) == temeraire::Status::Ok);
    assert(fan.count <= temeraire::kMaxClippedTriangles);

    temeraire::ScreenTriangle3D tri {};
    tri.entityId     = 7U;
    tri.screenPos[0] = { 0.0F, 0.0F };
    tri.screenPos[1] = { 4.0F, 0.0F };
    tri.screenPos[2] = { 0.0F, 4.0F };
    tri.ndcDepth[0]  = 0.8F;
    tri.ndcDepth[1]  = 0.8F;
    tri.ndcDepth[2]  = 0.8F;
    tri.invW[0]      = 1.0F;
    tri.invW[1]      = 1.0F;
    tri.invW[2]      = 1.0F;
    tri.maxX         = 4;
    tri.maxY         = 4;
    temeraire::TileBinList bin {};
    assert(temeraire::binTrianglesToTile(&tri, 1U, temeraire::TileRect { 0U, 0U, 16U, 16U }, bin)
        == temeraire::Status::Ok);
    assert(bin.count == 1U);

    temeraire::LinearRgba msaaCol[16] {};
    uint32_t msaaId[16] {};
    float msaaDepth[16] {};
    temeraire::LinearRgba resCol[16] {};
    uint32_t resId[16] {};
    temeraire::AttachmentArena arena { msaaCol, msaaId, msaaDepth, resCol, resId, 16U, 16U };
    temeraire::RenderTarget target {};
    assert(target.bind(temeraire::ViewportBounds { 4U, 4U }, 1U, arena) == temeraire::Status::Ok);
    target.clear(temeraire::LinearRgba { 0.0F, 0.0F, 0.0F, 1.0F });
    temeraire::rasteriseTriangleInBin16x16(tri, temeraire::TileRect { 0U, 0U, 4U, 4U }, target, nullptr, nullptr);
    const int32_t qx      = __VERIFIER_nondet_int() % 8 - 2;
    const uint32_t picked = temeraire::queryPickedEntity(target, qx, 0);
    assert((qx < 0 || qx >= 4) ? (picked == 0U) : (picked == 0U || picked == 7U));

    temeraire::TranslucentEntry in[1] { { tri, 1.0F } };
    temeraire::TranslucentBatch batch {};
    assert(temeraire::buildSortedTranslucentBatch(in, 1U, batch) == temeraire::Status::Ok);
    temeraire::EditorOverlayConfig overlayCfg {};
    overlayCfg.showGrid         = true;
    overlayCfg.selectedEntityId = 7U;
    temeraire::applyEditorOverlayPass(target, overlayCfg);
    float inspDepth[16] {};
    assert(temeraire::renderInspectionPass(temeraire::InspectionLayerView { nullptr, 1U, inspDepth, 16U }, target)
        == temeraire::Status::InvalidArgument);
    assert(temeraire::renderInspectionPass(temeraire::InspectionLayerView { &tri, 1U, inspDepth, 16U }, target)
        == temeraire::Status::Ok);
    temeraire::ScreenTriangle3D trTri = tri;
    trTri.attrs[0].opacity            = 0.5F;
    trTri.attrs[1].opacity            = 0.5F;
    trTri.attrs[2].opacity            = 0.5F;
    temeraire::rasteriseTranslucentTriangleInBin16x16(
        trTri, temeraire::TileRect { 0U, 0U, 4U, 4U }, target, nullptr, nullptr);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
