#include "KernelInternal.hpp"

namespace victorios::kernel {

namespace {

/// @brief Snapshot of target thread attributes captured under `schedLock` for `KillTid`.
struct KillTargetSnapshot {
    /// @brief Pointer to target thread control block.
    victorios::sched::ThreadControlBlock* thread { nullptr };
    /// @brief Target thread identifier.
    uint64_t tid { 0ULL };
    /// @brief Target parent thread identifier.
    uint64_t parentTid { 0ULL };
    /// @brief Target signal table index.
    uint32_t sigIdx { static_cast<uint32_t>(kMaxSignalTables) };
    /// @brief True when the target thread has already exited.
    bool exited { false };
    /// @brief True when the target thread is a dynamic `ProcSpawn` worker.
    bool isSpawned { false };
    /// @brief True when the target thread is a protected Ring-3 system server.
    bool isSystemServer { false };
    /// @brief Recorded exit status when exited.
    int64_t exitCode { 0LL };
};

/// @brief Look up and snapshot the target thread for `SyscallNumber::KillTid`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param procDirected True when bit 33 of `arg2` selects caller's process.
/// @param outSnap Output snapshot structure.
/// @return True when a valid user thread was found.
bool snapshotKillTarget(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    bool procDirected, KillTargetSnapshot& outSnap) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    victorios::sched::ThreadControlBlock* target = (procDirected || (frame->arg0 == 0ULL))
        ? st.scheduler.findThread(cur->tid)
        : st.scheduler.findThread(frame->arg0);
    if ((target == nullptr) || !target->isUser) {
        return false;
    }
    outSnap.thread         = target;
    outSnap.tid            = target->tid;
    outSnap.parentTid      = target->parentTid;
    outSnap.sigIdx         = target->signalTableIdx;
    outSnap.exited         = (target->state == victorios::sched::ThreadState::Exited);
    outSnap.isSpawned      = target->isSpawnedWorker;
    outSnap.isSystemServer = target->isProtectedServer;
    outSnap.exitCode       = target->exitCode;
    return true;
}

/// @brief Enqueue a `tgkill` thread-directed signal and wake `target` when blocked.
/// @param target Target thread control block.
/// @param sigIdx Target signal table index.
/// @param sig Signal number.
/// @param senderPid Sender process identifier encoded in `arg2`.
void enqueueTgkillSignal(
    victorios::sched::ThreadControlBlock* target, uint32_t sigIdx, int32_t sig, int32_t senderPid) noexcept
{
    KernelState& st    = kernelState();
    const uint64_t bit = victorios::sys::signalBit(sig);
    victorios::sys::PendingSigInfo info { };
    info.sig       = sig;
    info.code      = -6;
    info.pid       = senderPid;
    info.targetTid = target->tid;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        (void)st.signalTables[sigIdx].enqueueThreadSignal(info);
    }
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    target->sigPending |= bit;
    if (target->state != victorios::sched::ThreadState::Blocked) {
        return;
    }
    if (target->waitingSigWait && ((target->sigWaitSet & bit) != 0ULL)) {
        target->sleepDeadlineTick = 0ULL;
        (void)st.scheduler.wakeThread(target->tid);
    } else if (((target->sigMask & bit) == 0ULL)
        // else: intentionally unhandled
        && (target->inSigSuspend || (target->futexKey != 0ULL) || target->waitingIrq)) {
        target->wakeInterrupted   = true;
        target->futexKey          = 0ULL;
        target->waitingIrq        = false;
        target->sleepDeadlineTick = 0ULL;
        (void)st.scheduler.wakeThread(target->tid);
    }
}

/// @brief Deliver a non-`SIGKILL` signal from `KillTid` to the target thread or process.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param snap Validated target snapshot.
/// @param sig Valid signal number in `[1, 64]`.
void deliverKillTidSignal(const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    const KillTargetSnapshot& snap, int32_t sig) noexcept
{
    if (snap.sigIdx >= kMaxSignalTables) {
        return;
    }
    KernelState& st         = kernelState();
    const bool procDirected = (frame->arg2 & (1ULL << 33U)) != 0ULL;
    if ((frame->arg2 & (1ULL << 32U)) != 0ULL) {
        enqueueTgkillSignal(snap.thread, snap.sigIdx, sig, static_cast<int32_t>(static_cast<uint32_t>(frame->arg2)));
        return;
    }
    victorios::sys::PendingSigInfo info { };
    info.sig  = sig;
    info.code = 0;
    info.pid  = static_cast<int32_t>(cur->tgid);
    if (!procDirected && snap.isSpawned && (snap.tid == frame->arg0)) {
        info.targetTid = snap.tid;
        {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            (void)st.signalTables[snap.sigIdx].enqueueThreadSignal(info);
        }
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            snap.thread->sigPending |= victorios::sys::signalBit(sig);
        }
    } else {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        (void)st.signalTables[snap.sigIdx].enqueueSignal(info);
    }
    wakeThreadsForSignal(snap.sigIdx, sig);
}

/// @brief Handle privileged POSIX-server zero-signal queries (`arg2 == 2` or `3`) for `KillTid`.
/// @param isPosixCaller True when caller is `posix.elf`.
/// @param mode Query mode from `frame->arg2`.
/// @param snap Target thread snapshot.
/// @return Signed query result or `kErrPerm`.
int64_t evaluatePosixKillQuery(bool isPosixCaller, uint64_t mode, const KillTargetSnapshot& snap) noexcept
{
    if (mode == 3ULL) {
        const bool allowed = isPosixCaller && !snap.isSystemServer && !snap.isSpawned && (snap.parentTid != 0ULL);
        return allowed ? static_cast<int64_t>(snap.parentTid) : victorios::abi::kErrPerm;
    }
    if (!isPosixCaller) {
        return victorios::abi::kErrPerm;
    }
    return snap.exited ? (snap.exitCode + 1LL) : 0LL;
}

/// @brief Validate caller permissions and handle zero-signal query modes for `KillTid`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param snap Target thread snapshot.
/// @param outResult Output return value when query or rejection completed.
/// @return True when `KillTid` returns `outResult` immediately.
bool evaluateKillTidQueryOrPerms(const victorios::sched::ThreadControlBlock* cur,
    const victorios::abi::SyscallFrame* frame, const KillTargetSnapshot& snap, int64_t& outResult) noexcept
{
    const bool zeroQuery     = ((frame->arg2 & (1ULL << 33U)) == 0ULL) && (frame->arg1 == 0ULL);
    const bool isPosixCaller = isPosixServerThread(cur);
    if (zeroQuery && (frame->arg2 == 3ULL)) {
        outResult = evaluatePosixKillQuery(isPosixCaller, 3ULL, snap);
        return true;
    }
    if (zeroQuery && (frame->arg2 == 2ULL) && !isPosixCaller) {
        outResult = victorios::abi::kErrPerm;
        return true;
    }
    if ((snap.thread != cur)
        && !victorios::sys::canCallerTargetTid(
            isPosixCaller, cur->tgid, snap.thread->tgid, snap.thread->isUser, snap.isSystemServer)) {
        outResult = victorios::abi::kErrPerm;
        return true;
    }
    if (zeroQuery && (frame->arg2 == 2ULL)) {
        outResult = evaluatePosixKillQuery(isPosixCaller, 2ULL, snap);
        return true;
    }
    return false;
}

/// @brief Handle `SyscallNumber::KillTid`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero or queried status on success, or negative kernel errno.
int64_t handleKillTid(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    const bool procDirected = (frame->arg2 & (1ULL << 33U)) != 0ULL;
    KillTargetSnapshot snap { };
    if (!snapshotKillTarget(cur, frame, procDirected, snap)) {
        return victorios::abi::kErrSrch;
    }
    int64_t queryResult = 0LL;
    if (evaluateKillTidQueryOrPerms(cur, frame, snap, queryResult)) {
        return queryResult;
    }
    if (snap.exited) {
        return victorios::abi::kErrSrch;
    }
    int32_t sig = 0;
    if (!victorios::sys::validateSignalNumber64(frame->arg1, true, sig)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (sig == 0) {
        return 0LL;
    }
    if (sig == victorios::sys::kSigNumKill) {
        terminateThreadGroup(snap.thread, 128LL + static_cast<int64_t>(sig));
        if (snap.thread == cur) {
            asm volatile("cli" : : : "memory");
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
                next = kernelState().scheduler.scheduleNextForCpu(currentCpuId());
            }
            switchToThread(cur, next);
            haltForever();
        }
        return 0LL;
    }
    deliverKillTidSignal(cur, frame, snap, sig);
    return 0LL;
}

/// @brief Query the ignored-signal bitmask of `targetTid` for `SigAction(0, targetTid, outMask)`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t queryIgnoredSignalMask(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st       = kernelState();
    uint32_t targetSigIdx = static_cast<uint32_t>(kMaxSignalTables);
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock* target
            = (frame->arg1 == 0ULL) ? cur : st.scheduler.findThread(frame->arg1);
        if ((target != nullptr) && target->isUser && (target->signalTableIdx < kMaxSignalTables)) {
            targetSigIdx = target->signalTableIdx;
        }
    }
    if (targetSigIdx >= kMaxSignalTables) {
        return victorios::abi::kErrSrch;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(uint64_t))) {
        return victorios::abi::kErrFault;
    }
    uint64_t ignored = 0ULL;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        ignored = st.signalTables[targetSigIdx].ignoredMask();
    }
    return copyToUserObj(frame->arg2, ignored) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Copy the existing signal action for `sig` to `dstAddr` when non-zero.
/// @param cur Active caller thread.
/// @param sig Valid signal number.
/// @param dstAddr Optional Ring-3 output pointer.
/// @return Zero on success, or `kErrFault`.
int64_t copyOutOldSigAction(const victorios::sched::ThreadControlBlock* cur, int32_t sig, uint64_t dstAddr) noexcept
{
    if (dstAddr == 0ULL) {
        return 0LL;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, dstAddr, sizeof(victorios::sys::KernelSigAction))) {
        return victorios::abi::kErrFault;
    }
    victorios::sys::KernelSigAction oldAct { };
    {
        victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
        oldAct = kernelState().signalTables[cur->signalTableIdx].getAction(sig);
    }
    return copyToUserObj(dstAddr, oldAct) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Install a new signal action from Ring-3 address `srcAddr` when non-zero.
/// @param cur Active caller thread.
/// @param sig Valid signal number.
/// @param srcAddr Optional Ring-3 source pointer.
/// @return Zero on success, or negative kernel errno.
int64_t applyNewSigAction(const victorios::sched::ThreadControlBlock* cur, int32_t sig, uint64_t srcAddr) noexcept
{
    if (srcAddr == 0ULL) {
        return 0LL;
    }
    victorios::sys::KernelSigAction newAct { };
    if (!checkUserMapped(cur->pml4Physical, srcAddr, sizeof(victorios::sys::KernelSigAction), false)
        || !copyFromUserObj(newAct, srcAddr)) {
        return victorios::abi::kErrFault;
    }
    victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
    return kernelState().signalTables[cur->signalTableIdx].setAction(sig, newAct) ? 0LL
                                                                                  : victorios::abi::kErrInvalidArg;
}

/// @brief Handle `SyscallNumber::SigAction`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleSigAction(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrInvalidArg;
    }
    int32_t sig = 0;
    if (!victorios::sys::validateSignalNumber64(frame->arg0, true, sig)) {
        return victorios::abi::kErrInvalidArg;
    }
    if ((sig == 0) && (frame->arg2 != 0ULL)) {
        return queryIgnoredSignalMask(cur, frame);
    }
    if (sig < 1) {
        return victorios::abi::kErrInvalidArg;
    }
    const int64_t oldErr = copyOutOldSigAction(cur, sig, frame->arg2);
    if (oldErr != 0LL) {
        return oldErr;
    }
    return applyNewSigAction(cur, sig, frame->arg1);
}

/// @brief Handle `SyscallNumber::SigProcMask`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleSigProcMask(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    if (frame->arg2 != 0ULL) {
        if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(uint64_t))
            || !copyToUserObj(frame->arg2, cur->sigMask)) {
            return victorios::abi::kErrFault;
        }
    }
    if (frame->arg1 != 0ULL) {
        uint64_t operand = 0ULL;
        if (!checkUserMapped(cur->pml4Physical, frame->arg1, sizeof(uint64_t), false)
            || !copyFromUserObj(operand, frame->arg1)) {
            return victorios::abi::kErrFault;
        }
        bool ok                 = false;
        const uint64_t nextMask = victorios::sys::ProcessSignalTable::applyMask(
            static_cast<int32_t>(frame->arg0), operand, cur->sigMask, ok);
        if (!ok) {
            return victorios::abi::kErrInvalidArg;
        }
        cur->sigMask = nextMask;
    }
    return 0LL;
}

/// @brief Stop `cur` with `SIGSEGV` when `SigReturn` detects a corrupted user frame.
/// @param cur Active user thread.
[[noreturn]] void abortCorruptSigReturn(victorios::sched::ThreadControlBlock* cur) noexcept
{
    terminateThreadGroup(cur, 128LL + static_cast<int64_t>(victorios::sys::kSigNumSegv));
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
        next = kernelState().scheduler.scheduleNextForCpu(currentCpuId());
    }
    switchToThread(cur, next);
    haltForever();
}

/// @brief Handle `SyscallNumber::SigReturn`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Never returns on valid frame; returns `kErrFault` on invalid caller.
int64_t handleSigReturn(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint64_t ufAddr = 0ULL;
    if ((cur == nullptr) || !cur->isUser || !victorios::sys::computeSigReturnFrameAddr(frame->arg0, ufAddr)) {
        return victorios::abi::kErrFault;
    }
    victorios::sys::UserSignalFrame uf { };
    if (!checkUserMapped(cur->pml4Physical, ufAddr, sizeof(victorios::sys::UserSignalFrame), false)
        || !copyFromUserObj(uf, ufAddr) || !victorios::abi::isCanonicalUserAddress(uf.rip)
        || (uf.rsp >= victorios::mm::kUserCanonicalLimit)) {
        abortCorruptSigReturn(cur);
    }
    victorios::sys::restoreSigReturnThreadState(*cur, uf.savedSigMask);
    victorios::arch::x86_64::InterruptFrame iretFrame { };
    victorios::sys::buildSanitizedSigReturnFrame(uf, iretFrame);
    deliverPendingSignalFromInterrupt(cur, &iretFrame);
    sigReturnIretq(ptrToAddr(&iretFrame));
}

/// @brief Handle `SyscallNumber::SigAltStack`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleSigAltStack(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    if (frame->arg1 != 0ULL) {
        const victorios::sys::UserAltStack oss { cur->altStackBase, static_cast<int32_t>(cur->altStackFlags), 0U,
            cur->altStackSize };
        if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg1, sizeof(victorios::sys::UserAltStack))
            || !copyToUserObj(frame->arg1, oss)) {
            return victorios::abi::kErrFault;
        }
    }
    if (frame->arg0 == 0ULL) {
        return 0LL;
    }
    victorios::sys::UserAltStack ss { };
    if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(victorios::sys::UserAltStack), false)
        || !copyFromUserObj(ss, frame->arg0)) {
        return victorios::abi::kErrFault;
    }
    return victorios::sys::applyUserAltStack(*cur, ss);
}

/// @brief Handle `SyscallNumber::SigSuspend`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return `kErrIntr` once an unmasked signal arrives, or negative kernel errno.
int64_t handleSigSuspend(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrInvalidArg;
    }
    uint64_t newMask = 0ULL;
    if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(uint64_t), false)
        || !copyFromUserObj(newMask, frame->arg0)) {
        return victorios::abi::kErrFault;
    }
    cur->sigSuspendSavedMask = cur->sigMask;
    cur->inSigSuspend        = true;
    cur->sigMask             = victorios::sys::sanitizeSignalMask(newMask);
    for (;;) {
        bool hasPending = false;
        {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            const uint64_t pending
                = (cur->sigPending | st.signalTables[cur->signalTableIdx].processPendingMask()) & ~cur->sigMask;
            if (pending != 0ULL) {
                hasPending = true;
            } else {
                cur->wakeInterrupted = false;
                (void)st.scheduler.blockThread(cur);
            }
        }
        if (hasPending) {
            return victorios::abi::kErrIntr;
        }
        switchAfterIpcBlock(cur);
    }
}

/// @brief Handle `SyscallNumber::SigPending`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleSigPending(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, sizeof(uint64_t))) {
        return victorios::abi::kErrFault;
    }
    uint64_t pending = 0ULL;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        pending = (cur->sigPending | st.signalTables[cur->signalTableIdx].processPendingMask()) & cur->sigMask;
    }
    return copyToUserObj(frame->arg0, pending) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Copy a `PendingSigInfo` into a 128-byte Ring-3 `siginfo_t` buffer.
/// @param dstAddr Ring-3 destination pointer.
/// @param info Pending signal metadata to serialise.
/// @return True when copied cleanly.
bool writeSigTimedWaitInfo(uint64_t dstAddr, const victorios::sys::PendingSigInfo& info) noexcept
{
    if (dstAddr == 0ULL) {
        return true;
    }
    uint8_t si[128] { };
    const int32_t header[3] { info.sig, 0, info.code };
    __builtin_memcpy(si, header, sizeof(header));
    __builtin_memcpy(si + 16U, &info.pid, sizeof(info.pid));
    __builtin_memcpy(si + 24U, &info.valueOrAddr, sizeof(info.valueOrAddr));
    return copyToUser(dstAddr, si, sizeof(si));
}

/// @brief Atomically pop a signal in `waitSet` or block `cur` until `timeoutTicks`.
/// @param cur Active caller thread.
/// @param waitSet Signal bitmask awaited.
/// @param timeoutTicks Relative timeout in ticks (`0` non-blocking, `UINT64_MAX` infinite).
/// @param outInfo Output popped signal metadata.
/// @return `1` if popped, `0` if blocked, `-1` on immediate timeout.
int32_t tryPopOrBlockSigWait(victorios::sched::ThreadControlBlock* cur, uint64_t waitSet, uint64_t timeoutTicks,
    victorios::sys::PendingSigInfo& outInfo) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    if (st.signalTables[cur->signalTableIdx].popDeliverable(cur->sigPending, waitSet, outInfo, cur->tid)) {
        return 1;
    }
    if (timeoutTicks == 0ULL) {
        return -1;
    }
    cur->waitingSigWait    = true;
    cur->sigWaitSet        = waitSet;
    cur->sleepDeadlineTick = (timeoutTicks == UINT64_MAX) ? 0ULL : (st.timerTicks + timeoutTicks);
    cur->wakeTimedOut      = false;
    (void)st.scheduler.blockThread(cur);
    return 0;
}

/// @brief Validate `SigTimedWait` arguments and read the awaited signal mask.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outWaitSet Output sanitised wait mask.
/// @return Zero on success, or negative kernel errno.
int64_t prepareSigTimedWaitArgs(const victorios::sched::ThreadControlBlock* cur,
    const victorios::abi::SyscallFrame* frame, uint64_t& outWaitSet) noexcept
{
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrInvalidArg;
    }
    uint64_t rawWaitSet = 0ULL;
    if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(uint64_t), false)
        || !copyFromUserObj(rawWaitSet, frame->arg0)) {
        return victorios::abi::kErrFault;
    }
    if ((frame->arg1 != 0ULL) && !ensureUserPagesWritable(cur->pml4Physical, frame->arg1, 128U)) {
        return victorios::abi::kErrFault;
    }
    outWaitSet = victorios::sys::sanitizeSignalMask(rawWaitSet);
    return 0LL;
}

/// @brief Handle `SyscallNumber::SigTimedWait`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Delivered signal number on success, or negative kernel errno.
int64_t handleSigTimedWait(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint64_t waitSet      = 0ULL;
    const int64_t prepErr = prepareSigTimedWaitArgs(cur, frame, waitSet);
    if (prepErr != 0LL) {
        return prepErr;
    }
    victorios::sys::PendingSigInfo info { };
    for (;;) {
        const int32_t step = tryPopOrBlockSigWait(cur, waitSet, frame->arg2, info);
        if (step > 0) {
            return writeSigTimedWaitInfo(frame->arg1, info) ? static_cast<int64_t>(info.sig)
                                                            : victorios::abi::kErrFault;
        }
        if (step < 0) {
            return victorios::abi::kErrAgain;
        }
        switchAfterIpcBlock(cur);
        cur->waitingSigWait    = false;
        cur->sigWaitSet        = 0ULL;
        cur->sleepDeadlineTick = 0ULL;
        if (cur->wakeTimedOut) {
            cur->wakeTimedOut = false;
            return victorios::abi::kErrAgain;
        }
    }
}

/// @brief Enqueue a `SigQueue` signal onto either the target thread or process signal table.
/// @param snap Validated target thread snapshot.
/// @param info Signal metadata to enqueue.
/// @param threadDirected True when `frame->arg0 != 0`.
/// @return Zero on success, or `kErrAgain` when the queue is full.
int64_t enqueueQueuedSignal(
    const KillTargetSnapshot& snap, victorios::sys::PendingSigInfo& info, bool threadDirected) noexcept
{
    KernelState& st = kernelState();
    bool queued     = false;
    if (threadDirected) {
        info.targetTid = snap.tid;
        {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            queued = st.signalTables[snap.sigIdx].enqueueThreadSignal(info);
        }
        if (queued) {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            snap.thread->sigPending |= victorios::sys::signalBit(info.sig);
        }
    } else {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        queued = st.signalTables[snap.sigIdx].enqueueSignal(info);
    }
    if (queued) {
        wakeThreadsForSignal(snap.sigIdx, info.sig);
    }
    return queued ? 0LL : victorios::abi::kErrAgain;
}

/// @brief Handle `SyscallNumber::SigQueue`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleSigQueue(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    KillTargetSnapshot snap { };
    if (!snapshotKillTarget(cur, frame, false, snap) || snap.exited) {
        return victorios::abi::kErrSrch;
    }
    const bool permitted = (snap.thread == cur)
        || victorios::sys::canCallerTargetTid(
            isPosixServerThread(cur), cur->tgid, snap.thread->tgid, true, snap.isSystemServer);
    if (!permitted) {
        return victorios::abi::kErrPerm;
    }
    int32_t sig = 0;
    if (!victorios::sys::validateSignalNumber64(frame->arg1, true, sig)) {
        return victorios::abi::kErrInvalidArg;
    }
    if ((sig == 0) || (snap.sigIdx >= kMaxSignalTables)) {
        return 0LL;
    }
    victorios::sys::PendingSigInfo info
        = victorios::sys::buildSigQueuePendingInfo(frame->arg2, frame->arg3, cur->tgid, sig);
    return enqueueQueuedSignal(snap, info, frame->arg0 != 0ULL);
}

/// @brief Compute the base tick counter for interval timer `which`.
/// @param signalTableIdx Target process signal table index.
/// @param which Interval timer selector (`ITIMER_REAL`, `ITIMER_VIRTUAL`, `ITIMER_PROF`).
/// @param fallbackReal Value returned for `ITIMER_REAL`.
/// @return Current tick counter for `which`.
uint64_t computeItimerBaseTicks(uint32_t signalTableIdx, size_t which, uint64_t fallbackReal) noexcept
{
    uint64_t cpuUser  = 0ULL;
    uint64_t cpuTotal = 0ULL;
    sumCpuTicksForSignalTable(signalTableIdx, cpuUser, cpuTotal);
    if (which == victorios::sys::kItimerVirtual) {
        return cpuUser;
    }
    if (which == victorios::sys::kItimerProf) {
        return cpuTotal;
    }
    return fallbackReal;
}

/// @brief Handle `SyscallNumber::SetItimer`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleSetItimer(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrInvalidArg;
    }
    const victorios::sys::DecodedItimerArgs decoded = victorios::sys::decodeSetItimerArg0(frame->arg0);
    const uint64_t cpuBase                          = computeItimerBaseTicks(cur->signalTableIdx, decoded.which, 0ULL);
    if (frame->arg2 != 0ULL) {
        const size_t oldWhich = static_cast<size_t>(frame->arg3 & 0xFFULL);
        if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, 2U * sizeof(uint64_t))) {
            return victorios::abi::kErrFault;
        }
        uint64_t out[2] { };
        const uint64_t oldBase = computeItimerBaseTicks(cur->signalTableIdx, oldWhich, st.timerTicks);
        {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            st.signalTables[cur->signalTableIdx].getItimer(oldWhich, st.timerTicks, oldBase, out[0], out[1]);
        }
        if (!copyToUser(frame->arg2, out, sizeof(out))) {
            return victorios::abi::kErrFault;
        }
    }
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        st.signalTables[cur->signalTableIdx].setItimer(victorios::sys::ProcessSignalTable::ItimerSpec {
            .which         = decoded.which,
            .nowTick       = st.timerTicks,
            .cpuTicks      = cpuBase,
            .valueTicks    = decoded.valueTicks,
            .intervalTicks = frame->arg1,
            .sig           = decoded.sig,
        });
    }
    return 0LL;
}

/// @brief Handle `SyscallNumber::GetItimer`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleGetItimer(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, 2U * sizeof(uint64_t))) {
        return victorios::abi::kErrFault;
    }
    const size_t which     = static_cast<size_t>(frame->arg1 & 0xFFULL);
    const uint64_t cpuBase = computeItimerBaseTicks(cur->signalTableIdx, which, st.timerTicks);
    uint64_t out[2] { };
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        st.signalTables[cur->signalTableIdx].getItimer(which, st.timerTicks, cpuBase, out[0], out[1]);
    }
    return copyToUser(frame->arg0, out, sizeof(out)) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Dispatch secondary signal wait, queue, and interval-timer syscalls.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled.
bool dispatchSignalAuxSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::SigPending:
        outRet = handleSigPending(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SigTimedWait:
        outRet = handleSigTimedWait(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SigQueue:
        outRet = handleSigQueue(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SetItimer:
        outRet = handleSetItimer(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::GetItimer:
        outRet = handleGetItimer(cur, frame);
        return true;
    default:
        return false;
    }
}

} // namespace

/// @brief Dispatch POSIX signal and interval-timer syscalls.
bool dispatchSignalSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::KillTid:
        outRet = handleKillTid(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SigAction:
        outRet = handleSigAction(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SigProcMask:
        outRet = handleSigProcMask(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SigReturn:
        outRet = handleSigReturn(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SigAltStack:
        outRet = handleSigAltStack(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SigSuspend:
        outRet = handleSigSuspend(cur, frame);
        return true;
    default:
        return dispatchSignalAuxSyscall(cur, frame, outRet);
    }
}

} // namespace victorios::kernel
