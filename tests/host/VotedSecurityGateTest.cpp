#include "victorios/sys/VotedSecurityGate.hpp"

#include <gtest/gtest.h>

namespace {

TEST(VotedSecurityGateTest, RequiresStrictMajorityAndBlocksDuplicatesOrForgeries)
{
    victorios::sys::VoteBallot ballot {};
    EXPECT_FALSE(victorios::sys::commitQuorumMutation(ballot));

    victorios::sys::resetVoteRound(ballot, victorios::sys::PolicyMutation::Firewall, 0xCAFEBABEULL);
    EXPECT_TRUE(ballot.hasValidQuorum());
    EXPECT_FALSE(victorios::sys::submitPolicyVote(ballot, 3U, 0xCAFEBABEULL));
    EXPECT_FALSE(victorios::sys::submitPolicyVote(ballot, 0U, 0xDEADBEEFULL));
    EXPECT_EQ(ballot.dissentMask, 1U);
    EXPECT_EQ(ballot.voterMask, 1U);

    victorios::sys::resetVoteRound(ballot, victorios::sys::PolicyMutation::Firewall, 0xCAFEBABEULL);
    EXPECT_EQ(ballot.dissentMask, 0U);
    ASSERT_TRUE(victorios::sys::submitPolicyVote(ballot, 0U, 0xCAFEBABEULL));
    EXPECT_FALSE(victorios::sys::submitPolicyVote(ballot, 0U, 0xCAFEBABEULL));
    EXPECT_FALSE(victorios::sys::commitQuorumMutation(ballot));

    ASSERT_TRUE(victorios::sys::submitPolicyVote(ballot, 2U, 0xCAFEBABEULL));
    ASSERT_TRUE(victorios::sys::commitQuorumMutation(ballot));
    EXPECT_FALSE(victorios::sys::commitQuorumMutation(ballot));
    EXPECT_FALSE(victorios::sys::submitPolicyVote(ballot, 1U, 0xCAFEBABEULL));

    // Invalid even tie quorum rejected.
    ballot.voters = 4U;
    ballot.quorum = 2U;
    EXPECT_FALSE(ballot.hasValidQuorum());
}

} // namespace
