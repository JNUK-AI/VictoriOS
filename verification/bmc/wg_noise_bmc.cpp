#include "victorios/net/WireGuardNoise.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned long long __VERIFIER_nondet_ulonglong();

int main()
{
    victorios::net::WgHandshake hs {};
    assert(hs.acceptReplayCounter(0ULL));
    assert(!hs.acceptReplayCounter(0ULL));
    assert(hs.acceptReplayCounter(10ULL));
    assert(!hs.acceptReplayCounter(10ULL));

    // Stale counter older than 64-packet window must always be rejected.
    assert(hs.acceptReplayCounter(100ULL));
    const uint64_t stale = __VERIFIER_nondet_ulonglong() & 31ULL;
    assert(!hs.acceptReplayCounter(stale));

    uint8_t buf[4] { 1U, 2U, 3U, 4U };
    uint8_t out[4] {};
    uint8_t tag[16] {};
    assert(!victorios::net::wgTransportSeal(hs, victorios::types::Span<const uint8_t>(buf, 4U), out, tag));
    assert(!victorios::net::wgTransportOpen(hs, 101ULL, victorios::types::Span<const uint8_t>(out, 4U), tag, out));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
