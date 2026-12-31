#include "victorios/sched/CoreDomainSched.hpp"

#include <gtest/gtest.h>

namespace {

TEST(CoreDomainSchedTest, BlocksUntrustedParserAlongsideSecretDomains)
{
    using victorios::sched::SecurityDomain;
    EXPECT_FALSE(victorios::sched::canCoSchedule(SecurityDomain::TrustedKernel, SecurityDomain::UntrustedParser));
    EXPECT_FALSE(victorios::sched::canCoSchedule(SecurityDomain::SecretHolder, SecurityDomain::UntrustedParser));
    EXPECT_FALSE(victorios::sched::canCoSchedule(SecurityDomain::UntrustedParser, SecurityDomain::SecretHolder));
    EXPECT_TRUE(victorios::sched::canCoSchedule(SecurityDomain::GeneralUser, SecurityDomain::UntrustedParser));
    EXPECT_TRUE(victorios::sched::canCoSchedule(SecurityDomain::TrustedKernel, SecurityDomain::SecretHolder));

    victorios::sched::CorePairState pair {};
    EXPECT_FALSE(victorios::sched::markTaskDomain(pair, 2U, SecurityDomain::GeneralUser));
    ASSERT_TRUE(victorios::sched::markTaskDomain(pair, 0U, SecurityDomain::SecretHolder));
    EXPECT_FALSE(victorios::sched::markTaskDomain(pair, 1U, SecurityDomain::UntrustedParser));
    EXPECT_EQ(pair.blockedCount, 1U);
    EXPECT_TRUE(victorios::sched::markTaskDomain(pair, 1U, SecurityDomain::GeneralUser));

    const SecurityDomain cands[2] { SecurityDomain::UntrustedParser, SecurityDomain::SecretHolder };
    EXPECT_TRUE(victorios::sched::markTaskDomain(pair, 1U, SecurityDomain::Idle));
    EXPECT_EQ(victorios::sched::selectSafeSiblingTask(pair, 1U, cands, 2U), 1U);
    EXPECT_EQ(victorios::sched::selectSafeSiblingTask(pair, 2U, cands, 2U), 2U);
    EXPECT_EQ(victorios::sched::selectSafeSiblingTask(pair, 0U, nullptr, 2U), 2U);
}

} // namespace
