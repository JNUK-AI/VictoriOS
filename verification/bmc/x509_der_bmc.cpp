#include "victorios/tls/X509DerVerifier.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    const uint8_t ber[4] { 0x30U, 0x80U, 0x00U, 0x00U };
    victorios::tls::DerSpan span { ber, sizeof(ber), 0U };
    victorios::tls::DerSpan out {};
    assert(!span.readTlv(0x30U, out));

    const uint8_t nonMin[4] { 0x04U, 0x81U, 0x01U, 0xAAU };
    victorios::tls::DerSpan span2 { nonMin, sizeof(nonMin), 0U };
    assert(!span2.readTlv(0x04U, out));

    const uint8_t valid[3] { 0x04U, 0x01U, 0x42U };
    victorios::tls::DerSpan span3 { valid, sizeof(valid), 0U };
    const uint8_t tag = __VERIFIER_nondet_uchar();
    if (tag != 0x04U) {
        assert(!span3.readTlv(tag, out));
    }

    victorios::tls::ParsedCert leaf {};
    victorios::tls::ParsedCert nonCaIssuer {};
    nonCaIssuer.isCa        = false;
    nonCaIssuer.keyCertSign = false;
    assert(!victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(ber, sizeof(ber)), leaf, nonCaIssuer, "a.example", 100ULL));

    // Wildcard must never match multiple labels.
    leaf.reset();
    leaf.sanDnsName[0] = '*';
    leaf.sanDnsName[1] = '.';
    leaf.sanDnsName[2] = 'a';
    leaf.sanDnsName[3] = '.';
    leaf.sanDnsName[4] = 'b';
    leaf.sanDnsLen     = 5U;
    assert(!leaf.matchesHostname("x.y.a.b"));
    assert(leaf.matchesHostname("x.a.b"));

    assert(!victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(ber, sizeof(ber)), leaf));

    // Symbolic validity epoch and TBSCertificate bounds wraparound rejection.
    leaf.notBefore          = 100ULL;
    leaf.notAfter           = 200ULL;
    const uint64_t nowEpoch = 50ULL;
    assert((nowEpoch < leaf.notBefore) || (nowEpoch > leaf.notAfter));
    assert(!victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(valid, sizeof(valid)), leaf, nonCaIssuer, "x.a.b", nowEpoch));
    leaf.tbsOffset = SIZE_MAX;
    leaf.tbsLen    = 16U;
    victorios::tls::ParsedCert caIssuer {};
    caIssuer.isCa        = true;
    caIssuer.keyCertSign = true;
    assert(!victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(valid, sizeof(valid)), leaf, caIssuer, "x.a.b", 150ULL));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
