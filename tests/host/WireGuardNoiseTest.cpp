#include "victorios/net/WireGuardNoise.hpp"

#include <gtest/gtest.h>

namespace {

TEST(WireGuardNoiseTest, EnforcesMac1StealthDropHandshakeAndReplayWindow)
{
    uint8_t aSk[32] { 0x31U };
    uint8_t bSk[32] { 0x32U };
    uint8_t basePoint[32] { 9U };
    uint8_t aPub[32] {};
    uint8_t bPub[32] {};
    ASSERT_TRUE(victorios::crypto::x25519Shared(aSk, basePoint, aPub));
    ASSERT_TRUE(victorios::crypto::x25519Shared(bSk, basePoint, bPub));

    victorios::net::WgHandshake initHs {};
    victorios::net::WgHandshake respHs {};
    for (size_t i = 0U; i < 32U; ++i) {
        initHs.mac1Key[i] = static_cast<uint8_t>(i + 1U);
        respHs.mac1Key[i] = static_cast<uint8_t>(i + 1U);
    }

    const uint8_t initBody[8] { 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U };
    uint8_t digest[32] {};
    victorios::crypto::blake3KeyedHash(
        initHs.mac1Key, victorios::types::Span<const uint8_t>(initBody, sizeof(initBody)), digest);
    EXPECT_TRUE(victorios::net::wgVerifyMac1(respHs, victorios::types::Span<const uint8_t>(initBody, 8U), digest));

    uint8_t badMac[16] {};
    EXPECT_FALSE(victorios::net::wgNoiseResponse(
        respHs, victorios::types::Span<const uint8_t>(initBody, 8U), badMac, bSk, aPub));
    ASSERT_TRUE(victorios::net::wgNoiseInitiation(initHs, aSk, bPub, initHs.mac1Key));
    ASSERT_TRUE(victorios::net::wgNoiseResponse(
        respHs, victorios::types::Span<const uint8_t>(initBody, 8U), digest, bSk, aPub));

    // Align initiator TX -> responder RX.
    for (size_t i = 0U; i < 32U; ++i) {
        respHs.rxKey[i] = initHs.txKey[i];
    }

    const uint8_t payload[5] { 't', 'u', 'n', 'n', 'l' };
    uint8_t ct[5] {};
    uint8_t pt[5] {};
    uint8_t tag[16] {};
    ASSERT_TRUE(victorios::net::wgTransportSeal(initHs, victorios::types::Span<const uint8_t>(payload, 5U), ct, tag));
    ASSERT_TRUE(victorios::net::wgTransportOpen(respHs, 0ULL, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));
    EXPECT_EQ(pt[0], 't');
    // Replay of counter 0 must be dropped.
    EXPECT_FALSE(victorios::net::wgTransportOpen(respHs, 0ULL, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));

    EXPECT_TRUE(respHs.acceptReplayCounter(100ULL));
    EXPECT_FALSE(respHs.acceptReplayCounter(10ULL));
    EXPECT_TRUE(respHs.acceptReplayCounter(95ULL));
    EXPECT_FALSE(respHs.acceptReplayCounter(95ULL));
}

} // namespace
