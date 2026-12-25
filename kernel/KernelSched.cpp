#include "KernelInternal.hpp"

namespace victorios::kernel {

namespace {

/// @brief Populate the POSIX `siginfo_t` and `ucontext_t` byte arrays inside `uf`.
/// @param uf Target user signal frame structure.
/// @param info Delivered signal metadata.
/// @param regs Saved general-purpose and control registers.
void populateSignalContextBytes(victorios::sys::UserSignalFrame& uf, const victorios::sys::PendingSigInfo& info,
    const SignalSavedRegs& regs) noexcept
{
    int32_t siHeader[3] { info.sig, 0, info.code };
    __builtin_memcpy(uf.sigInfoBytes, siHeader, sizeof(siHeader));
    if ((info.sig == victorios::sys::kSigNumSegv) || (info.sig == victorios::sys::kSigNumIll)
        || (info.sig == victorios::sys::kSigNumFpe)) {
        __builtin_memcpy(uf.sigInfoBytes + 16U, &info.valueOrAddr, sizeof(info.valueOrAddr));
    } else {
        __builtin_memcpy(uf.sigInfoBytes + 16U, &info.pid, sizeof(info.pid));
        __builtin_memcpy(uf.sigInfoBytes + 24U, &info.valueOrAddr, sizeof(info.valueOrAddr));
    }

    const uint64_t gregs[18] {
        regs.r8,
        regs.r9,
        regs.r10,
        regs.r11,
        regs.r12,
        regs.r13,
        regs.r14,
        regs.r15,
        regs.rdi,
        regs.rsi,
        regs.rbp,
        regs.rbx,
        regs.rdx,
        regs.rax,
        regs.rcx,
        regs.rsp,
        regs.rip,
        regs.rflags,
    };
    __builtin_memcpy(uf.ucontextBytes + 40U, gregs, sizeof(gregs));
    __builtin_memcpy(uf.ucontextBytes + 296U, &uf.savedSigMask, sizeof(uf.savedSigMask));
}

/// @brief Stop `cur`'s thread group for fatal signal `sig` and switch away permanently.
/// @param cur Active user thread.
/// @param sig Fatal signal number.
[[noreturn]] void terminateForFatalSignal(victorios::sched::ThreadControlBlock* cur, int32_t sig) noexcept
{
    KernelState& st = kernelState();
    terminateThreadGroup(cur, 128LL + static_cast<int64_t>(sig));
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        next = st.scheduler.scheduleNextForCpu(currentCpuId());
    }
    switchToThread(cur, next);
    haltForever();
}

/// @brief Pop one deliverable pending signal and its action for `cur`.
/// @param cur Active user thread.
/// @param outInfo Output pending signal metadata.
/// @param outAct Output signal action configuration.
/// @return True when a deliverable signal was popped.
bool popNextDeliverableSignal(victorios::sched::ThreadControlBlock* cur, victorios::sys::PendingSigInfo& outInfo,
    victorios::sys::KernelSigAction& outAct) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
    victorios::sys::ProcessSignalTable& tbl = st.signalTables[cur->signalTableIdx];
    if (!tbl.popDeliverable(cur->sigPending, ~cur->sigMask, outInfo, cur->tid)) {
        return false;
    }
    outAct = tbl.getAction(outInfo.sig);
    return true;
}

/// @brief Stop `cur` in response to a stop signal such as `SIGSTOP` or `SIGTSTP`.
/// @param cur Active user thread.
/// @param fromInterrupt True when called from `deliverPendingSignalFromInterrupt`.
void stopThreadForSignal(victorios::sched::ThreadControlBlock* cur, bool fromInterrupt) noexcept
{
    KernelState& st      = kernelState();
    cur->stoppedBySignal = true;
    notifyParentSigchld(cur, 5);
    if (!fromInterrupt) {
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            (void)st.scheduler.blockThread(cur);
        }
        switchAfterIpcBlock(cur);
        return;
    }
    const uint64_t savedIrq                    = X86IrqPolicy::saveAndDisable();
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        (void)st.scheduler.blockThread(cur);
        next = st.scheduler.scheduleNextForCpu(currentCpuId());
    }
    switchToThread(cur, next);
    X86IrqPolicy::restore(savedIrq);
}

/// @brief Apply `SIGCONT` or stop-signal cancellation across threads in `signalTableIdx` (caller holds `schedLock`).
/// @param signalTableIdx Target process signal table index.
/// @param sig Delivered signal number.
/// @return Optional resumed leader thread for `CLD_CONTINUED` notification.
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

/// @brief Handle default disposition for `info.sig`; return true when delivery stops the thread.
/// @param cur Active user thread.
/// @param info Delivered signal metadata.
/// @param fromInterrupt True when called from interrupt return path.
/// @return True when delivery stopped the thread and the caller returns.
bool handleDefaultSignalDisposition(
    victorios::sched::ThreadControlBlock* cur, const victorios::sys::PendingSigInfo& info, bool fromInterrupt) noexcept
{
    if (victorios::sys::ProcessSignalTable::defaultStops(info.sig)) {
        stopThreadForSignal(cur, fromInterrupt);
        return true;
    }
    if (info.sig == victorios::sys::kSigNumCont) {
        wakeThreadsForSignal(cur->signalTableIdx, victorios::sys::kSigNumCont);
        return false;
    }
    if (victorios::sys::ProcessSignalTable::defaultTerminates(info.sig)) {
        terminateForFatalSignal(cur, info.sig);
    }
    return false;
}

/// @brief Save or defer outgoing user thread `FPU` state before switching away on SMP.
/// @param cpuId Current logical CPU index.
/// @param prev Outgoing thread.
/// @param next Incoming thread.
void saveOutgoingFpuIfNeeded(uint32_t cpuId, victorios::sched::ThreadControlBlock* prev,
    const victorios::sched::ThreadControlBlock* next) noexcept
{
    KernelState& st = kernelState();
    if ((__atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE) <= 1U) || !prev->isUser || prev->isProtectedServer
        || (__atomic_load_n(&st.cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE) != prev)) {
        return;
    }
    if (next->isProtectedServer && (prev->state == victorios::sched::ThreadState::Blocked)) {
        prev->fpuOwnerCpu = static_cast<int8_t>(cpuId);
        setCr0Ts();
        return;
    }
    clearCr0Ts();
    asm volatile("fxsave64 %0" : "=m"(prev->fxState));
    prev->hasFxState  = true;
    prev->fpuOwnerCpu = static_cast<signed char>(-1);
    __atomic_store_n(&st.cpuFpuOwner[cpuId], nullptr, __ATOMIC_RELEASE);
    setCr0Ts();
}

/// @brief Interrupt a single blocked thread when an unmasked signal arrives (caller holds `schedLock`).
/// @param t Blocked thread to inspect.
/// @param sig Signal number.
/// @param bit Signal bitmask.
/// @return True when `t` satisfied a `sigwait` and the loop stops.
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
            t->exitCode = exitCode;
            t->state    = victorios::sched::ThreadState::Exited;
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

/// @brief Fill a `UserSignalFrame` structure from `act`, `sigInfo`, `regs`, and `cur`.
/// @param cur Target thread.
/// @param sigInfo Delivered signal metadata.
/// @param act Installed signal action.
/// @param regs Saved register snapshot.
/// @param outFrame Output `UserSignalFrame`.
void fillUserSignalFrame(const victorios::sched::ThreadControlBlock* cur, const victorios::sys::PendingSigInfo& sigInfo,
    const victorios::sys::KernelSigAction& act, const SignalSavedRegs& regs,
    victorios::sys::UserSignalFrame& outFrame) noexcept
{
    outFrame.restorerAddr      = act.restorer;
    outFrame.r15               = regs.r15;
    outFrame.r14               = regs.r14;
    outFrame.r13               = regs.r13;
    outFrame.r12               = regs.r12;
    outFrame.r11               = regs.r11;
    outFrame.r10               = regs.r10;
    outFrame.r9                = regs.r9;
    outFrame.r8                = regs.r8;
    outFrame.rbp               = regs.rbp;
    outFrame.rdi               = regs.rdi;
    outFrame.rsi               = regs.rsi;
    outFrame.rdx               = regs.rdx;
    outFrame.rcx               = regs.rcx;
    outFrame.rbx               = regs.rbx;
    outFrame.rax               = regs.rax;
    outFrame.rip               = regs.rip;
    outFrame.rflags            = regs.rflags;
    outFrame.rsp               = regs.rsp;
    outFrame.savedSigMask      = cur->inSigSuspend ? cur->sigSuspendSavedMask : cur->sigMask;
    outFrame.savedInSigSuspend = cur->inSigSuspend ? 1ULL : 0ULL;
    populateSignalContextBytes(outFrame, sigInfo, regs);
}

/// @brief Apply post-delivery signal mask and `SA_RESETHAND` updates on `cur`.
/// @param cur Target thread.
/// @param sigInfo Delivered signal metadata.
/// @param act Installed signal action.
void applyDeliveredSignalMask(victorios::sched::ThreadControlBlock* cur, const victorios::sys::PendingSigInfo& sigInfo,
    const victorios::sys::KernelSigAction& act) noexcept
{
    cur->inSigSuspend = false;
    cur->sigMask      = (cur->sigMask | act.mask)
        & ~(victorios::sys::signalBit(victorios::sys::kSigNumKill)
            | victorios::sys::signalBit(victorios::sys::kSigNumStop));
    if ((act.flags & victorios::sys::kSigFlagNoDefer) == 0U) {
        cur->sigMask |= victorios::sys::signalBit(sigInfo.sig);
    }
    if (((act.flags & victorios::sys::kSigFlagResetHand) != 0U) && (cur->signalTableIdx < kMaxSignalTables)) {
        victorios::sys::KernelSigAction resetAct { };
        victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
        (void)kernelState().signalTables[cur->signalTableIdx].setAction(sigInfo.sig, resetAct);
    }
}

/// @brief Pop the next handler-bound signal, processing ignored and default dispositions internally.
/// @param cur Active user thread.
/// @param fromInterrupt True when called from interrupt return path.
/// @param outInfo Output signal metadata for a user handler.
/// @param outAct Output signal action for a user handler.
/// @return True when a user signal handler runs next.
bool selectUserSignalHandler(victorios::sched::ThreadControlBlock* cur, bool fromInterrupt,
    victorios::sys::PendingSigInfo& outInfo, victorios::sys::KernelSigAction& outAct) noexcept
{
    for (;;) {
        if (!popNextDeliverableSignal(cur, outInfo, outAct)) {
            return false;
        }
        if (outAct.handler == victorios::sys::kSigActionIgnore) {
            continue;
        }
        if (outAct.handler == victorios::sys::kSigActionDefault) {
            if (handleDefaultSignalDisposition(cur, outInfo, fromInterrupt)) {
                return false;
            }
            continue;
        }
        return true;
    }
}

} // namespace

/// @brief Release the outgoing thread's `onCpu` flag once safely off its kernel stack.
void finishContextSwitch() noexcept
{
    KernelState& st                                = kernelState();
    const uint32_t cpuId                           = currentCpuId();
    victorios::sched::ThreadControlBlock* released = st.cpuPendingRelease[cpuId];
    if (released != nullptr) {
        st.cpuPendingRelease[cpuId] = nullptr;
        __atomic_store_n(&released->onCpu, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    }
}

/// @brief Switch TSS rsp0, per-CPU stack, CR3, GS/FS base, lazy `FPU`, and CPU context.
void switchToThread(victorios::sched::ThreadControlBlock* prev, victorios::sched::ThreadControlBlock* next) noexcept
{
    if ((prev == nullptr) || (next == nullptr) || (next == prev)) {
        return;
    }
    KernelState& st         = kernelState();
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    const uint32_t cpuId    = currentCpuId();
    saveOutgoingFpuIfNeeded(cpuId, prev, next);
    if ((cpuId != 0U) && next->isUser) {
        __atomic_fetch_add(&st.apUserSwitches, 1ULL, __ATOMIC_RELAXED);
    }
    st.cpuPendingRelease[cpuId] = (!prev->isCpuIdle) ? prev : nullptr;
    if (next->kernelStackTop != 0ULL) {
        st.cpuTss[cpuId].rsp0      = next->kernelStackTop;
        st.perCpu[cpuId].kernelRsp = next->kernelStackTop;
    }
    switchAddressSpaceIfNeeded(next->pml4Physical, next->pcid);
    if (next->isUser) {
        writeFsBaseIfNeeded(next->fsBase);
    }
    activateFpuForThread(cpuId, next);
    switchContext(&prev->savedRsp, next->savedRsp);
    finishContextSwitch();
    X86IrqPolicy::restore(savedIrq);
}

/// @brief Yield to the next runnable thread after blocking inside a system call.
void switchAfterIpcBlock(victorios::sched::ThreadControlBlock* cur, bool voluntaryYield) noexcept
{
    KernelState& st                            = kernelState();
    const uint64_t savedIrq                    = X86IrqPolicy::saveAndDisable();
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        next = st.scheduler.scheduleNextForCpu(currentCpuId(), voluntaryYield);
    }
    if ((next != nullptr) && (next != cur)) {
        switchToThread(cur, next);
    }
    X86IrqPolicy::restore(savedIrq);
}

/// @brief Ring-0 bootstrap wrapper preparing MSRs and `sysretq` state for a forked child thread.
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
    writeMsr(victorios::abi::kMsrGsBase, 0ULL);
    writeMsr(victorios::abi::kMsrKernelGsBase, ptrToAddr(&st.perCpu[cpuId]));
    st.cpuActiveFsBase[cpuId]      = thread->fsBase;
    st.cpuActiveFsBaseValid[cpuId] = true;
    enterUserspace(thread->userEntry, thread->userStackTop, thread->fsBase);
}

/// @brief Release any dynamic `forkSlotUsed` entry matching `tid` (caller holds `signalLock`).
void releaseForkSlotByTidUnlocked(uint64_t tid) noexcept
{
    KernelState& st = kernelState();
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        if (st.forkSlotUsed[i] && (st.forkThreads[i].tid == tid)) {
            st.forkSlotUsed[i] = false;
            return;
        }
    }
}

/// @brief Release any dynamic `forkSlotUsed` entry matching `tid` under `signalLock`.
void releaseForkSlotByTid(uint64_t tid) noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
    releaseForkSlotByTidUnlocked(tid);
}

/// @brief Allocate and initialise a fresh per-process signal table (caller holds `signalLock`).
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
    return 0U;
}

/// @brief Allocate and initialise a fresh per-process signal table under `signalLock`.
uint32_t allocateSignalTable() noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
    return allocateSignalTableUnlocked();
}

/// @brief Wake a parent thread blocked in `WaitTid` for `childTid` (caller holds `schedLock`).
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
        victorios::sys::PendingSigInfo chld { };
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
                victorios::sys::PendingSigInfo chld { };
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
    if (parentSigIdx < kMaxSignalTables) {
        wakeThreadsForSignal(parentSigIdx, victorios::sys::kSigNumChld);
    }
}

/// @brief Construct a Ring-3 signal handler frame on the target stack.
bool setupUserSignalFrame(victorios::sched::ThreadControlBlock* cur, const victorios::sys::PendingSigInfo& sigInfo,
    const victorios::sys::KernelSigAction& act, const SignalSavedRegs& regs, SignalFrameOut& out) noexcept
{
    if ((cur == nullptr) || !victorios::abi::isCanonicalUserAddress(act.handler)
        || !victorios::abi::isCanonicalUserAddress(act.restorer)) {
        return false;
    }
    const uint64_t frameAddr = victorios::sys::ProcessSignalTable::computeSignalFrameAddr(
        regs.rsp, cur->altStackBase, cur->altStackSize, cur->altStackFlags, act.flags);
    if ((frameAddr == 0ULL)
        || !ensureUserPagesWritable(cur->pml4Physical, frameAddr, sizeof(victorios::sys::UserSignalFrame))) {
        return false;
    }
    const uint32_t prevAltFlags = cur->altStackFlags;
    const uint32_t prevAltDepth = cur->altStackDepth;
    const bool usesAltStack     = victorios::sys::isFrameOnAltStack(
        frameAddr, cur->altStackBase, cur->altStackSize, cur->altStackFlags, act.flags);
    if (usesAltStack) {
        cur->altStackFlags |= victorios::sys::kAltStackOnStack;
        ++cur->altStackDepth;
    }

    victorios::sys::UserSignalFrame localUf { };
    fillUserSignalFrame(cur, sigInfo, act, regs, localUf);
    if (!copyToUserObj(frameAddr, localUf)) {
        cur->altStackFlags = prevAltFlags;
        cur->altStackDepth = prevAltDepth;
        return false;
    }
    applyDeliveredSignalMask(cur, sigInfo, act);
    out.frameAddr = frameAddr;
    out.infoAddr  = frameAddr + offsetof(victorios::sys::UserSignalFrame, sigInfoBytes);
    out.uctxAddr  = frameAddr + offsetof(victorios::sys::UserSignalFrame, ucontextBytes);
    return true;
}

/// @brief Deliver any pending unmasked signal when returning from a syscall.
void deliverPendingSignalFromSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& ioRax) noexcept
{
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return;
    }
    KernelState& st         = kernelState();
    const uint64_t fastPend = __atomic_load_n(&cur->sigPending, __ATOMIC_RELAXED)
        | st.signalTables[cur->signalTableIdx].processPendingMaskAtomic();
    if ((fastPend & ~__atomic_load_n(&cur->sigMask, __ATOMIC_RELAXED)) == 0ULL) {
        return;
    }
    victorios::sys::PendingSigInfo info { };
    victorios::sys::KernelSigAction act { };
    if (!selectUserSignalHandler(cur, false, info, act)) {
        if (cur->inSigSuspend) {
            cur->sigMask      = cur->sigSuspendSavedMask;
            cur->inSigSuspend = false;
        }
        return;
    }
    const SignalSavedRegs regs { static_cast<uint64_t>(ioRax), frame->rbx, frame->userRip, frame->arg2, frame->arg1,
        frame->arg0, frame->rbp, frame->arg4, frame->arg5, frame->arg3, frame->userRflags, frame->r12, frame->r13,
        frame->r14, frame->r15, frame->userRip, frame->userRflags, frame->userRsp };
    SignalFrameOut out { };
    if (!setupUserSignalFrame(cur, info, act, regs, out)) {
        terminateForFatalSignal(cur, victorios::sys::kSigNumSegv);
    }
    frame->userRip = act.handler;
    frame->userRsp = out.frameAddr;
    frame->arg0    = static_cast<uint64_t>(info.sig);
    frame->arg1    = (act.flags & victorios::sys::kSigFlagSigInfo) != 0U ? out.infoAddr : 0ULL;
    frame->arg2    = (act.flags & victorios::sys::kSigFlagSigInfo) != 0U ? out.uctxAddr : 0ULL;
    ioRax          = 0LL;
}

/// @brief Deliver any pending unmasked signal when returning from an interrupt.
void deliverPendingSignalFromInterrupt(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser || ((frame->cs & 3ULL) != 3ULL) || (cur->signalTableIdx >= kMaxSignalTables)) {
        return;
    }
    victorios::sys::PendingSigInfo info { };
    victorios::sys::KernelSigAction act { };
    if (!selectUserSignalHandler(cur, true, info, act)) {
        return;
    }
    const SignalSavedRegs regs { frame->rax, frame->rbx, frame->rcx, frame->rdx, frame->rsi, frame->rdi, frame->rbp,
        frame->r8, frame->r9, frame->r10, frame->r11, frame->r12, frame->r13, frame->r14, frame->r15, frame->rip,
        frame->rflags, frame->rsp };
    SignalFrameOut out { };
    if (!setupUserSignalFrame(cur, info, act, regs, out)) {
        terminateForFatalSignal(cur, victorios::sys::kSigNumSegv);
    }
    frame->rip = act.handler;
    frame->rsp = out.frameAddr;
    frame->rdi = static_cast<uint64_t>(info.sig);
    frame->rsi = (act.flags & victorios::sys::kSigFlagSigInfo) != 0U ? out.infoAddr : 0ULL;
    frame->rdx = (act.flags & victorios::sys::kSigFlagSigInfo) != 0U ? out.uctxAddr : 0ULL;
}

} // namespace victorios::kernel

/// @brief Stop the current kernel thread and switch to the next runnable thread.
/// @param exitCode Exit status recorded for the terminating thread.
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
