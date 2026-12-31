#include "victorios/sys/Entropy.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned long long __VERIFIER_nondet_ulonglong();

int main()
{
    victorios::sys::EntropyPool pool;
    assert(!pool.reseedFromRdseed(0U));
    const uint64_t sample = __VERIFIER_nondet_ulonglong();
    for (uint32_t i = 0U; i < 8U; ++i)
        pool.mixIrqJitter(sample ^ i, i);
    assert(pool.jitterEventCount() == 8ULL);
    assert(pool.reseedCount() == 2ULL);

    const uint8_t bootSeed[8] { 0xA1U, 0xB2U, 0xC3U, 0xD4U, 0xE5U, 0xF6U, 0x07U, 0x18U };
    pool.reseedMultiPool(bootSeed, sizeof(bootSeed), sample, 32U);
    assert(pool.jitterEventCount() == 9ULL);
    assert(pool.reseedCount() >= 3ULL);

    uint8_t out[16] {};
    assert(pool.fillBytes(out, sizeof(out)));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
