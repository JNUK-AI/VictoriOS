#include "victorios/net/NtsClient.hpp"

#include <gtest/gtest.h>

#include <cstring>

namespace {

void buildReply(const victorios::net::NtsCookieJar& jar, const uint8_t nonce[12], const uint8_t uid[32], uint64_t epoch,
    const uint8_t nextCookie[16], uint8_t out[victorios::net::kNtsPacketBytes])
{
    std::memset(out, 0, victorios::net::kNtsPacketBytes);
    std::memcpy(out + 24U, nonce, 12U);
    std::memcpy(out + 36U, uid, 32U);
    uint8_t pt[24] {};
    for (size_t i = 0U; i < 8U; ++i) {
        pt[i] = static_cast<uint8_t>((epoch >> ((7U - i) * 8U)) & 0xFFULL);
    }
    std::memcpy(pt + 8U, nextCookie, 16U);
    ASSERT_TRUE(victorios::crypto::aeadSeal(jar.s2cKey, nonce, victorios::types::Span<const uint8_t>(out, 68U),
        victorios::types::Span<const uint8_t>(pt, sizeof(pt)), victorios::types::Span<uint8_t>(out + 68U, 40U)));
}

TEST(NtsClientTest, AuthenticatesUniqueIdRotatesCookieAndBoundsClockStep)
{
    victorios::net::NtsCookieJar jar;
    const uint8_t exporter[32] { 0x77U };
    const uint8_t cookie1[16] { 0x10U, 0x20U, 0x30U };
    const uint8_t cookie2[16] { 0xAAU, 0xBBU, 0xCCU };
    const uint8_t nonce[12] { 0x01U, 0x02U, 0x03U };
    const uint8_t uid[32] { 0x51U, 0x52U, 0x53U };
    uint8_t pkt[victorios::net::kNtsPacketBytes] {};

    EXPECT_FALSE(victorios::net::runNtsKeTls13(jar, exporter, cookie1, false));
    EXPECT_FALSE(victorios::net::buildNtsQuery(jar, nonce, uid, 100ULL, pkt));
    ASSERT_TRUE(victorios::net::runNtsKeTls13(jar, exporter, cookie1, true));
    ASSERT_TRUE(victorios::net::buildNtsQuery(jar, nonce, uid, 100ULL, pkt));

    // Reject mismatched Unique Identifier.
    uint8_t wrongUid[32] { 0x99U };
    uint8_t resp[victorios::net::kNtsPacketBytes] {};
    buildReply(jar, nonce, wrongUid, 500ULL, cookie2, resp);
    uint64_t accepted = 0ULL;
    EXPECT_FALSE(victorios::net::verifyNtsResponse(jar, resp, victorios::net::kNtsDefaultMaxStepSec, accepted));

    // Reject UINT64_MAX clock-pinning DoS step.
    buildReply(jar, nonce, uid, UINT64_MAX, cookie2, resp);
    EXPECT_FALSE(victorios::net::verifyNtsResponse(jar, resp, victorios::net::kNtsDefaultMaxStepSec, accepted));

    // Valid reply accepts timestamp, rotates cookie, and rejects replay.
    buildReply(jar, nonce, uid, 500ULL, cookie2, resp);
    ASSERT_TRUE(victorios::net::verifyNtsResponse(jar, resp, victorios::net::kNtsDefaultMaxStepSec, accepted));
    EXPECT_EQ(accepted, 500ULL);
    EXPECT_EQ(std::memcmp(jar.cookie, cookie2, 16U), 0);
    EXPECT_FALSE(victorios::net::verifyNtsResponse(jar, resp, victorios::net::kNtsDefaultMaxStepSec, accepted));

    // Rollback rejected on next query.
    ASSERT_TRUE(victorios::net::buildNtsQuery(jar, nonce, uid, 500ULL, pkt));
    buildReply(jar, nonce, uid, 400ULL, cookie1, resp);
    EXPECT_FALSE(victorios::net::verifyNtsResponse(jar, resp, victorios::net::kNtsDefaultMaxStepSec, accepted));

    jar.clear();
    EXPECT_FALSE(jar.ready);
    EXPECT_EQ(jar.c2sKey[0], 0U);
    EXPECT_EQ(jar.s2cKey[0], 0U);
}

} // namespace
