#include "KernelDeclarations.hpp"

/// @brief Kernel interval timers, `sigsuspend`, `sigtimedwait`, and `sigqueue` handlers.
namespace victorios::kernel {

/// @brief Temporarily replace signal mask and sleep until a signal arrives.
/// @satisfies VICTORIOS-ABI-001-08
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
            if (!hasInterruptingPending(cur)) {
                cur->sigMask      = cur->sigSuspendSavedMask;
                cur->inSigSuspend = false;
            }
            return victorios::abi::kErrIntr;
        }
        switchAfterIpcBlock(cur);
    }
}

/// @brief Handle `SyscallNumber::SigPending`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-ABI-001-08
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
/// @satisfies VICTORIOS-ABI-001-08
bool writeSigTimedWaitInfo(uint64_t dstAddr, const victorios::sys::PendingSigInfo& info) noexcept
{
    if (dstAddr == 0ULL) {
        return true;
    }
    uint8_t si[128] {};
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
/// @satisfies VICTORIOS-ABI-001-08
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
/// @satisfies VICTORIOS-ABI-001-08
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
/// @satisfies VICTORIOS-ABI-001-08
int64_t handleSigTimedWait(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint64_t waitSet      = 0ULL;
    const int64_t prepErr = prepareSigTimedWaitArgs(cur, frame, waitSet);
    if (prepErr != 0LL) {
        return prepErr;
    }
    victorios::sys::PendingSigInfo info {};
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
/// @satisfies VICTORIOS-ABI-001-08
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
/// @satisfies VICTORIOS-ABI-001-08
int64_t handleSigQueue(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    KillTargetSnapshot snap {};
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
/// @satisfies VICTORIOS-ABI-001-08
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
/// @satisfies VICTORIOS-ABI-001-08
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
        uint64_t out[2] {};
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
/// @satisfies VICTORIOS-ABI-001-14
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
    uint64_t out[2] {};
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        st.signalTables[cur->signalTableIdx].getItimer(which, st.timerTicks, cpuBase, out[0], out[1]);
    }
    return copyToUser(frame->arg0, out, sizeof(out)) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Dispatch auxiliary signal syscalls (`sigpending`, `sigtimedwait`, `sigqueue`, timers).
/// @satisfies VICTORIOS-ABI-001-14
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

} // namespace victorios::kernel
