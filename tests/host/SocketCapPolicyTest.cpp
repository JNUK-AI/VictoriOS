#include "victorios/net/SocketCapPolicy.hpp"

#include <gtest/gtest.h>

namespace {

TEST(SocketCapPolicyTest, EnforcesInboundOnlyAndLoopbackOnlyRules)
{
    victorios::net::SocketCapTable tbl {};
    EXPECT_TRUE(victorios::net::allowSocketCreate(tbl, 2U));

    const victorios::net::SocketCapRule loopback { 1U, victorios::net::SocketDir::Loopback, 8080U, true };
    const victorios::net::SocketCapRule inbound { 1U, victorios::net::SocketDir::Inbound, 443U, false };
    const victorios::net::SocketCapRule badProto { 9U, victorios::net::SocketDir::Outbound, 53U, false };
    EXPECT_FALSE(victorios::net::addSocketCapRule(tbl, badProto));
    ASSERT_TRUE(victorios::net::addSocketCapRule(tbl, loopback));
    ASSERT_TRUE(victorios::net::addSocketCapRule(tbl, inbound));
    victorios::net::lockSocketCapTable(tbl);
    EXPECT_FALSE(victorios::net::addSocketCapRule(tbl, loopback));

    EXPECT_TRUE(victorios::net::allowSocketCreate(tbl, 1U));
    EXPECT_FALSE(victorios::net::allowSocketCreate(tbl, 2U));
    EXPECT_TRUE(victorios::net::allowSocketBind(tbl, 1U, victorios::net::kLoopbackIpv4Host, 8080U));
    EXPECT_FALSE(victorios::net::allowSocketBind(tbl, 1U, 0x0A000202U, 8080U));
    EXPECT_TRUE(victorios::net::allowSocketBind(tbl, 1U, 0U, 443U));
    EXPECT_FALSE(victorios::net::allowSocketConnect(tbl, 1U, 0x0A000202U, 443U));
    EXPECT_TRUE(victorios::net::allowSocketConnect(tbl, 1U, victorios::net::kLoopbackIpv4Host, 8080U));
}

} // namespace
