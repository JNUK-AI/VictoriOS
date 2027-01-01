#include "victorios/tls/SshTransportAuth.hpp"

#include <gtest/gtest.h>

#include <cstring>

namespace {

TEST(SshTransportAuthTest, EnforcesDirectionalKeysHostAuthUserAuthAndSeqExhaustion)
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
    EXPECT_FALSE(victorios::tls::sshCurve25519Kex(client, true, nullptr, bPub, exchHash));
    ASSERT_TRUE(victorios::tls::sshCurve25519Kex(client, true, aSk, bPub, exchHash));
    ASSERT_TRUE(victorios::tls::sshCurve25519Kex(server, false, bSk, aPub, exchHash));
    // Must not be established before host signature verification.
    EXPECT_FALSE(client.established);
    EXPECT_FALSE(server.established);
    EXPECT_NE(std::memcmp(client.txKey, client.rxKey, 32U), 0);
    EXPECT_EQ(std::memcmp(client.txKey, server.rxKey, 32U), 0);
    EXPECT_EQ(std::memcmp(client.rxKey, server.txKey, 32U), 0);

    uint8_t hostSeed[32] { 0x55U };
    uint8_t hostPub[32] {};
    uint8_t hostSk[64] {};
    victorios::crypto::ed25519Keypair(hostSeed, hostPub, hostSk);
    uint8_t hostSig[64] {};
    ASSERT_TRUE(victorios::tls::sshEd25519HostSign(hostSk, exchHash, hostSig));

    // Bad host signature wipes client state fail-closed.
    victorios::tls::SshKexState badClient = client;
    uint8_t badHostSig[64] {};
    std::memcpy(badHostSig, hostSig, 64U);
    badHostSig[0] ^= 0xFFU;
    EXPECT_FALSE(victorios::tls::sshVerifyHostAndEstablish(badClient, hostPub, badHostSig));
    EXPECT_FALSE(badClient.kexDerived);
    EXPECT_FALSE(badClient.established);

    ASSERT_TRUE(victorios::tls::sshVerifyHostAndEstablish(client, hostPub, hostSig));
    ASSERT_TRUE(victorios::tls::sshVerifyHostAndEstablish(server, hostPub, hostSig));

    const uint8_t msg[6] { 'p', 'a', 'c', 'k', 'e', 't' };
    uint8_t ct[6] {};
    uint8_t pt[6] {};
    uint8_t tag[16] {};
    ASSERT_TRUE(victorios::tls::sshChachaSeal(client, victorios::types::Span<const uint8_t>(msg, 6U), ct, tag));
    // Reflection back to sender must fail (txKey != rxKey).
    std::memset(pt, 0xAA, sizeof(pt));
    EXPECT_FALSE(victorios::tls::sshChachaOpen(client, victorios::types::Span<const uint8_t>(ct, 6U), tag, pt));
    EXPECT_EQ(pt[0], 0U);
    ASSERT_TRUE(victorios::tls::sshChachaOpen(server, victorios::types::Span<const uint8_t>(ct, 6U), tag, pt));
    EXPECT_EQ(std::memcmp(pt, msg, 6U), 0);

    // RFC 4252 userauth binding rejects cross-username and cross-session replay.
    uint8_t userSeed[32] { 0x66U };
    uint8_t userPub[32] {};
    uint8_t userSk[64] {};
    victorios::crypto::ed25519Keypair(userSeed, userPub, userSk);
    const victorios::tls::SshUserAuthRequest req { exchHash, "alice", userPub };
    uint8_t userSig[64] {};
    ASSERT_TRUE(victorios::tls::sshSignUserAuth(userSk, req, userSig));
    EXPECT_TRUE(victorios::tls::sshVerifyUserAuth(req, userSig));
    const victorios::tls::SshUserAuthRequest wrongUser { exchHash, "bob", userPub };
    EXPECT_FALSE(victorios::tls::sshVerifyUserAuth(wrongUser, userSig));
    // Host signature over sessionId cannot be confused with userauth signature.
    EXPECT_FALSE(victorios::tls::sshVerifyUserAuth(req, hostSig));

    // Sequence exhaustion at UINT64_MAX wipes session fail-closed.
    client.sendSeq = UINT64_MAX;
    EXPECT_FALSE(victorios::tls::sshChachaSeal(client, victorios::types::Span<const uint8_t>(msg, 6U), ct, tag));
    EXPECT_FALSE(client.established);
}

} // namespace
