#include "victorios/net/NetSynCookie.hpp"

#include <gtest/gtest.h>

namespace {

TEST(NetSynCookieTest, ComputesVerifiesCookiesAndRfc6056Ports)
{
    const uint8_t key[16] { 0x10U, 0x20U, 0x30U, 0x40U, 0x50U, 0x60U, 0x70U, 0x80U };
    const victorios::net::SynTuple tup { 0x0A000202U, 0x0A00020FU, 51234U, 443U };
    EXPECT_EQ(victorios::net::computeSynCookie(nullptr, tup, 1U), 0U);
    EXPECT_FALSE(victorios::net::verifySynCookie(nullptr, tup, 1U, 1U));

    const uint32_t c5 = victorios::net::computeSynCookie(key, tup, 5U);
    EXPECT_TRUE(victorios::net::verifySynCookie(key, tup, c5, 5U));
    EXPECT_TRUE(victorios::net::verifySynCookie(key, tup, c5, 6U));
    EXPECT_FALSE(victorios::net::verifySynCookie(key, tup, c5, 7U));
    EXPECT_FALSE(victorios::net::verifySynCookie(key, tup, c5 ^ 1U, 5U));

    const uint16_t p0 = victorios::net::selectRfc6056Port(key, tup, 0U);
    const uint16_t p1 = victorios::net::selectRfc6056Port(key, tup, 1U);
    EXPECT_GE(p0, 49152U);
    EXPECT_LE(p0, 65535U);
    EXPECT_GE(p1, 49152U);
    EXPECT_LE(p1, 65535U);
    EXPECT_NE(p0, p1);
    EXPECT_EQ(victorios::net::selectRfc6056Port(nullptr, tup, 0U), 49152U);
}

} // namespace
