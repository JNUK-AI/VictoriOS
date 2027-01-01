#include "victorios/net/WireGuardNoise.hpp"

#include <gtest/gtest.h>

#include <cstring>

namespace {

TEST(WireGuardNoiseTest, EnforcesMac1SwappedKeysTai64nAndReplayBeforeDecrypt)
{
    uint8_t aSk[32] { 0x31U };
    uint8_t aEph[32] { 0x71U };
    uint8_t bSk[32] { 0x32U };
    uint8_t bEph[32] { 0x72U };
    uint8_t basePoint[32] { 9U };
    uint8_t aPub[32] {};
    uint8_t bPub[32] {};
    ASSERT_TRUE(victorios::crypto::x25519Shared(aSk, basePoint, aPub));
    ASSERT_TRUE(victorios::crypto::x25519Shared(bSk, basePoint, bPub));

    victorios::net::WgKexMaterial initKeys {};
    victorios::net::WgKexMaterial respKeys {};
    std::memcpy(initKeys.staticScalar, aSk, 32U);
    std::memcpy(initKeys.ephemeralScalar, aEph, 32U);
    std::memcpy(initKeys.peerStaticPub, bPub, 32U);
    std::memcpy(respKeys.staticScalar, bSk, 32U);
    std::memcpy(respKeys.ephemeralScalar, bEph, 32U);
    std::memcpy(respKeys.peerStaticPub, aPub, 32U);
    for (size_t i = 0U; i < 32U; ++i) {
        initKeys.mlkemSecret[i] = static_cast<uint8_t>(0xA0U + i);
        respKeys.mlkemSecret[i] = static_cast<uint8_t>(0xA0U + i);
    }

    victorios::net::WgHandshake initHs {};
    victorios::net::WgHandshake respHs {};
    victorios::net::WgHandshake::deriveMac1Key(bPub, respHs.mac1Key);

    victorios::net::WgInitiationFrame frame {};
    ASSERT_TRUE(victorios::net::wgNoiseInitiation(initHs, initKeys, 1000ULL, frame));
    EXPECT_NE(std::memcmp(initHs.mac1Key, initKeys.mlkemSecret, 32U), 0);

    // Bad MAC1 must drop silently.
    victorios::net::WgInitiationFrame badFrame = frame;
    badFrame.mac1[0] ^= 0xFFU;
    EXPECT_FALSE(victorios::net::wgNoiseResponse(respHs, badFrame, respKeys));

    // Valid response automatically swaps (txKey, rxKey) without manual alignment.
    ASSERT_TRUE(victorios::net::wgNoiseResponse(respHs, frame, respKeys));
    EXPECT_EQ(std::memcmp(initHs.txKey, respHs.rxKey, 32U), 0);
    EXPECT_EQ(std::memcmp(initHs.rxKey, respHs.txKey, 32U), 0);

    // Replayed initiation timestamp must be rejected without disturbing active session.
    EXPECT_FALSE(victorios::net::wgNoiseResponse(respHs, frame, respKeys));
    EXPECT_TRUE(respHs.established);

    const uint8_t payload[5] { 't', 'u', 'n', 'n', 'l' };
    uint8_t ct[5] {};
    uint8_t pt[5] {};
    uint8_t tag[16] {};
    ASSERT_TRUE(victorios::net::wgTransportSeal(initHs, victorios::types::Span<const uint8_t>(payload, 5U), ct, tag));
    ASSERT_TRUE(victorios::net::wgTransportOpen(respHs, 0ULL, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));
    EXPECT_EQ(std::memcmp(pt, payload, 5U), 0);

    // S3-19: Replay of counter 0 must wipe plaintext buffer before decryption.
    std::memset(pt, 0xCC, sizeof(pt));
    EXPECT_FALSE(victorios::net::wgTransportOpen(respHs, 0ULL, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));
    for (uint8_t b : pt) {
        EXPECT_EQ(b, 0U);
    }

    // Reverse direction works with zero key swapping hacks.
    ASSERT_TRUE(victorios::net::wgTransportSeal(respHs, victorios::types::Span<const uint8_t>(payload, 5U), ct, tag));
    ASSERT_TRUE(victorios::net::wgTransportOpen(initHs, 0ULL, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));
    EXPECT_EQ(std::memcmp(pt, payload, 5U), 0);

    EXPECT_TRUE(respHs.acceptReplayCounter(100ULL));
    EXPECT_FALSE(respHs.acceptReplayCounter(10ULL));
    EXPECT_TRUE(respHs.acceptReplayCounter(95ULL));
    EXPECT_FALSE(respHs.acceptReplayCounter(95ULL));

    // Reject-After-Messages guard wipes state fail-closed.
    initHs.sendCounter = victorios::net::kWgRejectAfterMessages;
    EXPECT_FALSE(victorios::net::wgTransportSeal(initHs, victorios::types::Span<const uint8_t>(payload, 5U), ct, tag));
    EXPECT_FALSE(initHs.established);
}

} // namespace
