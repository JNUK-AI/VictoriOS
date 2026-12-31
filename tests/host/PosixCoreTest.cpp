#include "victorios/libc/SyncOps.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/sys/Entropy.hpp"
#include "victorios/sys/FdTable.hpp"
#include "victorios/sys/InitSupervision.hpp"
#include "victorios/sys/PosixMqTable.hpp"
#include "victorios/sys/ProcessTable.hpp"
#include "victorios/sys/Pty.hpp"
#include "victorios/sys/SignalState.hpp"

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
    EXPECT_EQ(table.allocate(FdEntry {}), -1);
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
    while (cloned.allocate(FdEntry { FdKind::PipeRead, 1, 0ULL, 0U, false }) >= 0) {}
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
    while (procs.forkProcess(1) > 0) {}
    EXPECT_EQ(procs.activeCount(), kMaxProcesses);
    EXPECT_EQ(procs.forkProcess(1), -1);

    ProcessTable m6Procs;
    EXPECT_EQ(m6Procs.createInitProcess(), 1);
    EXPECT_NE(m6Procs.entryAt(0U), nullptr);
    EXPECT_EQ(m6Procs.entryAt(kMaxProcesses), nullptr);
    EXPECT_EQ(m6Procs.findByClientSlot(0U)->pid, 1);
    EXPECT_EQ(m6Procs.allocateFreeClientSlot(), 1U);
    EXPECT_EQ(m6Procs.findByClientSlot(static_cast<uint32_t>(kMaxProcesses)), nullptr);
    const int32_t slotChild = m6Procs.forkProcess(1);
    ASSERT_GT(slotChild, 0);
    EXPECT_FALSE(m6Procs.setClientSlot(999, 3U));
    EXPECT_FALSE(m6Procs.setClientSlot(slotChild, static_cast<uint32_t>(kMaxProcesses)));
    ASSERT_TRUE(m6Procs.setClientSlot(slotChild, 3U));
    ASSERT_NE(m6Procs.findByClientSlot(3U), nullptr);
    EXPECT_EQ(m6Procs.findByClientSlot(3U)->pid, slotChild);
    ASSERT_TRUE(m6Procs.setClientSlot(slotChild, 5U));
    EXPECT_EQ(m6Procs.findByClientSlot(3U), nullptr);
    ASSERT_NE(m6Procs.findByClientSlot(5U), nullptr);
    EXPECT_EQ(m6Procs.findByClientSlot(5U)->pid, slotChild);
    ASSERT_TRUE(m6Procs.markExited(slotChild, 0));
    EXPECT_EQ(m6Procs.findByClientSlot(5U), nullptr);
    int32_t slotStatus = -1;
    EXPECT_EQ(m6Procs.waitChild(1, slotChild, slotStatus), slotChild);
    EXPECT_EQ(m6Procs.findByClientSlot(5U), nullptr);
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
    a->exitSysTicks  = 7U;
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
    // RFC 8439 Section 2.3.2 ChaCha20 block test vector.
    const uint32_t key[8] {
        0x03020100U,
        0x07060504U,
        0x0B0A0908U,
        0x0F0E0D0CU,
        0x13121110U,
        0x17161514U,
        0x1B1A1918U,
        0x1F1E1D1CU,
    };
    const uint32_t nonce[3] { 0x09000000U, 0x4A000000U, 0x00000000U };
    uint8_t block[victorios::sys::kChaChaBlockBytes] {};
    EntropyPool::chacha20Block(key, 1U, nonce, block);
    EXPECT_EQ(block[0], 0x10U);
    EXPECT_EQ(block[1], 0xF1U);
    EXPECT_EQ(block[2], 0xE7U);
    EXPECT_EQ(block[3], 0xE4U);
    EXPECT_EQ(block[60], 0xA2U);
    EXPECT_EQ(block[61], 0x50U);
    EXPECT_EQ(block[62], 0x3CU);
    EXPECT_EQ(block[63], 0x4EU);

    EntropyPool pool;
    uint8_t buf[32] {};
    uint8_t buf2[32] {};
    EXPECT_FALSE(pool.fillBytes(nullptr, 8U));
    EXPECT_FALSE(pool.fillBytes(buf, kMaxGetEntropyBytes + 1U));
    EXPECT_TRUE(pool.fillBytes(buf, 0U));
    EXPECT_TRUE(pool.fillBytes(buf, sizeof(buf)));
    EXPECT_TRUE(pool.fillBytes(buf2, sizeof(buf2)));
    bool differs = false;
    for (size_t i = 0U; i < sizeof(buf); ++i) {
        if (buf[i] != buf2[i])
            differs = true;
    }
    EXPECT_TRUE(differs);

    const uint64_t a = pool.nextU64();
    const uint32_t w = pool.nextU32();
    const uint8_t seed[40] { 0xA5U, 0x5AU, 0x3CU, 0xC3U, 0x11U, 0x22U, 0x33U, 0x44U };
    pool.reseedBytes(seed, sizeof(seed));
    EXPECT_EQ(pool.reseedCount(), 2ULL);
    pool.reseed(0x12345678ULL);
    EXPECT_EQ(pool.reseedCount(), 3ULL);
    const uint64_t b = pool.nextU64();
    EXPECT_NE(a, b);
    EXPECT_NE(w, static_cast<uint32_t>(b));

    EXPECT_TRUE(victorios::libc::isValidSyncClockId(0));
    EXPECT_TRUE(victorios::libc::isValidSyncClockId(1));
    EXPECT_FALSE(victorios::libc::isValidSyncClockId(2));
    EXPECT_FALSE(victorios::libc::isValidSyncClockId(-1));
}

TEST(PosixCoreTest, DispatchGuardsEnforceAuthorizationAndBounds)
{
    using namespace victorios::sys;

    EXPECT_TRUE(canCallerTargetTid(true, 0ULL, 42ULL, true));
    EXPECT_TRUE(canCallerTargetTid(false, 7ULL, 7ULL, true));
    EXPECT_FALSE(canCallerTargetTid(false, 7ULL, 8ULL, true));
    EXPECT_FALSE(canCallerTargetTid(false, 0ULL, 0ULL, true));
    EXPECT_FALSE(canCallerTargetTid(true, 7ULL, 7ULL, false));

    EXPECT_TRUE(isValidVmMapRequest(4096ULL, 3ULL, 8192ULL));
    EXPECT_FALSE(isValidVmMapRequest(0ULL, 3ULL, 8192ULL));
    EXPECT_FALSE(isValidVmMapRequest(9000ULL, 3ULL, 8192ULL));
    EXPECT_FALSE(isValidVmMapRequest(4096ULL, 8ULL, 8192ULL));
    EXPECT_FALSE(isValidVmMapRequest(4096ULL, 6ULL, 8192ULL));

    EXPECT_TRUE(isValidVmProtectRequest(4096ULL, 5ULL, 8192ULL));
    EXPECT_FALSE(isValidVmProtectRequest(0ULL, 1ULL, 8192ULL));
    EXPECT_FALSE(isValidVmProtectRequest(9000ULL, 1ULL, 8192ULL));
    EXPECT_FALSE(isValidVmProtectRequest(4096ULL, 16ULL, 8192ULL));
    EXPECT_FALSE(isValidVmProtectRequest(4096ULL, 6ULL, 8192ULL));

    EXPECT_TRUE(isValidSchedulerPolicy(0U, false));
    EXPECT_FALSE(isValidSchedulerPolicy(1U, false));
    EXPECT_FALSE(isValidSchedulerPolicy(2U, false));
    EXPECT_FALSE(isValidSchedulerPolicy(4U, false));
    EXPECT_TRUE(isValidSchedulerPolicy(4U, true));
    EXPECT_FALSE(isValidSchedulerPolicy(3U, true));

    uint64_t pages = 0ULL;
    EXPECT_TRUE(computeShmBackingPages(4097ULL, 1024ULL, pages));
    EXPECT_EQ(pages, 2ULL);
    EXPECT_FALSE(computeShmBackingPages(UINT64_MAX, 1024ULL, pages));
    EXPECT_FALSE(computeShmBackingPages(4096ULL, UINT64_MAX, pages));

    EXPECT_TRUE(canAccessProcPid(5U, 5U, false));
    EXPECT_FALSE(canAccessProcPid(5U, 6U, false));
    EXPECT_FALSE(canAccessProcPid(0U, 0U, false));
    EXPECT_TRUE(canAccessProcPid(5U, 6U, true));

    EXPECT_TRUE(canCreateSocketType(1, false));
    EXPECT_FALSE(canCreateSocketType(kDispatchSockRaw, false));
    EXPECT_TRUE(canCreateSocketType(kDispatchSockRaw, true));

    EXPECT_TRUE(canBindInetPort(0U, false));
    EXPECT_TRUE(canBindInetPort(1024U, false));
    EXPECT_FALSE(canBindInetPort(80U, false));
    EXPECT_TRUE(canBindInetPort(80U, true));

    EXPECT_TRUE(canUpdateRlimit(100ULL, 200ULL, 200ULL, false));
    EXPECT_FALSE(canUpdateRlimit(201ULL, 200ULL, 300ULL, true));
    EXPECT_FALSE(canUpdateRlimit(100ULL, 300ULL, 200ULL, false));
    EXPECT_TRUE(canUpdateRlimit(100ULL, 300ULL, 200ULL, true));

    uint64_t start = 0ULL;
    uint64_t end   = 0ULL;
    EXPECT_TRUE(computeRelroProtectionBounds(0x2000ULL, 0U, true, start, end));
    EXPECT_EQ(start, 0ULL);
    EXPECT_EQ(end, 0ULL);
    EXPECT_TRUE(computeRelroProtectionBounds(0x2000ULL, 0x118ULL, true, start, end));
    EXPECT_EQ(start, 0x2000ULL);
    EXPECT_EQ(end, 0x3000ULL);
    EXPECT_TRUE(computeRelroProtectionBounds(0x2000ULL, 0x1118ULL, false, start, end));
    EXPECT_EQ(start, 0x2000ULL);
    EXPECT_EQ(end, 0x3000ULL);
    EXPECT_FALSE(computeRelroProtectionBounds(UINT64_MAX - 8ULL, 16ULL, false, start, end));
    EXPECT_FALSE(computeRelroProtectionBounds(UINT64_MAX - 100ULL, 100ULL, true, start, end));

    EXPECT_TRUE(isPathWithinRoot("/etc/passwd", "/"));
    EXPECT_TRUE(isPathWithinRoot("/etc/passwd", ""));
    EXPECT_TRUE(isPathWithinRoot("/jail", "/jail"));
    EXPECT_TRUE(isPathWithinRoot("/jail/bin/sh", "/jail"));
    EXPECT_FALSE(isPathWithinRoot("/ja", "/jail"));
    EXPECT_FALSE(isPathWithinRoot("/jail2/sh", "/jail"));

    EXPECT_TRUE(isValidUserFsBase(0ULL, 0x0000800000000000ULL));
    EXPECT_TRUE(isValidUserFsBase(0x00007FFFFFFFE000ULL, 0x0000800000000000ULL));
    EXPECT_FALSE(isValidUserFsBase(0x0000800000000000ULL, 0x0000800000000000ULL));
    EXPECT_FALSE(isValidUserFsBase(0xFFFF800000000000ULL, 0x0000800000000000ULL));

    int32_t sig  = 0;
    int32_t code = 0;
    EXPECT_TRUE(mapUserExceptionToSignal(0ULL, sig, code));
    EXPECT_EQ(sig, kSigNumFpe);
    EXPECT_TRUE(mapUserExceptionToSignal(1ULL, sig, code));
    EXPECT_EQ(sig, kSigNumTrap);
    EXPECT_EQ(code, 2);
    EXPECT_TRUE(mapUserExceptionToSignal(3ULL, sig, code));
    EXPECT_EQ(sig, kSigNumTrap);
    EXPECT_EQ(code, 1);
    EXPECT_TRUE(mapUserExceptionToSignal(6ULL, sig, code));
    EXPECT_EQ(sig, kSigNumIll);
    EXPECT_TRUE(mapUserExceptionToSignal(17ULL, sig, code));
    EXPECT_EQ(sig, kSigNumBus);
    EXPECT_TRUE(mapUserExceptionToSignal(13ULL, sig, code));
    EXPECT_EQ(sig, kSigNumSegv);
    EXPECT_TRUE(mapUserExceptionToSignal(21ULL, sig, code));
    EXPECT_EQ(sig, kSigNumSegv);
    EXPECT_FALSE(mapUserExceptionToSignal(2ULL, sig, code));
    EXPECT_EQ(sig, 0);
    EXPECT_FALSE(mapUserExceptionToSignal(8ULL, sig, code));
    EXPECT_EQ(sig, 0);
    EXPECT_FALSE(mapUserExceptionToSignal(18ULL, sig, code));
    EXPECT_EQ(sig, 0);
    EXPECT_FALSE(mapUserExceptionToSignal(32ULL, sig, code));
}

TEST(PosixCoreTest, InitSupervisorEnforcesBoundedBackoffAndFailureLatch)
{
    InitSupervisor sup;
    EXPECT_FALSE(sup.registerService(0U, 1U, 2U));
    ASSERT_TRUE(sup.registerService(1U, 10U, 2U));
    EXPECT_FALSE(sup.registerService(1U, 11U, 2U));
    EXPECT_EQ(sup.serviceCount(), 1U);
    EXPECT_EQ(sup.failedCount(), 0U);
    EXPECT_EQ(sup.stateOf(1U), ServiceState::Stopped);
    EXPECT_EQ(sup.stateOf(99U), ServiceState::Failed);
    EXPECT_EQ(sup.restartCountOf(99U), 0U);

    EXPECT_FALSE(sup.markStarted(1U, 0U));
    ASSERT_TRUE(sup.markStarted(1U, 42U));
    EXPECT_EQ(sup.stateOf(1U), ServiceState::Running);

    bool shouldRestart = false;
    uint64_t nextTick  = 0ULL;
    // First abnormal exit -> backoff = 10 ticks.
    ASSERT_TRUE(sup.recordExit(1U, 1LL, 100ULL, shouldRestart, nextTick));
    EXPECT_TRUE(shouldRestart);
    EXPECT_EQ(nextTick, 110ULL);
    EXPECT_EQ(sup.restartCountOf(1U), 1U);
    EXPECT_FALSE(sup.canRestartNow(1U, 109ULL));
    EXPECT_TRUE(sup.canRestartNow(1U, 110ULL));

    // Second abnormal exit -> backoff = 20 ticks.
    ASSERT_TRUE(sup.markStarted(1U, 43U));
    ASSERT_TRUE(sup.recordExit(1U, 2LL, 120ULL, shouldRestart, nextTick));
    EXPECT_TRUE(shouldRestart);
    EXPECT_EQ(nextTick, 140ULL);
    EXPECT_EQ(sup.restartCountOf(1U), 2U);

    // Third abnormal exit exhausts restart budget and latches Failed.
    ASSERT_TRUE(sup.markStarted(1U, 44U));
    ASSERT_TRUE(sup.recordExit(1U, 3LL, 150ULL, shouldRestart, nextTick));
    EXPECT_FALSE(shouldRestart);
    EXPECT_EQ(sup.stateOf(1U), ServiceState::Failed);
    EXPECT_EQ(sup.failedCount(), 1U);
    EXPECT_FALSE(sup.markStarted(1U, 45U));

    // Clean exit stops service cleanly without restart.
    ASSERT_TRUE(sup.registerService(2U, 12U, 1U));
    ASSERT_TRUE(sup.markStarted(2U, 50U));
    ASSERT_TRUE(sup.recordExit(2U, 0LL, 200ULL, shouldRestart, nextTick));
    EXPECT_FALSE(shouldRestart);
    EXPECT_EQ(sup.stateOf(2U), ServiceState::Stopped);
}

TEST(PosixCoreTest, ProtectsSystemServersSubtreePathsMqForkRefsAndPtyChown)
{
    using namespace victorios::sys;

    // System servers cannot be targeted even by posix.elf.
    EXPECT_FALSE(canCallerTargetTid(true, 10ULL, 10ULL, true, true));
    EXPECT_FALSE(canCallerTargetTid(false, 10ULL, 10ULL, true, true));
    EXPECT_TRUE(canCallerTargetTid(true, 10ULL, 20ULL, true, false));

    // Subdirectory cycle helper distinguishes siblings from strict descendants.
    EXPECT_TRUE(isStrictDescendantPath("/a/b/c", "/a/b"));
    EXPECT_TRUE(isStrictDescendantPath("/a", "/"));
    EXPECT_FALSE(isStrictDescendantPath("/", "/"));
    EXPECT_FALSE(isStrictDescendantPath("/a/b", "/a/b"));
    EXPECT_FALSE(isStrictDescendantPath("/a/b2", "/a/b"));

    // PosixMqTable & PosixSemTable fork refcounting and generation isolation.
    PosixMqTable mqs;
    PosixSemTable sems;
    ProcessCredentials root = ProcessCredentials::root();
    ProcessCredentials user {};
    user.uid  = 1000U;
    user.euid = 1000U;
    user.suid = 1000U;
    user.gid  = 1000U;
    user.egid = 1000U;
    user.sgid = 1000U;

    const int64_t mqId = mqs.mqOpen({ "/forkq", true, true, 0600U, nullptr, &user, kAccessRead | kAccessWrite });
    ASSERT_GE(mqId, 0LL);
    const uint64_t gen1 = mqs.mqGeneration(static_cast<int32_t>(mqId));
    EXPECT_GT(gen1, 0ULL);
    ASSERT_EQ(mqs.mqAddRef(static_cast<int32_t>(mqId), 1U), 0LL);

    // Non-owner PID cannot clear another process's mq_notify registration.
    ASSERT_EQ(mqs.mqNotify(static_cast<int32_t>(mqId), 10, 10, true), 0LL);
    EXPECT_EQ(mqs.mqNotify(static_cast<int32_t>(mqId), 20, 0, false), victorios::abi::kErrBusy);
    EXPECT_EQ(mqs.mqNotify(static_cast<int32_t>(mqId), 10, 0, false), 0LL);
    EXPECT_EQ(mqs.mqWaiter(static_cast<int32_t>(mqId), INT64_MIN), 0LL);

    // Child closes its inherited reference after unlink; parent reference keeps queue alive.
    ASSERT_EQ(mqs.mqUnlink("/forkq", &user), 0LL);
    ASSERT_EQ(mqs.mqClose(static_cast<int32_t>(mqId)), 0LL);
    EXPECT_TRUE(mqs.isActive(static_cast<int32_t>(mqId)));
    ASSERT_EQ(mqs.mqClose(static_cast<int32_t>(mqId)), 0LL);
    EXPECT_FALSE(mqs.isActive(static_cast<int32_t>(mqId)));

    // Reallocating the same slot produces a distinct monotonic generation.
    const int64_t mqId2 = mqs.mqOpen({ "/rootq", true, true, 0600U, nullptr, &root, kAccessRead | kAccessWrite });
    ASSERT_EQ(mqId2, mqId);
    EXPECT_GT(mqs.mqGeneration(static_cast<int32_t>(mqId2)), gen1);

    const int64_t semId = sems.semOpen({ "/forksem", true, true, 0600U, 1U, &user, kSemOpenAccessMask });
    ASSERT_GE(semId, 0LL);
    const uint64_t sGen1 = sems.semGeneration(static_cast<int32_t>(semId));
    ASSERT_EQ(sems.semAddRef(static_cast<int32_t>(semId), 1U), 0LL);
    ASSERT_EQ(sems.semUnlink("/forksem", &user), 0LL);
    ASSERT_EQ(sems.semClose(static_cast<int32_t>(semId)), 0LL);
    EXPECT_TRUE(sems.isActive(static_cast<int32_t>(semId)));
    ASSERT_EQ(sems.semClose(static_cast<int32_t>(semId)), 0LL);
    EXPECT_FALSE(sems.isActive(static_cast<int32_t>(semId)));
    const int64_t semId2 = sems.semOpen({ "/rootsem", true, true, 0600U, 1U, &root, kSemOpenAccessMask });
    ASSERT_EQ(semId2, semId);
    EXPECT_GT(sems.semGeneration(static_cast<int32_t>(semId2)), sGen1);

    // PTY sessionId, setFgPgid <= 0 rejection, and chownSlot DAC.
    PtyTable ptys;
    int32_t ptyId = -1;
    ASSERT_EQ(ptys.openMaster(ptyId, 1000U, 1000U), 0LL);
    EXPECT_EQ(ptys.sessionId(ptyId), 0);
    EXPECT_EQ(ptys.setFgPgid(ptyId, 0), victorios::abi::kErrInvalidArg);
    EXPECT_EQ(ptys.setFgPgid(ptyId, -5), victorios::abi::kErrInvalidArg);
    ASSERT_EQ(ptys.setControllingSession(ptyId, 42, 42), 0LL);
    EXPECT_EQ(ptys.sessionId(ptyId), 42);
    EXPECT_EQ(ptys.chownSlot(ptyId, 0U, kNoId, user), victorios::abi::kErrPerm);
    EXPECT_EQ(ptys.chownSlot(ptyId, 1000U, 1000U, user), 0LL);
    EXPECT_EQ(ptys.chownSlot(ptyId, 0U, 0U, root), 0LL);

    // Kernel RLIMIT hard-ceiling guard and RELRO-seal protection flag validation.
    EXPECT_TRUE(canApplyKernelRlimit(100ULL, 200ULL, 500ULL, false));
    EXPECT_FALSE(canApplyKernelRlimit(300ULL, 200ULL, 500ULL, false));
    EXPECT_FALSE(canApplyKernelRlimit(100ULL, 600ULL, 500ULL, false));
    EXPECT_TRUE(canApplyKernelRlimit(100ULL, 600ULL, 500ULL, true));
    EXPECT_TRUE(isValidVmProtectRequest(4096ULL, 1ULL | victorios::abi::kVmProtSealRelro, 8192ULL));
    EXPECT_FALSE(isValidVmProtectRequest(4096ULL, 3ULL | victorios::abi::kVmProtSealRelro, 8192ULL));
    EXPECT_FALSE(isValidVmProtectRequest(4096ULL, victorios::abi::kVmProtSealRelro, 8192ULL));
}
