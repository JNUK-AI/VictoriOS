#include "victorios/tls/Tls13Engine.hpp"

#include <gtest/gtest.h>

#include <cstring>

namespace {

void putBe64(uint8_t out[8], uint64_t val)
{
    for (size_t i = 0U; i < 8U; ++i) {
        out[i] = static_cast<uint8_t>((val >> ((7U - i) * 8U)) & 0xFFULL);
    }
}

size_t makeCert(const uint8_t issuerSk[64], const uint8_t subjectPub[32], uint8_t flags, uint8_t pathLen,
    uint64_t notBefore, uint64_t notAfter, const char* sanDns, uint8_t out[256])
{
    const size_t sanLen = (sanDns != nullptr) ? std::strlen(sanDns) : 0U;
    uint8_t body[160] {};
    size_t p  = 0U;
    body[p++] = 0xA0U;
    body[p++] = 0x03U;
    body[p++] = 0x02U;
    body[p++] = 0x01U;
    body[p++] = 0x02U;
    body[p++] = 0x01U;
    body[p++] = 0x01U;
    body[p++] = flags;
    body[p++] = 0x30U;
    body[p++] = 20U;
    body[p++] = 0x02U;
    body[p++] = 0x08U;
    putBe64(body + p, notBefore);
    p += 8U;
    body[p++] = 0x02U;
    body[p++] = 0x08U;
    putBe64(body + p, notAfter);
    p += 8U;
    body[p++] = 0x02U;
    body[p++] = 0x01U;
    body[p++] = pathLen;
    body[p++] = 0x04U;
    body[p++] = 32U;
    std::memcpy(body + p, subjectPub, 32U);
    p += 32U;
    body[p++] = 0x82U;
    body[p++] = static_cast<uint8_t>(sanLen);
    if (sanLen > 0U) {
        std::memcpy(body + p, sanDns, sanLen);
        p += sanLen;
    }
    uint8_t tbs[164] {};
    tbs[0] = 0x30U;
    tbs[1] = static_cast<uint8_t>(p);
    std::memcpy(tbs + 2U, body, p);
    const size_t tbsTotal = p + 2U;
    uint8_t sig[64] {};
    victorios::crypto::ed25519Sign(issuerSk, victorios::types::Span<const uint8_t>(tbs, tbsTotal), sig);
    const size_t certBodyLen = tbsTotal + 66U;
    size_t op                = 0U;
    out[op++]                = 0x30U;
    if (certBodyLen >= 128U) {
        out[op++] = 0x81U;
    }
    out[op++] = static_cast<uint8_t>(certBodyLen);
    std::memcpy(out + op, tbs, tbsTotal);
    op += tbsTotal;
    out[op++] = 0x04U;
    out[op++] = 64U;
    std::memcpy(out + op, sig, 64U);
    op += 64U;
    return op;
}

TEST(Tls13EngineTest, RequiresAuthenticatedHandshakeAndProtectsRecords)
{
    const uint8_t caSeed[32] { 0x10U };
    const uint8_t srvSeed[32] { 0x20U };
    uint8_t caPub[32] {};
    uint8_t caSk[64] {};
    uint8_t srvPub[32] {};
    uint8_t srvSk[64] {};
    victorios::crypto::ed25519Keypair(caSeed, caPub, caSk);
    victorios::crypto::ed25519Keypair(srvSeed, srvPub, srvSk);

    uint8_t caDer[256] {};
    const size_t caLen = makeCert(caSk, caPub, 0x05U, 1U, 100ULL, 1000ULL, "", caDer);
    victorios::tls::ParsedCert caCert {};
    ASSERT_TRUE(victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(caDer, caLen), caCert));

    uint8_t srvDer[256] {};
    const size_t srvLen = makeCert(caSk, srvPub, 0x00U, 0U, 200ULL, 900ULL, "srv.example.com", srvDer);

    victorios::tls::TlsSession client {};
    uint8_t rnd[32] { 0x12U };
    uint8_t ch[40] {};
    ASSERT_EQ(victorios::tls::clientHelloEncode(client, rnd, ch, sizeof(ch)), 40U);
    EXPECT_FALSE(victorios::tls::serverHelloProcess(
        client, 0x0303U, victorios::tls::kGroupX25519MlKem768, victorios::tls::kCipherChacha20Poly1305));
    EXPECT_EQ(client.state, victorios::tls::TlsState::Failed);

    client = victorios::tls::TlsSession {};
    ASSERT_EQ(victorios::tls::clientHelloEncode(client, rnd, ch, sizeof(ch)), 40U);
    ASSERT_TRUE(victorios::tls::serverHelloProcess(client, victorios::tls::kTlsVersion13,
        victorios::tls::kGroupX25519MlKem768, victorios::tls::kCipherChacha20Poly1305));

    const uint8_t mlkem[32] { 0xAAU };
    const uint8_t x25519[32] { 0xBBU };
    const uint8_t transcript[32] { 0xCCU };
    ASSERT_TRUE(victorios::tls::deriveHandshakeKeys(client, mlkem, x25519, transcript));
    EXPECT_EQ(client.state, victorios::tls::TlsState::WaitEncryptedExtensions);

    // Application records must be rejected before Finished completes.
    const uint8_t msg[5] { 'h', 'e', 'l', 'l', 'o' };
    uint8_t ct[6] {};
    uint8_t tag[16] {};
    EXPECT_FALSE(victorios::tls::sealRecord(client, victorios::types::Span<const uint8_t>(msg, 5U), ct, tag));

    const uint8_t ee[2] { 0x00U, 0x00U };
    ASSERT_TRUE(victorios::tls::processEncryptedExtensions(client, ee));
    ASSERT_TRUE(victorios::tls::processServerCertificate(
        client, victorios::types::Span<const uint8_t>(srvDer, srvLen), caCert, "srv.example.com", 500ULL));

    // Sign RFC 8446 130-byte CertificateVerify context (raw 32-byte signature must be rejected).
    uint8_t rawSig[64] {};
    victorios::crypto::ed25519Sign(srvSk, client.transcriptHash, rawSig);
    victorios::tls::TlsSession badCv = client;
    EXPECT_FALSE(victorios::tls::processCertificateVerify(badCv, rawSig));
    EXPECT_EQ(badCv.state, victorios::tls::TlsState::Failed);

    uint8_t cvInput[130] {};
    victorios::tls::buildTls13CertVerifyInput(client.transcriptHash, cvInput);
    uint8_t cvSig[64] {};
    victorios::crypto::ed25519Sign(srvSk, cvInput, cvSig);
    ASSERT_TRUE(victorios::tls::processCertificateVerify(client, cvSig));

    // Verify Finished MAC check and transition to Connected.
    uint8_t fin[32] {};
    ASSERT_TRUE(victorios::tls::computeServerFinished(client, fin));
    victorios::tls::TlsSession badFin = client;
    uint8_t tamperedFin[32] {};
    std::memcpy(tamperedFin, fin, 32U);
    tamperedFin[0] ^= 0x01U;
    EXPECT_FALSE(victorios::tls::processServerFinished(badFin, tamperedFin));
    EXPECT_EQ(badFin.state, victorios::tls::TlsState::Failed);

    ASSERT_TRUE(victorios::tls::processServerFinished(client, fin));
    EXPECT_EQ(client.state, victorios::tls::TlsState::Connected);

    // Mirror server keys for authenticated record round-trip and ContentType check.
    victorios::tls::TlsSession server = client;
    std::memcpy(server.serverWriteKey, client.clientWriteKey, 32U);
    std::memcpy(server.serverWriteIv, client.clientWriteIv, 12U);
    ASSERT_TRUE(victorios::tls::sealRecord(client, victorios::types::Span<const uint8_t>(msg, 5U), ct, tag, 0x17U));
    uint8_t pt[5] {};
    uint8_t ctType = 0U;
    ASSERT_TRUE(victorios::tls::openRecord(server, ct, tag, pt, &ctType));
    EXPECT_EQ(ctType, 0x17U);
    EXPECT_EQ(std::memcmp(pt, msg, 5U), 0);

    // Tampered tag must fail and keep recvSeq unchanged.
    tag[0] ^= 0xFFU;
    EXPECT_FALSE(victorios::tls::openRecord(server, ct, tag, pt, &ctType));
    EXPECT_EQ(server.recvSeq, 1ULL);

    // Sequence exhaustion at UINT64_MAX must fail closed and wipe session.
    client.sendSeq = UINT64_MAX;
    EXPECT_FALSE(victorios::tls::sealRecord(client, victorios::types::Span<const uint8_t>(msg, 5U), ct, tag));
    EXPECT_EQ(client.state, victorios::tls::TlsState::Failed);
}

} // namespace
