#include "victorios/tls/X509DerVerifier.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    // Indefinite BER length (0x80) must always be rejected.
    const uint8_t ber[4] { 0x30U, 0x80U, 0x00U, 0x00U };
    victorios::tls::DerSpan span { ber, sizeof(ber), 0U };
    victorios::tls::DerSpan out {};
    assert(!span.readTlv(0x30U, out));

    // Non-minimal BER long length (0x81 0x01 < 128) must always be rejected.
    const uint8_t nonMin[4] { 0x04U, 0x81U, 0x01U, 0xAAU };
    victorios::tls::DerSpan span2 { nonMin, sizeof(nonMin), 0U };
    assert(!span2.readTlv(0x04U, out));

    // Short DER tag-length-value rejects wrong tag symbolically.
    const uint8_t valid[3] { 0x04U, 0x01U, 0x42U };
    victorios::tls::DerSpan span3 { valid, sizeof(valid), 0U };
    const uint8_t tag = __VERIFIER_nondet_uchar();
    if (tag != 0x04U) {
        assert(!span3.readTlv(tag, out));
    }

    victorios::tls::ParsedCert cert {};
    assert(!victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(ber, sizeof(ber)), cert));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
