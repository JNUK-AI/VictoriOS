#include "victorios/sys/Entropy.hpp"

#include <assert.h>

extern "C" size_t __VERIFIER_nondet_ulong(void);

using victorios::sys::EntropyPool;
using victorios::sys::kMaxGetEntropyBytes;

int main()
{
    EntropyPool pool;
    uint8_t buf[16] { };

    // 1. Null buffer and lengths exceeding 256 fail closed.
    assert(!pool.fillBytes(nullptr, 8U));
    const size_t reqLen = __VERIFIER_nondet_ulong();
    if (reqLen > kMaxGetEntropyBytes)
        assert(!pool.fillBytes(buf, reqLen));

    // 2. Zero length and bounded requests succeed cleanly with fast key erasure.
    assert(pool.fillBytes(buf, 0U));
    const uint8_t seed[8] { 0x12U, 0x34U, 0x56U, 0x78U, 0x9AU, 0xBCU, 0xDEU, 0xF0U };
    pool.reseedBytes(seed, sizeof(seed));
    assert(pool.reseedCount() == 1ULL);
    assert(pool.fillBytes(buf, sizeof(buf)));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
