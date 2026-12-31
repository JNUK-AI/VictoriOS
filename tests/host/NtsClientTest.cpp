#include "victorios/net/NtsClient.hpp"

#include <gtest/gtest.h>

namespace {

TEST(NtsClientTest, AuthenticatesQueryResponseAndBlocksRollback)
{
    victorios::net::NtsCookieJar jar {};
    uint8_t exporter[32] { 0x77U };
    uint8_t cookie[16] { 0x10U, 0x20U, 0x30U };
    uint8_t nonce[12] { 0x01U, 0x02U, 0x03U };
    uint8_t pkt[48] {};

    EXPECT_FALSE(victorios::net::runNtsKeTls13(jar, exporter, cookie, false));
    EXPECT_FALSE(victorios::net::buildNtsQuery(jar, nonce, 100ULL, pkt));
    ASSERT_TRUE(victorios::net::runNtsKeTls13(jar, exporter, cookie, true));
    ASSERT_TRUE(victorios::net::buildNtsQuery(jar, nonce, 100ULL, pkt));

    // Forge server response encrypted with jar.s2cKey.
    uint8_t resp[48] {};
    uint8_t pt[8] { 0U, 0U, 0U, 0U, 0U, 0U, 0x01U, 0xF4U }; // 500
    ASSERT_TRUE(victorios::crypto::aeadSeal(jar.s2cKey, nonce, victorios::types::Span<const uint8_t>(resp, 24U),
        victorios::types::Span<const uint8_t>(pt, 8U), victorios::types::Span<uint8_t>(resp + 24U, 24U)));
    uint64_t accepted = 0ULL;
    ASSERT_TRUE(victorios::net::verifyNtsResponse(jar, nonce, resp, accepted));
    EXPECT_EQ(accepted, 500ULL);

    // Reject older timestamp (rollback attack).
    uint8_t oldPt[8] { 0U, 0U, 0U, 0U, 0U, 0U, 0x00U, 0x64U }; // 100
    ASSERT_TRUE(victorios::crypto::aeadSeal(jar.s2cKey, nonce, victorios::types::Span<const uint8_t>(resp, 24U),
        victorios::types::Span<const uint8_t>(oldPt, 8U), victorios::types::Span<uint8_t>(resp + 24U, 24U)));
    EXPECT_FALSE(victorios::net::verifyNtsResponse(jar, nonce, resp, accepted));

    // Reject tampered AEAD tag.
    resp[47] ^= 0xFFU;
    EXPECT_FALSE(victorios::net::verifyNtsResponse(jar, nonce, resp, accepted));
}

} // namespace
