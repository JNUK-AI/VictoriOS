#include "KernelDeclarations.hpp"

namespace victorios::kernel {

namespace {

/// @brief Populate the POSIX `siginfo_t` and `ucontext_t` byte arrays inside `uf`.
/// @param uf Target user signal frame structure.
/// @param info Delivered signal metadata.
/// @param regs Saved general-purpose and control registers.
/// @satisfies VICTORIOS-SMP-001-08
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

} // namespace

/// @brief Stop `cur`'s thread group for fatal signal `sig` and switch away permanently.
/// @satisfies VICTORIOS-SMP-001-08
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

namespace {

/// @brief Pop one deliverable pending signal and its action for `cur`.
/// @param cur Active user thread.
/// @param outInfo Output pending signal metadata.
/// @param outAct Output signal action configuration.
/// @return True when a deliverable signal was popped.
/// @satisfies VICTORIOS-SMP-001-08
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
/// @satisfies VICTORIOS-SMP-001-08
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

/// @brief Handle default disposition for `info.sig`; return true when delivery stops the thread.
/// @param cur Active user thread.
/// @param info Delivered signal metadata.
/// @param fromInterrupt True when called from interrupt return path.
/// @return True when delivery stopped the thread and the caller returns.
/// @satisfies VICTORIOS-SMP-001-08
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
/// @satisfies VICTORIOS-SMP-001-08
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
    asm volatile("fxsave64 %0" : "=m"(prev->fxState) : : "memory");
    __atomic_store_n(&prev->hasFxState, true, __ATOMIC_RELEASE);
    __atomic_store_n(&prev->fpuOwnerCpu, static_cast<signed char>(-1), __ATOMIC_RELEASE);
    __atomic_store_n(&st.cpuFpuOwner[cpuId], nullptr, __ATOMIC_RELEASE);
    setCr0Ts();
}

/// @brief Fill a `UserSignalFrame` structure from `act`, `sigInfo`, `regs`, and `cur`.
/// @param cur Target thread.
/// @param sigInfo Delivered signal metadata.
/// @param act Installed signal action.
/// @param regs Saved register snapshot.
/// @param outFrame Output `UserSignalFrame`.
/// @satisfies VICTORIOS-SMP-001-08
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
/// @satisfies VICTORIOS-SMP-001-08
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
        victorios::sys::KernelSigAction resetAct {};
        victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort signal or scheduler notification
        (void)kernelState().signalTables[cur->signalTableIdx].setAction(sigInfo.sig, resetAct);
    }
}

/// @brief Pop the next handler-bound signal, processing ignored and default dispositions internally.
/// @param cur Active user thread.
/// @param fromInterrupt True when called from interrupt return path.
/// @param outInfo Output signal metadata for a user handler.
/// @param outAct Output signal action for a user handler.
/// @return True when a user signal handler runs next.
/// @satisfies VICTORIOS-SMP-001-08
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
/// @satisfies VICTORIOS-SMP-001-08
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

namespace {

/// @brief Check whether `rsp` lies inside a guarded `IST` stack's usable range.
/// @param stack Per-CPU guarded `IST` stack instance.
/// @param rsp Current Ring-0 stack pointer.
/// @return True when `rsp` falls within `[guardAddr, top]`.
/// @satisfies VICTORIOS-SMP-001-17
template <size_t UsableBytes> bool isRspInGuardedStack(const GuardedStack<UsableBytes>& stack, uint64_t rsp) noexcept
{
    const uint64_t low  = stack.guardAddr();
    const uint64_t high = stack.top();
    return (rsp >= low) && (rsp <= high);
}

/// @brief Return true when `rsp` lies inside any per-CPU shared `IST` stack for `cpuId`.
/// @param cpuId Current logical CPU index.
/// @param rsp Current Ring-0 stack pointer.
/// @return True when switching now would persist a shared `IST` stack pointer.
/// @satisfies VICTORIOS-SMP-001-17
bool isRspOnPerCpuIstStack(uint32_t cpuId, uint64_t rsp) noexcept
{
    if (cpuId >= victorios::smp::kMaxSmpCpus) {
        return false;
    }
    const KernelBssStorage& bss = kernelBss();
    return isRspInGuardedStack(bss.cpuIst1Stacks[cpuId], rsp) || isRspInGuardedStack(bss.cpuIst2Stacks[cpuId], rsp)
        || isRspInGuardedStack(bss.cpuIst3Stacks[cpuId], rsp) || isRspInGuardedStack(bss.cpuIst4Stacks[cpuId], rsp);
}

} // namespace

/// @brief Switch TSS rsp0, per-CPU stack, CR3, GS/FS base, lazy `FPU`, and CPU context with `IF=0`.
/// @satisfies VICTORIOS-SMP-001-17
void switchToThreadPreDisabled(
    victorios::sched::ThreadControlBlock* prev, victorios::sched::ThreadControlBlock* next) noexcept
{
    if ((prev == nullptr) || (next == nullptr) || (next == prev)) {
        return;
    }
    KernelState& st      = kernelState();
    const uint32_t cpuId = currentCpuId();
    uint64_t curRsp      = 0ULL;
    asm volatile("mov %%rsp, %0" : "=r"(curRsp));
    if (isRspOnPerCpuIstStack(cpuId, curRsp)) {
        haltForever();
    }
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
}

/// @brief Switch TSS rsp0, per-CPU stack, CR3, GS/FS base, lazy `FPU`, and CPU context.
/// @satisfies VICTORIOS-SMP-001-17
void switchToThread(victorios::sched::ThreadControlBlock* prev, victorios::sched::ThreadControlBlock* next) noexcept
{
    if ((prev == nullptr) || (next == nullptr) || (next == prev)) {
        return;
    }
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    switchToThreadPreDisabled(prev, next);
    X86IrqPolicy::restore(savedIrq);
}

/// @brief Yield to the next runnable thread after blocking inside a system call.
/// @satisfies VICTORIOS-SMP-001-17
void switchAfterIpcBlock(victorios::sched::ThreadControlBlock* cur, bool voluntaryYield) noexcept
{
    KernelState& st                            = kernelState();
    const uint64_t savedIrq                    = X86IrqPolicy::saveAndDisable();
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
        next = st.scheduler.scheduleNextForCpu(currentCpuId(), voluntaryYield);
    }
    if ((next != nullptr) && (next != cur)) {
        switchToThreadPreDisabled(cur, next);
    }
    X86IrqPolicy::restore(savedIrq);
}

/// @brief Construct a Ring-3 signal handler frame on the target stack.
/// @satisfies VICTORIOS-SMP-001-17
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

    victorios::sys::UserSignalFrame localUf {};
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
/// @satisfies VICTORIOS-SMP-001-17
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
    if (cur->edacStepCount > 0U) {
        if (!resealThreadEdacStepWindow(cur)) {
            frame->userRflags &= ~(1ULL << 8U);
        }
    }
    victorios::sys::PendingSigInfo info {};
    victorios::sys::KernelSigAction act {};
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
    SignalFrameOut out {};
    if (!setupUserSignalFrame(cur, info, act, regs, out)) {
        terminateForFatalSignal(cur, victorios::sys::kSigNumSegv);
    }
    frame->userRip = act.handler;
    frame->userRsp = out.frameAddr;
    frame->userRflags &= ~0x500ULL;
    frame->arg0 = static_cast<uint64_t>(info.sig);
    frame->arg1 = (act.flags & victorios::sys::kSigFlagSigInfo) != 0U ? out.infoAddr : 0ULL;
    frame->arg2 = (act.flags & victorios::sys::kSigFlagSigInfo) != 0U ? out.uctxAddr : 0ULL;
    ioRax       = 0LL;
}

/// @brief Deliver any pending unmasked signal when returning from an interrupt.
/// @satisfies VICTORIOS-SMP-001-17
void deliverPendingSignalFromInterrupt(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser || ((frame->cs & 3ULL) != 3ULL) || (cur->signalTableIdx >= kMaxSignalTables)) {
        return;
    }
    victorios::sys::PendingSigInfo info {};
    victorios::sys::KernelSigAction act {};
    if (!selectUserSignalHandler(cur, true, info, act)) {
        return;
    }
    if (cur->edacStepCount > 0U) {
        const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
        asm volatile("sti" : : : "memory");
        const bool hadTf = resealThreadEdacStepWindow(cur);
        X86IrqPolicy::restore(savedIrq);
        if (!hadTf) {
            frame->rflags &= ~(1ULL << 8U);
        }
    }
    const SignalSavedRegs regs { frame->rax, frame->rbx, frame->rcx, frame->rdx, frame->rsi, frame->rdi, frame->rbp,
        frame->r8, frame->r9, frame->r10, frame->r11, frame->r12, frame->r13, frame->r14, frame->r15, frame->rip,
        frame->rflags, frame->rsp };
    SignalFrameOut out {};
    if (!setupUserSignalFrame(cur, info, act, regs, out)) {
        terminateForFatalSignal(cur, victorios::sys::kSigNumSegv);
    }
    frame->rip = act.handler;
    frame->rsp = out.frameAddr;
    frame->rflags &= ~0x500ULL;
    frame->rdi = static_cast<uint64_t>(info.sig);
    frame->rsi = (act.flags & victorios::sys::kSigFlagSigInfo) != 0U ? out.infoAddr : 0ULL;
    frame->rdx = (act.flags & victorios::sys::kSigFlagSigInfo) != 0U ? out.uctxAddr : 0ULL;
}

} // namespace victorios::kernel

/// @brief Assembly-callable wrapper releasing the outgoing thread's `onCpu` flag.
/// @satisfies VICTORIOS-SMP-001-17
extern "C" void finishContextSwitchAsm() noexcept
{
    victorios::kernel::finishContextSwitch();
}
