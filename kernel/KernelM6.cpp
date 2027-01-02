#include "KernelDeclarations.hpp"
#include "KernelSvcLaunch.hpp"

/// @brief Milestone 6 (`M6`) server supervision, AP scheduling, and runtime execution loop.
namespace victorios::kernel {

/// @brief Configure protected server flags, `PCID`, signal table, and round-robin priority on `thread`.
/// @satisfies VICTORIOS-ABI-001-11
void configureProtectedServerThread(victorios::sched::ThreadControlBlock& thread, uint16_t pcid, bool pinToBsp) noexcept
{
    KernelState& st          = kernelState();
    thread.isProtectedServer = true;
    thread.pinToBsp          = pinToBsp;
    thread.pcid              = pcid;
    thread.signalTableIdx    = allocateSignalTable();
    if ((thread.signalTableIdx < kMaxSignalTables)
        && (thread.nextMmapAddr > st.processNextMmapAddr[thread.signalTableIdx])) {
        st.processNextMmapAddr[thread.signalTableIdx] = thread.nextMmapAddr;
    }
    thread.schedPolicy   = victorios::sched::kSchedRr;
    thread.schedPriority = victorios::sched::kSchedPriorityMax;
}

/// @brief Stop and reclaim any sibling threads sharing `oldPml4`.
/// @satisfies VICTORIOS-ABI-001-11
bool drainM6ServerSiblings(uint64_t oldPml4, int64_t exitCode) noexcept
{
    if (oldPml4 == 0ULL) {
        return true;
    }
    KernelState& st        = kernelState();
    bool siblingStillOnCpu = false;
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    for (size_t j = 0U; j < kMaxSpawnedUserThreads; ++j) {
        if (!st.spawnedSlotUsed[j] || (st.spawnedThreads[j].pml4Physical != oldPml4)) {
            continue;
        }
        if (st.spawnedThreads[j].state != victorios::sched::ThreadState::Exited) {
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.spawnedThreads[j]);
            st.scheduler.exitThread(&st.spawnedThreads[j], exitCode);
        }
        if (__atomic_load_n(&st.spawnedThreads[j].onCpu, __ATOMIC_ACQUIRE) != 0U) {
            siblingStillOnCpu = true;
        } else {
            discardFpuOwnerIfMatching(&st.spawnedThreads[j]);
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.spawnedThreads[j]);
            (void)st.scheduler.removeExitedThread(st.spawnedThreads[j].tid);
            st.spawnedSlotUsed[j] = false;
        }
    }
    return !siblingStillOnCpu;
}

namespace {

/// @brief Restart any crashed `M6` server thread eligible under `m6Supervisor`.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param serverMods Array of 5 server boot modules.
/// @param m6Supervisor Active `InitSupervisor` instance.
/// @satisfies VICTORIOS-ABI-001-11
void superviseM6Servers(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&serverMods)[5], victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st        = kernelState();
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    for (size_t i = 0U; i < 5U; ++i) {
        if (isM6SlotRedundancyManaged(i)) {
            continue;
        }
        const uint32_t svcId = static_cast<uint32_t>(i + 1U);
        if ((st.m6Threads[i].state != victorios::sched::ThreadState::Exited) || (st.m6Threads[i].exitCode == 0LL)) {
            continue;
        }
        if (m6Supervisor.stateOf(svcId) == victorios::sys::ServiceState::Running) {
            bool shouldRestart = false;
            uint64_t nextTick  = 0ULL;
            (void)m6Supervisor.recordExit(svcId, st.m6Threads[i].exitCode, nowTick, shouldRestart, nextTick);
        }
        if (!m6Supervisor.canRestartNow(svcId, nowTick)
            || (__atomic_load_n(&st.m6Threads[i].onCpu, __ATOMIC_ACQUIRE) != 0U)) {
            continue;
        }
        const uint64_t oldPml4 = st.m6Threads[i].pml4Physical;
        if (!drainM6ServerSiblings(oldPml4, st.m6Threads[i].exitCode)) {
            continue;
        }
        if (oldPml4 != 0ULL) {
            enqueueDestroyPml4(oldPml4);
        }
        {
            victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            discardFpuOwnerIfMatching(&st.m6Threads[i]);
            (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.m6Threads[i]);
            (void)st.scheduler.removeExitedThread(st.m6Threads[i].tid);
        }
        const UserModuleInitSpec spec { st.nextUserTid++, st.kernelPml4Phys, serverMods[i], &st.m6CNodes[i],
            kernelBss().m6KernelStacks[i].top() };
        if (initUserModuleThread(st.m6Threads[i], userSpace, spec)) {
            configureProtectedServerThread(st.m6Threads[i], static_cast<uint16_t>(1U + i), false);
            (void)m6Supervisor.markStarted(svcId, st.m6Threads[i].tid);
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            (void)st.scheduler.addThread(&st.m6Threads[i]);
        }
    }
}

/// @brief Restart crashed optional `ironduke.elf` thread when eligible under `m6Supervisor`.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param ironDukeMod Optional Iron Duke boot module pointer.
/// @param m6Supervisor Active `InitSupervisor` instance.
/// @satisfies VICTORIOS-IRONDUKE-002-03
void superviseOptionalIronDuke(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* ironDukeMod, victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st = kernelState();
    if (!st.ironDukeActive || (ironDukeMod == nullptr)) {
        return;
    }
    const uint64_t nowTick    = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    constexpr uint32_t kSvcId = 6U;
    if ((st.ironDukeThread.state != victorios::sched::ThreadState::Exited) || (st.ironDukeThread.exitCode == 0LL)) {
        return;
    }
    if (m6Supervisor.stateOf(kSvcId) == victorios::sys::ServiceState::Running) {
        bool shouldRestart = false;
        uint64_t nextTick  = 0ULL;
        (void)m6Supervisor.recordExit(kSvcId, st.ironDukeThread.exitCode, nowTick, shouldRestart, nextTick);
    }
    if (!m6Supervisor.canRestartNow(kSvcId, nowTick)
        || (__atomic_load_n(&st.ironDukeThread.onCpu, __ATOMIC_ACQUIRE) != 0U)) {
        return;
    }
    const uint64_t oldPml4 = st.ironDukeThread.pml4Physical;
    if (!drainM6ServerSiblings(oldPml4, st.ironDukeThread.exitCode)) {
        return;
    }
    if (oldPml4 != 0ULL) {
        enqueueDestroyPml4(oldPml4);
    }
    {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&st.ironDukeThread);
        (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.ironDukeThread);
        (void)st.scheduler.removeExitedThread(st.ironDukeThread.tid);
    }
    const UserModuleInitSpec spec { st.nextUserTid++, st.kernelPml4Phys, ironDukeMod, &st.ironDukeCNode,
        kernelBss().ironDukeKernelStack.top() };
    if (initUserModuleThread(st.ironDukeThread, userSpace, spec)) {
        configureProtectedServerThread(st.ironDukeThread, 8U, false);
        (void)m6Supervisor.markStarted(kSvcId, st.ironDukeThread.tid);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        (void)st.scheduler.addThread(&st.ironDukeThread);
    }
}

/// @brief Check whether any `M6` server or client thread is still running or restarting.
/// @param m6Supervisor Active `InitSupervisor` instance.
/// @return True when the `M6` pass must continue running.
/// @satisfies VICTORIOS-ABI-001-11
bool isM6EnsembleActive(const victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st = kernelState();
    for (size_t i = 0U; i < 6U; ++i) {
        if (isM6SlotRedundancyManaged(i)) {
            if (isM6RedundancySlotActive(i))
                return true;
            continue;
        }
        if (st.m6Threads[i].state != victorios::sched::ThreadState::Exited)
            return true;
        if ((i < 5U)
            && (m6Supervisor.stateOf(static_cast<uint32_t>(i + 1U)) == victorios::sys::ServiceState::Restarting)) {
            return true;
        }
    }
    return false;
}

/// @brief Wait for all Application Processors to return to their idle threads after `M6` completion.
/// @param onlineCpus Number of online logical CPUs.
/// @satisfies VICTORIOS-ABI-001-11
void drainApsAfterM6(uint32_t onlineCpus) noexcept
{
    KernelState& st = kernelState();
    __atomic_store_n(&st.apCpuIdle[0], static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.apSchedulingEnabled, 0U, __ATOMIC_RELEASE);
    kickAllAps();
    if (onlineCpus <= 1U) {
        return;
    }
    constexpr uint64_t kMaxApDrainSpins = 5000000ULL;
    for (uint64_t spin = 0ULL; spin < kMaxApDrainSpins; ++spin) {
        bool allIdle = true;
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            for (uint32_t cpu = 1U; (cpu < onlineCpus) && (cpu < victorios::smp::kMaxSmpCpus); ++cpu) {
                if (st.scheduler.currentThreadForCpu(cpu) != &st.apIdleThreads[cpu]) {
                    allIdle = false;
                    break;
                }
            }
        }
        if (allIdle) {
            break;
        }
        asm volatile("pause");
    }
    if (__atomic_load_n(&st.apUserSwitches, __ATOMIC_ACQUIRE) > 0ULL) {
        writeKernelConsole("[VICTORIOS] SMP AP user sched: OK\n");
    }
}

/// @brief Register AP idle threads and all 7 `M6` threads in the global scheduler.
/// @param onlineCpus Number of online logical CPUs.
/// @return True when the scheduler accepted all threads cleanly.
/// @satisfies VICTORIOS-ABI-001-11
bool populateM6Scheduler(uint32_t onlineCpus) noexcept
{
    KernelState& st = kernelState();
    if (!st.scheduler.initialize(&st.bootstrapThread)) {
        return false;
    }
    st.scheduler.setCpuCount(onlineCpus);
    for (uint32_t cpu = 1U; (cpu < onlineCpus) && (cpu < victorios::smp::kMaxSmpCpus); ++cpu) {
        st.apIdleThreads[cpu]                = victorios::sched::ThreadControlBlock {};
        st.apIdleThreads[cpu].tid            = 0x10000ULL + static_cast<uint64_t>(cpu);
        st.apIdleThreads[cpu].pml4Physical   = st.kernelPml4Phys;
        st.apIdleThreads[cpu].kernelStackTop = kernelBss().apKernelStacks[cpu].top();
        st.apIdleThreads[cpu].isCpuIdle      = true;
        __atomic_store_n(&st.apCpuIdle[cpu], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        (void)st.scheduler.setCpuIdleThread(cpu, &st.apIdleThreads[cpu]);
    }
    for (size_t i = 0U; i < 7U; ++i) {
        if (!st.scheduler.addThread(&st.m6Threads[i]))
            return false;
    }
    if (st.ironDukeActive && !st.scheduler.addThread(&st.ironDukeThread)) {
        return false;
    }
    return registerM6RedundancyInScheduler() && registerM6SvcInScheduler();
}

/// @brief Drive the BSP supervision and scheduling loop until all M6 threads exit.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param serverMods Array of 5 server boot modules.
/// @param ironDukeMod Optional Iron Duke boot module pointer.
/// @param m6Supervisor Active `InitSupervisor` instance.
/// @satisfies VICTORIOS-ABI-001-11
void driveM6BspLoop(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* const (&serverMods)[5], const victorios::boot::BootModule* ironDukeMod,
    victorios::sys::InitSupervisor& m6Supervisor) noexcept
{
    KernelState& st = kernelState();
    for (;;) {
        reclaimPendingAddressSpaces();
        serviceM6RedundancyAndFaults(userSpace);
        superviseM6Servers(userSpace, serverMods, m6Supervisor);
        superviseOptionalIronDuke(userSpace, ironDukeMod, m6Supervisor);
        if (!isM6EnsembleActive(m6Supervisor)) {
            shutdownM6SvcServer();
            shutdownM6RedundancyReplicas();
            if (st.m6Threads[6].state != victorios::sched::ThreadState::Exited) {
                victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
                victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
                st.m6Threads[6].state    = victorios::sched::ThreadState::Exited;
                st.m6Threads[6].exitCode = 0LL;
                (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.m6Threads[6]);
            }
            if (st.ironDukeActive && (st.ironDukeThread.state != victorios::sched::ThreadState::Exited)) {
                victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
                victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
                st.ironDukeThread.state    = victorios::sched::ThreadState::Exited;
                st.ironDukeThread.exitCode = 0LL;
                (void)st.objectTable.unlinkThreadFromAllEndpoints(&st.ironDukeThread);
            }
            return;
        }
        asm volatile("cli" : : : "memory");
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            next = st.scheduler.scheduleNextForCpu(0U);
            const uint8_t idleFlag
                = static_cast<unsigned char>(((next == nullptr) || (next == &st.bootstrapThread)) ? 1U : 0U);
            __atomic_store_n(&st.apCpuIdle[0], idleFlag, __ATOMIC_RELEASE);
        }
        if ((next != nullptr) && (next != &st.bootstrapThread)) {
            st.preemptEnabled = true;
            switchToThread(&st.bootstrapThread, next);
            st.preemptEnabled = false;
        } else {
            asm volatile("sti; hlt; cli" : : : "memory");
        }
    }
}

/// @brief Check whether Milestone 6 slot `i` exited cleanly with status zero.
/// @param i Slot index in `0..6`.
/// @return True when the slot (or its supervising ensemble) exited zero.
/// @satisfies VICTORIOS-ABI-001-11
bool didM6SlotExitZero(size_t i) noexcept
{
    if (isM6SlotRedundancyManaged(i))
        return didM6RedundancySlotExitZero(i);
    const victorios::sched::ThreadControlBlock& t = kernelState().m6Threads[i];
    return (t.state == victorios::sched::ThreadState::Exited) && (t.exitCode == 0LL);
}

/// @brief Verify all 7 M6 threads exited with status zero.
/// @return True when every thread in `m6Threads[0..6]` exited cleanly.
/// @satisfies VICTORIOS-ABI-001-11
bool verifyAllM6ThreadsExitedZero() noexcept
{
    for (size_t i = 0U; i < 7U; ++i) {
        if (!didM6SlotExitZero(i))
            return false;
    }
    const KernelState& st = kernelState();
    if (st.ironDukeActive
        && ((st.ironDukeThread.state != victorios::sched::ThreadState::Exited)
            || (st.ironDukeThread.exitCode != 0LL))) {
        return false;
    }
    return true;
}

} // namespace

/// @brief Launch the Milestone 6 (`M6`) server ensemble and execute the configured program.
/// @satisfies VICTORIOS-ABI-001-11
bool runM6Program(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const M6ProgramConfig& cfg) noexcept
{
    const victorios::boot::BootModule* serverMods[5] { cfg.drvMod, cfg.blkMod, cfg.vfsMod, cfg.netMod, cfg.posixMod };
    victorios::sys::InitSupervisor m6Supervisor {};
    const bool ready          = prepareM6Ensemble(pageBackend, userSpace, cfg, m6Supervisor);
    KernelState& st           = kernelState();
    const uint32_t onlineCpus = __atomic_load_n(&st.onlineCpuCount, __ATOMIC_ACQUIRE);
    if (!ready || !populateM6Scheduler(onlineCpus))
        return false;
    victorios::sched::ThreadControlBlock* first = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        first = st.scheduler.scheduleNextForCpu(0U);
    }
    if ((first == nullptr) || (first == &st.bootstrapThread))
        return false;
    __atomic_store_n(&st.apUserSwitches, 0ULL, __ATOMIC_RELEASE);
    __atomic_store_n(&st.apSchedulingEnabled, 1U, __ATOMIC_RELEASE);
    kickAllAps();
    st.preemptEnabled = true;
    switchToThread(&st.bootstrapThread, first);
    st.preemptEnabled = false;
    driveM6BspLoop(userSpace, serverMods, cfg.ironDukeMod, m6Supervisor);
    drainApsAfterM6(onlineCpus);
    const bool allZero = verifyAllM6ThreadsExitedZero();
    reclaimM6RedundancyAfterDrain();
    reclaimPendingAddressSpaces();
    return allZero;
}

} // namespace victorios::kernel
