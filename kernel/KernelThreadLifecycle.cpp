#include "KernelDeclarations.hpp"

/// @brief Thread entry trampolines, signal-table lifecycle, and group exit teardown.
namespace victorios::kernel {

/// @brief Apply `SIGCONT` or stop-signal cancellation across threads in `signalTableIdx` (caller holds `schedLock`).
/// @param signalTableIdx Target process signal table index.
/// @param sig Delivered signal number.
/// @return Optional resumed leader thread for `CLD_CONTINUED` notification.
/// @satisfies VICTORIOS-SMP-001-12
victorios::sched::ThreadControlBlock* updateStopStateForSignalUnlocked(uint32_t signalTableIdx, int32_t sig) noexcept
{
    KernelState& st                                     = kernelState();
    victorios::sched::ThreadControlBlock* resumedLeader = nullptr;
    const size_t n                                      = st.scheduler.threadCount();
    if (sig == victorios::sys::kSigNumCont) {
        const uint64_t stopBits = victorios::sys::signalBit(victorios::sys::kSigNumStop)
            | victorios::sys::signalBit(victorios::sys::kSigNumTstp)
            | victorios::sys::signalBit(victorios::sys::kSigNumTtin)
            | victorios::sys::signalBit(victorios::sys::kSigNumTtou);
        for (size_t i = 0U; i < n; ++i) {
            victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
            if ((t == nullptr) || (t->signalTableIdx != signalTableIdx)) {
                continue;
            }
            t->sigPending &= ~stopBits;
            if (t->stoppedBySignal) {
                t->stoppedBySignal = false;
                if (resumedLeader == nullptr) {
                    resumedLeader = t;
                }
                if (t->state == victorios::sched::ThreadState::Blocked) {
                    (void)st.scheduler.wakeThread(t->tid);
                }
            }
        }
        return resumedLeader;
    }
    if (victorios::sys::ProcessSignalTable::defaultStops(sig)) {
        const uint64_t contBit = victorios::sys::signalBit(victorios::sys::kSigNumCont);
        for (size_t i = 0U; i < n; ++i) {
            victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
            if ((t != nullptr) && (t->signalTableIdx == signalTableIdx)) {
                t->sigPending &= ~contBit;
            }
        }
    }
    return nullptr;
}

/// @brief Interrupt a single blocked thread when an unmasked signal arrives (caller holds `schedLock`).
/// @param t Blocked thread to inspect.
/// @param sig Signal number.
/// @param bit Signal bitmask.
/// @return True when `t` satisfied a `sigwait` and the loop stops.
/// @satisfies VICTORIOS-SMP-001-12
bool wakeSingleBlockedThreadForSignalUnlocked(
    victorios::sched::ThreadControlBlock* t, int32_t sig, uint64_t bit) noexcept
{
    KernelState& st = kernelState();
    if (t->waitingSigWait && ((t->sigWaitSet & bit) != 0ULL)) {
        t->sleepDeadlineTick = 0ULL;
        (void)st.scheduler.wakeThread(t->tid);
        return true;
    }
    const bool unmasked      = ((t->sigMask & bit) == 0ULL) || (sig == victorios::sys::kSigNumKill);
    const bool interruptible = t->inSigSuspend || (t->futexKey != 0ULL) || t->waitingIrq || t->waitingForChild;
    if (unmasked && interruptible) {
        t->wakeInterrupted   = true;
        t->futexKey          = 0ULL;
        t->waitingIrq        = false;
        t->waitingForChild   = false;
        t->waitTargetTid     = victorios::sched::kInvalidTid;
        t->sleepDeadlineTick = 0ULL;
        (void)st.scheduler.wakeThreadDirect(t);
    }
    return false;
}

/// @brief Mark every thread belonging to `leaderTid` as exited and unlink it from endpoints.
/// @param cur Initiating thread.
/// @param leaderTid Thread-group leader identifier.
/// @param exitCode Process exit status.
/// @satisfies VICTORIOS-SMP-001-12
void markThreadGroupExitedUnlocked(
    const victorios::sched::ThreadControlBlock* cur, uint64_t leaderTid, int64_t exitCode) noexcept
{
    KernelState& st    = kernelState();
    const size_t count = st.scheduler.threadCount();
    for (size_t i = 0U; i < count; ++i) {
        victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
        if ((t == nullptr) || !t->isUser || (t->state == victorios::sched::ThreadState::Unused)) {
            continue;
        }
        const uint64_t tLeader = t->tgid != victorios::sched::kInvalidTid ? t->tgid : t->tid;
        if ((t != cur) && (tLeader != leaderTid)) {
            continue;
        }
        if (t->state != victorios::sched::ThreadState::Exited) {
            st.scheduler.exitThread(t, exitCode);
        }
        t->futexKey          = 0ULL;
        t->waitingIrq        = false;
        t->waitingSigWait    = false;
        t->waitingForChild   = false;
        t->waitTargetTid     = victorios::sched::kInvalidTid;
        t->sleepDeadlineTick = 0ULL;
        (void)st.objectTable.unlinkThreadFromAllEndpoints(t);
    }
}

/// @brief Ring-0 bootstrap wrapper preparing MSRs and `sysretq` state for a forked child thread.
/// @satisfies VICTORIOS-SMP-001-12
int64_t forkChildEntry(uint64_t threadPtr) noexcept
{
    victorios::sched::ThreadControlBlock* thread = addrToPtr<victorios::sched::ThreadControlBlock>(threadPtr);
    if ((thread == nullptr) || (thread->forkFrameAddr == 0ULL)) {
        haltForever();
    }
    asm volatile("cli");
    finishContextSwitch();
    const uint32_t cpuId = currentCpuId();
    writeMsr(victorios::abi::kMsrGsBase, ptrToAddr(&kernelState().perCpu[cpuId]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);
    writeFsBaseIfNeeded(thread->fsBase);
    activateFpuForThread(cpuId, thread);
    forkReturnSysret(thread->forkFrameAddr);
}

/// @brief Preemptive worker thread routine counting kRequiredWorkerIterations yields.
/// @satisfies VICTORIOS-SMP-001-12
int64_t workerThreadEntry(uint64_t workerId) noexcept
{
    KernelState& st = kernelState();
    finishContextSwitch();
    for (uint64_t iter = 0ULL; iter < kRequiredWorkerIterations; ++iter) {
        if (workerId == 0ULL) {
            st.workerACount = st.workerACount + 1ULL;
        } else {
            st.workerBCount = st.workerBCount + 1ULL;
        }
        asm volatile("hlt");
    }
    return 0LL;
}

/// @brief Ring-0 bootstrap wrapper that prepares GS MSRs and enters Ring 3 via iretq.
/// @satisfies VICTORIOS-SMP-001-12
int64_t userThreadEntry(uint64_t threadPtr) noexcept
{
    victorios::sched::ThreadControlBlock* thread = addrToPtr<victorios::sched::ThreadControlBlock>(threadPtr);
    if (thread == nullptr) {
        haltForever();
    }
    KernelState& st = kernelState();
    asm volatile("cli");
    finishContextSwitch();
    const uint32_t cpuId = currentCpuId();
    activateFpuForThread(cpuId, thread);
    writeMsr(victorios::abi::kMsrGsBase, ptrToAddr(&st.perCpu[cpuId]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);
    st.cpuActiveFsBase[cpuId]      = thread->fsBase;
    st.cpuActiveFsBaseValid[cpuId] = true;
    enterUserspace(thread->userEntry, thread->userStackTop, thread->fsBase);
}

/// @brief Release any dynamic `forkSlotUsed` entry matching `tid` (caller holds `signalLock`).
/// @satisfies VICTORIOS-SMP-001-12
void releaseForkSlotByTidUnlocked(uint64_t tid) noexcept
{
    KernelState& st = kernelState();
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        if (st.forkSlotUsed[i] && (st.forkThreads[i].tid == tid)) {
            st.forkThreads[i].state          = victorios::sched::ThreadState::Unused;
            st.forkThreads[i].clientSlot     = 0U;
            st.forkThreads[i].signalTableIdx = static_cast<uint32_t>(kMaxSignalTables);
            st.forkSlotUsed[i]               = false;
            return;
        }
    }
}

/// @brief Release any dynamic `forkSlotUsed` entry matching `tid` under `signalLock`.
/// @satisfies VICTORIOS-SMP-001-12
void releaseForkSlotByTid(uint64_t tid) noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
    releaseForkSlotByTidUnlocked(tid);
}

/// @brief Allocate and initialise a fresh per-process signal table (caller holds `signalLock`).
/// @satisfies VICTORIOS-SMP-001-12
uint32_t allocateSignalTableUnlocked() noexcept
{
    KernelState& st = kernelState();
    for (uint32_t i = 0U; i < static_cast<uint32_t>(kMaxSignalTables); ++i) {
        if (!st.signalTableUsed[i]) {
            st.signalTableUsed[i] = true;
            st.signalTables[i].resetAll();
            st.processNextMmapAddr[i]     = randomizeMmapBase();
            st.processRlimitAs[i]         = victorios::abi::kDefaultRlimitAs;
            st.processRlimitAsMax[i]      = ~0ULL;
            st.processMappedBytes[i]      = 0ULL;
            st.processRlimitMemlock[i]    = ~0ULL;
            st.processRlimitMemlockMax[i] = ~0ULL;
            st.processMlockFuture[i]      = false;
            return i;
        }
    }
    return static_cast<uint32_t>(kMaxSignalTables);
}

/// @brief Allocate and initialise a fresh per-process signal table under `signalLock`.
/// @satisfies VICTORIOS-SMP-001-12
uint32_t allocateSignalTable() noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
    return allocateSignalTableUnlocked();
}

/// @brief Wake a parent thread blocked in `WaitTid` for `childTid` (caller holds `schedLock`).
/// @satisfies VICTORIOS-SMP-001-21
victorios::sched::ThreadControlBlock* wakeWaitingParentUnlocked(uint64_t parentTid, uint64_t childTid) noexcept
{
    if (parentTid == victorios::sched::kInvalidTid) {
        return nullptr;
    }
    KernelState& st                              = kernelState();
    victorios::sched::ThreadControlBlock* parent = st.scheduler.findThread(parentTid);
    if ((parent != nullptr) && (parent->state == victorios::sched::ThreadState::Blocked) && parent->waitingForChild
        && ((parent->waitTargetTid == victorios::sched::kInvalidTid) || (parent->waitTargetTid == childTid))) {
        parent->waitingForChild = false;
        parent->waitTargetTid   = victorios::sched::kInvalidTid;
        (void)st.scheduler.wakeThreadDirect(parent);
        return parent;
    }
    return nullptr;
}

/// @brief Sum user and total CPU ticks across all threads sharing `signalTableIdx`.
/// @satisfies VICTORIOS-SMP-001-21
void sumCpuTicksForSignalTable(uint32_t signalTableIdx, uint64_t& userOut, uint64_t& totalOut) noexcept
{
    KernelState& st = kernelState();
    userOut         = 0ULL;
    totalOut        = 0ULL;
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    const size_t n = st.scheduler.threadCount();
    for (size_t i = 0U; i < n; ++i) {
        const victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
        if ((t == nullptr) || (t->signalTableIdx != signalTableIdx)) {
            continue;
        }
        userOut  = userOut + t->userTicks;
        totalOut = totalOut + t->userTicks + t->sysTicks;
    }
}

/// @brief Check whether `cur` has an unmasked pending signal that interrupts blocking syscalls.
/// @satisfies VICTORIOS-SMP-001-21
bool hasInterruptingPending(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    if ((cur == nullptr) || (cur->signalTableIdx >= kMaxSignalTables)) {
        return false;
    }
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    const victorios::sys::ProcessSignalTable& tbl = st.signalTables[cur->signalTableIdx];
    const uint64_t pending                        = (cur->sigPending | tbl.processPendingMask()) & ~cur->sigMask;
    for (int32_t sig = 1; sig <= victorios::sys::kMaxSignalNumber; ++sig) {
        if ((pending & victorios::sys::signalBit(sig)) == 0ULL) {
            continue;
        }
        const victorios::sys::KernelSigAction act = tbl.getAction(sig);
        if (act.handler == victorios::sys::kSigActionIgnore) {
            continue;
        }
        if ((act.handler == victorios::sys::kSigActionDefault)
            && !victorios::sys::ProcessSignalTable::defaultTerminates(sig)
            && !victorios::sys::ProcessSignalTable::defaultStops(sig)) {
            continue;
        }
        return true;
    }
    return false;
}

/// @brief Deliver `SIGCHLD` to the parent process of `cur` when applicable.
/// @satisfies VICTORIOS-SMP-001-21
void notifyParentSigchld(const victorios::sched::ThreadControlBlock* cur, int32_t cldCode) noexcept
{
    if ((cur == nullptr) || (cur->parentTid == victorios::sched::kInvalidTid)) {
        return;
    }
    KernelState& st       = kernelState();
    uint32_t parentSigIdx = static_cast<uint32_t>(kMaxSignalTables);
    uint64_t childPid     = 0ULL;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock* parent = st.scheduler.findThread(cur->parentTid);
        if ((parent == nullptr) || !parent->isUser || (parent->state == victorios::sched::ThreadState::Exited)
            || (parent->signalTableIdx >= kMaxSignalTables)) {
            return;
        }
        parentSigIdx = parent->signalTableIdx;
        childPid     = cur->tgid != 0ULL ? cur->tgid : cur->tid;
    }
    bool shouldWake = false;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        victorios::sys::ProcessSignalTable& parentTbl = st.signalTables[parentSigIdx];
        if (((cldCode == 5) || (cldCode == 6))
            && ((parentTbl.getAction(victorios::sys::kSigNumChld).flags & victorios::sys::kSigFlagNoCldStop) != 0U)) {
            return;
        }
        victorios::sys::PendingSigInfo chld {};
        chld.sig  = victorios::sys::kSigNumChld;
        chld.code = cldCode;
        chld.pid  = static_cast<int32_t>(childPid);
        (void)parentTbl.enqueueSignal(chld);
        shouldWake = true;
    }
    if (shouldWake) {
        wakeThreadsForSignal(parentSigIdx, victorios::sys::kSigNumChld);
    }
}

/// @brief Wake blocked threads belonging to `signalTableIdx` when signal `sig` becomes pending.
/// @satisfies VICTORIOS-SMP-001-21
void wakeThreadsForSignal(uint32_t signalTableIdx, int32_t sig) noexcept
{
    const uint64_t bit = victorios::sys::signalBit(sig);
    if (bit == 0ULL) {
        return;
    }
    KernelState& st                                     = kernelState();
    victorios::sched::ThreadControlBlock* resumedLeader = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        resumedLeader      = updateStopStateForSignalUnlocked(signalTableIdx, sig);
        const size_t count = st.scheduler.threadCount();
        for (size_t i = 0U; i < count; ++i) {
            victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
            if ((t == nullptr) || !t->isUser || (t->state != victorios::sched::ThreadState::Blocked)
                || (t->signalTableIdx != signalTableIdx)) {
                continue;
            }
            if (wakeSingleBlockedThreadForSignalUnlocked(t, sig, bit)) {
                break;
            }
        }
    }
    if (resumedLeader != nullptr) {
        notifyParentSigchld(resumedLeader, 6);
    }
}

/// @brief Stop all threads sharing `cur`'s thread group with `exitCode`.
/// @satisfies VICTORIOS-SMP-001-21
void terminateThreadGroup(victorios::sched::ThreadControlBlock* cur, int64_t exitCode) noexcept
{
    if (cur == nullptr) {
        return;
    }
    KernelState& st                                   = kernelState();
    uint32_t parentSigIdx                             = static_cast<uint32_t>(kMaxSignalTables);
    victorios::sched::ThreadControlBlock* wokenParent = nullptr;
    {
        victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const uint64_t leaderTid = cur->tgid != victorios::sched::kInvalidTid ? cur->tgid : cur->tid;
        markThreadGroupExitedUnlocked(cur, leaderTid, exitCode);
        wokenParent = wakeWaitingParentUnlocked(cur->parentTid, leaderTid);
        if (cur->parentTid != victorios::sched::kInvalidTid) {
            const victorios::sched::ThreadControlBlock* parent = st.scheduler.findThread(cur->parentTid);
            if ((parent != nullptr) && parent->isUser && (parent->state != victorios::sched::ThreadState::Exited)
                && (parent->signalTableIdx < kMaxSignalTables)) {
                victorios::sys::PendingSigInfo chld {};
                chld.sig  = victorios::sys::kSigNumChld;
                chld.code = 1;
                chld.pid  = static_cast<int32_t>(leaderTid);
                (void)st.signalTables[parent->signalTableIdx].enqueueSignal(chld);
                parentSigIdx = parent->signalTableIdx;
            }
        }
        enqueueDestroyPml4Unlocked(cur->pml4Physical);
        __atomic_fetch_add(&st.reclaimEpoch, 1ULL, __ATOMIC_RELEASE);
    }
    if (wokenParent != nullptr) {
        kickIdleCpuForThread(wokenParent);
    }
    kickAllAps();
    if (parentSigIdx < kMaxSignalTables) {
        wakeThreadsForSignal(parentSigIdx, victorios::sys::kSigNumChld);
    }
}

} // namespace victorios::kernel

/// @brief Stop the current kernel thread and switch to the next runnable thread.
/// @param exitCode Exit status recorded for the terminating thread.
/// @satisfies VICTORIOS-SMP-001-21
extern "C" [[noreturn]] void kernelThreadReturn(int64_t exitCode)
{
    victorios::kernel::KernelState& st = victorios::kernel::kernelState();
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* prev = nullptr;
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        prev = st.scheduler.currentThreadForCpu(victorios::kernel::currentCpuId());
        st.scheduler.exitThread(prev, exitCode);
        next = st.scheduler.scheduleNextForCpu(victorios::kernel::currentCpuId());
    }
    victorios::kernel::switchToThread(prev, next);
    victorios::kernel::haltForever();
}
