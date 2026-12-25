#include "KernelInternal.hpp"

namespace victorios::kernel {

namespace {

/// @brief Handle `SyscallNumber::WriteDebug` writing Ring-3 bytes to `COM1`.
/// @param frame Saved syscall register frame.
/// @return Byte count written on success, or `kErrFault`.
int64_t handleWriteDebug(const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg0, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    char chunk[256] { };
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
int64_t handleGetTicks(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (frame->arg0 != 0ULL) {
        if ((cur == nullptr) || !cur->isUser
            || !ensureUserPagesWritable(cur->pml4Physical, frame->arg0, 2U * sizeof(uint64_t))) {
            return victorios::abi::kErrFault;
        }
        uint64_t outTicks[2] { };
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

/// @brief Poll interactive console readiness for `ReadConsole(..., cmd = 1)`.
/// @return `1` when input or EOF is ready, `0` otherwise.
int64_t pollConsoleReadiness() noexcept
{
    KernelState& st = kernelState();
    if (!st.interactiveConsole) {
        return 0LL;
    }
    if (st.consoleRawMode) {
        if (st.consoleRawPos >= st.consoleRawCount) {
            st.consoleRawCount = 0U;
            st.consoleRawPos   = 0U;
        }
        char ch = '\0';
        while ((st.consoleRawCount < sizeof(st.consoleRawBuf)) && g_console.tryReadChar(ch)) {
            st.consoleRawBuf[st.consoleRawCount++] = ch;
        }
        return (st.consoleRawPos < st.consoleRawCount) ? 1LL : 0LL;
    }
    bool hitEof = false;
    pollCanonicalConsoleInput(hitEof);
    return (st.consoleLineReady || hitEof) ? 1LL : 0LL;
}

/// @brief Handle control subcommands of `ReadConsole` (`arg0 == 0 && arg1 == 0 && arg2 != 0`).
/// @param cur Active caller thread.
/// @param cmd Control opcode in `frame->arg2`.
/// @return Control result or negative kernel errno.
int64_t handleReadConsoleControl(const victorios::sched::ThreadControlBlock* cur, uint64_t cmd) noexcept
{
    if (!isDrvServerThread(cur) && !isPosixServerThread(cur)) {
        return victorios::abi::kErrPerm;
    }
    KernelState& st = kernelState();
    if (cmd == 2ULL) {
        st.consoleRawMode = true;
        return 0LL;
    }
    if (cmd == 3ULL) {
        st.consoleRawMode  = false;
        st.consoleRawCount = 0U;
        st.consoleRawPos   = 0U;
        return 0LL;
    }
    return (cmd == 1ULL) ? pollConsoleReadiness() : victorios::abi::kErrInvalidArg;
}

/// @brief Read buffered canonical line bytes for interactive `ReadConsole`.
/// @param frame Saved syscall register frame.
/// @return Bytes read, `0` on EOF, `kErrAgain`, or `kErrFault`.
int64_t readConsoleCanonicalBytes(const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    bool hitEof     = false;
    pollCanonicalConsoleInput(hitEof);
    if (hitEof) {
        return 0LL;
    }
    if (!st.consoleLineReady) {
        return victorios::abi::kErrAgain;
    }
    char kchunk[256] { };
    size_t readCount = 0U;
    while ((readCount < frame->arg1) && (readCount < sizeof(kchunk)) && (st.consoleLinePos < st.consoleLineLen)) {
        kchunk[readCount++] = st.consoleLineBuf[st.consoleLinePos++];
    }
    if (st.consoleLinePos >= st.consoleLineLen) {
        st.consoleLineLen   = 0U;
        st.consoleLinePos   = 0U;
        st.consoleLineReady = false;
    }
    return ((readCount > 0U) && !copyToUser(frame->arg0, kchunk, readCount)) ? victorios::abi::kErrFault
                                                                             : static_cast<int64_t>(readCount);
}

/// @brief Read raw serial bytes in interactive raw mode for `ReadConsole`.
/// @param frame Saved syscall register frame.
/// @return Bytes read, `kErrAgain`, or `kErrFault`.
int64_t readConsoleRawBytes(const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    char kchunk[256] { };
    size_t readCount = 0U;
    while ((readCount < frame->arg1) && (readCount < sizeof(kchunk)) && (st.consoleRawPos < st.consoleRawCount)) {
        kchunk[readCount++] = st.consoleRawBuf[st.consoleRawPos++];
    }
    if (st.consoleRawPos >= st.consoleRawCount) {
        st.consoleRawCount = 0U;
        st.consoleRawPos   = 0U;
    }
    char ch = '\0';
    while ((readCount < frame->arg1) && (readCount < sizeof(kchunk)) && g_console.tryReadChar(ch)) {
        kchunk[readCount++] = ch;
    }
    if ((readCount > 0U) && !copyToUser(frame->arg0, kchunk, readCount)) {
        return victorios::abi::kErrFault;
    }
    return readCount > 0U ? static_cast<int64_t>(readCount) : victorios::abi::kErrAgain;
}

/// @brief Read serial bytes directly without interactive line editing.
/// @param frame Saved syscall register frame.
/// @return Bytes read, or `kErrFault`.
int64_t readConsoleDirectBytes(const victorios::abi::SyscallFrame* frame) noexcept
{
    char kchunk[256] { };
    size_t readCount = 0U;
    char ch          = '\0';
    while ((readCount < frame->arg1) && (readCount < sizeof(kchunk)) && g_console.tryReadChar(ch)) {
        kchunk[readCount++] = ch;
    }
    return ((readCount > 0U) && !copyToUser(frame->arg0, kchunk, readCount)) ? victorios::abi::kErrFault
                                                                             : static_cast<int64_t>(readCount);
}

/// @brief Handle `SyscallNumber::ReadConsole`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Bytes read, control status, or negative kernel errno.
int64_t handleReadConsole(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((frame->arg0 == 0ULL) && (frame->arg1 == 0ULL) && (frame->arg2 != 0ULL)) {
        return handleReadConsoleControl(cur, frame->arg2);
    }
    if (!isDrvServerThread(cur)) {
        return victorios::abi::kErrPerm;
    }
    if (!victorios::abi::isValidUserBuffer(frame->arg0, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    KernelState& st = kernelState();
    if (!st.interactiveConsole) {
        return readConsoleDirectBytes(frame);
    }
    if (frame->arg1 == 0ULL) {
        return 0LL;
    }
    return st.consoleRawMode ? readConsoleRawBytes(frame) : readConsoleCanonicalBytes(frame);
}

/// @brief Handle `SyscallNumber::QueryFrameSize` or `SyscallNumber::QueryFramePhys`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param queryPhys True for physical base, false for byte size.
/// @return Queried value or negative kernel errno.
int64_t handleQueryFrame(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, bool queryPhys) noexcept
{
    const uint32_t reqRights              = queryPhys ? (victorios::ipc::kRightRead | victorios::ipc::kRightWrite) : 0U;
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = victorios::ipc::resolveCapability(cur != nullptr ? cur->rootCNode : nullptr,
        frame->arg0, victorios::ipc::CapabilityKind::MemoryFrame, reqRights, capErr);
    if (cap == nullptr) {
        return capErr;
    }
    victorios::smp::ScopedLockGuard ipcGuard(kernelState().ipcLock);
    const victorios::ipc::SharedFrame* shared = kernelState().objectTable.findFrame(cap->objectId);
    if (shared == nullptr) {
        return victorios::abi::kErrBadCap;
    }
    return static_cast<int64_t>(queryPhys ? shared->physicalAddress : shared->sizeBytes);
}

/// @brief Handle `SyscallNumber::PortIo`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Byte read or zero on write, or negative kernel errno.
int64_t handlePortIo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint16_t port        = 0U;
    const int64_t valErr = victorios::ipc::validatePortIoCap(
        cur != nullptr ? cur->rootCNode : nullptr, frame->arg0, frame->arg1, frame->arg2, port);
    if (valErr != 0LL) {
        return valErr;
    }
    if (frame->arg2 == 0ULL) {
        return static_cast<int64_t>(victorios::hal::X86PortIo::readByte(port));
    }
    victorios::hal::X86PortIo::writeByte(port, static_cast<uint8_t>(frame->arg3 & 0xFFULL));
    return 0LL;
}

/// @brief Read `CLOCK_REALTIME` and write optional `sec`/`nsec` outputs to Ring 3.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or `kErrFault`.
int64_t handleWallClockGet(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    int64_t sec  = 0LL;
    int64_t nsec = 0LL;
    readKernelRealtime(sec, nsec);
    if (frame->arg1 != 0ULL) {
        if ((cur == nullptr) || !cur->isUser
            || !ensureUserPagesWritable(cur->pml4Physical, frame->arg1, sizeof(int64_t))
            || !copyToUserObj(frame->arg1, sec)) {
            return victorios::abi::kErrFault;
        }
    }
    if (frame->arg2 != 0ULL) {
        if ((cur == nullptr) || !cur->isUser
            || !ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(int64_t))
            || !copyToUserObj(frame->arg2, nsec)) {
            return victorios::abi::kErrFault;
        }
    }
    return 0LL;
}

/// @brief Handle `SyscallNumber::WallClock`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleWallClock(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (frame->arg0 == 0ULL) {
        return handleWallClockGet(cur, frame);
    }
    if (frame->arg0 != 1ULL) {
        return victorios::abi::kErrInvalidArg;
    }
    if (!isPosixServerThread(cur)) {
        return victorios::abi::kErrPerm;
    }
    const int64_t targetSec = static_cast<int64_t>(frame->arg1);
    if ((targetSec < 0LL) || (frame->arg2 >= 1000000000ULL)) {
        return victorios::abi::kErrInvalidArg;
    }
    setKernelRealtime(targetSec, static_cast<int64_t>(frame->arg2));
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    const size_t tcount = st.scheduler.threadCount();
    for (size_t i = 0U; i < tcount; ++i) {
        victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
        if ((t != nullptr) && t->isUser && (t->absRealDeadlineNs != 0ULL)
            && (t->state == victorios::sched::ThreadState::Blocked)) {
            t->wakeReeval        = true;
            t->futexKey          = 0ULL;
            t->sleepDeadlineTick = 0ULL;
            (void)st.scheduler.wakeThread(t->tid);
        }
    }
    return 0LL;
}

/// @brief Resolve target thread-group scope for `SchedSetPolicy` under `schedLock`.
/// @param cur Active caller thread.
/// @param tid Requested thread identifier (`0` for caller's group).
/// @param outTgid Output target thread-group ID.
/// @param outWholeGroup Output true when updating all threads in `outTgid`.
/// @return Zero on success, or negative kernel errno.
int64_t resolveSchedPolicyScopeUnlocked(
    const victorios::sched::ThreadControlBlock* cur, uint64_t tid, uint64_t& outTgid, bool& outWholeGroup) noexcept
{
    outTgid       = cur->tgid;
    outWholeGroup = (tid == 0ULL);
    if (tid == 0ULL) {
        return 0LL;
    }
    const bool isPosixServer                           = isPosixServerThread(cur);
    const victorios::sched::ThreadControlBlock* leader = kernelState().scheduler.findThread(tid);
    if (leader == nullptr) {
        return victorios::abi::kErrSrch;
    }
    if ((leader != cur)
        && !victorios::sys::canCallerTargetTid(
            isPosixServer, cur->tgid, leader->tgid, leader->isUser, leader->isProtectedServer)) {
        return victorios::abi::kErrPerm;
    }
    if (isPosixServer) {
        outTgid       = leader->tgid;
        outWholeGroup = true;
    }
    return 0LL;
}

/// @brief Update a single thread's policy/priority and return true when preemption is warranted.
/// @param cur Active caller thread.
/// @param t Target thread control block.
/// @param policy New scheduling policy.
/// @param newPrio New scheduling priority.
/// @return True when caller yields immediately.
bool updateThreadPolicyAndCheckPreempt(const victorios::sched::ThreadControlBlock* cur,
    victorios::sched::ThreadControlBlock* t, int32_t policy, int32_t newPrio) noexcept
{
    const bool preemptReady
        = (t != cur) && (t->state == victorios::sched::ThreadState::Ready) && (newPrio > cur->schedPriority);
    const bool preemptSelf = ((t == cur) && (newPrio < cur->schedPriority));
    t->schedPolicy         = policy;
    t->schedPriority       = newPrio;
    return preemptReady || preemptSelf;
}

/// @brief Apply a validated scheduling policy and priority across matching threads under `schedLock`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outShouldPreempt Output true when caller yields immediately.
/// @return Zero on success, or negative kernel errno.
int64_t applySchedPolicyUnlocked(const victorios::sched::ThreadControlBlock* cur,
    const victorios::abi::SyscallFrame* frame, bool& outShouldPreempt) noexcept
{
    uint64_t targetTgid    = 0ULL;
    bool matchWholeGroup   = false;
    const int64_t scopeErr = resolveSchedPolicyScopeUnlocked(cur, frame->arg0, targetTgid, matchWholeGroup);
    if (scopeErr != 0LL) {
        return scopeErr;
    }
    KernelState& st       = kernelState();
    const int32_t policy  = static_cast<int32_t>(frame->arg1);
    const int32_t newPrio = (policy != victorios::sched::kSchedOther) ? static_cast<int32_t>(frame->arg2) : 0;
    const size_t n        = st.scheduler.threadCount();
    for (size_t i = 0U; i < n; ++i) {
        victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
        if ((t == nullptr) || t->isProtectedServer || (t->tgid != targetTgid)) {
            continue;
        }
        if ((matchWholeGroup || (t->tid == frame->arg0))
            && updateThreadPolicyAndCheckPreempt(cur, t, policy, newPrio)) {
            outShouldPreempt = true;
        }
    }
    return 0LL;
}

/// @brief Handle `SyscallNumber::SchedSetPolicy`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleSchedSetPolicy(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    const int64_t argErr = victorios::ipc::validateSchedSetPolicyArgs(
        static_cast<int32_t>(frame->arg1), static_cast<int32_t>(frame->arg2), isPosixServerThread(cur));
    if (argErr != 0LL) {
        return argErr;
    }
    bool shouldPreempt = false;
    int64_t ret        = 0LL;
    {
        victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
        ret = applySchedPolicyUnlocked(cur, frame, shouldPreempt);
    }
    if ((ret == 0LL) && shouldPreempt) {
        switchAfterIpcBlock(cur);
    }
    return ret;
}

/// @brief Handle `SyscallNumber::SchedGetPolicy`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Policy identifier on success, or negative kernel errno.
int64_t handleSchedGetPolicy(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrInvalidArg;
    }
    int32_t outPolicy = 0;
    int32_t outPrio   = 0;
    {
        victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
        const victorios::sched::ThreadControlBlock* target
            = (frame->arg0 == 0ULL) ? cur : kernelState().scheduler.findThread(frame->arg0);
        if (target == nullptr) {
            return victorios::abi::kErrSrch;
        }
        outPolicy = target->schedPolicy;
        outPrio   = target->schedPriority;
    }
    if ((frame->arg1 != 0ULL)
        && (!ensureUserPagesWritable(cur->pml4Physical, frame->arg1, sizeof(int64_t))
            || !copyToUserObj(frame->arg1, outPolicy))) {
        return victorios::abi::kErrFault;
    }
    if ((frame->arg2 != 0ULL)
        && (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(int64_t))
            || !copyToUserObj(frame->arg2, outPrio))) {
        return victorios::abi::kErrFault;
    }
    return outPolicy;
}

/// @brief Handle `SyscallNumber::ThreadExit`, terminating only the calling thread.
/// @param cur Active caller thread.
/// @param code Exit code.
[[noreturn]] void handleThreadExit(victorios::sched::ThreadControlBlock* cur, int64_t code) noexcept
{
    KernelState& st = kernelState();
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        (void)st.objectTable.unlinkThreadFromAllEndpoints(cur);
        st.scheduler.exitThread(cur, code);
        (void)wakeWaitingParentUnlocked(cur->parentTid, cur->tid);
        __atomic_fetch_add(&st.reclaimEpoch, 1ULL, __ATOMIC_RELEASE);
        bool pml4StillUsed = false;
        const size_t count = st.scheduler.threadCount();
        for (size_t i = 0U; i < count; ++i) {
            const victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
            if ((t != nullptr) && (t != cur) && (t->state != victorios::sched::ThreadState::Unused)
                && (t->state != victorios::sched::ThreadState::Exited) && (t->pml4Physical == cur->pml4Physical)) {
                pml4StillUsed = true;
                break;
            }
        }
        if (!pml4StillUsed) {
            enqueueDestroyPml4Unlocked(cur->pml4Physical);
        }
        next = st.scheduler.scheduleNextForCpu(currentCpuId());
    }
    kickIdleCpuForThread(nullptr);
    switchToThread(cur, next);
    haltForever();
}

/// @brief Handle `SyscallNumber::Exit`, terminating the entire calling thread group.
/// @param cur Active caller thread.
/// @param code Process exit code.
[[noreturn]] void handleProcessExit(victorios::sched::ThreadControlBlock* cur, int64_t code) noexcept
{
    KernelState& st = kernelState();
    if (cur == &st.userThread) {
        st.userExitCode = code;
        st.userExited   = true;
    }
    terminateThreadGroup(cur, code);
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        next = st.scheduler.scheduleNextForCpu(currentCpuId());
    }
    kickIdleCpuForThread(nullptr);
    switchToThread(cur, next);
    haltForever();
}

/// @brief Validate an `Irq` capability and decode its hardware `GSI` number.
/// @param cur Active caller thread.
/// @param capSlot Capability slot index.
/// @param requiredRight Required capability right (`kRightRead` or `kRightWrite`).
/// @param outGsi Output validated `GSI` number.
/// @return Zero on success, or negative kernel errno.
int64_t resolveIrqCapGsi(const victorios::sched::ThreadControlBlock* cur, uint64_t capSlot, uint32_t requiredRight,
    uint32_t& outGsi) noexcept
{
    if ((cur == nullptr) || !cur->isUser) {
        return victorios::abi::kErrBadCap;
    }
    return victorios::ipc::validateIrqCapGsi(
        cur->rootCNode, capSlot, requiredRight, victorios::arch::x86_64::kMaxIoApicIrqs, outGsi);
}

/// @brief Atomically consume pending interrupts for `gsi` or block `cur` on `gsi`.
/// @param cur Active driver thread.
/// @param frame Saved syscall register frame.
/// @param gsi Target `GSI` number.
/// @return Positive count when consumed immediately, `0` when blocked, or `kErrAgain`.
int64_t tryConsumeOrBlockIrq(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, uint32_t gsi) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    victorios::smp::ScopedLockGuard ioGuard(st.ioApicLock);
    if (st.irqPendingCount[gsi] > 0ULL) {
        const uint64_t count    = st.irqPendingCount[gsi];
        st.irqPendingCount[gsi] = 0ULL;
        return static_cast<int64_t>(count);
    }
    if ((frame->arg2 & 1ULL) != 0ULL) {
        return victorios::abi::kErrAgain;
    }
    cur->waitingIrq      = true;
    cur->waitingIrqGsi   = gsi;
    cur->wakeTimedOut    = false;
    cur->wakeInterrupted = false;
    cur->sleepDeadlineTick
        = ((frame->arg1 != 0ULL) && (frame->arg1 != UINT64_MAX)) ? (st.timerTicks + frame->arg1) : 0ULL;
    (void)st.scheduler.blockThread(cur);
    return 0LL;
}

/// @brief Handle `SyscallNumber::IrqWait`.
/// @param cur Active driver thread.
/// @param frame Saved syscall register frame.
/// @return Pending interrupt count on success, or negative kernel errno.
int64_t handleIrqWait(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint32_t gsi         = 0U;
    const int64_t capErr = resolveIrqCapGsi(cur, frame->arg0, victorios::ipc::kRightRead, gsi);
    if (capErr != 0LL) {
        return capErr;
    }
    const int64_t immediate = tryConsumeOrBlockIrq(cur, frame, gsi);
    if (immediate != 0LL) {
        return immediate;
    }
    switchAfterIpcBlock(cur);
    cur->waitingIrq        = false;
    cur->sleepDeadlineTick = 0ULL;
    uint64_t wokeCount     = 0ULL;
    {
        victorios::smp::ScopedLockGuard ioGuard(kernelState().ioApicLock);
        wokeCount                          = kernelState().irqPendingCount[gsi];
        kernelState().irqPendingCount[gsi] = 0ULL;
    }
    if (wokeCount > 0ULL) {
        cur->wakeTimedOut    = false;
        cur->wakeInterrupted = false;
        return static_cast<int64_t>(wokeCount);
    }
    const bool interrupted = cur->wakeInterrupted;
    cur->wakeInterrupted   = false;
    cur->wakeTimedOut      = false;
    return interrupted ? victorios::abi::kErrIntr : victorios::abi::kErrTimedOut;
}

/// @brief Handle `SyscallNumber::IrqAck`.
/// @param cur Active driver thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleIrqAck(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if (!st.ioApicReady) {
        return victorios::abi::kErrBadCap;
    }
    uint32_t gsi         = 0U;
    const int64_t capErr = resolveIrqCapGsi(cur, frame->arg0, victorios::ipc::kRightWrite, gsi);
    if (capErr != 0LL) {
        return capErr;
    }
    victorios::smp::ScopedLockGuard ioGuard(st.ioApicLock);
    if (gsi < st.ioApic.gsiBase()) {
        return victorios::abi::kErrInvalidArg;
    }
    return st.ioApic.unmaskPin(static_cast<uint8_t>(gsi - st.ioApic.gsiBase())) ? 0LL : victorios::abi::kErrInvalidArg;
}

/// @brief Handle `SyscallNumber::GetEntropy`.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleGetEntropy(const victorios::abi::SyscallFrame* frame) noexcept
{
    if (frame->arg1 > victorios::sys::kMaxGetEntropyBytes) {
        return victorios::abi::kErrIo;
    }
    if (frame->arg1 == 0ULL) {
        return 0LL;
    }
    if (!victorios::abi::isCanonicalUserAddress(frame->arg0)
        || (frame->arg1 > victorios::mm::kUserCanonicalLimit - frame->arg0)) {
        return victorios::abi::kErrFault;
    }
    uint8_t kbuf[victorios::sys::kMaxGetEntropyBytes] { };
    const size_t n = static_cast<size_t>(frame->arg1);
    if (!kernelRandomBytes(kbuf, n)) {
        return victorios::abi::kErrIo;
    }
    const bool ok = copyToUser(frame->arg0, kbuf, n);
    victorios::mm::zeroizeBytes(kbuf, sizeof(kbuf));
    return ok ? 0LL : victorios::abi::kErrFault;
}

/// @brief Dispatch high-frequency syscalls before falling through to subsystem switchers.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled.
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
        switchAfterIpcBlock(cur, true);
        outRet = 0LL;
        return true;
    default:
        return false;
    }
}

/// @brief Dispatch hardware, clock, console, and scheduling syscalls.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled.
bool dispatchDeviceAndSchedSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::ReadConsole:
        outRet = handleReadConsole(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::QueryFrameSize:
        outRet = handleQueryFrame(cur, frame, false);
        return true;
    case victorios::abi::SyscallNumber::QueryFramePhys:
        outRet = handleQueryFrame(cur, frame, true);
        return true;
    case victorios::abi::SyscallNumber::PortIo:
        outRet = handlePortIo(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::WallClock:
        outRet = handleWallClock(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SchedSetPolicy:
        outRet = handleSchedSetPolicy(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::SchedGetPolicy:
        outRet = handleSchedGetPolicy(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IrqWait:
        outRet = handleIrqWait(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IrqAck:
        outRet = handleIrqAck(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::GetEntropy:
        outRet = handleGetEntropy(frame);
        return true;
    default:
        return false;
    }
}

/// @brief Handle `SyscallNumber::SetFsBase`.
/// @param cur Active caller thread.
/// @param fsBase Requested lower-half `IA32_FS_BASE` value.
/// @return Zero on success, or `kErrInvalidArg`.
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

} // namespace

} // namespace victorios::kernel

/// @brief Dispatch an x86-64 user-space system call and deliver pending signals.
/// @param frame Saved user-space register frame from assembly entry.
/// @return System call result or negative error code.
extern "C" int64_t syscallDispatch(victorios::abi::SyscallFrame* frame)
{
    if ((frame == nullptr) || !victorios::abi::isCanonicalUserAddress(frame->userRip)) {
        return victorios::abi::kErrFault;
    }
    asm volatile("sti" : : : "memory");
    victorios::sched::ThreadControlBlock* cur
        = victorios::kernel::kernelState().scheduler.currentThreadForCpu(victorios::kernel::currentCpuId());
    int64_t ret       = victorios::abi::kErrNoSys;
    bool checkSignals = true;

    const bool handled = victorios::kernel::dispatchHotSyscall(cur, frame, ret)
        || victorios::kernel::dispatchIpcSyscall(cur, frame, ret)
        || victorios::kernel::dispatchMmSyscall(cur, frame, ret)
        || victorios::kernel::dispatchCoreProcessSyscall(cur, frame, ret, checkSignals)
        || victorios::kernel::dispatchSignalSyscall(cur, frame, ret)
        || victorios::kernel::dispatchDeviceAndSchedSyscall(cur, frame, ret);
    (void)handled;
    if (checkSignals) {
        victorios::kernel::deliverPendingSignalFromSyscall(cur, frame, ret);
    }
    return ret;
}
