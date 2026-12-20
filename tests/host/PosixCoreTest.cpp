#include "victorios/libc/SyncOps.hpp"
#include "victorios/sys/Entropy.hpp"
#include "victorios/sys/FdTable.hpp"
#include "victorios/sys/ProcessTable.hpp"

#include <gtest/gtest.h>

using namespace victorios::abi;
using namespace victorios::sys;

TEST(PosixCoreTest, ManagesStdioDupDup2CloexecAndTableCapacity)
{
    FdTable table;
    table.initializeStdio();
    EXPECT_EQ(table.openCount(), 3U);
    ASSERT_NE(table.get(1), nullptr);
    EXPECT_EQ(table.getConst(1)->kind, FdKind::Console);
    EXPECT_EQ(table.get(-1), nullptr);
    EXPECT_EQ(table.getConst(static_cast<int32_t>(kMaxFds)), nullptr);
    EXPECT_FALSE(table.close(-1));

    // Reject closed entry allocation and allocate lowest free fd=3.
    EXPECT_EQ(table.allocate(FdEntry { }), -1);
    const int32_t fd = table.allocate(FdEntry { FdKind::VfsFile, 5, 0ULL, 0U, true });
    EXPECT_EQ(fd, 3);
    EXPECT_EQ(table.openCount(), 4U);

    // dup clears cloexec and assigns fd=4; dup2 copies onto fd=10 and supports same-fd no-op.
    const int32_t dupFd = table.dup(fd);
    EXPECT_EQ(dupFd, 4);
    ASSERT_NE(table.get(dupFd), nullptr);
    EXPECT_FALSE(table.get(dupFd)->cloexec);
    EXPECT_EQ(table.dup(9), -1);

    EXPECT_EQ(table.dup2(dupFd, dupFd), dupFd);
    EXPECT_EQ(table.dup2(dupFd, 10), 10);
    EXPECT_EQ(table.dup2(9, 10), -1);
    EXPECT_EQ(table.dup2(dupFd, static_cast<int32_t>(kMaxFds)), -1);

    // closeOnExec removes fd=3 (cloexec=true) while preserving dupFd and stdio.
    table.closeOnExec();
    EXPECT_EQ(table.get(fd), nullptr);
    EXPECT_NE(table.get(dupFd), nullptr);
    EXPECT_TRUE(table.close(dupFd));

    // Fork clone preserves open descriptors; test overflow capacity.
    FdTable cloned;
    cloned.cloneFrom(table);
    EXPECT_EQ(cloned.openCount(), table.openCount());
    while (cloned.allocate(FdEntry { FdKind::PipeRead, 1, 0ULL, 0U, false }) >= 0) {
    }
    EXPECT_EQ(cloned.openCount(), kMaxFds);
    EXPECT_EQ(cloned.dup(0), -1);

    EXPECT_EQ(kMaxFds, 288U);
    EXPECT_EQ(table.dupFrom(1, 256), 256);
    EXPECT_TRUE(table.close(256));
}

TEST(PosixCoreTest, TracksForkWaitpidSignalsAndReapsChildSlots)
{
    ProcessTable procs;
    EXPECT_EQ(procs.createInitProcess(), 1);
    EXPECT_EQ(procs.activeCount(), 1U);
    EXPECT_EQ(procs.findProcess(0), nullptr);
    EXPECT_EQ(procs.takePendingSignal(99), 0U);
    EXPECT_EQ(procs.forkProcess(99), -1);
    EXPECT_FALSE(procs.markExited(99, 0));

    const int32_t child1 = procs.forkProcess(1);
    ASSERT_EQ(child1, 2);
    const int32_t child2 = procs.forkProcess(1);
    ASSERT_EQ(child2, 3);
    EXPECT_EQ(procs.activeCount(), 3U);

    int32_t status = -1;
    EXPECT_EQ(procs.waitChild(1, child1, status), 0); // Still running.

    // Mask SIGCHLD temporarily, exit child1, verify pending signal honors mask.
    ProcessEntry* initProc = procs.findProcess(1);
    ASSERT_NE(initProc, nullptr);
    initProc->blockedSignals = (1U << kSigChld);
    ASSERT_TRUE(procs.markExited(child1, 42));
    EXPECT_EQ(procs.takePendingSignal(1), 0U);
    initProc->blockedSignals = 0U;
    EXPECT_EQ(procs.takePendingSignal(1), kSigChld);
    EXPECT_EQ(procs.takePendingSignal(1), 0U);

    // Reap child1 and verify reaped status and count.
    EXPECT_EQ(procs.waitChild(1, -1, status), child1);
    EXPECT_EQ(status, 42);
    EXPECT_EQ(procs.activeCount(), 2U);

    // Verify invalid signals, missing PID, non-fatal signal queueing, and SIGKILL exit.
    EXPECT_EQ(procs.sendSignal(child2, 0U), kErrInvalidArg);
    EXPECT_EQ(procs.sendSignal(999, kSigTerm), kErrNoEnt);
    EXPECT_EQ(procs.sendSignal(child2, kSigTerm), 0LL);
    EXPECT_EQ(procs.takePendingSignal(child2), kSigTerm);
    EXPECT_EQ(procs.sendSignal(child2, kSigKill), 0LL);
    EXPECT_EQ(procs.waitChild(1, child2, status), child2);
    EXPECT_EQ(status, 128 + static_cast<int32_t>(kSigKill));
    EXPECT_EQ(procs.waitChild(1, -1, status), static_cast<int32_t>(kErrChild));

    // Verify table capacity reuse across forked and reaped children.
    for (int i = 0; i < 20; ++i) {
        const int32_t tmpChild = procs.forkProcess(1);
        ASSERT_GT(tmpChild, 0);
        ASSERT_TRUE(procs.markExited(tmpChild, 0));
        ASSERT_EQ(procs.waitChild(1, tmpChild, status), tmpChild);
    }
    while (procs.forkProcess(1) > 0) {
    }
    EXPECT_EQ(procs.activeCount(), kMaxProcesses);
    EXPECT_EQ(procs.forkProcess(1), -1);

    ProcessTable m6Procs;
    EXPECT_EQ(m6Procs.createInitProcess(), 1);
    EXPECT_NE(m6Procs.entryAt(0U), nullptr);
    EXPECT_EQ(m6Procs.entryAt(kMaxProcesses), nullptr);
    EXPECT_EQ(m6Procs.findByClientSlot(0U)->pid, 1);
    EXPECT_EQ(m6Procs.allocateFreeClientSlot(), 1U);
    ASSERT_TRUE(m6Procs.setCwd(1, "/etc", 4U));
    EXPECT_STREQ(m6Procs.findProcess(1)->cwd, "/etc");
    EXPECT_FALSE(m6Procs.setCwd(99, "/etc", 4U));

    FdTable fds;
    fds.initializeStdio();
    EXPECT_EQ(fds.dupFrom(0, 5), 5);
    EXPECT_EQ(fds.dupFrom(99, 5), -1);
    EXPECT_EQ(fds.seek(0, 0, kSeekSet, 0ULL), kErrSPipe);
    const int32_t regFd = fds.allocate(FdEntry { FdKind::VfsFile, 2, 0ULL, 0U, false });
    EXPECT_EQ(fds.seek(regFd, 4, kSeekSet, 20ULL), 4LL);
    EXPECT_EQ(fds.seek(regFd, 2, kSeekCur, 20ULL), 6LL);
    EXPECT_EQ(fds.seek(regFd, -5, kSeekEnd, 20ULL), 15LL);
    EXPECT_EQ(fds.seek(regFd, -1, kSeekSet, 20ULL), kErrInvalidArg);
}

TEST(PosixCoreTest, SetPgidValidatesSessionLeaderExecAndGroupRules)
{
    ProcessTable procs;
    ASSERT_EQ(procs.createInitProcess(), 1);
    const int32_t child = procs.forkProcess(1);
    ASSERT_EQ(child, 2);
    ProcessEntry* kid = procs.findProcess(child);
    ASSERT_NE(kid, nullptr);
    // fork inherits pgid and sid from the parent.
    EXPECT_EQ(kid->pgid, 1);
    EXPECT_EQ(kid->sid, 1);

    // Unknown target gives ESRCH.
    EXPECT_EQ(procs.setPgid(99, 1, 1), kErrSrch);
    // Session leader cannot be moved into another group.
    EXPECT_EQ(procs.setPgid(1, 2, 1), kErrPerm);
    // Caller in another session is denied.
    const int32_t other = procs.forkProcess(1);
    ASSERT_GT(other, 0);
    ASSERT_EQ(procs.setSid(other), static_cast<int64_t>(other));
    EXPECT_EQ(procs.setPgid(child, 1, other), kErrPerm);
    // pgid must reference a process in the same session.
    EXPECT_EQ(procs.setPgid(child, 1, 1), 0LL);
    EXPECT_EQ(procs.setPgid(child, 99, 1), kErrPerm);
    // After execve, setpgid fails with EACCES.
    kid->hasExeced = true;
    EXPECT_EQ(procs.setPgid(child, 1, 1), kErrPermission);
    kid->hasExeced = false;
    EXPECT_EQ(procs.setPgid(child, 0, 1), 0LL);
    EXPECT_EQ(kid->pgid, child);
    EXPECT_EQ(procs.getPgidOf(0, 1), 1LL);
    EXPECT_EQ(procs.getPgidOf(99, 1), kErrSrch);
}

TEST(PosixCoreTest, SetsidCreatesSessionAndDetachesTerminal)
{
    ProcessTable procs;
    ASSERT_EQ(procs.createInitProcess(), 1);
    // Init is already a session leader.
    EXPECT_EQ(procs.setSid(1), kErrPerm);
    const int32_t child = procs.forkProcess(1);
    ASSERT_EQ(child, 2);
    ProcessEntry* kid = procs.findProcess(child);
    ASSERT_NE(kid, nullptr);
    kid->cttyPtyId = 3;
    EXPECT_EQ(procs.setSid(child), static_cast<int64_t>(child));
    EXPECT_EQ(kid->sid, child);
    EXPECT_EQ(kid->pgid, child);
    EXPECT_EQ(kid->cttyPtyId, -1);
    EXPECT_EQ(procs.getSidOf(0, child), static_cast<int64_t>(child));
    EXPECT_EQ(procs.getSidOf(child, 1), static_cast<int64_t>(child));
    EXPECT_EQ(procs.getSidOf(99, 1), kErrSrch);
    // A session owns a controlling terminal through sidForPty.
    kid->cttyPtyId = 5;
    EXPECT_EQ(procs.sidForPty(5), static_cast<int64_t>(child));
    EXPECT_EQ(procs.sidForPty(6), kErrNoEnt);
}

TEST(PosixCoreTest, WaitChildFiltersByGroupAndReportsStopContinue)
{
    ProcessTable procs;
    ASSERT_EQ(procs.createInitProcess(), 1);
    const int32_t childA = procs.forkProcess(1);
    const int32_t childB = procs.forkProcess(1);
    ASSERT_EQ(childA, 2);
    ASSERT_EQ(childB, 3);
    ProcessEntry* a = procs.findProcess(childA);
    ProcessEntry* b = procs.findProcess(childB);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    // Put childB in its own group.
    ASSERT_EQ(procs.setPgid(childB, 0, 1), 0LL);
    EXPECT_EQ(b->pgid, childB);

    int32_t status = -1;
    // Selector 0 matches the caller's own process group (childA only).
    EXPECT_EQ(procs.waitChild(1, 0, status, kWaitNoHang), 0);
    // Negative selector matches childB's group.
    EXPECT_EQ(procs.waitChild(1, -childB, status, kWaitNoHang), 0);
    // SIGSTOP stops childB; WUNTRACED reports (sig << 8) | 0x7F with the high bit set.
    ASSERT_EQ(procs.sendSignal(childB, kSigStop), 0LL);
    EXPECT_EQ(b->stopState, kStopStopped);
    EXPECT_EQ(procs.waitChild(1, -1, status, kWaitUntraced), childB);
    EXPECT_EQ(status, static_cast<int32_t>(0x80000000U | (kSigStop << 8U) | 0x7FU));
    // Second WUNTRACED report is suppressed until continued.
    EXPECT_EQ(procs.waitChild(1, -1, status, kWaitUntraced), 0);
    // SIGCONT clears the stop state and raises WCONTINUED.
    ASSERT_EQ(procs.sendSignal(childB, kSigCont), 0LL);
    EXPECT_EQ(b->stopState, kStopRunning);
    EXPECT_EQ(procs.waitChild(1, -1, status, kWaitContinued), childB);
    EXPECT_EQ(status, static_cast<int32_t>(0x80000000U | 0xFFFFU));
    // Reaping rolls child CPU ticks into the parent.
    a->exitUserTicks = 11U;
    a->exitSysTicks = 7U;
    ASSERT_TRUE(procs.markExited(childA, 5));
    EXPECT_EQ(procs.waitChild(1, childA, status), childA);
    EXPECT_EQ(status, 5);
    const ProcessEntry* parent = procs.findProcess(1);
    ASSERT_NE(parent, nullptr);
    EXPECT_EQ(parent->childUserTicks, 11ULL);
    EXPECT_EQ(parent->childSysTicks, 7ULL);
    // childB still runs, so a plain wait reports zero; after exit it reaps, then ECHILD.
    EXPECT_EQ(procs.waitChild(1, -1, status), 0);
    ASSERT_TRUE(procs.markExited(childB, 0));
    EXPECT_EQ(procs.waitChild(1, -1, status), childB);
    EXPECT_EQ(procs.waitChild(1, -1, status), static_cast<int32_t>(kErrChild));
}

TEST(FdTableTest, CloseOnForkAndDup3Semantics)
{
    FdTable parent;
    parent.initializeStdio();
    const int32_t keepFd = parent.allocate(FdEntry { FdKind::VfsFile, 10, 0ULL, 0U, false, false });
    const int32_t dropFd = parent.allocate(FdEntry { FdKind::VfsFile, 11, 0ULL, 0U, false, true });
    ASSERT_EQ(keepFd, 3);
    ASSERT_EQ(dropFd, 4);

    FdTable child;
    child.cloneFrom(parent);
    EXPECT_NE(child.getConst(keepFd), nullptr);
    EXPECT_EQ(child.getConst(dropFd), nullptr);

    const int32_t dupFlagFd = parent.dupFromWithFlags(keepFd, 10, true, true);
    ASSERT_EQ(dupFlagFd, 10);
    ASSERT_NE(parent.getConst(dupFlagFd), nullptr);
    EXPECT_TRUE(parent.getConst(dupFlagFd)->cloexec);
    EXPECT_TRUE(parent.getConst(dupFlagFd)->clofork);

    EXPECT_EQ(parent.dup3(keepFd, keepFd, true, false), -1);
    EXPECT_EQ(parent.dup3(keepFd, 12, true, false), 12);
    ASSERT_NE(parent.getConst(12), nullptr);
    EXPECT_TRUE(parent.getConst(12)->cloexec);
    EXPECT_FALSE(parent.getConst(12)->clofork);
}

TEST(PosixCoreTest, EntropyPoolAndSyncClockValidation)
{
    EntropyPool pool;
    uint8_t buf[32] { };
    EXPECT_FALSE(pool.fillBytes(nullptr, 8U));
    EXPECT_FALSE(pool.fillBytes(buf, kMaxGetEntropyBytes + 1U));
    EXPECT_TRUE(pool.fillBytes(buf, 0U));
    EXPECT_TRUE(pool.fillBytes(buf, sizeof(buf)));
    const uint64_t a = pool.nextU64();
    pool.reseed(0x12345678ULL);
    const uint64_t b = pool.nextU64();
    EXPECT_NE(a, b);

    EXPECT_TRUE(victorios::libc::isValidSyncClockId(0));
    EXPECT_TRUE(victorios::libc::isValidSyncClockId(1));
    EXPECT_FALSE(victorios::libc::isValidSyncClockId(2));
    EXPECT_FALSE(victorios::libc::isValidSyncClockId(-1));
}
