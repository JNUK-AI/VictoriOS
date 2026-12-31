#include "victorios/sys/SimplexWorkerSupervisor.hpp"

#include <gtest/gtest.h>

namespace {

TEST(SimplexWorkerSupervisorTest, StopsZeroisesAndRespawnsWithin500Ms)
{
    victorios::sys::SimplexSlot slot {};
    slot.ephemeralKey[0]  = 0x5AU;
    slot.ephemeralKey[31] = 0xC3U;

    EXPECT_FALSE(victorios::sys::checkInflightTimeout(slot, 50ULL));
    EXPECT_TRUE(victorios::sys::checkInflightTimeout(slot, 51ULL));
    EXPECT_FALSE(victorios::sys::handleWorkerTrap(slot, victorios::sys::WorkerFaultReason::None, 0ULL));
    EXPECT_FALSE(victorios::sys::zeroiseAndQuarantine(slot));

    ASSERT_TRUE(victorios::sys::handleWorkerTrap(slot, victorios::sys::WorkerFaultReason::PledgeTrap, 0x2000ULL));
    EXPECT_TRUE(slot.halted);
    EXPECT_FALSE(slot.runningVerified);
    // Cannot respawn before keys are zeroised or without Merkle verification.
    EXPECT_FALSE(victorios::sys::respawnVerifiedWorker(slot, true, 60ULL));
    ASSERT_TRUE(victorios::sys::zeroiseAndQuarantine(slot));
    EXPECT_EQ(slot.ephemeralKey[0], 0U);
    EXPECT_EQ(slot.ephemeralKey[31], 0U);
    EXPECT_FALSE(victorios::sys::respawnVerifiedWorker(slot, false, 60ULL));
    ASSERT_TRUE(victorios::sys::respawnVerifiedWorker(slot, true, 60ULL));
    EXPECT_FALSE(slot.halted);
    EXPECT_TRUE(slot.runningVerified);
    EXPECT_EQ(slot.respawnCount, 1U);
    EXPECT_EQ(slot.quarantinedFrame, 0x2000ULL);

    // Exhaust bounded respawn cap.
    slot.respawnCount = 16U;
    ASSERT_TRUE(victorios::sys::handleWorkerTrap(slot, victorios::sys::WorkerFaultReason::EdacUe, 0x3000ULL));
    ASSERT_TRUE(victorios::sys::zeroiseAndQuarantine(slot));
    EXPECT_FALSE(victorios::sys::respawnVerifiedWorker(slot, true, 70ULL));
}

} // namespace
