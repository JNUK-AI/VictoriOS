// @esbmc-no-irep2-adjust
#include "victorios/sys/FdTable.hpp"
#include "victorios/sys/FileLockTable.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" int __VERIFIER_nondet_int(void);
extern "C" int64_t __VERIFIER_nondet_long(void);

using victorios::sys::FdEntry;
using victorios::sys::FdKind;
using victorios::sys::FdTable;
using victorios::sys::FileLock;
using victorios::sys::FileLockTable;
using victorios::sys::FileLockType;
using victorios::sys::kMaxFds;

int main()
{
    // 1. FdTable bounds checking and stdio/allocation invariants.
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

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    assert(false);
#endif
    return 0;
}
