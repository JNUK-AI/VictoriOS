// clang-format off
// @esbmc-sources: userspace/libs/temeraire/src/ColourLut.cpp userspace/libs/temeraire/src/TargetBlit.cpp userspace/libs/temeraire/src/Clipper3D.cpp userspace/libs/temeraire/src/TileBinner3D.cpp userspace/libs/temeraire/src/Raster3D.cpp userspace/libs/temeraire/src/Translucency3D.cpp userspace/libs/temeraire/src/EditorOverlay3D.cpp userspace/libs/temeraire/src/InspectionPass3D.cpp userspace/libs/temeraire/src/MaterialShading.cpp userspace/libs/temeraire/src/ShadowPass.cpp userspace/libs/temeraire/src/SsaoPass.cpp userspace/libs/temeraire/src/EnvironmentPass.cpp userspace/libs/temeraire/src/WaterRainShading.cpp
// @esbmc-extra-flags: --unwind 18
// clang-format on
#include "temeraire/Diagnostics.hpp"
#include "temeraire/DreadnoughtBridge.hpp"
#include "temeraire/OrionFacade.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    uint8_t seg[64] {};
    temeraire::MultiRegionSurface surf {};
    surf.width                 = 4U;
    surf.height                = 4U;
    surf.pitchBytes            = 16U;
    surf.format                = temeraire::PixelFormat::Rgb10A2Linear;
    surf.segmentCount          = 1U;
    surf.segments[0].data      = seg;
    surf.segments[0].sizeBytes = sizeof(seg);
    temeraire::DamageTracker dmg {};
    assert(dmg.reset(4U, 4U) == temeraire::Status::Ok);
    dmg.markTileDirty(0U, 0U);
    temeraire::FrameCommit2D commit {};
    assert(temeraire::buildAtomicFrameCommit(surf, dmg, 1U, commit) == temeraire::Status::Ok);
    assert(commit.colourSpace == temeraire::ColourSpaceTag::Linear10);
    assert(commit.segmentCount == 1U);

    temeraire::FrameCommit2D badCommit {};
    badCommit.segmentCount = 999U;
    uint64_t ignoredBytes  = 0ULL;
    assert(temeraire::sumCommitSegments(badCommit, ignoredBytes) == temeraire::Status::OutOfBounds);
    badCommit.width                 = 4U;
    badCommit.height                = 4U;
    badCommit.pitchBytes            = 0U;
    badCommit.segmentCount          = 1U;
    badCommit.segments[0].sizeBytes = 64U;
    assert(temeraire::validateFrameCommit(badCommit) == temeraire::Status::InvalidArgument);
    temeraire::DamageTracker mismatchDmg {};
    assert(mismatchDmg.reset(8U, 8U) == temeraire::Status::Ok);
    assert(temeraire::buildAtomicFrameCommit(surf, mismatchDmg, 2U, badCommit) == temeraire::Status::InvalidArgument);

    temeraire::RendererFacade renderer {};
    const uint32_t badReq = (__VERIFIER_nondet_uint() % 5U) + 3U;
    if ((badReq != 4U) && (badReq != 8U)) {
        assert(renderer.setSamples(badReq) == temeraire::Status::InvalidArgument);
    }

    temeraire::LinearRgba msaaCol[16] {};
    uint32_t msaaId[16] {};
    float msaaDepth[16] {};
    temeraire::LinearRgba resCol[16] {};
    uint32_t resId[16] {};
    temeraire::AttachmentArena arena { msaaCol, msaaId, msaaDepth, resCol, resId, 16U, 16U };
    assert(renderer.setSamples(2U) == temeraire::Status::Ok);
    assert(renderer.bindTarget(temeraire::ViewportBounds { 2U, 2U }, arena) == temeraire::Status::Ok);
    assert(renderer.pick(-1, 0) == 0U);
    const temeraire::Rgba8 px = renderer.pixel(-1, 0);
    assert(px.a == 0U);

    temeraire::FrameDiagnostics diag {};
    diag.dirtyTiles = 1U;
    diag.totalTiles = 4U;
    diag.frameMs    = 1.25F;
    char text[128] {};
    assert(temeraire::formatDiagnosticsText(diag, text, sizeof(text)) > 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
