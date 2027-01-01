#include "victorios/sys/ForwardSecureAudit.hpp"

#include <gtest/gtest.h>
#include <string.h>

namespace {

TEST(ForwardSecureAuditTest, RatchetsEpochKeysVerifiesChainAndFormatsDenialLines)
{
    victorios::sys::AuditEpochState state {};
    uint8_t initialKey[32] {};
    uint8_t prevMac[32] {};
    for (size_t i = 0U; i < 32U; ++i) {
        state.epochKey[i] = static_cast<uint8_t>(i + 1U);
        initialKey[i]     = state.epochKey[i];
    }

    EXPECT_FALSE(victorios::sys::appendAuditRecord(state, victorios::sys::AuditEventKind::FirewallDrop, 1U, nullptr));
    uint8_t mac1[32] {};
    ASSERT_TRUE(victorios::sys::appendAuditRecord(state, victorios::sys::AuditEventKind::FirewallDrop, 0x42U, mac1));
    EXPECT_EQ(state.epoch, 1ULL);
    EXPECT_EQ(state.recordCount, 1ULL);
    EXPECT_NE(memcmp(state.epochKey, initialKey, 32U), 0);

    // Verify chain using saved historical key and reject tampered subject.
    EXPECT_TRUE(victorios::sys::verifyAuditChain(
        initialKey, prevMac, victorios::sys::AuditEventKind::FirewallDrop, 0x42U, mac1));
    EXPECT_FALSE(victorios::sys::verifyAuditChain(
        initialKey, prevMac, victorios::sys::AuditEventKind::FirewallDrop, 0x43U, mac1));
    EXPECT_FALSE(
        victorios::sys::verifyAuditChain(nullptr, prevMac, victorios::sys::AuditEventKind::FirewallDrop, 0x42U, mac1));

    char line[64] {};
    EXPECT_EQ(victorios::sys::formatBosunDenialLine(victorios::sys::AuditEventKind::UnveilDeny, 9U, line, 16U), 0U);
    ASSERT_GT(victorios::sys::formatBosunDenialLine(victorios::sys::AuditEventKind::UnveilDeny, 0xABU, line, 64U), 0U);
    EXPECT_STREQ(line, "sec_event=unveil id=000000ab\n");

    uint8_t zeroSeed[32] {};
    EXPECT_FALSE(victorios::sys::seedAuditEpochKey(state, zeroSeed));
    EXPECT_FALSE(victorios::sys::seedAuditEpochKey(state, nullptr));
    uint8_t realSeed[32] {};
    realSeed[0] = 0xA5U;
    ASSERT_TRUE(victorios::sys::seedAuditEpochKey(state, realSeed));
    EXPECT_EQ(state.epoch, 0ULL);
    EXPECT_EQ(state.recordCount, 0ULL);
}

} // namespace
