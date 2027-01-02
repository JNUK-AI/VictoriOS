// @esbmc-sources: userspace/libs/temeraire/src/CpuTileBackend.cpp
// @esbmc-extra-flags: --unwind 18 -D__ESBMC__
#include "temeraire/TileExecutor.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

static temeraire::DamageTracker g_dmg;
static temeraire::TilePartition g_part;

int main()
{
    assert(g_dmg.reset(128U, 128U) == temeraire::Status::Ok);
    g_dmg.markTileDirty(0U, 0U);
    g_dmg.markTileDirty(1U, 0U);
    assert(temeraire::partitionDirtyTiles(g_dmg, 2U, g_part) == temeraire::Status::Ok);
    assert(g_part.workerCount == 2U);
    assert(temeraire::verifyPartitionDisjoint(g_part));
    assert(temeraire::partitionDirtyTiles(g_dmg, 0U, g_part) == temeraire::Status::Ok);
    assert(g_part.workerCount == 1U);

    const size_t symWorkers = static_cast<size_t>(__VERIFIER_nondet_uint() % 8U) + 1U;
    const temeraire::DamageTracker emptyDmg {};
    assert(temeraire::partitionDirtyTiles(emptyDmg, symWorkers, g_part) == temeraire::Status::InvalidArgument);

    temeraire::LinearRgba bufA[4] {};
    temeraire::LinearRgba bufB[4] {};
    const temeraire::LinearRgba src { 0.5F, 0.25F, 0.75F, 1.0F };
    temeraire::shadeSpanScalar(bufA, src, 1U);
    temeraire::shadeSpanSimd4(bufB, src, 1U);
    assert(bufA[0].r == bufB[0].r);
    assert(bufA[0].a == bufB[0].a);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
