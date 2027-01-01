#include "KernelDeclarations.hpp"

/// @brief Kernel capability revocation and physical-address futex wait/wake.
namespace victorios::kernel {

/// @brief Handle `SyscallNumber::CapRevoke`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-07
int64_t handleCapRevoke(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    victorios::ipc::CapRevokeOutcome outcome {};
    {
        victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
        outcome = victorios::ipc::revokeCapabilitySlot(
            cur != nullptr ? victorios::ipc::asCNode(cur->rootCNode) : nullptr, frame->arg0);
    }
    if (outcome.status != 0LL) {
        return outcome.status;
    }
    if (outcome.destroySharedRegion && (st.activePageBackend != nullptr)) {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        (void)st.sharedRegions.reapZeroRefRegions(*st.activePageBackend);
    }
    return 0LL;
}

/// @brief Compute remaining monotonic ticks until `absRealNs` against `CLOCK_REALTIME`.
/// @param absRealNs Target absolute `CLOCK_REALTIME` timestamp in nanoseconds.
/// @return Positive relative tick count.
/// @satisfies VICTORIOS-IPC-001-07
uint64_t computeAbsRealRemainingTicks(uint64_t absRealNs) noexcept
{
    int64_t rtSec  = 0LL;
    int64_t rtNsec = 0LL;
    readKernelRealtime(rtSec, rtNsec);
    return victorios::ipc::computeAbsRealRemainingTicks(absRealNs, rtSec, rtNsec);
}

/// @brief Resolve a user futex virtual address to its physical word address and break `CoW` when needed.
/// @param cur Active user thread.
/// @param userAddr Canonical 4-byte-aligned user address.
/// @param outPhys Output physical address.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-07
int64_t translateFutexPhys(
    const victorios::sched::ThreadControlBlock* cur, uint64_t userAddr, uint64_t& outPhys) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (((userAddr & 3ULL) != 0ULL) || !victorios::abi::isValidUserBuffer(userAddr, sizeof(uint32_t))) {
        return victorios::abi::kErrFault;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    constexpr uint64_t kUserPresent = victorios::mm::kFlagPresent | victorios::mm::kFlagUser;
    uint64_t flags                  = 0ULL;
    bool needCow                    = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        if (!mapper.translate(cur->pml4Physical, userAddr, outPhys, flags)
            || ((flags & kUserPresent) != kUserPresent)) {
            return victorios::abi::kErrFault;
        }
        needCow = (flags & victorios::mm::kFlagCow) != 0ULL;
    }
    if (needCow) {
        if (!ensureUserPagesWritable(cur->pml4Physical, userAddr, sizeof(uint32_t))) {
            return victorios::abi::kErrFault;
        }
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        return (mapper.translate(cur->pml4Physical, userAddr, outPhys, flags)
                   && ((flags & kUserPresent) == kUserPresent))
            ? 0LL
            : victorios::abi::kErrFault;
    }
    return 0LL;
}

/// @brief Atomically check the futex word and block `cur` when it equals `expectedVal`.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @param phys Physical futex key.
/// @param relTicks Relative tick timeout (`UINT64_MAX` for infinite).
/// @return `1` when blocked, or a negative errno (`kErrFault`, `kErrAgain`, `kErrTimedOut`).
/// @satisfies VICTORIOS-IPC-001-07
int64_t tryBlockOnFutex(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    uint64_t phys, uint64_t relTicks) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    uint32_t currentVal = 0U;
    if (!loadUserU32(frame->arg0, currentVal)) {
        return victorios::abi::kErrFault;
    }
    if (currentVal != static_cast<uint32_t>(frame->arg1)) {
        cur->sleepDeadlineTick = 0ULL;
        cur->absRealDeadlineNs = 0ULL;
        return victorios::abi::kErrAgain;
    }
    if (frame->arg2 == 0ULL) {
        return victorios::abi::kErrTimedOut;
    }
    if ((frame->arg3 & 1ULL) != 0ULL) {
        cur->absRealDeadlineNs = frame->arg2;
    }
    cur->futexKey        = phys;
    cur->futexEnqueueSeq = ++st.futexSeqCounter;
    cur->sleepDeadlineTick
        = (relTicks == UINT64_MAX) ? 0ULL : victorios::ipc::saturatingAddTicks(st.timerTicks, relTicks);
    cur->wakeTimedOut    = false;
    cur->wakeInterrupted = false;
    cur->wakeReeval      = false;
    (void)st.scheduler.blockThread(cur);
    return 1LL;
}

/// @brief Clear futex wait deadline fields on `cur` and return `code`.
/// @param cur Active user thread.
/// @param code Return code to propagate.
/// @return `code`.
/// @satisfies VICTORIOS-IPC-001-07
int64_t finishFutexWait(victorios::sched::ThreadControlBlock* cur, int64_t code) noexcept
{
    cur->sleepDeadlineTick = 0ULL;
    cur->absRealDeadlineNs = 0ULL;
    return code;
}

/// @brief Classify a woken futex thread's post-switch status; return `1` to continue waiting.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @param deadline Absolute monotonic tick deadline (`0` for infinite).
/// @param relTicks In/out remaining relative ticks for retry.
/// @param outRet Output return code when wait finishes.
/// @return True when wait must loop and re-block.
/// @satisfies VICTORIOS-IPC-001-07
bool evaluateFutexWakeReason(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    uint64_t deadline, uint64_t& relTicks, int64_t& outRet) noexcept
{
    KernelState& st = kernelState();
    cur->futexKey   = 0ULL;
    if (cur->wakeTimedOut) {
        cur->wakeTimedOut = false;
        outRet            = finishFutexWait(cur, victorios::abi::kErrTimedOut);
        return false;
    }
    if (cur->wakeReeval && ((frame->arg3 & 1ULL) != 0ULL)) {
        relTicks = computeAbsRealRemainingTicks(frame->arg2);
        return true;
    }
    if (!cur->wakeInterrupted) {
        outRet = finishFutexWait(cur, 0LL);
        return false;
    }
    cur->wakeInterrupted = false;
    if (hasInterruptingPending(cur)) {
        outRet = finishFutexWait(cur, victorios::abi::kErrIntr);
        return false;
    }
    if ((deadline != 0ULL) && (st.timerTicks >= deadline)) {
        outRet = finishFutexWait(cur, victorios::abi::kErrTimedOut);
        return false;
    }
    relTicks = (deadline != 0ULL) ? (deadline - st.timerTicks) : relTicks;
    return true;
}

/// @brief Handle `SyscallNumber::FutexWait`.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @return Zero on wake, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-07
int64_t handleFutexWait(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint64_t phys = 0ULL;
    victorios::types::ScopeExit clearFutexState([cur]() noexcept {
        if (cur != nullptr) {
            cur->futexKey          = 0ULL;
            cur->sleepDeadlineTick = 0ULL;
            cur->absRealDeadlineNs = 0ULL;
        }
    });
    KernelState& st   = kernelState();
    uint64_t relTicks = ((frame->arg3 & 1ULL) != 0ULL) ? computeAbsRealRemainingTicks(frame->arg2) : frame->arg2;
    const uint64_t deadline
        = (relTicks == UINT64_MAX) ? 0ULL : victorios::ipc::saturatingAddTicks(st.timerTicks, relTicks);
    for (;;) {
        const int64_t loopTransErr = translateFutexPhys(cur, frame->arg0, phys);
        if (loopTransErr != 0LL) {
            return loopTransErr;
        }
        const int64_t blk = tryBlockOnFutex(cur, frame, phys, relTicks);
        if (blk <= 0LL) {
            return blk;
        }
        switchAfterIpcBlock(cur);
        int64_t doneRet = 0LL;
        if (!evaluateFutexWakeReason(cur, frame, deadline, relTicks, doneRet)) {
            return doneRet;
        }
    }
}

/// @brief Find the highest-priority blocked waiter on `phys` (caller holds `ipcLock` and `schedLock`).
/// @param phys Physical futex key.
/// @return Best waiting thread pointer, or nullptr.
/// @satisfies VICTORIOS-IPC-001-07
victorios::sched::ThreadControlBlock* findBestFutexWaiterUnlocked(uint64_t phys) noexcept
{
    return victorios::ipc::selectBestFutexWaiter(kernelState().scheduler, phys);
}

/// @brief Handle `SyscallNumber::FutexWake`.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @return Number of woken threads, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-07
int64_t handleFutexWake(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint64_t phys          = 0ULL;
    const int64_t transErr = translateFutexPhys(cur, frame->arg0, phys);
    if (transErr != 0LL) {
        return transErr;
    }
    KernelState& st    = kernelState();
    uint64_t woken     = 0ULL;
    bool shouldPreempt = false;
    {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const size_t count    = st.scheduler.threadCount();
        const size_t maxWakes = (frame->arg1 < static_cast<uint64_t>(count)) ? static_cast<size_t>(frame->arg1) : count;
        for (size_t step = 0U; step < maxWakes; ++step) {
            victorios::sched::ThreadControlBlock* best = findBestFutexWaiterUnlocked(phys);
            if (best == nullptr) {
                break;
            }
            best->futexKey          = 0ULL;
            best->sleepDeadlineTick = 0ULL;
            (void)st.scheduler.wakeThreadDirect(best);
            if (best->schedPriority > cur->schedPriority) {
                shouldPreempt = true;
            }
            ++woken;
        }
    }
    if (woken > 0ULL) {
        kickIdleCpuForThread(nullptr);
    }
    if (shouldPreempt) {
        switchAfterIpcBlock(cur);
    }
    return static_cast<int64_t>(woken);
}

/// @brief Dispatch capability revocation and futex syscalls.
/// @satisfies VICTORIOS-IPC-001-07
bool dispatchCapAndFutexSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::CapMint: {
        if ((frame->arg2 >> 32U) != 0ULL) {
            outRet = victorios::abi::kErrInvalidArg;
            return true;
        }
        const uint32_t reqRights = static_cast<uint32_t>(frame->arg2);
        if ((cur != nullptr) && __atomic_load_n(&cur->pledgeLocked, __ATOMIC_ACQUIRE)
            && ((reqRights & ~__atomic_load_n(&cur->pledgeCapRightsCeiling, __ATOMIC_ACQUIRE)) != 0U)) {
            outRet = victorios::abi::kErrPerm;
            return true;
        }
        victorios::smp::ScopedLockGuard cnodeGuard(kernelState().cnodeLock);
        outRet = victorios::ipc::mintCapabilitySlot(cur != nullptr ? victorios::ipc::asCNode(cur->rootCNode) : nullptr,
            frame->arg0, frame->arg1, reqRights, frame->arg3);
        return true;
    }
    case victorios::abi::SyscallNumber::CapRevoke:
        outRet = handleCapRevoke(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::FutexWait:
        outRet = handleFutexWait(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::FutexWake:
        outRet = handleFutexWake(cur, frame);
        return true;
    default:
        return false;
    }
}

} // namespace
