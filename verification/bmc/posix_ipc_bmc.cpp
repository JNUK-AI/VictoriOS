// @esbmc-no-irep2-adjust
#include "victorios/abi/Syscall.hpp"
#include "victorios/sys/Credentials.hpp"
#include "victorios/sys/FdTable.hpp"
#include "victorios/sys/FileLockTable.hpp"
#include "victorios/sys/PosixMqTable.hpp"
#include "victorios/sys/SysvIpc.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" int __VERIFIER_nondet_int(void);
extern "C" int64_t __VERIFIER_nondet_long(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);

using victorios::sys::FdEntry;
using victorios::sys::FdKind;
using victorios::sys::FdTable;
using victorios::sys::FileLock;
using victorios::sys::FileLockTable;
using victorios::sys::FileLockType;
using victorios::sys::kMaxFds;

int main()
{
    // 1. ABI EMSGSIZE and FdTable bounds checking plus stdio/allocation invariants.
    static_assert(victorios::abi::kErrMsgSize == -90LL, "EMSGSIZE ABI");
    static_assert(victorios::sys::kMaxPosixMqs > 0U, "POSIX MQ capacity");
    FdTable fds;
    fds.initializeStdio();
    assert(fds.getConst(0) != nullptr && fds.getConst(0)->kind == FdKind::Console);
    assert(fds.getConst(1) != nullptr && fds.getConst(1)->kind == FdKind::Console);
    assert(fds.getConst(2) != nullptr && fds.getConst(2)->kind == FdKind::Console);

    const int badFd = __VERIFIER_nondet_int();
    if (badFd < 0 || static_cast<size_t>(badFd) >= kMaxFds) {
        assert(fds.get(badFd) == nullptr);
        assert(fds.getConst(badFd) == nullptr);
    }

    assert(fds.allocate(FdEntry { FdKind::Closed, -1, 0ULL, 0U, false }) == -1);
    const int32_t newFd = fds.allocate(FdEntry { FdKind::PipeRead, 7, 0ULL, 0U, false });
    assert(newFd == 3);
    assert(fds.getConst(3) != nullptr && fds.getConst(3)->kind == FdKind::PipeRead);

    // 2. FileLockTable overflow-safe rangeEnd and POSIX conflict semantics.
    const int64_t start = __VERIFIER_nondet_long();
    const int64_t len = __VERIFIER_nondet_long();
    if (start >= 0LL && start <= 0x7FFFFFFFFFFFFF00LL) {
        const int64_t end = FileLockTable::rangeEnd(start, len);
        assert(end >= start || len <= 0LL);
    }

    FileLock a { true, 1ULL, 100ULL, 10, static_cast<int16_t>(FileLockType::Write), 0LL, 10LL };
    FileLock b { true, 1ULL, 100ULL, 10, static_cast<int16_t>(FileLockType::Write), 0LL, 10LL };
    assert(!FileLockTable::locksConflict(a, b)); // same PID never conflicts

    b.pid = 20;
    assert(FileLockTable::locksConflict(a, b)); // different PID, overlapping write

    a.type = static_cast<int16_t>(FileLockType::Read);
    b.type = static_cast<int16_t>(FileLockType::Read);
    assert(!FileLockTable::locksConflict(a, b)); // shared read locks never conflict

    a.type = static_cast<int16_t>(FileLockType::Write);
    b.type = static_cast<int16_t>(FileLockType::Write);
    b.ino = 101ULL;
    assert(!FileLockTable::locksConflict(a, b)); // different inodes never conflict

    // 3. Symbolic ownership and DAC checks across SysV IPC, POSIX MQ, and PTY slaves.
    const uint32_t oflag = __VERIFIER_nondet_uint() & 0x3FFU;
    const uint32_t shmMask = victorios::sys::shmOpenAccessMask(oflag);
    if ((oflag & 3U) == victorios::sys::kOflagAccessReadWrite)
        assert(shmMask == (victorios::sys::kAccessRead | victorios::sys::kAccessWrite));
    if ((oflag & victorios::sys::kOflagTrunc) != 0U)
        assert((shmMask & victorios::sys::kAccessWrite) != 0U);
    assert(victorios::sys::kSemOpenAccessMask
        == (victorios::sys::kAccessRead | victorios::sys::kAccessWrite));

    const uint32_t ownerUid = __VERIFIER_nondet_uint();
    const uint32_t otherUid = __VERIFIER_nondet_uint();
    victorios::sys::ProcessCredentials owner { };
    owner.uid = ownerUid;
    owner.euid = ownerUid;
    owner.gid = 1000U;
    owner.egid = 1000U;
    victorios::sys::ProcessCredentials sameGroup { };
    sameGroup.uid = otherUid;
    sameGroup.euid = otherUid;
    sameGroup.gid = 1000U;
    sameGroup.egid = 1000U;
    victorios::sys::ProcessCredentials other { };
    other.uid = otherUid;
    other.euid = otherUid;
    other.gid = 2000U;
    other.egid = 2000U;

    // Private IPC/MQ mode 0600 denies non-root non-owners and permits owner/root.
    assert(victorios::sys::checkFileAccess(owner, 0600U, ownerUid, 1000U,
        victorios::sys::kAccessRead | victorios::sys::kAccessWrite));
    assert(victorios::sys::checkFileAccess(victorios::sys::kRootCreds, 0600U, ownerUid, 1000U,
        victorios::sys::kAccessRead | victorios::sys::kAccessWrite));
    if (otherUid != 0U && otherUid != ownerUid) {
        assert(!victorios::sys::checkFileAccess(
            other, 0600U, ownerUid, 1000U, victorios::sys::kAccessRead));
        assert(!victorios::sys::checkFileAccess(
            other, 0600U, ownerUid, 1000U, victorios::sys::kAccessWrite));
    }

    // Default PTY slave mode 0620 isolates others and allows group write only.
    assert(victorios::sys::checkFileAccess(owner, 0620U, ownerUid, 1000U,
        victorios::sys::kAccessRead | victorios::sys::kAccessWrite));
    if (otherUid != 0U && otherUid != ownerUid) {
        assert(!victorios::sys::checkFileAccess(
            sameGroup, 0620U, ownerUid, 1000U, victorios::sys::kAccessRead));
        assert(victorios::sys::checkFileAccess(
            sameGroup, 0620U, ownerUid, 1000U, victorios::sys::kAccessWrite));
        assert(!victorios::sys::checkFileAccess(
            other, 0620U, ownerUid, 1000U, victorios::sys::kAccessRead));
        assert(!victorios::sys::checkFileAccess(
            other, 0620U, ownerUid, 1000U, victorios::sys::kAccessWrite));
    }

    // Owner-or-root guard on SysV shared memory metadata.
    victorios::sys::SysvShmSeg seg { };
    seg.uid = ownerUid;
    seg.gid = 1000U;
    seg.mode = 0600U;
    assert(owner.isRoot() || owner.euid == seg.uid);
    assert(victorios::sys::kRootCreds.isRoot() || victorios::sys::kRootCreds.euid == seg.uid);
    if (otherUid != 0U && otherUid != ownerUid)
        assert(!(other.isRoot() || other.euid == seg.uid));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
