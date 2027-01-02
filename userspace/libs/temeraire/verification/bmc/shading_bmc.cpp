// clang-format off
// @esbmc-sources: userspace/libs/temeraire/src/MaterialShading.cpp userspace/libs/temeraire/src/ShadowPass.cpp userspace/libs/temeraire/src/SsaoPass.cpp userspace/libs/temeraire/src/LightBake.cpp userspace/libs/temeraire/src/EnvironmentPass.cpp userspace/libs/temeraire/src/WaterRainShading.cpp
// @esbmc-extra-flags: --unwind 8
// clang-format on
#include "temeraire/InteriorProbe.hpp"
#include "temeraire/MaterialLibrary.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    temeraire::Rgba8 col[4] {};
    temeraire::Rgba8 resp[4] {};
    temeraire::DetailLayerView layer { col, resp };
    temeraire::MaterialLibraryView lib { 2U, 1U, &layer, 1U, 0U, 0U };
    assert(temeraire::validateMaterialLibrary(lib) == temeraire::Status::Ok);
    const temeraire::MaterialSample s0 = temeraire::sampleDetailLayer(lib, 0U, temeraire::Vec2 { 0.0F, 0.0F });
    assert(s0.roughness == 1.0F);

    temeraire::MaterialLibraryView foliageLib { 0U, 0U, nullptr, 1U, 0U, 0U };
    temeraire::FragmentInput3D fin {};
    fin.detailLayer = 1U;
    fin.opacity     = 0.25F;
    temeraire::ShadingContext ctx {};
    ctx.materials                      = &foliageLib;
    const temeraire::LinearRgba shaded = temeraire::shadeSurfaceSample(fin, ctx);
    assert(shaded.a == 0.0F);

    float sunDepth[4] {};
    temeraire::ShadowMapSet sms {};
    sms.sunSize    = 2U;
    sms.sunExtentM = 10.0F;
    sms.sunDepth   = sunDepth;
    assert(temeraire::clearAndPrepareShadows(sms, nullptr, 0U) == temeraire::Status::Ok);
    assert(temeraire::sampleSunShadowVisibility(sms, temeraire::Vec3 { 100.0F, 0.0F, 0.0F }, 0.5F) == 1.0F);

    temeraire::RenderTarget unbound {};
    temeraire::OcclusionOutput ao {};
    assert(temeraire::evaluateHalfResOcclusion(unbound, ao) == temeraire::Status::InvalidState);

    const uint32_t probes = (__VERIFIER_nondet_uint() % 8U) + 9U;
    assert(temeraire::validateInteriorProbes(nullptr, probes) == temeraire::Status::OutOfBounds);

    temeraire::Vec3 faces[6] {};
    temeraire::Vec3 outFaces[6] {};
    temeraire::LightBakeConfig badBake {};
    badBake.bounces = 9U;
    assert(temeraire::bakeInteriorFaces(badBake, faces, outFaces, 6U) == temeraire::Status::InvalidArgument);

    const temeraire::SkyAtmosphereConfig sky {};
    const temeraire::Vec3 hazed = temeraire::applyDistanceHaze(temeraire::Vec3 { 0.5F, 0.5F, 0.5F }, 0.0F, sky);
    assert(hazed.x == 0.5F);

    const temeraire::RainCell dryCell { 0.0F, -10.0F, 0.0F, 0.0F };
    const temeraire::Vec3 dry = temeraire::evaluateWetAndPuddle(dryCell, temeraire::Vec3 { 0.5F, 0.5F, 0.5F });
    assert(dry.x == 0.5F);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
