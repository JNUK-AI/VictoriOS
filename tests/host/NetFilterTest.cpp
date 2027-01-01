#include "victorios/net/NetFilter.hpp"
#include "victorios/net/NetIpUdp.hpp"
#include "victorios/net/NetTcpEngine.hpp"

#include <gtest/gtest.h>

namespace {

TEST(NetFilterTest, EnforcesPostureModesBogonDropAndRateLimit)
{
    victorios::net::PfState pf {};
    pf.mode = victorios::sys::FirewallDefaultMode::Permissive;
    const uint32_t wan[3] { 0x08080808U, 0x0A00020FU, (12345U << 16U) | 443U };
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, wan, 6U, true, 1ULL), victorios::net::PfAction::Allow);
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, nullptr, 6U, true, 1ULL), victorios::net::PfAction::Drop);

    pf.mode = victorios::sys::FirewallDefaultMode::ManifestDefaultDeny;
    const uint32_t bogon[3] { 0x00000001U, 0x0A00020FU, 443U };
    const uint32_t spoofLoop[3] { 0x7F000001U, 0x0A00020FU, 443U };
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, bogon, 6U, true, 1ULL), victorios::net::PfAction::Drop);
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, spoofLoop, 6U, true, 1ULL), victorios::net::PfAction::Drop);
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, wan, 6U, true, 1ULL), victorios::net::PfAction::Drop);

    ASSERT_TRUE(victorios::net::bindManifestPinhole(pf, victorios::net::PfRule { 6U, true, 443U, true }));
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, wan, 6U, true, 2ULL), victorios::net::PfAction::Allow);
    const uint32_t rev[3] { 0x0A00020FU, 0x08080808U, (443U << 16U) | 12345U };
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, rev, 6U, false, 3ULL), victorios::net::PfAction::Allow);

    // Exhaust token bucket for unmatched inbound packet.
    pf.inboundBucket.tokens   = 0U;
    pf.inboundBucket.lastTick = 10ULL;
    const uint32_t wan80[3] { 0x01010101U, 0x0A00020FU, 80U };
    EXPECT_EQ(
        victorios::net::evaluatePacketFilter(pf, wan80, 6U, true, 10ULL), victorios::net::PfAction::RateLimitDrop);

    // Outbound stateful permits new egress and return traffic.
    pf.mode = victorios::sys::FirewallDefaultMode::OutboundStateful;
    const uint32_t out[3] { 0x0A00020FU, 0x09090909U, (50000U << 16U) | 53U };
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, out, 17U, false, 11ULL), victorios::net::PfAction::Allow);
    const uint32_t ret[3] { 0x09090909U, 0x0A00020FU, (53U << 16U) | 50000U };
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, ret, 17U, true, 11ULL), victorios::net::PfAction::Allow);

    // Non-TCP/UDP protocols must fail closed.
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, out, 1U, false, 12ULL), victorios::net::PfAction::Drop);

    // Flow expiry after TTL drops stale inbound return traffic; explicit removeFlow clears active slot.
    EXPECT_EQ(victorios::net::evaluatePacketFilter(pf, ret, 17U, true, 11ULL + victorios::net::kPfFlowTtlTicks + 1ULL),
        victorios::net::PfAction::Drop);
    ASSERT_TRUE(pf.removeFlow(wan[0], wan[1], wan[2], 6U));
    EXPECT_FALSE(pf.matchesFlow(wan[0], wan[1], wan[2], 6U, 4ULL));
}

TEST(NetFilterTest, HardensRfc5961SackOverlapAndPmtud)
{
    EXPECT_EQ(victorios::net::checkRfc5961Challenge(1000U, 500U, 1000U), 0U);
    EXPECT_EQ(victorios::net::checkRfc5961Challenge(1000U, 500U, 1100U), 1U);
    EXPECT_EQ(victorios::net::checkRfc5961Challenge(1000U, 500U, 2000U), 2U);
    EXPECT_TRUE(victorios::net::handleSynCookieAck(43U, 42U));
    EXPECT_FALSE(victorios::net::handleSynCookieAck(43U, 0U));

    uint32_t starts[4] {};
    uint32_t ends[4] {};
    size_t count = 0U;
    EXPECT_FALSE(victorios::net::insertBoundedSack(starts, ends, count, 10U, 10U));
    for (size_t i = 0U; i < 4U; ++i) {
        ASSERT_TRUE(victorios::net::insertBoundedSack(starts, ends, count, 10U, 20U));
    }
    EXPECT_FALSE(victorios::net::insertBoundedSack(starts, ends, count, 10U, 20U));

    EXPECT_TRUE(victorios::net::rejectOverlappingFragment(0U, 100U, 50U, 150U));
    EXPECT_FALSE(victorios::net::rejectOverlappingFragment(0U, 100U, 100U, 200U));
    EXPECT_EQ(victorios::net::enforcePmtudBounds(64U), 576U);
    EXPECT_EQ(victorios::net::enforcePmtudBounds(1400U), 1400U);
    EXPECT_EQ(victorios::net::enforcePmtudBounds(9000U), 1500U);

    size_t used = 0U;
    EXPECT_TRUE(victorios::net::allocateBoundedReasm(used, 1024U, 512U));
    EXPECT_FALSE(victorios::net::allocateBoundedReasm(used, 1024U, 600U));
}

} // namespace
