#include "victorios/net/DnssecResolver.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned int __VERIFIER_nondet_uint();

int main()
{
    uint8_t rr[4] { 0x01U, 0x02U, 0x03U, 0x04U };
    uint8_t rootKey[32] {};
    uint8_t zoneKey[32] {};
    victorios::net::DnsDelegation del {};
    del.childZone = "a.org";
    del.keyFlags  = 0x0101U;
    del.inception = 10ULL;
    del.expiry    = 100ULL;

    victorios::net::DnsRecordView rec {};
    rec.ownerName          = "w.a.org";
    rec.signerZone         = "a.org";
    rec.rrsetData          = rr;
    rec.rrsetLen           = 4U;
    rec.encryptedTransport = false;
    rec.sigInception       = 10ULL;
    rec.sigExpiry          = 100ULL;
    assert(!rec.isWellFormed(512U));
    assert(!victorios::net::resolveDoTDoh(rec, rootKey, del, 20ULL));

    // Expired RRSIG and out-of-bailiwick owner fail closed.
    rec.encryptedTransport = true;
    assert(!victorios::net::validateRrsig(rec, zoneKey, 101ULL));
    rec.ownerName = "w.b.org";
    assert(!rec.isInBailiwick());
    assert(!victorios::net::resolveDoTDoh(rec, rootKey, del, 20ULL));

    // Null anchor key fails closed.
    assert(!victorios::net::verifyDnskeyChain(nullptr, del, 20ULL));

    // Symbolic oversized RRset fails closed.
    rec.ownerName = "w.a.org";
    rec.rrsetLen  = 513U + (__VERIFIER_nondet_uint() & 0xFFU);
    assert(!rec.isWellFormed(512U));

    uint8_t delBuf[128] {};
    size_t delLen = 0U;
    assert(del.buildSignedPayload(delBuf, delLen));
    assert(delLen > 0U);
    uint8_t rrBuf[768] {};
    size_t rrLen = 0U;
    assert(!rec.buildSignedPayload(rrBuf, rrLen));
    assert(rrLen == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
