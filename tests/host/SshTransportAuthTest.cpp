#include "victorios/tls/SshTransportAuth.hpp"

#include <gtest/gtest.h>

namespace {

TEST(SshTransportAuthTest, RunsKexHostSignAndChachaFraming)
{
    uint8_t aSk[32] { 0x41U };
    uint8_t bSk[32] { 0x42U };
    uint8_t basePoint[32] { 9U };
    uint8_t aPub[32] {};
    uint8_t bPub[32] {};
    ASSERT_TRUE(victorios::crypto::x25519Shared(aSk, basePoint, aPub));
    ASSERT_TRUE(victorios::crypto::x25519Shared(bSk, basePoint, bPub));

    uint8_t exchHash[32] { 0x99U };
    victorios::tls::SshKexState client {};
    victorios::tls::SshKexState server {};
    EXPECT_FALSE(victorios::tls::sshCurve25519Kex(client, nullptr, bPub, exchHash));
    ASSERT_TRUE(victorios::tls::sshCurve25519Kex(client, aSk, bPub, exchHash));
    ASSERT_TRUE(victorios::tls::sshCurve25519Kex(server, bSk, aPub, exchHash));

    uint8_t hostSeed[32] { 0x55U };
    uint8_t hostPub[32] {};
    uint8_t hostSk[64] {};
    victorios::crypto::ed25519Keypair(hostSeed, hostPub, hostSk);
    uint8_t sig[64] {};
    EXPECT_FALSE(victorios::tls::sshEd25519HostSign(nullptr, exchHash, sig));
    ASSERT_TRUE(victorios::tls::sshEd25519HostSign(hostSk, exchHash, sig));
    EXPECT_TRUE(victorios::crypto::ed25519Verify(hostPub, victorios::types::Span<const uint8_t>(exchHash, 32U), sig));

    const uint8_t msg[6] { 'p', 'a', 'c', 'k', 'e', 't' };
    uint8_t ct[6] {};
    uint8_t pt[6] {};
    uint8_t tag[16] {};
    ASSERT_TRUE(victorios::tls::sshChachaSeal(client, victorios::types::Span<const uint8_t>(msg, 6U), ct, tag));
    ASSERT_TRUE(victorios::tls::sshChachaOpen(server, victorios::types::Span<const uint8_t>(ct, 6U), tag, pt));
    EXPECT_EQ(pt[0], 'p');
    EXPECT_EQ(pt[5], 't');

    // Reject oversized packet and wiped session.
    EXPECT_FALSE(victorios::tls::sshChachaSeal(
        client, victorios::types::Span<const uint8_t>(msg, victorios::tls::kSshMaxPacketBytes + 1U), ct, tag));
    tag[0] ^= 1U;
    EXPECT_FALSE(victorios::tls::sshChachaOpen(server, victorios::types::Span<const uint8_t>(ct, 6U), tag, pt));

    client.wipe();
    EXPECT_FALSE(client.established);
    EXPECT_FALSE(victorios::tls::sshChachaSeal(client, victorios::types::Span<const uint8_t>(msg, 6U), ct, tag));
}

} // namespace
