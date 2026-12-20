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

    // 2. Zero length and bounded requests succeed cleanly.
    assert(pool.fillBytes(buf, 0U));
    assert(pool.fillBytes(buf, sizeof(buf)));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
