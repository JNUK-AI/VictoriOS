#include "victorios/tls/Tls13Engine.hpp"

#include <gtest/gtest.h>

namespace {

TEST(Tls13EngineTest, HandshakeRejectsDowngradeAndSealsRecords)
{
    victorios::tls::TlsSession client {};
    uint8_t rnd[32] {};
    rnd[0] = 0x12U;
    uint8_t ch[40] {};
    EXPECT_EQ(victorios::tls::clientHelloEncode(client, rnd, nullptr, 40U), 0U);
    EXPECT_EQ(victorios::tls::clientHelloEncode(client, rnd, ch, 16U), 0U);
    ASSERT_EQ(victorios::tls::clientHelloEncode(client, rnd, ch, sizeof(ch)), 40U);
    EXPECT_EQ(client.state, victorios::tls::TlsState::WaitServerHello);

    // Reject legacy TLS 1.2 downgrade immediately.
    EXPECT_FALSE(victorios::tls::serverHelloProcess(
        client, 0x0303U, victorios::tls::kGroupX25519MlKem768, victorios::tls::kCipherChacha20Poly1305));
    EXPECT_EQ(client.state, victorios::tls::TlsState::Failed);

    // Reject non-hybrid group and wrong state.
    EXPECT_FALSE(victorios::tls::serverHelloProcess(
        client, victorios::tls::kTlsVersion13, 0x001DU, victorios::tls::kCipherChacha20Poly1305));
    client = victorios::tls::TlsSession {};
    ASSERT_EQ(victorios::tls::clientHelloEncode(client, rnd, ch, sizeof(ch)), 40U);
    EXPECT_FALSE(victorios::tls::serverHelloProcess(
        client, victorios::tls::kTlsVersion13, 0x001DU, victorios::tls::kCipherChacha20Poly1305));

    // Happy path handshake and key derivation.
    client = victorios::tls::TlsSession {};
    ASSERT_EQ(victorios::tls::clientHelloEncode(client, rnd, ch, sizeof(ch)), 40U);
    ASSERT_TRUE(victorios::tls::serverHelloProcess(client, victorios::tls::kTlsVersion13,
        victorios::tls::kGroupX25519MlKem768, victorios::tls::kCipherChacha20Poly1305));

    uint8_t mlkem[32] {};
    uint8_t x25519[32] {};
    uint8_t transcript[32] {};
    mlkem[0]      = 0xAAU;
    x25519[0]     = 0xBBU;
    transcript[0] = 0xCCU;
    EXPECT_FALSE(victorios::tls::deriveTrafficKeys(client, nullptr, x25519, transcript));
    ASSERT_TRUE(victorios::tls::deriveTrafficKeys(client, mlkem, x25519, transcript));
    EXPECT_EQ(client.state, victorios::tls::TlsState::Connected);

    // Mirror server keys by swapping read/write slots for loopback round-trip.
    victorios::tls::TlsSession server = client;
    for (size_t i = 0U; i < 32U; ++i) {
        server.serverWriteKey[i] = client.clientWriteKey[i];
    }
    for (size_t i = 0U; i < 12U; ++i) {
        server.serverWriteIv[i] = client.clientWriteIv[i];
    }

    const uint8_t msg[5] { 'h', 'e', 'l', 'l', 'o' };
    uint8_t ct[5] {};
    uint8_t pt[5] {};
    uint8_t tag[16] {};
    ASSERT_TRUE(victorios::tls::sealRecord(client, victorios::types::Span<const uint8_t>(msg, 5U), ct, tag));
    ASSERT_TRUE(victorios::tls::openRecord(server, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));
    EXPECT_EQ(pt[0], 'h');
    EXPECT_EQ(pt[4], 'o');

    // Tampered tag must fail and keep recvSeq unchanged.
    tag[0] ^= 0xFFU;
    EXPECT_FALSE(victorios::tls::openRecord(server, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));
    EXPECT_EQ(server.recvSeq, 1ULL);

    client.wipe();
    EXPECT_EQ(client.state, victorios::tls::TlsState::Failed);
    EXPECT_FALSE(victorios::tls::sealRecord(client, victorios::types::Span<const uint8_t>(msg, 5U), ct, tag));
    EXPECT_FALSE(victorios::tls::openRecord(client, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));
}

} // namespace
