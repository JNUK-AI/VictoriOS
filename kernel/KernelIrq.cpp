#include "KernelDeclarations.hpp"

namespace victorios::kernel {

namespace {

/// @brief Advance all active process interval timers for one monotonic timer tick.
/// @param ticks Current monotonic kernel timer tick count.
/// @satisfies VICTORIOS-SMP-001-07
void tickProcessItimers(uint64_t ticks) noexcept
{
    KernelState& st = kernelState();
    for (uint32_t s = 0U; s < static_cast<uint32_t>(kMaxSignalTables); ++s) {
        bool used = false;
        {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            used = st.signalTableUsed[s];
        }
        if (!used) {
            continue;
        }
        uint64_t cpuUser  = 0ULL;
        uint64_t cpuTotal = 0ULL;
        sumCpuTicksForSignalTable(s, cpuUser, cpuTotal);
        uint64_t firedItimers = 0ULL;
        int32_t itimerSigs[victorios::sys::kItimerCount] {};
        {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            if (st.signalTableUsed[s]) {
                firedItimers = st.signalTables[s].tickItimerMask(ticks, cpuUser, cpuTotal);
                for (size_t w = 0U; w < victorios::sys::kItimerCount; ++w) {
                    itimerSigs[w] = st.signalTables[s].itimerSignal(w);
                }
            }
        }
        for (size_t w = 0U; w < victorios::sys::kItimerCount; ++w) {
            if ((firedItimers & (1ULL << w)) != 0ULL) {
                wakeThreadsForSignal(s, itimerSigs[w]);
            }
        }
    }
}

/// @brief Wake any blocked threads whose sleep deadline expired by `ticks` (caller holds `schedLock`).
/// @param ticks Current monotonic kernel timer tick count.
/// @satisfies VICTORIOS-SMP-001-07
void wakeExpiredSleepersUnlocked(uint64_t ticks) noexcept
{
    KernelState& st     = kernelState();
    const size_t tcount = st.scheduler.threadCount();
    for (size_t i = 0U; i < tcount; ++i) {
        victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
        if ((t != nullptr) && (t->state == victorios::sched::ThreadState::Blocked) && (t->sleepDeadlineTick != 0ULL)
            && (ticks >= t->sleepDeadlineTick)) {
            t->wakeTimedOut      = true;
            t->futexKey          = 0ULL;
            t->waitingIrq        = false;
            t->sleepDeadlineTick = 0ULL;
            (void)st.scheduler.wakeThread(t->tid);
        }
    }
}

/// @brief Charge one timer tick to the active thread running on `cpuId`.
/// @param cpuId Executing logical CPU index.
/// @param fromUser True when the interrupt interrupted Ring-3 execution.
/// @satisfies VICTORIOS-SMP-001-07
void chargeTimerTick(uint32_t cpuId, bool fromUser) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    victorios::sched::ThreadControlBlock* active = st.scheduler.currentThreadForCpu(cpuId);
    if (active == nullptr) {
        return;
    }
    if (fromUser) {
        active->userTicks = active->userTicks + 1ULL;
    } else {
        active->sysTicks = active->sysTicks + 1ULL;
    }
}

/// @brief Return true when the bootstrap core must return immediately to service failover or respawn.
/// @param cpuId Executing logical CPU index.
/// @param outPrev Current thread being interrupted.
/// @return True when `drvFailoverPending` or `drvRespawnPending` requires BSP service.
/// @satisfies VICTORIOS-REDUND-004-10
static bool shouldPreemptForDrvFailover(uint32_t cpuId, const victorios::sched::ThreadControlBlock* outPrev) noexcept
{
    const KernelState& st       = kernelState();
    const BlkStandbyStorage& bs = kernelBss().blkStandby;
    return (cpuId == 0U) && (outPrev != &st.bootstrapThread)
        && ((__atomic_load_n(&st.drvFailoverPending, __ATOMIC_ACQUIRE) != 0U)
            || (__atomic_load_n(&st.drvRespawnPending, __ATOMIC_ACQUIRE) != 0U)
            || (__atomic_load_n(&bs.failoverPending, __ATOMIC_ACQUIRE) != 0U)
            || (__atomic_load_n(&bs.respawnPending, __ATOMIC_ACQUIRE) != 0U)
            || (__atomic_load_n(&st.votedNetPendingQuarantineMask, __ATOMIC_ACQUIRE) != 0U)
            || (__atomic_load_n(&st.votedVfsPendingQuarantineMask, __ATOMIC_ACQUIRE) != 0U));
}

/// @brief Select outgoing and incoming threads for timer preemption on `cpuId`.
/// @param cpuId Executing logical CPU index.
/// @param fromUser True when the interrupt interrupted Ring-3 execution.
/// @param outPrev Output outgoing thread pointer.
/// @param outNext Output incoming thread pointer.
/// @satisfies VICTORIOS-SMP-001-07
void selectTimerPreemption(uint32_t cpuId, bool fromUser, victorios::sched::ThreadControlBlock*& outPrev,
    victorios::sched::ThreadControlBlock*& outNext) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    if (cpuId == 0U) {
        wakeExpiredSleepersUnlocked(__atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED));
    }
    const bool canPreempt
        = (cpuId == 0U) ? st.preemptEnabled : (__atomic_load_n(&st.apSchedulingEnabled, __ATOMIC_ACQUIRE) != 0U);
    if (!canPreempt) {
        return;
    }
    outPrev = st.scheduler.currentThreadForCpu(cpuId);
    if (outPrev == nullptr) {
        return;
    }
    const bool userPreempt = outPrev->isUser && fromUser;
    const bool kernPreempt = !outPrev->isUser && ((cpuId == 0U) || !outPrev->isCpuIdle);
    if (userPreempt || kernPreempt) {
        outNext = shouldPreemptForDrvFailover(cpuId, outPrev) ? st.scheduler.preemptToIdleOnCpu(0U)
                                                              : st.scheduler.scheduleNextForCpu(cpuId);
    }
}

/// @brief Handle the periodic Local Advanced Programmable Interrupt Controller (`LAPIC`) timer interrupt on vector 32.
/// @param frame Saved interrupt stack frame.
/// @satisfies VICTORIOS-SMP-001-07
void handleTimerInterrupt(victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    KernelState& st      = kernelState();
    const uint32_t cpuId = currentCpuId();
    const bool fromUser  = (frame->cs & 3ULL) == 3ULL;
    chargeTimerTick(cpuId, fromUser);
    st.lapic.sendEndOfInterrupt();
    if (cpuId == 0U) {
        const uint64_t ticks = __atomic_add_fetch(&st.timerTicks, 1ULL, __ATOMIC_RELAXED);
        publishVdsoClock(ticks);
        mixInterruptJitter();
        tickProcessItimers(ticks);
        edacScrubTick();
        redundancyHeartbeatTick(ticks);
    }

    victorios::sched::ThreadControlBlock* prev = nullptr;
    victorios::sched::ThreadControlBlock* next = nullptr;
    selectTimerPreemption(cpuId, fromUser, prev, next);
    if ((prev != nullptr) && (next != nullptr)) {
        switchToThread(prev, next);
        if (prev->isUser && fromUser) {
            deliverPendingSignalFromInterrupt(prev, frame);
        }
    }
}

/// @brief Handle a cross-CPU `TLB` shootdown IPI.
/// @satisfies VICTORIOS-SMP-001-07
void handleTlbShootdownIpi() noexcept
{
    KernelState& st                            = kernelState();
    constexpr uint64_t kFullFlushPageThreshold = 32ULL;
    uint64_t targetAddr                        = 0ULL;
    uint64_t pageCount                         = 0ULL;
    uint64_t targetCr3                         = 0ULL;
    uint64_t gen                               = 0ULL;
    if (st.tlbShootdown.targetRangeGen(targetAddr, pageCount, targetCr3, gen)) {
        const uint32_t selfCpu = currentCpuId();
        const bool clearAll    = (targetCr3 == 0ULL) || (targetCr3 == st.kernelPml4Phys);
        for (size_t p = 1U; p < kTrackedPcidCount; ++p) {
            if (clearAll || (__atomic_load_n(&st.cpuPcidCr3[selfCpu][p], __ATOMIC_SEQ_CST) == targetCr3)) {
                __atomic_store_n(&st.cpuPcidCr3[selfCpu][p], 0ULL, __ATOMIC_SEQ_CST);
            }
        }
        uint64_t cr3 = 0ULL;
        asm volatile("mov %%cr3, %0" : "=r"(cr3));
        const uint64_t pureCr3 = cr3 & ~0xFFFULL & ~(1ULL << 63U);
        const bool canInvlpg
            = (targetAddr != 0ULL) && (pageCount < kFullFlushPageThreshold) && (clearAll || (pureCr3 == targetCr3));
        if (!canInvlpg) {
            cr3 &= ~(1ULL << 63U);
            asm volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
        } else {
            for (uint64_t i = 0ULL; i < pageCount; ++i) {
                asm volatile("invlpg (%0)" : : "r"(targetAddr + i * victorios::mm::kPageSize4K) : "memory");
            }
        }
        (void)st.tlbShootdown.acknowledgeGen(selfCpu, gen);
    }
    st.lapic.sendEndOfInterrupt();
}

/// @brief Handle a lazy `FPU`/`SSE` `#NM` device-not-available exception.
/// @satisfies VICTORIOS-SMP-001-07
void handleDeviceNotAvailable() noexcept
{
    KernelState& st                           = kernelState();
    const uint32_t cpuId                      = currentCpuId();
    victorios::sched::ThreadControlBlock* cur = st.scheduler.currentThreadForCpu(cpuId);
    clearCr0Ts();
    victorios::sched::ThreadControlBlock* owner = __atomic_load_n(&st.cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE);
    if ((owner != nullptr) && (owner != cur) && owner->isUser) {
        asm volatile("fxsave64 %0" : "=m"(owner->fxState) : : "memory");
        __atomic_store_n(&owner->hasFxState, true, __ATOMIC_RELEASE);
        __atomic_store_n(&owner->fpuOwnerCpu, static_cast<signed char>(-1), __ATOMIC_RELEASE);
    }
    if ((cur != nullptr) && cur->isUser) {
        if (__atomic_load_n(&cur->hasFxState, __ATOMIC_ACQUIRE)) {
            asm volatile("fxrstor64 %0" : : "m"(cur->fxState) : "memory");
        } else {
            victorios::mm::zeroizeFxState(cur->fxState);
            asm volatile("fxrstor64 %0" : : "m"(cur->fxState) : "memory");
        }
        __atomic_store_n(&cur->fpuOwnerCpu, static_cast<int8_t>(cpuId), __ATOMIC_RELEASE);
        __atomic_store_n(&st.cpuFpuOwner[cpuId], cur, __ATOMIC_RELEASE);
    } else {
        __atomic_store_n(&st.cpuFpuOwner[cpuId], nullptr, __ATOMIC_RELEASE);
    }
}

/// @brief Handle a reschedule inter-processor interrupt.
/// @param frame Saved interrupt stack frame.
/// @satisfies VICTORIOS-SMP-001-07
void handleRescheduleIpi(const victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    KernelState& st      = kernelState();
    const uint32_t cpuId = currentCpuId();
    __atomic_fetch_add(&st.cpuRescheduleIpiCount[cpuId], 1ULL, __ATOMIC_RELEASE);
    st.lapic.sendEndOfInterrupt();
    if ((frame->cs & 3ULL) != 3ULL) {
        return;
    }
    victorios::sched::ThreadControlBlock* prev = nullptr;
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        prev = st.scheduler.currentThreadForCpu(cpuId);
        if ((prev != nullptr) && !prev->isCpuIdle
            && ((prev->state == victorios::sched::ThreadState::Exited)
                || st.scheduler.hasHigherPriorityReadyOnCpu(cpuId, prev))) {
            next = st.scheduler.scheduleNextForCpu(cpuId);
        }
    }
    if ((prev != nullptr) && (next != nullptr) && (next != prev)) {
        switchToThread(prev, next);
    }
}

/// @brief Handle an IOAPIC hardware device interrupt and wake waiting driver threads.
/// @param vector Hardware interrupt vector in `[kVectorIrqBase, kVectorIrqBase + kMaxIoApicIrqs)`.
/// @satisfies VICTORIOS-SMP-001-07
void handleHardwareIrq(uint64_t vector) noexcept
{
    KernelState& st    = kernelState();
    const uint32_t gsi = static_cast<uint32_t>(vector - victorios::arch::x86_64::kVectorIrqBase);
    mixInterruptJitter();
    {
        victorios::smp::ScopedLockGuard ioGuard(st.ioApicLock);
        const bool isMsi = (gsi < 64U) && ((st.msiAllocatedMask & (1ULL << gsi)) != 0ULL);
        if (st.ioApicReady && !isMsi) {
            (void)st.ioApic.maskGsi(gsi);
        }
        __atomic_fetch_add(&st.irqPendingCount[gsi], 1ULL, __ATOMIC_RELEASE);
        st.irqTotalCount[gsi] = st.irqTotalCount[gsi] + 1ULL;
    }
    st.lapic.sendEndOfInterrupt();
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const size_t tcount = st.scheduler.threadCount();
        for (size_t i = 0U; i < tcount; ++i) {
            victorios::sched::ThreadControlBlock* t = st.scheduler.threadAt(i);
            if ((t != nullptr) && (t->state == victorios::sched::ThreadState::Blocked) && t->waitingIrq
                && (t->waitingIrqGsi == gsi)) {
                t->waitingIrq        = false;
                t->sleepDeadlineTick = 0ULL;
                (void)st.scheduler.wakeThread(t->tid);
            }
        }
    }
}

/// @brief Handle a synchronous CPU exception raised while executing Ring-3 code.
/// @param frame Saved interrupt stack frame.
/// @return True when handled by signal delivery or thread termination.
/// @satisfies VICTORIOS-SMP-001-07
bool handleUserCpuException(victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    int32_t sig  = 0;
    int32_t code = 0;
    if (!victorios::sys::mapUserExceptionToSignal(frame->vector, sig, code)) {
        return false;
    }
    KernelState& st = kernelState();
    frame->rflags &= ~((1ULL << 8U) | (1ULL << 18U));
    victorios::sched::ThreadControlBlock* cur = st.scheduler.currentThreadForCpu(currentCpuId());
    if ((cur != nullptr) && cur->isUser && (cur->signalTableIdx < kMaxSignalTables)) {
        victorios::sys::PendingSigInfo faultInfo {};
        faultInfo.sig         = sig;
        faultInfo.code        = code;
        faultInfo.valueOrAddr = frame->rip;
        {
            victorios::smp::ScopedLockGuard sigGuard(st.signalLock);
            (void)st.signalTables[cur->signalTableIdx].enqueueSignal(faultInfo);
        }
        deliverPendingSignalFromInterrupt(cur, frame);
        return true;
    }
    if ((cur != nullptr) && cur->isUser) {
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            st.scheduler.exitThread(cur, 128LL + static_cast<int64_t>(sig));
            next = st.scheduler.scheduleNextForCpu(currentCpuId());
        }
        if ((next != nullptr) && (next != cur)) {
            switchToThread(cur, next);
            return true;
        }
    }
    return false;
}

/// @brief Process one canonical serial input byte and return true when polling stops.
/// @param ch Received ASCII byte.
/// @param outEof Output flag set true on Ctrl-D at line start.
/// @return True when the line is complete or EOF was signalled.
/// @satisfies VICTORIOS-SMP-001-15
bool processCanonicalInputChar(char ch, bool& outEof) noexcept
{
    KernelState& st   = kernelState();
    const uint8_t uch = static_cast<uint8_t>(ch);
    switch (uch) {
    case '\n':
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case '\r':
        g_console.writeChar('\n');
        if (st.consoleLineLen < sizeof(st.consoleLineBuf)) {
            st.consoleLineBuf[st.consoleLineLen++] = '\n';
        }
        st.consoleLineReady = true;
        return true;
    case 0x7FU:
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case '\b':
        if (st.consoleLineLen > 0U) {
            --st.consoleLineLen;
            g_console.writeString("\b \b");
        }
        return false;
    case 0x04U:
        outEof = (st.consoleLineLen == 0U);
        return outEof;
    case 0x03U:
        g_console.writeString("^C\n");
        st.consoleLineLen                      = 0U;
        st.consoleLinePos                      = 0U;
        st.consoleLineBuf[st.consoleLineLen++] = '\n';
        st.consoleLineReady                    = true;
        return true;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    default:
        if (((uch >= 0x20U) || (ch == '\t')) && (st.consoleLineLen + 2U < sizeof(st.consoleLineBuf))) {
            st.consoleLineBuf[st.consoleLineLen++] = ch;
            g_console.writeChar(ch);
        }
        return false;
    }
}

/// @brief Dispatch system vectors (`#BP`, timer, spurious, IPIs, `#NM`) and return true when handled.
/// @param frame Saved interrupt stack frame.
/// @return True when the vector was handled.
/// @satisfies VICTORIOS-SMP-001-15
bool dispatchSystemVector(victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    KernelState& st = kernelState();
    switch (frame->vector) {
    case victorios::arch::x86_64::kVectorDebug:
        return handleEdacDebugStep(frame);
    case victorios::arch::x86_64::kVectorBreakpoint:
        if ((frame->cs & 3ULL) == 0ULL) {
            st.breakpointCount = st.breakpointCount + 1ULL;
            return true;
        }
        return false;
    case victorios::arch::x86_64::kVectorTimer:
        handleTimerInterrupt(frame);
        return true;
    case victorios::arch::x86_64::kVectorSpurious:
        return true;
    case victorios::arch::x86_64::kVectorIpiTlbShootdown:
        handleTlbShootdownIpi();
        return true;
    case 7ULL:
        handleDeviceNotAvailable();
        return true;
    case victorios::arch::x86_64::kVectorIpiReschedule:
        handleRescheduleIpi(frame);
        return true;
    // misra-cpp23-exempt: MISRA-M23-026 (std-byteswap-unreachable) - case terminates explicitly
    case victorios::arch::x86_64::kVectorIpiHalt:
        st.lapic.sendEndOfInterrupt();
        haltForever();
    default:
        return false;
    }
}

} // namespace

/// @brief Read current `CLOCK_REALTIME` seconds and nanoseconds from ticks and wall-clock offset.
/// @satisfies VICTORIOS-SMP-001-15
void readKernelRealtime(int64_t& outSec, int64_t& outNsec) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard guard(st.wallClockLock);
    const uint64_t ticks   = st.timerTicks;
    const int64_t monoSec  = static_cast<int64_t>(ticks / kTimerHz);
    const int64_t monoNsec = static_cast<int64_t>((ticks % kTimerHz) * kNsPerTick);
    int64_t sec            = st.realtimeSecOffset + monoSec;
    int64_t nsec           = st.realtimeNsecOffset + monoNsec;
    if (nsec >= 1000000000LL) {
        nsec -= 1000000000LL;
        sec += 1LL;
    }
    if (sec < 0LL) {
        sec  = 0LL;
        nsec = 0LL;
    }
    outSec  = sec;
    outNsec = nsec;
}

/// @brief Publish current monotonic and wall-clock time to the shared read-only `vDSO` page.
/// @satisfies VICTORIOS-SMP-001-15
void publishVdsoClockUnlocked(KernelState& st, uint64_t ticks) noexcept VICTORIOS_REQUIRES(st.wallClockLock)
{
    if ((st.vdsoPagePhys == 0ULL) || (st.activePageBackend == nullptr)) {
        return;
    }
    victorios::abi::VdsoClockData* page
        = static_cast<victorios::abi::VdsoClockData*>(st.activePageBackend->physToVirt(st.vdsoPagePhys));
    if (page == nullptr) {
        return;
    }
    const int64_t monoSec  = static_cast<int64_t>(ticks / kTimerHz);
    const int64_t monoNsec = static_cast<int64_t>((ticks % kTimerHz) * kNsPerTick);
    int64_t sec            = st.realtimeSecOffset + monoSec;
    int64_t nsec           = st.realtimeNsecOffset + monoNsec;
    if (nsec >= 1000000000LL) {
        nsec -= 1000000000LL;
        sec += 1LL;
    }
    if (sec < 0LL) {
        sec  = 0LL;
        nsec = 0LL;
    }
    victorios::abi::vdsoWriteBegin(*page);
    page->magic        = victorios::abi::kVdsoMagic;
    page->version      = victorios::abi::kVdsoVersion;
    page->timerTicks   = ticks;
    page->timerHz      = kTimerHz;
    page->wallSecBase  = sec;
    page->wallNsecBase = nsec;
    page->wallTickBase = ticks;
    page->tscFreqHz    = 0ULL;
    page->onlineCpus   = __atomic_load_n(&st.onlineCpuCount, __ATOMIC_RELAXED);
    victorios::abi::vdsoWriteEnd(*page);
}

/// @brief Lock `wallClockLock` and publish `vDSO` clock state safely.
/// @satisfies VICTORIOS-SMP-001-15
void publishVdsoClock(uint64_t ticks) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard guard(st.wallClockLock);
    publishVdsoClockUnlocked(st, ticks);
}

/// @brief Update the kernel `CLOCK_REALTIME` offset relative to current monotonic ticks.
/// @satisfies VICTORIOS-SMP-001-15
void setKernelRealtime(int64_t targetSec, int64_t targetNsec) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard guard(st.wallClockLock);
    const uint64_t ticks   = st.timerTicks;
    const int64_t monoSec  = static_cast<int64_t>(ticks / kTimerHz);
    const int64_t monoNsec = static_cast<int64_t>((ticks % kTimerHz) * kNsPerTick);
    int64_t diffSec        = targetSec - monoSec;
    int64_t diffNsec       = targetNsec - monoNsec;
    if (diffNsec < 0LL) {
        diffNsec += 1000000000LL;
        diffSec -= 1LL;
    }
    st.realtimeSecOffset  = diffSec;
    st.realtimeNsecOffset = diffNsec;
    publishVdsoClockUnlocked(st, ticks);
}

/// @brief Poll canonical line input into `consoleLineBuf` and report end-of-file when `Ctrl-D` arrives.
/// @satisfies VICTORIOS-SMP-001-15
void pollCanonicalConsoleInput(bool& outEof) noexcept
{
    KernelState& st = kernelState();
    outEof          = false;
    if (st.consoleLineReady) {
        return;
    }
    char ch = '\0';
    while (g_console.tryReadChar(ch)) {
        if (processCanonicalInputChar(ch, outEof)) {
            break;
        }
    }
}

/// @brief Print an unsigned 32-bit integer in decimal to `COM1`.
/// @satisfies VICTORIOS-SMP-001-15
void writeDecimalU32(uint32_t value) noexcept
{
    char buf[12] {};
    size_t len = 0U;
    if (value == 0U) {
        g_console.writeChar('0');
        return;
    }
    while ((value > 0U) && (len < sizeof(buf))) {
        buf[len++] = static_cast<char>(static_cast<unsigned int>('0') + (value % 10U));
        value /= 10U;
    }
    while (len > 0U) {
        g_console.writeChar(buf[--len]);
    }
}

/// @brief Halt the CPU forever with interrupts disabled.
/// @satisfies VICTORIOS-SMP-001-15
[[noreturn]] void haltForever() noexcept
{
    for (;;) {
        asm volatile("cli; hlt");
    }
}

/// @brief Write the QEMU isa-debug-exit status code and halt the machine.
/// @satisfies VICTORIOS-SMP-001-15
[[noreturn]] void shutdownWithExitCode(uint8_t exitCode) noexcept
{
    victorios::hal::X86PortIo::writeByte(victorios::hal::kQemuDebugExitPort, exitCode);
    haltForever();
}

/// @brief Read one 64-bit random word using `CPUID`-verified `RDSEED` or `RDRAND`.
/// @satisfies VICTORIOS-SMP-001-16
bool readHardwareRandom64(uint64_t& out) noexcept
{
    KernelState& st = kernelState();
    if (st.hasRdseed) {
        for (uint32_t attempt = 0U; attempt < 8U; ++attempt) {
            uint64_t val = 0ULL;
            uint8_t ok   = 0U;
            asm volatile("rdseed %0; setc %1" : "=r"(val), "=qm"(ok));
            if (ok != 0U) {
                out = val;
                return true;
            }
        }
    }
    if (st.hasRdrand) {
        for (uint32_t attempt = 0U; attempt < 10U; ++attempt) {
            uint64_t val = 0ULL;
            uint8_t ok   = 0U;
            asm volatile("rdrand %0; setc %1" : "=r"(val), "=qm"(ok));
            if (ok != 0U) {
                out = val;
                return true;
            }
        }
    }
    return false;
}

/// @brief Read the current `RDTSC` timestamp counter value.
/// @satisfies VICTORIOS-SMP-001-16
uint64_t readTsc64() noexcept
{
    uint32_t lo = 0U;
    uint32_t hi = 0U;
    asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<uint64_t>(hi) << 32U) | static_cast<uint64_t>(lo);
}

/// @brief Fold interrupt arrival timestamp jitter into `irqJitterAccum` without locks.
/// @satisfies VICTORIOS-SMP-001-16
void mixInterruptJitter() noexcept
{
    KernelState& st      = kernelState();
    const uint64_t tsc   = readTsc64();
    const uint64_t cnt   = __atomic_fetch_add(&st.irqJitterCount, 1ULL, __ATOMIC_RELAXED);
    const uint64_t mixed = (tsc ^ (tsc << 13U) ^ (tsc >> 7U)) + cnt * 0x9E3779B97F4A7C15ULL;
    __atomic_fetch_xor(&st.irqJitterAccum, mixed, __ATOMIC_RELAXED);
}

/// @brief Seed the global kernel `ChaCha20` `CSPRNG` from `BootInfo`, hardware randomness, and jitter.
/// @satisfies VICTORIOS-SMP-001-16
void seedKernelEntropy(const victorios::boot::BootInfo* bootInfo) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard entropyGuard(st.entropyLock);
    if (bootInfo != nullptr) {
        st.entropyPool.reseedBytes(bootInfo->bootEntropy, sizeof(bootInfo->bootEntropy));
        const uint64_t meta[3] {
            bootInfo->pml4PhysicalBase,
            bootInfo->acpiRsdpPhysical,
            bootInfo->totalUsableBytes,
        };
        st.entropyPool.reseedBytes(static_cast<const uint8_t*>(static_cast<const void*>(meta)), sizeof(meta));
    }
    uint64_t hwWords[4] {};
    for (size_t i = 0U; i < 4U; ++i) {
        uint64_t val = 0ULL;
        hwWords[i]   = readHardwareRandom64(val) ? val : readTsc64();
    }
    st.entropyPool.reseedBytes(static_cast<const uint8_t*>(static_cast<const void*>(hwWords)), sizeof(hwWords));
    victorios::mm::zeroizeBytes(hwWords, sizeof(hwWords));
}

/// @brief Fill `dst[0..len)` from the kernel `ChaCha20` `CSPRNG` under `entropyLock`.
/// @satisfies VICTORIOS-SMP-001-16
bool kernelRandomBytes(uint8_t* dst, size_t len) noexcept
{
    KernelState& st = kernelState();
    uint64_t extra[5] {
        readTsc64(),
        st.timerTicks,
        __atomic_load_n(&st.irqJitterAccum, __ATOMIC_RELAXED),
        __atomic_load_n(&st.irqJitterCount, __ATOMIC_RELAXED),
        0ULL,
    };
    uint64_t hwWord = 0ULL;
    if (readHardwareRandom64(hwWord)) {
        extra[4] = hwWord;
    }
    bool filled = false;
    {
        victorios::smp::ScopedLockGuard entropyGuard(st.entropyLock);
        st.entropyPool.reseedBytes(static_cast<const uint8_t*>(static_cast<const void*>(extra)), sizeof(extra));
        filled = st.entropyPool.fillBytes(dst, len);
    }
    victorios::mm::zeroizeBytes(extra, sizeof(extra));
    return filled;
}

/// @brief Return one 64-bit random integer from the kernel `ChaCha20` `CSPRNG`.
/// @satisfies VICTORIOS-SMP-001-16
uint64_t kernelRandomU64() noexcept
{
    uint64_t val = 0ULL;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort entropy fill on fallback path
    (void)kernelRandomBytes(static_cast<uint8_t*>(static_cast<void*>(&val)), sizeof(val));
    return val;
}

/// @brief Compute a page-aligned randomized anonymous `mmap` or position-independent base address.
/// @satisfies VICTORIOS-SMP-001-16
uint64_t randomizeMmapBase() noexcept
{
    const uint64_t pageOffset = kernelRandomU64() & 0xFFFFFFULL;
    return victorios::mm::kUserMmapBase + (pageOffset << 12U);
}

/// @brief Compute a page-aligned randomized Ring-3 stack top inside the demand-growth window.
/// @satisfies VICTORIOS-SMP-001-16
uint64_t randomizeUserStackTop() noexcept
{
    const uint64_t slidePages = kernelRandomU64() & 0x3FULL;
    return victorios::mm::kUserStackTop - (slidePages * victorios::mm::kPageSize4K);
}

} // namespace victorios::kernel

/// @brief Verify canonical Ring-3 `CS`, `SS`, `RIP`, and `RSP` before returning from an interrupt.
/// @param frame Saved CPU interrupt frame from assembly entry.
/// @satisfies VICTORIOS-SMP-001-16
static void ensureCanonicalUserReturn(const victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    if ((frame->cs & 3ULL) != 3ULL) {
        return;
    }
    const bool badSelectors = (frame->cs != (victorios::arch::x86_64::kSelectorUserCode | 3U))
        || (frame->ss != (victorios::arch::x86_64::kSelectorUserData | 3U));
    if (!badSelectors && victorios::abi::isCanonicalUserAddress(frame->rip)
        && (frame->rsp < victorios::mm::kUserCanonicalLimit)) {
        return;
    }
    victorios::kernel::KernelState& st        = victorios::kernel::kernelState();
    victorios::sched::ThreadControlBlock* cur = st.scheduler.currentThreadForCpu(victorios::kernel::currentCpuId());
    if ((cur == nullptr) || !cur->isUser) {
        return;
    }
    victorios::kernel::terminateThreadGroup(cur, 128LL + static_cast<int64_t>(victorios::sys::kSigNumSegv));
    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        next = st.scheduler.scheduleNextForCpu(victorios::kernel::currentCpuId());
    }
    victorios::kernel::switchToThread(cur, next);
    victorios::kernel::haltForever();
}

/// @brief Atomic guard ensuring one CPU logs and halts during broadcast `#MC`.
/// @satisfies VICTORIOS-SMP-001-25
// misra-cpp23-exempt: MISRA-M23-015 (constexpr-cpp23) - atomic cross-CPU panic serialisation guard
static uint32_t g_mcePanicClaimed = 0U;

/// @brief Scan `MCA` banks and print the primary hardware fault record before halting.
/// @satisfies VICTORIOS-SMP-001-25
static void logMachineCheckFault() noexcept
{
    if (__atomic_exchange_n(&g_mcePanicClaimed, 1U, __ATOMIC_ACQ_REL) != 0U) {
        victorios::kernel::haltForever();
    }
    victorios::arch::x86_64::McaScanSummary summary {};
    if (!victorios::arch::x86_64::scanMcaBanks<victorios::arch::x86_64::X86McaMsr>(summary)) {
        return;
    }
    victorios::kernel::g_console.writeString("[VICTORIOS] #MC bank=");
    victorios::kernel::g_console.writeHex(summary.firstFault.bank);
    victorios::kernel::g_console.writeString(" cat=");
    victorios::kernel::g_console.writeHex(static_cast<uint64_t>(summary.firstFault.category));
    victorios::kernel::g_console.writeString(" cod=");
    victorios::kernel::g_console.writeHex(summary.firstFault.mcaCode);
    victorios::kernel::g_console.writeString(" uc=");
    victorios::kernel::g_console.writeHex(summary.firstFault.uncorrected ? 1ULL : 0ULL);
    victorios::kernel::g_console.writeString(" addr=");
    victorios::kernel::g_console.writeHex(summary.firstFault.address);
    victorios::kernel::g_console.writeString("\n");
}

/// @brief Dispatch an x86-64 hardware interrupt, exception, or system vector.
/// @param frame Saved CPU interrupt frame from assembly entry.
/// @satisfies VICTORIOS-SMP-001-16
extern "C" void interruptDispatch(victorios::arch::x86_64::InterruptFrame* frame)
{
    const uint64_t savedGsFlag = frame->vector & (1ULL << 63U);
    frame->vector &= 0xFFULL;
    victorios::types::ScopeExit restoreGsFlag([frame, savedGsFlag]() noexcept { frame->vector |= savedGsFlag; });
    victorios::kernel::KernelState& st = victorios::kernel::kernelState();
    if (victorios::kernel::dispatchSystemVector(frame)) {
        ensureCanonicalUserReturn(frame);
        return;
    }
    const uint64_t irqEnd
        = static_cast<uint64_t>(victorios::arch::x86_64::kVectorIrqBase) + victorios::arch::x86_64::kMaxIoApicIrqs;
    if ((frame->vector >= victorios::arch::x86_64::kVectorIrqBase) && (frame->vector < irqEnd)) {
        victorios::kernel::handleHardwareIrq(frame->vector);
        ensureCanonicalUserReturn(frame);
        return;
    }
    if ((frame->vector == victorios::arch::x86_64::kVectorPageFault) && (st.activePageBackend != nullptr)
        && victorios::kernel::handlePageFaultInterrupt(frame)) {
        ensureCanonicalUserReturn(frame);
        return;
    }
    if (((frame->cs & 3ULL) == 3ULL) && (frame->vector < 32ULL) && victorios::kernel::handleUserCpuException(frame)) {
        ensureCanonicalUserReturn(frame);
        return;
    }
    if (frame->vector == victorios::arch::x86_64::kVectorMachineCheck) {
        logMachineCheckFault();
    }
    victorios::kernel::g_console.writeString("[VICTORIOS] Unexpected interrupt vector=");
    victorios::kernel::g_console.writeHex(frame->vector);
    victorios::kernel::g_console.writeString(" err=");
    victorios::kernel::g_console.writeHex(frame->errorCode);
    victorios::kernel::g_console.writeString(" rip=");
    victorios::kernel::g_console.writeHex(frame->rip);
    victorios::kernel::g_console.writeString("\n[VICTORIOS] M3 self-test FAIL\n");
    victorios::kernel::shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
}
