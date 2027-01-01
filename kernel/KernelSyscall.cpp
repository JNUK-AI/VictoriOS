#include "KernelDeclarations.hpp"

namespace victorios::kernel {

/// @brief Handle `SyscallNumber::WriteDebug` writing Ring-3 bytes to `COM1`.
/// @param frame Saved syscall register frame.
/// @return Byte count written on success, or `kErrFault`.
/// @satisfies VICTORIOS-ABI-001-04
int64_t handleWriteDebug(const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg0, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    char chunk[256] {};
    uint64_t written = 0ULL;
    while (written < frame->arg1) {
        const uint64_t rem = frame->arg1 - written;
        const size_t n     = rem < sizeof(chunk) ? static_cast<size_t>(rem) : sizeof(chunk);
        if (!copyFromUser(chunk, frame->arg0 + written, n)) {
            return victorios::abi::kErrFault;
        }
        {
            victorios::smp::ScopedLockGuard conGuard(kernelState().consoleLock);
            g_console.writeString(victorios::types::StringView(chunk, n));
        }
        written += static_cast<uint64_t>(n);
    }
    return static_cast<int64_t>(frame->arg1);
}

/// @brief Result of one `WaitTid` lock-step check.
/// @satisfies VICTORIOS-ABI-001-04
enum class WaitStepKind : uint8_t {
    Reaped,
    NoChildren,
    NonBlockingEmpty,
    Blocked,
    RetryOnCpu,
    Interrupted,
};

/// @brief Attempt to reap one exited child or block `cur` under `signalLock` + `ipcLock` + `schedLock`.
/// @param cur Parent thread calling `WaitTid`.
/// @param frame Saved syscall register frame.
/// @param outTid Output reaped child thread identifier.
/// @param outStatus Output reaped child exit status.
/// @return Step outcome classifying next action.
/// @satisfies VICTORIOS-ABI-001-04
WaitStepKind tryReapOrBlockChild(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    uint64_t& outTid, int64_t& outStatus) noexcept
{
    KernelState& st        = kernelState();
    const bool nonBlocking = (frame->arg2 & 1ULL) != 0ULL;
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    bool hasRunning                             = false;
    victorios::sched::ThreadControlBlock* child = st.scheduler.findChildStatus(cur->tid, frame->arg0, hasRunning);
    if ((child != nullptr) && (__atomic_load_n(&child->onCpu, __ATOMIC_ACQUIRE) != 0U)) {
        return WaitStepKind::RetryOnCpu;
    }
    if (child != nullptr) {
        child->reaped = true;
        outTid        = child->tid;
        outStatus     = child->exitCode;
        discardFpuOwnerIfMatching(child);
        (void)st.objectTable.unlinkThreadFromAllEndpoints(child);
        if (st.scheduler.removeExitedThread(outTid)) {
            releaseForkSlotByTidUnlocked(outTid);
        }
        return WaitStepKind::Reaped;
    }
    if (!hasRunning) {
        return WaitStepKind::NoChildren;
    }
    if (nonBlocking) {
        return WaitStepKind::NonBlockingEmpty;
    }
    const uint64_t pend = __atomic_load_n(&cur->sigPending, __ATOMIC_RELAXED)
        | (cur->signalTableIdx < kMaxSignalTables ? st.signalTables[cur->signalTableIdx].processPendingMaskAtomic()
                                                  : 0ULL);
    if ((pend & ~cur->sigMask) != 0ULL) {
        return WaitStepKind::Interrupted;
    }
    cur->waitingForChild = true;
    cur->waitTargetTid   = frame->arg0;
    cur->wakeInterrupted = false;
    (void)st.scheduler.blockThread(cur);
    return WaitStepKind::Blocked;
}

/// @brief Translate a non-reaped terminal `WaitStepKind` to its signed syscall return value.
/// @param step Terminal step kind (`NoChildren`, `NonBlockingEmpty`, or `Interrupted`).
/// @return Signed return value.
/// @satisfies VICTORIOS-ABI-001-04
int64_t mapWaitStepError(WaitStepKind step) noexcept
{
    if (step == WaitStepKind::NoChildren) {
        return victorios::abi::kErrChild;
    }
    return step == WaitStepKind::NonBlockingEmpty ? 0LL : victorios::abi::kErrIntr;
}

/// @brief Handle `SyscallNumber::WaitTid`.
/// @param cur Active parent thread.
/// @param frame Saved syscall register frame.
/// @return Reaped child thread identifier, zero for non-blocking empty, or negative kernel errno.
/// @satisfies VICTORIOS-ABI-001-04
int64_t handleWaitTid(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    if ((frame->arg1 != 0ULL) && !victorios::abi::isValidUserBuffer(frame->arg1, sizeof(int64_t))) {
        return victorios::abi::kErrFault;
    }
    reclaimPendingAddressSpaces();
    for (;;) {
        uint64_t reapedTid      = 0ULL;
        int64_t status          = 0LL;
        const WaitStepKind step = tryReapOrBlockChild(cur, frame, reapedTid, status);
        if ((step == WaitStepKind::Blocked) || (step == WaitStepKind::RetryOnCpu)) {
            switchAfterIpcBlock(cur, step == WaitStepKind::RetryOnCpu);
            continue;
        }
        if (step == WaitStepKind::Reaped) {
            reclaimPendingAddressSpaces();
            const bool copyOk = (frame->arg1 == 0ULL) || copyToUserObj(frame->arg1, status);
            return copyOk ? static_cast<int64_t>(reapedTid) : victorios::abi::kErrFault;
        }
        return mapWaitStepError(step);
    }
}

/// @brief Handle `SyscallNumber::GetTicks`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Monotonic kernel timer tick count, or `kErrFault`.
/// @satisfies VICTORIOS-ABI-001-04
int64_t handleGetTicks(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (frame->arg0 != 0ULL) {
        if ((cur == nullptr) || !cur->isUser
            || !ensureUserPagesWritable(cur->pml4Physical, frame->arg0, 2U * sizeof(uint64_t))) {
            return victorios::abi::kErrFault;
        }
        uint64_t outTicks[2] {};
        if (frame->arg1 != 0ULL) {
            uint64_t userSum  = 0ULL;
            uint64_t totalSum = 0ULL;
            sumCpuTicksForSignalTable(cur->signalTableIdx, userSum, totalSum);
            outTicks[0] = userSum;
            outTicks[1] = totalSum - userSum;
        } else {
            outTicks[0] = cur->userTicks;
            outTicks[1] = cur->sysTicks;
        }
        if (!copyToUser(frame->arg0, outTicks, sizeof(outTicks))) {
            return victorios::abi::kErrFault;
        }
    }
    return static_cast<int64_t>(kernelState().timerTicks);
}

/// @brief Execute `SyscallNumber::Yield` with `IF=1`, skipping queue churn only on single-CPU empty queues.
/// @param cur Active thread issuing `Yield`.
/// @satisfies VICTORIOS-ABI-001-04
static void handleHotYield(victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st = kernelState();
    if (__atomic_load_n(&st.onlineCpuCount, __ATOMIC_RELAXED) <= 1U) {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        if ((cur != nullptr) && !cur->isCpuIdle && (cur->state == victorios::sched::ThreadState::Running)
            && !st.scheduler.hasAnyQueuedReady()) {
            ++cur->ticksRun;
            return;
        }
    }
    switchAfterIpcBlock(cur, true);
}

/// @brief Dispatch high-frequency syscalls before falling through to subsystem switchers.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled.
/// @satisfies VICTORIOS-ABI-001-04
bool dispatchHotSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::GetTid:
        outRet = cur != nullptr ? static_cast<int64_t>(cur->tid) : victorios::abi::kErrInvalidArg;
        return true;
    case victorios::abi::SyscallNumber::GetTicks:
        outRet = (frame->arg0 == 0ULL) ? static_cast<int64_t>(kernelState().timerTicks) : handleGetTicks(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::Yield:
        handleHotYield(cur);
        outRet = 0LL;
        return true;
    default:
        return false;
    }
}

/// @brief Handle `SyscallNumber::SetFsBase`.
/// @param cur Active caller thread.
/// @param fsBase Requested lower-half `IA32_FS_BASE` value.
/// @return Zero on success, or `kErrInvalidArg`.
/// @satisfies VICTORIOS-ABI-001-04
int64_t handleSetFsBase(victorios::sched::ThreadControlBlock* cur, uint64_t fsBase) noexcept
{
    if ((cur == nullptr) || !cur->isUser || (fsBase >= victorios::mm::kUserCanonicalLimit)) {
        return victorios::abi::kErrInvalidArg;
    }
    cur->fsBase = fsBase;
    writeFsBaseIfNeeded(cur->fsBase);
    return 0LL;
}

/// @brief Dispatch core process lifecycle and basic thread syscalls.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @param outCheckSignals Output flag cleared on `ExecImage`.
/// @return True when handled.
/// @satisfies VICTORIOS-ABI-001-04
bool dispatchCoreProcessSyscall(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame,
    int64_t& outRet, bool& outCheckSignals) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::WriteDebug:
        outRet = handleWriteDebug(frame);
        return true;
    case victorios::abi::SyscallNumber::ProcSpawn:
        outRet = handleProcSpawn(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SetFsBase:
        outRet = handleSetFsBase(cur, frame->arg0);
        return true;
    case victorios::abi::SyscallNumber::ForkProcess:
        outRet = handleForkProcess(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::ExecImage:
        outRet          = handleExecImage(cur, frame);
        outCheckSignals = false;
        return true;
    case victorios::abi::SyscallNumber::WaitTid:
        outRet = handleWaitTid(cur, frame);
        return true;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case victorios::abi::SyscallNumber::ThreadExit:
        handleThreadExit(cur, static_cast<int64_t>(frame->arg0));
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case victorios::abi::SyscallNumber::Exit:
        handleProcessExit(cur, static_cast<int64_t>(frame->arg0));
    default:
        return false;
    }
}

/// @brief Switch away permanently when a syscall finishes on an exited thread.
/// @param cur Active thread pointer returning from syscall dispatch.
/// @satisfies VICTORIOS-ABI-001-13
static void exitIfThreadTerminated(victorios::sched::ThreadControlBlock* cur) noexcept
{
    if ((cur == nullptr) || (cur->state != victorios::sched::ThreadState::Exited)) {
        return;
    }
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
        next = kernelState().scheduler.scheduleNextForCpu(currentCpuId());
    }
    switchToThread(cur, next);
    haltForever();
}

/// @brief Return true when a syscall exit must run signal delivery, `sigsuspend` restore, or exit switch.
/// @param cur Active thread returning from syscall dispatch.
/// @return True when slow-path epilogue work is pending.
/// @satisfies VICTORIOS-ABI-001-13
static bool needsSyscallExitSlowPath(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    if (cur == nullptr) {
        return false;
    }
    if (cur->inSigSuspend || (cur->state == victorios::sched::ThreadState::Exited)) {
        return true;
    }
    if (!cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return false;
    }
    const uint64_t fastPend = __atomic_load_n(&cur->sigPending, __ATOMIC_RELAXED)
        | kernelState().signalTables[cur->signalTableIdx].processPendingMaskAtomic();
    return (fastPend & ~__atomic_load_n(&cur->sigMask, __ATOMIC_RELAXED)) != 0ULL;
}

/// @brief Dispatch non-faulting register-only syscalls while `IF=0` remains masked from `syscall`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled without enabling interrupts.
/// @satisfies VICTORIOS-ABI-001-13
static bool tryDispatchIrqDisabledFastSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    const auto scNum = static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber);
    if (checkThreadPledgeTrap(cur, scNum) != 0LL) {
        outRet = victorios::abi::kErrPerm;
        return true;
    }
    switch (scNum) {
    case victorios::abi::SyscallNumber::GetTid:
        outRet = cur != nullptr ? static_cast<int64_t>(cur->tid) : victorios::abi::kErrInvalidArg;
        return true;
    case victorios::abi::SyscallNumber::GetTicks:
        if ((frame->arg0 != 0ULL) || ((cur != nullptr) && isVotedPosixReplicaPml4(cur->pml4Physical))) {
            return false;
        }
        outRet = static_cast<int64_t>(kernelState().timerTicks);
        return true;
    case victorios::abi::SyscallNumber::IpcCallFast:
        outRet = handleIpcCallFastPreDisabled(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IpcReplyRecvFast:
        outRet = handleIpcReplyRecvFastPreDisabled(cur, frame);
        return true;
    default:
        return false;
    }
}

/// @brief Dispatch a general syscall with interrupts enabled across subsystem switchers.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @param checkSignals Output flag cleared on `ExecImage`.
/// @satisfies VICTORIOS-ABI-001-13
static void runGeneralSyscallDispatch(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame,
    int64_t& outRet, bool& checkSignals) noexcept
{
    if (tryInterceptVotedPosixSyscall(cur, frame, outRet)) {
        return;
    }
    const auto scNum = static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber);
    if (scNum == victorios::abi::SyscallNumber::Pledge) {
        outRet = sysPledge(cur, frame);
        return;
    }
    if (checkThreadPledgeTrap(cur, scNum) != 0LL) {
        outRet = victorios::abi::kErrPerm;
        return;
    }
    const bool handled = dispatchHotSyscall(cur, frame, outRet) || dispatchIpcSyscall(cur, frame, outRet)
        || dispatchMmSyscall(cur, frame, outRet) || dispatchCoreProcessSyscall(cur, frame, outRet, checkSignals)
        || dispatchSignalSyscall(cur, frame, outRet) || dispatchDeviceAndSchedSyscall(cur, frame, outRet);
    (void)handled;
}

} // namespace victorios::kernel

/// @brief Dispatch an x86-64 user-space system call and deliver pending signals.
/// @param frame Saved user-space register frame from assembly entry.
/// @return System call result or negative error code.
/// @satisfies VICTORIOS-ABI-001-13
extern "C" int64_t syscallDispatch(victorios::abi::SyscallFrame* frame)
{
    if ((frame == nullptr) || !victorios::abi::isCanonicalUserAddress(frame->userRip)) {
        return victorios::abi::kErrFault;
    }
    const uint32_t cpuId                      = victorios::kernel::currentCpuId();
    victorios::sched::ThreadControlBlock* cur = victorios::kernel::kernelState().scheduler.currentThreadForCpu(cpuId);
    int64_t ret                               = victorios::abi::kErrNoSys;
    bool checkSignals                         = true;

    if ((cur != nullptr) && (cur->edacStepCount > 0U)) {
        asm volatile("sti" : : : "memory");
        if (!victorios::kernel::resealThreadEdacStepWindow(cur)) {
            frame->userRflags &= ~(1ULL << 8U);
        }
        victorios::kernel::runGeneralSyscallDispatch(cur, frame, ret, checkSignals);
    } else if (victorios::kernel::tryDispatchIrqDisabledFastSyscall(cur, frame, ret)) {
        if (!victorios::kernel::needsSyscallExitSlowPath(cur)) {
            return ret;
        }
        asm volatile("sti" : : : "memory");
    } else {
        asm volatile("sti" : : : "memory");
        victorios::kernel::runGeneralSyscallDispatch(cur, frame, ret, checkSignals);
    }
    if (checkSignals) {
        victorios::kernel::deliverPendingSignalFromSyscall(cur, frame, ret);
    }
    if ((cur != nullptr) && cur->inSigSuspend) {
        cur->sigMask      = cur->sigSuspendSavedMask;
        cur->inSigSuspend = false;
    }
    victorios::kernel::exitIfThreadTerminated(cur);
    return ret;
}
