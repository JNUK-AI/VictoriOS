#include "victorios/sys/ServiceLogRing.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    victorios::sys::ServiceLogRing ring {};
    uint8_t sample[4] {};
    for (size_t i = 0U; i < 4U; ++i) {
        sample[i] = __VERIFIER_nondet_uchar();
    }
    assert(ring.write(victorios::types::Span<const uint8_t>(sample, 4U)) == 4U);
    assert(ring.size() == 4U);
    uint8_t readBack[4] {};
    assert(ring.read(readBack, 4U) == 4U);
    assert(readBack[0] == sample[0]);
    ring.reset();
    assert(ring.size() == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
