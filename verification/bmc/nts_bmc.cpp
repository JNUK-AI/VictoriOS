#include "victorios/net/NtsClient.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned long long __VERIFIER_nondet_ulonglong();

int main()
{
    victorios::net::NtsCookieJar jar;
    uint8_t exp[32] {};
    uint8_t cookie[16] {};
    uint8_t nonce[12] {};
    uint8_t uid[32] {};
    uint8_t pkt[victorios::net::kNtsPacketBytes] {};

    // Unverified TLS 1.3 handshake must leave NTS jar unarmed.
    assert(!victorios::net::runNtsKeTls13(jar, exp, cookie, false));
    assert(!jar.ready);
    assert(!victorios::net::buildNtsQuery(jar, nonce, uid, 10ULL, pkt));

    // Rollback timestamp check must reject older epochs symbolically.
    jar.lastEpoch      = 500ULL;
    const uint64_t old = __VERIFIER_nondet_ulonglong() % 500ULL;
    assert(!jar.isMonotonic(old));
    assert(jar.isMonotonic(500ULL));

    uint64_t accepted = 0ULL;
    assert(!victorios::net::verifyNtsResponse(jar, pkt, victorios::net::kNtsDefaultMaxStepSec, accepted));
    jar.clear();
    assert(!jar.hasPendingQuery);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
