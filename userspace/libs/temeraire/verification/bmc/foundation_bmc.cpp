// @esbmc-sources: userspace/libs/temeraire/src/ColourLut.cpp userspace/libs/temeraire/src/TargetBlit.cpp
// @esbmc-extra-flags: --unwind 18
#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/DamageTracker.hpp"
#include "temeraire/Math.hpp"
#include "temeraire/MultiRegionSurface.hpp"
#include "temeraire/RenderTarget.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    const uint32_t w = (__VERIFIER_nondet_uint() % 4U) + 1U;
    const uint32_t h = (__VERIFIER_nondet_uint() % 4U) + 1U;
    temeraire::ViewportBounds vp {};
    assert(temeraire::validateViewport(static_cast<int32_t>(w), static_cast<int32_t>(h), &vp) == temeraire::Status::Ok);
    assert(temeraire::validateViewport(0, 10) == temeraire::Status::InvalidArgument);
    assert(temeraire::validateViewport(4000, 10) == temeraire::Status::OutOfBounds);

    const temeraire::Mat4 id   = temeraire::Mat4::identity();
    const temeraire::Vec3 vsum = temeraire::Vec3 { 1.0F, 2.0F, 3.0F } + temeraire::Vec3 { 4.0F, 5.0F, 6.0F };
    assert(id.m[0] == 1.0F);
    assert(vsum.x == 5.0F);

    const temeraire::LinearRgba dec = temeraire::decodePixelToLinear(0U, temeraire::PixelFormat::Rgb10A2Linear);
    assert(dec.r == 0.0F);
    assert(temeraire::encodeLinearToRgb10A2(dec) == 0U);

    uint8_t segBuf[64] {};
    temeraire::MultiRegionSurface surf {};
    surf.width                 = 4U;
    surf.height                = 4U;
    surf.pitchBytes            = 16U;
    surf.segmentCount          = 1U;
    surf.segments[0].data      = segBuf;
    surf.segments[0].sizeBytes = sizeof(segBuf);
    assert(temeraire::validateSurfaceLayout(surf) == temeraire::Status::Ok);
    assert(temeraire::writeSurfacePixelWord(surf, 1U, 1U, 0xFF112233U) == temeraire::Status::Ok);
    uint32_t outWord = 0U;
    assert(temeraire::readSurfacePixelWord(surf, 1U, 1U, &outWord) == temeraire::Status::Ok);
    assert(outWord == 0xFF112233U);

    temeraire::DamageTracker dmg {};
    assert(dmg.reset(64U, 64U) == temeraire::Status::Ok);
    dmg.markTileDirty(0U, 0U);
    const temeraire::DamageBatch batch = dmg.coalesce();
    assert(batch.count == 1U);

    temeraire::LinearRgba msaaCol[4] {};
    uint32_t msaaId[4] {};
    float msaaDepth[4] {};
    temeraire::LinearRgba resCol[4] {};
    uint32_t resId[4] {};
    temeraire::AttachmentArena arena { msaaCol, msaaId, msaaDepth, resCol, resId, 4U, 4U };
    temeraire::RenderTarget target {};
    assert(target.bind(temeraire::ViewportBounds { 2U, 2U }, 1U, arena) == temeraire::Status::Ok);
    assert(temeraire::readResolvedPixel(target, -1, 0).a == 0U);
    assert(temeraire::copyDirtyTilesToSurface(target, dmg, surf) == temeraire::Status::InvalidArgument);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
