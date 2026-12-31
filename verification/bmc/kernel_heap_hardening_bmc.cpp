#include "victorios/mm/KernelHeap.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned long long __VERIFIER_nondet_ulonglong();

int main()
{
    const uint64_t ptr    = __VERIFIER_nondet_ulonglong();
    const uint64_t secret = __VERIFIER_nondet_ulonglong();
    const uint64_t slot   = __VERIFIER_nondet_ulonglong();
    const uint64_t masked = victorios::mm::maskFreelistPtr(ptr, secret, slot);
    assert(victorios::mm::maskFreelistPtr(masked, secret, slot) == ptr);

    victorios::mm::HeapQuarantineRing ring {};
    uint64_t evicted = 0ULL;
    assert(!victorios::mm::quarantinePush(ring, 0ULL, evicted));
    assert(victorios::mm::quarantinePush(ring, 0x1000ULL, evicted));
    assert(evicted == 0ULL && ring.count == 1U);
    uint64_t popped = 0ULL;
    assert(victorios::mm::quarantineDrain(ring, popped));
    assert(popped == 0x1000ULL && ring.count == 0U);
    assert(!victorios::mm::quarantineDrain(ring, popped));

    assert(victorios::mm::selectRandomSlot(ptr, 8U) < 8U);
    assert(victorios::mm::selectRandomSlot(ptr, 0U) == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
