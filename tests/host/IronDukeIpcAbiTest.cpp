#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/sys/InitSupervision.hpp"

#include <gtest/gtest.h>
#include <stdint.h>

namespace {

TEST(IronDukeIpcAbiTest, BufferAddressesArePageAlignedAndDisjoint)
{
    constexpr uint64_t kIpcBufSize = sizeof(victorios::ipc::SharedIpcBuffer);
    EXPECT_EQ(kIpcBufSize, 8192ULL);

    EXPECT_EQ(victorios::ipc::kVfsIronDukeBufAddr & 0xFFFULL, 0ULL);
    EXPECT_EQ(victorios::ipc::kIronDukeBootInfoAddr & 0xFFFULL, 0ULL);
    EXPECT_EQ(victorios::ipc::kIronDukeBlkBufAddr & 0xFFFULL, 0ULL);

    EXPECT_LE(victorios::ipc::kVfsBlkBufAddr + kIpcBufSize, victorios::ipc::kVfsIronDukeBufAddr);
    EXPECT_LE(victorios::ipc::kVfsIronDukeBufAddr + kIpcBufSize, victorios::ipc::kDrvFbInfoAddr);
    EXPECT_LE(victorios::ipc::kDrvFbInfoAddr + 4096ULL, victorios::ipc::kIronDukeBootInfoAddr);
    EXPECT_LE(victorios::ipc::kIronDukeBootInfoAddr + 4096ULL, victorios::ipc::kIronDukeBlkBufAddr);
    EXPECT_LE(victorios::ipc::kIronDukeBlkBufAddr + kIpcBufSize, victorios::ipc::kDrvRamdiskAddr);
}

TEST(IronDukeIpcAbiTest, BadgesAreDistinctAndVfsOpMatchesSysMlMirror)
{
    EXPECT_NE(victorios::ipc::kBlkClientVfsBadge, 0ULL);
    EXPECT_NE(victorios::ipc::kBlkClientIronDukeBadge, 0ULL);
    EXPECT_NE(victorios::ipc::kVfsIronDukeBadge, 0ULL);
    EXPECT_NE(victorios::ipc::kBlkClientVfsBadge, victorios::ipc::kBlkClientIronDukeBadge);
    EXPECT_NE(victorios::ipc::kBlkClientIronDukeBadge, victorios::ipc::kVfsIronDukeBadge);
    EXPECT_EQ(static_cast<uint64_t>(victorios::ipc::VfsOp::IronDukeCtl), 0x235ULL);
}

TEST(IronDukeIpcAbiTest, OptionalIronDukeServiceSupervisionIsBounded)
{
    victorios::sys::InitSupervisor supervisor;
    for (uint32_t id = 1U; id <= 5U; ++id) {
        ASSERT_TRUE(supervisor.registerService(id, id, 3U));
        ASSERT_TRUE(supervisor.markStarted(id, static_cast<uint64_t>(id)));
    }
    ASSERT_TRUE(supervisor.registerService(6U, 6U, 3U));
    ASSERT_TRUE(supervisor.markStarted(6U, 106ULL));
    EXPECT_EQ(supervisor.stateOf(6U), victorios::sys::ServiceState::Running);

    uint64_t tick      = 100ULL;
    bool shouldRestart = false;
    uint64_t nextTick  = 0ULL;
    for (uint32_t attempt = 1U; attempt <= 3U; ++attempt) {
        ASSERT_TRUE(supervisor.recordExit(6U, -1LL, tick, shouldRestart, nextTick));
        EXPECT_TRUE(shouldRestart);
        EXPECT_EQ(supervisor.restartCountOf(6U), attempt);
        EXPECT_GE(nextTick, tick);
        tick = nextTick;
        EXPECT_TRUE(supervisor.canRestartNow(6U, tick));
        ASSERT_TRUE(supervisor.markStarted(6U, 106ULL + attempt));
    }

    ASSERT_TRUE(supervisor.recordExit(6U, -1LL, tick, shouldRestart, nextTick));
    EXPECT_FALSE(shouldRestart);
    EXPECT_EQ(supervisor.stateOf(6U), victorios::sys::ServiceState::Failed);
}

} // namespace
