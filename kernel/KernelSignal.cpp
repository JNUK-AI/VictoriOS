#include "KernelDeclarations.hpp"

namespace victorios::kernel {

;

/// @brief Snapshot target thread identity and credentials for signal delivery.
/// @satisfies VICTORIOS-ABI-001-05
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

/// @brief Enqueue one signal directly onto a target thread or process group.
/// @satisfies VICTORIOS-ABI-001-05
void enqueueTgkillSignal(victorios::sched::ThreadControlBlock* target, uint64_t expectedTid, uint32_t sigIdx,
    int32_t sig, int32_t senderPid) noexcept
{
    KernelState& st    = kernelState();
    const uint64_t bit = victorios::sys::signalBit(sig);
    victorios::sys::PendingSigInfo info {};
    info.sig       = sig;
    info.code      = -6;
    info.pid       = senderPid;
    info.targetTid = expectedTid;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        (void)st.signalTables[sigIdx].enqueueThreadSignal(info);
    }
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    if ((target->tid != expectedTid) || (target->state == victorios::sched::ThreadState::Exited)) {
        return;
    }
    __atomic_fetch_or(&target->sigPending, bit, __ATOMIC_RELEASE);
    if (target->state != victorios::sched::ThreadState::Blocked) {
        return;
    }
    const bool canInterrupt = ((target->sigMask & bit) == 0ULL)
        && (target->inSigSuspend || (target->futexKey != 0ULL) || target->waitingIrq);
    if (target->waitingSigWait && ((target->sigWaitSet & bit) != 0ULL)) {
        target->sleepDeadlineTick = 0ULL;
        (void)st.scheduler.wakeThread(target->tid);
    } else if (canInterrupt) {
        target->wakeInterrupted   = true;
        target->futexKey          = 0ULL;
        target->waitingIrq        = false;
        target->sleepDeadlineTick = 0ULL;
        (void)st.scheduler.wakeThread(target->tid);
    } else {
        // Blocked in non-interruptible state.
    }
}

/// @brief Deliver a non-`SIGKILL` signal from `KillTid` to the target thread or process.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param snap Validated target snapshot.
/// @param sig Valid signal number in `[1, 64]`.
/// @satisfies VICTORIOS-ABI-001-05
void deliverKillTidSignal(const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    const KillTargetSnapshot& snap, int32_t sig) noexcept
{
    if (snap.sigIdx >= kMaxSignalTables) {
        return;
    }
    KernelState& st         = kernelState();
    const bool procDirected = (frame->arg2 & (1ULL << 33U)) != 0ULL;
    if ((frame->arg2 & (1ULL << 32U)) != 0ULL) {
        enqueueTgkillSignal(
            snap.thread, snap.tid, snap.sigIdx, sig, static_cast<int32_t>(static_cast<uint32_t>(frame->arg2)));
        return;
    }
    victorios::sys::PendingSigInfo info {};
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
            if ((snap.thread->tid == snap.tid) && (snap.thread->state != victorios::sched::ThreadState::Exited)) {
                __atomic_fetch_or(&snap.thread->sigPending, victorios::sys::signalBit(sig), __ATOMIC_RELEASE);
            }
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
/// @satisfies VICTORIOS-ABI-001-05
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
/// @satisfies VICTORIOS-ABI-001-05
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
/// @satisfies VICTORIOS-ABI-001-05
int64_t handleKillTid(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    const bool procDirected = (frame->arg2 & (1ULL << 33U)) != 0ULL;
    KillTargetSnapshot snap {};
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
/// @satisfies VICTORIOS-ABI-001-05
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
/// @satisfies VICTORIOS-ABI-001-05
int64_t copyOutOldSigAction(const victorios::sched::ThreadControlBlock* cur, int32_t sig, uint64_t dstAddr) noexcept
{
    if (dstAddr == 0ULL) {
        return 0LL;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, dstAddr, sizeof(victorios::sys::KernelSigAction))) {
        return victorios::abi::kErrFault;
    }
    victorios::sys::KernelSigAction oldAct {};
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
/// @satisfies VICTORIOS-ABI-001-05
int64_t applyNewSigAction(const victorios::sched::ThreadControlBlock* cur, int32_t sig, uint64_t srcAddr) noexcept
{
    if (srcAddr == 0ULL) {
        return 0LL;
    }
    victorios::sys::KernelSigAction newAct {};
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
/// @satisfies VICTORIOS-ABI-001-05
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
/// @satisfies VICTORIOS-ABI-001-12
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
/// @satisfies VICTORIOS-ABI-001-12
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
/// @satisfies VICTORIOS-ABI-001-12
int64_t handleSigReturn(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint64_t ufAddr = 0ULL;
    if ((cur == nullptr) || !cur->isUser || !victorios::sys::computeSigReturnFrameAddr(frame->arg0, ufAddr)) {
        return victorios::abi::kErrFault;
    }
    victorios::sys::UserSignalFrame uf {};
    if (!checkUserMapped(cur->pml4Physical, ufAddr, sizeof(victorios::sys::UserSignalFrame), false)
        || !copyFromUserObj(uf, ufAddr) || !victorios::abi::isCanonicalUserAddress(uf.rip)
        || (uf.rsp >= victorios::mm::kUserCanonicalLimit)) {
        abortCorruptSigReturn(cur);
    }
    victorios::sys::restoreSigReturnThreadState(*cur, uf.savedSigMask);
    victorios::arch::x86_64::InterruptFrame iretFrame {};
    victorios::sys::buildSanitizedSigReturnFrame(uf, iretFrame);
    deliverPendingSignalFromInterrupt(cur, &iretFrame);
    sigReturnIretq(ptrToAddr(&iretFrame));
}

/// @brief Handle `SyscallNumber::SigAltStack`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-ABI-001-12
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
    victorios::sys::UserAltStack ss {};
    if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(victorios::sys::UserAltStack), false)
        || !copyFromUserObj(ss, frame->arg0)) {
        return victorios::abi::kErrFault;
    }
    return victorios::sys::applyUserAltStack(*cur, ss);
}

/// @brief Dispatch POSIX signal and interval-timer syscalls.
/// @satisfies VICTORIOS-ABI-001-12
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
