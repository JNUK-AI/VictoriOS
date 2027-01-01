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

    // Quarantine frame inside a PhysicalAllocator.
    victorios::boot::MemoryRegion regions[1] {};
    regions[0].kind        = victorios::boot::MemoryKind::Usable;
    regions[0].baseAddress = 0x100000ULL;
    regions[0].lengthBytes = 0x100000ULL;
    victorios::boot::BootInfo bi {};
    bi.magic       = victorios::boot::kBootInfoMagic;
    bi.version     = victorios::boot::kBootInfoVersion;
    bi.hhdmOffset  = 0xFFFF800000000000ULL;
    bi.regions     = regions;
    bi.regionCount = 1U;
    uint8_t bmp[64] {};
    uint8_t qBmp[64] {};
    victorios::mm::PhysicalAllocator pmm;
    ASSERT_TRUE(pmm.initialize(bi, victorios::types::Span<uint8_t>(bmp, sizeof(bmp)), 0ULL));
    ASSERT_TRUE(pmm.attachQuarantineBitmap(victorios::types::Span<uint8_t>(qBmp, sizeof(qBmp)), 0ULL));
    const uint64_t badFrame = pmm.allocateFrame();
    ASSERT_NE(badFrame, 0ULL);
    slot.respawnCount = 0U;
    ASSERT_TRUE(victorios::sys::handleWorkerTrap(slot, victorios::sys::WorkerFaultReason::BoundsFault, badFrame));
    ASSERT_TRUE(victorios::sys::zeroiseAndQuarantine(slot, pmm));
    EXPECT_TRUE(slot.frameQuarantined);
    EXPECT_TRUE(pmm.isFrameQuarantined(badFrame));
}

} // namespace
