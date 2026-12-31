#include "bosun/BosunConfigureGate.hpp"

#include <gtest/gtest.h>

namespace {

TEST(BosunConfigureGateTest, RefusesWriteWithoutVerificationAndExplicitConfirm)
{
    EXPECT_TRUE(bosun::verifyProposalInvariants(2048ULL, 4096ULL, 0U));
    EXPECT_TRUE(bosun::verifyProposalInvariants(2048ULL, 4096ULL, 1U));
    EXPECT_FALSE(bosun::verifyProposalInvariants(2048ULL, 4096ULL, 2U));
    EXPECT_FALSE(bosun::verifyProposalInvariants(8192ULL, 4096ULL, 0U));

    const std::string diff = bosun::formatEtcDiff("posture=custom", "posture=internet_service");
    EXPECT_NE(diff.find("- posture=custom"), std::string::npos);
    EXPECT_NE(diff.find("+ posture=internet_service"), std::string::npos);

    std::string target = "posture=custom";
    EXPECT_EQ(bosun::awaitTrustedConfirm(bosun::ProposalState::Proposed, 'y'), bosun::ProposalState::Rejected);
    EXPECT_EQ(bosun::awaitTrustedConfirm(bosun::ProposalState::Verified, 'n'), bosun::ProposalState::Rejected);
    EXPECT_FALSE(bosun::applyVerifiedConfig(bosun::ProposalState::Verified, target, "posture=internet_service"));
    EXPECT_EQ(target, "posture=custom");

    const bosun::ProposalState confirmed = bosun::awaitTrustedConfirm(bosun::ProposalState::Verified, 'y');
    ASSERT_EQ(confirmed, bosun::ProposalState::Confirmed);
    ASSERT_TRUE(bosun::applyVerifiedConfig(confirmed, target, "posture=internet_service"));
    EXPECT_EQ(target, "posture=internet_service");
}

} // namespace
