#include "victorios/tls/X509DerVerifier.hpp"

#include <gtest/gtest.h>

#include <cstring>

namespace {

void writeBe64(uint8_t out[8], uint64_t val)
{
    for (size_t i = 0U; i < 8U; ++i) {
        out[i] = static_cast<uint8_t>((val >> ((7U - i) * 8U)) & 0xFFULL);
    }
}

size_t buildCert(const uint8_t issuerSk[64], const uint8_t subjectPub[32], uint8_t flags, uint8_t pathLen,
    uint64_t notBefore, uint64_t notAfter, const char* sanDns, uint8_t out[256])
{
    const size_t sanLen = (sanDns != nullptr) ? std::strlen(sanDns) : 0U;
    uint8_t tbsBody[160] {};
    size_t p     = 0U;
    tbsBody[p++] = 0xA0U;
    tbsBody[p++] = 0x03U;
    tbsBody[p++] = 0x02U;
    tbsBody[p++] = 0x01U;
    tbsBody[p++] = 0x02U;
    tbsBody[p++] = 0x01U;
    tbsBody[p++] = 0x01U;
    tbsBody[p++] = flags;
    tbsBody[p++] = 0x30U;
    tbsBody[p++] = 20U;
    tbsBody[p++] = 0x02U;
    tbsBody[p++] = 0x08U;
    writeBe64(tbsBody + p, notBefore);
    p += 8U;
    tbsBody[p++] = 0x02U;
    tbsBody[p++] = 0x08U;
    writeBe64(tbsBody + p, notAfter);
    p += 8U;
    tbsBody[p++] = 0x02U;
    tbsBody[p++] = 0x01U;
    tbsBody[p++] = pathLen;
    tbsBody[p++] = 0x04U;
    tbsBody[p++] = 32U;
    std::memcpy(tbsBody + p, subjectPub, 32U);
    p += 32U;
    tbsBody[p++] = 0x82U;
    tbsBody[p++] = static_cast<uint8_t>(sanLen);
    if (sanLen > 0U) {
        std::memcpy(tbsBody + p, sanDns, sanLen);
        p += sanLen;
    }

    uint8_t tbs[164] {};
    tbs[0] = 0x30U;
    tbs[1] = static_cast<uint8_t>(p);
    std::memcpy(tbs + 2U, tbsBody, p);
    const size_t tbsTotal = p + 2U;

    uint8_t sig[64] {};
    victorios::crypto::ed25519Sign(issuerSk, victorios::types::Span<const uint8_t>(tbs, tbsTotal), sig);

    const size_t certBodyLen = tbsTotal + 66U;
    size_t outPos            = 0U;
    out[outPos++]            = 0x30U;
    if (certBodyLen >= 128U) {
        out[outPos++] = 0x81U;
    }
    out[outPos++] = static_cast<uint8_t>(certBodyLen);
    std::memcpy(out + outPos, tbs, tbsTotal);
    outPos += tbsTotal;
    out[outPos++] = 0x04U;
    out[outPos++] = 64U;
    std::memcpy(out + outPos, sig, 64U);
    outPos += 64U;
    return outPos;
}

TEST(X509DerVerifierTest, AcceptsCanonicalDerAndEnforcesConstraintsValiditySanAndBinding)
{
    const uint8_t caSeed[32] { 0x11U, 0x22U, 0x33U };
    const uint8_t leafSeed[32] { 0x44U, 0x55U, 0x66U };
    uint8_t caPub[32] {};
    uint8_t caSk[64] {};
    uint8_t leafPub[32] {};
    uint8_t leafSk[64] {};
    victorios::crypto::ed25519Keypair(caSeed, caPub, caSk);
    victorios::crypto::ed25519Keypair(leafSeed, leafPub, leafSk);

    uint8_t caDer[256] {};
    const size_t caLen = buildCert(caSk, caPub, 0x05U, 1U, 100ULL, 1000ULL, "", caDer);
    victorios::tls::ParsedCert caCert {};
    ASSERT_TRUE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(caDer, caLen), caCert));
    EXPECT_TRUE(caCert.isCa);
    EXPECT_TRUE(caCert.keyCertSign);

    uint8_t leafDer[256] {};
    const size_t leafLen = buildCert(caSk, leafPub, 0x00U, 0U, 200ULL, 900ULL, "*.example.com", leafDer);
    victorios::tls::ParsedCert leafCert {};
    ASSERT_TRUE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(leafDer, leafLen), leafCert));
    EXPECT_TRUE(victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(leafDer, leafLen), leafCert, caCert, "api.example.com", 500ULL));

    // SAN mismatch and multi-level wildcard rejection.
    EXPECT_FALSE(victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(leafDer, leafLen), leafCert, caCert, "a.b.example.com", 500ULL));
    EXPECT_FALSE(victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(leafDer, leafLen), leafCert, caCert, "evil.org", 500ULL));

    // Expired or not-yet-valid rejected.
    EXPECT_FALSE(victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(leafDer, leafLen), leafCert, caCert, "api.example.com", 150ULL));
    EXPECT_FALSE(victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(leafDer, leafLen), leafCert, caCert, "api.example.com", 950ULL));

    // Leaf cannot sign another certificate (issuer.isCa && issuer.keyCertSign required).
    EXPECT_FALSE(victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(leafDer, leafLen), leafCert, leafCert, "api.example.com", 500ULL));

    // PathLen violation: sub-CA with pathLen=1 signed by CA with pathLen=1 must fail.
    uint8_t subCaDer[256] {};
    const size_t subCaLen = buildCert(caSk, leafPub, 0x05U, 1U, 200ULL, 900ULL, "", subCaDer);
    victorios::tls::ParsedCert subCa {};
    ASSERT_TRUE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(subCaDer, subCaLen), subCa));
    EXPECT_FALSE(victorios::tls::verifyCertChain(
        victorios::types::Span<const uint8_t>(subCaDer, subCaLen), subCa, caCert, "", 500ULL));

    // Unknown critical extension and BER indefinite length rejected.
    uint8_t badExt[256] {};
    const size_t badLen = buildCert(caSk, leafPub, 0x02U, 0U, 200ULL, 900ULL, "api.example.com", badExt);
    victorios::tls::ParsedCert parsed {};
    EXPECT_FALSE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(badExt, badLen), parsed));
    const uint8_t ber[4] { 0x30U, 0x80U, 0x00U, 0x00U };
    EXPECT_FALSE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(ber, sizeof(ber)), parsed));

    // OCSP staple bound to leafDer digest (replay against caDer fails).
    uint8_t ocsp[105] {};
    ocsp[0] = 0U;
    writeBe64(ocsp + 1U, 600ULL);
    victorios::crypto::Sha2::sha256(victorios::types::Span<const uint8_t>(leafDer, leafLen), ocsp + 9U);
    victorios::crypto::ed25519Sign(caSk, victorios::types::Span<const uint8_t>(ocsp, 41U), ocsp + 41U);
    EXPECT_TRUE(victorios::tls::verifyOcspStaple(victorios::types::Span<const uint8_t>(ocsp, 105U),
        victorios::types::Span<const uint8_t>(leafDer, leafLen), caPub, 500ULL));
    EXPECT_FALSE(victorios::tls::verifyOcspStaple(victorios::types::Span<const uint8_t>(ocsp, 105U),
        victorios::types::Span<const uint8_t>(caDer, caLen), caPub, 500ULL));
    EXPECT_FALSE(victorios::tls::verifyOcspStaple(victorios::types::Span<const uint8_t>(ocsp, 105U),
        victorios::types::Span<const uint8_t>(leafDer, leafLen), caPub, 700ULL));

    // CT SCT bound to leafDer digest and timestamp.
    uint8_t sct[105] {};
    sct[0] = 0U;
    writeBe64(sct + 1U, 400ULL);
    victorios::crypto::Sha2::sha256(victorios::types::Span<const uint8_t>(leafDer, leafLen), sct + 9U);
    victorios::crypto::ed25519Sign(caSk, victorios::types::Span<const uint8_t>(sct, 41U), sct + 41U);
    EXPECT_TRUE(victorios::tls::verifyCtSctList(victorios::types::Span<const uint8_t>(sct, 105U),
        victorios::types::Span<const uint8_t>(leafDer, leafLen), caPub, 500ULL));
    EXPECT_FALSE(victorios::tls::verifyCtSctList(victorios::types::Span<const uint8_t>(sct, 105U),
        victorios::types::Span<const uint8_t>(caDer, caLen), caPub, 500ULL));
}

} // namespace
