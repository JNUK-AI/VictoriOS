#include "victorios/net/DnssecResolver.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    uint8_t rr[4] { 0x01U, 0x02U, 0x03U, 0x04U };
    uint8_t rootKey[32] {};
    uint8_t zoneKey[32] {};
    uint8_t sig[64] {};

    // Unencrypted DNS transport must always be rejected.
    victorios::net::DnsRecordView rec {};
    rec.rrsetData          = rr;
    rec.rrsetLen           = 4U;
    rec.encryptedTransport = false;
    rec.sigExpiry          = 100ULL;
    assert(!rec.isWellFormed(512U));
    assert(!victorios::net::resolveDoTDoh(rec, rootKey, zoneKey, sig, 10ULL));

    // Concrete expired RRSIG must be rejected before entering Curve25519 verification.
    rec.encryptedTransport = true;
    assert(!victorios::net::validateRrsig(rec, zoneKey, 101ULL));

    // Null anchor key fails closed.
    assert(!victorios::net::verifyDnskeyChain(nullptr, zoneKey, sig));

    // Symbolic oversized RRset fails closed.
    rec.rrsetLen = 513U + (__VERIFIER_nondet_uint() & 0xFFU);
    assert(!rec.isWellFormed(512U));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
