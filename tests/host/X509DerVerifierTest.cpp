#include "victorios/tls/X509DerVerifier.hpp"

#include <gtest/gtest.h>

namespace {

size_t buildValidCert(const uint8_t issuerSk[64], const uint8_t subjectPub[32], uint8_t flags, uint8_t out[128])
{
    // TBS sequence: [A0 03 02 01 02] [01 01 flags] [04 20 subjectPub(32)] => 42 bytes payload.
    uint8_t tbs[44] {};
    tbs[0]  = 0x30U;
    tbs[1]  = 42U;
    tbs[2]  = 0xA0U;
    tbs[3]  = 0x03U;
    tbs[4]  = 0x02U;
    tbs[5]  = 0x01U;
    tbs[6]  = 0x02U;
    tbs[7]  = 0x01U;
    tbs[8]  = 0x01U;
    tbs[9]  = flags;
    tbs[10] = 0x04U;
    tbs[11] = 32U;
    for (size_t i = 0U; i < 32U; ++i) {
        tbs[12U + i] = subjectPub[i];
    }
    uint8_t sig[64] {};
    victorios::crypto::ed25519Sign(issuerSk, victorios::types::Span<const uint8_t>(tbs + 2U, 42U), sig);

    // Root sequence: [tbs(44)] [04 40 sig(64)] => 110 bytes payload.
    out[0] = 0x30U;
    out[1] = 110U;
    for (size_t i = 0U; i < 44U; ++i) {
        out[2U + i] = tbs[i];
    }
    out[46] = 0x04U;
    out[47] = 64U;
    for (size_t i = 0U; i < 64U; ++i) {
        out[48U + i] = sig[i];
    }
    return 112U;
}

TEST(X509DerVerifierTest, AcceptsCanonicalDerAndRejectsBerAndBadExtensions)
{
    const uint8_t seed[32] { 0x11U, 0x22U, 0x33U };
    uint8_t pub[32] {};
    uint8_t sk[64] {};
    victorios::crypto::ed25519Keypair(seed, pub, sk);

    uint8_t der[128] {};
    const size_t len = buildValidCert(sk, pub, 0x01U, der);
    victorios::tls::ParsedCert parsed {};
    ASSERT_TRUE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(der, len), parsed));
    EXPECT_EQ(parsed.version, 2U);
    EXPECT_TRUE(parsed.isCa);
    EXPECT_TRUE(victorios::tls::verifyCertChain(victorios::types::Span<const uint8_t>(der, len), parsed, pub));

    // Unknown critical extension bit (0x02) must fail closed.
    uint8_t badExt[128] {};
    const size_t badLen = buildValidCert(sk, pub, 0x02U, badExt);
    EXPECT_FALSE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(badExt, badLen), parsed));

    // Indefinite BER length and non-minimal long length must be rejected.
    const uint8_t ber[4] { 0x30U, 0x80U, 0x00U, 0x00U };
    EXPECT_FALSE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(ber, sizeof(ber)), parsed));
    const uint8_t nonMin[4] { 0x04U, 0x81U, 0x01U, 0xAAU };
    victorios::tls::DerSpan ds { nonMin, sizeof(nonMin), 0U };
    victorios::tls::DerSpan out {};
    EXPECT_FALSE(ds.readTlv(0x04U, out));

    // Valid long DER length (128 bytes) succeeds.
    uint8_t longBuf[131] {};
    longBuf[0] = 0x04U;
    longBuf[1] = 0x81U;
    longBuf[2] = 0x80U;
    victorios::tls::DerSpan longDs { longBuf, sizeof(longBuf), 0U };
    EXPECT_TRUE(longDs.readTlv(0x04U, out));
    EXPECT_EQ(out.size, 128U);

    // Leading zero in long length must be rejected.
    const uint8_t leadZero[5] { 0x04U, 0x82U, 0x00U, 0x80U, 0x00U };
    victorios::tls::DerSpan lzDs { leadZero, sizeof(leadZero), 0U };
    EXPECT_FALSE(lzDs.readTlv(0x04U, out));

    // OCSP staple verification (good vs revoked vs expired).
    uint8_t ocsp[73] {};
    ocsp[0] = 0U;
    ocsp[8] = 200U;
    victorios::crypto::ed25519Sign(sk, victorios::types::Span<const uint8_t>(ocsp, 9U), ocsp + 9U);
    EXPECT_TRUE(victorios::tls::verifyOcspStaple(victorios::types::Span<const uint8_t>(ocsp, 73U), pub, 100ULL));
    EXPECT_FALSE(victorios::tls::verifyOcspStaple(victorios::types::Span<const uint8_t>(ocsp, 73U), pub, 300ULL));
    ocsp[0] = 1U;
    EXPECT_FALSE(victorios::tls::verifyOcspStaple(victorios::types::Span<const uint8_t>(ocsp, 73U), pub, 100ULL));

    // CT SCT verification.
    uint8_t sct[65] {};
    sct[0] = 0U;
    victorios::crypto::ed25519Sign(sk, victorios::types::Span<const uint8_t>(sct, 1U), sct + 1U);
    EXPECT_TRUE(victorios::tls::verifyCtSctList(victorios::types::Span<const uint8_t>(sct, 65U), pub));
    sct[0] = 2U;
    EXPECT_FALSE(victorios::tls::verifyCtSctList(victorios::types::Span<const uint8_t>(sct, 65U), pub));
}

} // namespace
