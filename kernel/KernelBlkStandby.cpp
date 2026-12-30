#include "KernelDeclarations.hpp"

/// @brief Live Active-Standby `(1, 1, 1)` Ring-3 `blk.elf` standby provisioning and failover controller.
namespace victorios::kernel {

namespace {

/// @brief Logical service identifier for `blk.elf`.
inline constexpr uint32_t kBlkGroupServiceId = 2U;

/// @brief Hardware `PCID` reserved for the Hot-Standby `blk.elf` address space.
inline constexpr uint16_t kBlkStandbyPcid = 145U;

/// @brief Construct a capability descriptor for `blkStandby.cnode`.
/// @param kind Capability object kind.
/// @param rights Permission bitmask.
/// @param objectId Kernel object identifier.
/// @return Initialised `Capability`.
/// @satisfies VICTORIOS-REDUND-006-01
victorios::ipc::Capability makeBlkStandbyCap(
    victorios::ipc::CapabilityKind kind, uint32_t rights, uint64_t objectId) noexcept
{
    return victorios::ipc::Capability {
        .kind     = kind,
        .rights   = victorios::ipc::CapabilityRights { rights },
        .objectId = objectId,
        .badge    = 0ULL,
    };
}

/// @brief Revoke a single capability slot only when currently populated.
/// @param cnode Target capability table.
/// @param slot Capability slot index.
/// @return True when empty or revoked cleanly.
/// @satisfies VICTORIOS-REDUND-006-01
bool revokeBlkSlotIfPresent(victorios::ipc::CNode& cnode, uint32_t slot) noexcept
{
    return (cnode.lookup(slot) == nullptr) || cnode.revoke(slot);
}

/// @brief Check whether group `2` (`blk`) is configured with at least one hot standby.
/// @return True when group `2` requests a live `blk.elf` standby.
/// @satisfies VICTORIOS-REDUND-006-01
bool isBlkStandbyConfigured() noexcept
{
    KernelState& st = kernelState();
    if (!st.redundancyInitialized) {
        return false;
    }
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    const victorios::sys::RedundancyGroup* const grp = kernelBss().redundancyTable.findGroup(kBlkGroupServiceId);
    return (grp != nullptr) && grp->active && (grp->spec.standbys >= 1U) && (grp->spec.voters == 1U);
}

/// @brief Return the root capability table bound to `blk.elf` slot `slot`.
/// @param slot Replica slot index (`0` or `1`).
/// @return Mutable CNode reference.
/// @satisfies VICTORIOS-REDUND-006-01
victorios::ipc::CNode& blkCNodeForSlot(uint8_t slot) noexcept
{
    return slot == 0U ? kernelState().m6CNodes[1] : kernelBss().blkStandby.cnode;
}

/// @brief Return the kernel stack top reserved for `blk.elf` slot `slot`.
/// @param slot Replica slot index (`0` or `1`).
/// @return Stack top virtual address.
/// @satisfies VICTORIOS-REDUND-006-01
uint64_t blkKernelStackTopForSlot(uint8_t slot) noexcept
{
    KernelBssStorage& bss = kernelBss();
    return slot == 0U ? bss.m6KernelStacks[1].top() : bss.blkStandby.kernelStack.top();
}

/// @brief Return the hardware `PCID` assigned to `blk.elf` slot `slot`.
/// @param slot Replica slot index (`0` or `1`).
/// @return Non-zero `PCID`.
/// @satisfies VICTORIOS-REDUND-006-01
uint16_t blkPcidForSlot(uint8_t slot) noexcept
{
    return slot == 0U ? static_cast<uint16_t>(2U) : kBlkStandbyPcid;
}

/// @brief Populate output-gated base capabilities into the standby `blk.elf` CNode (`AHCI` absent).
/// @param cnode Target standby capability table.
/// @param spec Block standby launch resources.
/// @return True when all base capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-006-01
bool populateClosedBlkStandbyCNode(victorios::ipc::CNode& cnode, const BlkStandbyLaunchSpec& spec) noexcept
{
    const BlkStandbyStorage& bs = kernelBss().blkStandby;
    cnode                       = victorios::ipc::CNode {};
    constexpr uint32_t kRw      = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    const bool ok
        = cnode.insert(1U,
              makeBlkStandbyCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, bs.standbyEpId))
        && cnode.insert(2U, makeBlkStandbyCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, spec.vfsBlkFrameId));
    if (!ok) {
        return false;
    }
    if (spec.ramdiskFrameId == 0ULL) {
        return true;
    }
    return cnode.insert(5U,
        makeBlkStandbyCap(
            victorios::ipc::CapabilityKind::MemoryFrame, victorios::ipc::kRightRead, spec.ramdiskFrameId));
}

/// @brief Grant `AHCI` `MMIO` and `DMA` capabilities when promoting Standby `blk.elf`.
/// @param cnode Capability table of the promoted replica slot.
/// @return True when all hardware capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-006-01
bool grantStandbyBlkHardwareCaps(victorios::ipc::CNode& cnode) noexcept
{
    KernelState& st = kernelState();
    if ((st.blkMmioFrameId == 0ULL) || (st.blkDmaFrameId == 0ULL)) {
        return true;
    }
    constexpr uint32_t kRw = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    return cnode.insert(3U, makeBlkStandbyCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, st.blkMmioFrameId))
        && cnode.insert(4U, makeBlkStandbyCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, st.blkDmaFrameId));
}

/// @brief Attach the live Primary and Hot-Standby `blk.elf` replicas to `redundancyTable`.
/// @return True when both replicas registered cleanly.
/// @satisfies VICTORIOS-REDUND-006-01
bool registerLiveBlkPairInTable() noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    victorios::sys::RedundancyGroupTable<victorios::sys::kMaxRedundancyGroups>& table = bss.redundancyTable;
    const victorios::sys::RedundancyGroup* const existing = table.findGroup(kBlkGroupServiceId);
    if (existing == nullptr) {
        return false;
    }
    const victorios::sys::RedundancyGroupSpec spec = existing->spec;
    const uint32_t cpus                            = st.configuredCpuCount == 0U ? 1U : st.configuredCpuCount;
    const uint64_t nowTick                         = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    return table.configureGroup(spec, cpus)
        && table.attachReplica(kBlkGroupServiceId, 0U, st.m6Threads[1].tid, st.m6Threads[1].pml4Physical, nowTick)
        && table.attachReplica(
            kBlkGroupServiceId, 1U, bss.blkStandby.thread.tid, bss.blkStandby.thread.pml4Physical, nowTick);
}

/// @brief Revoke Primary `blk.elf` endpoint and `AHCI` capabilities and stop the active thread.
/// @param slot Active slot index being revoked (`0` or `1`).
/// @param reportCrashFault True once when non-`UE` crash reporting is required.
/// @satisfies VICTORIOS-REDUND-006-01
void revokePrimaryBlkStage(uint8_t slot, bool reportCrashFault) noexcept
{
    KernelState& st                           = kernelState();
    BlkStandbyStorage& bs                     = kernelBss().blkStandby;
    victorios::sched::ThreadControlBlock& tcb = blkThreadForSlot(slot);
    victorios::ipc::CNode& cnode              = blkCNodeForSlot(slot);
    if (reportCrashFault) {
        const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        if (!kernelBss().redundancyTable.reportReplicaFault(
                kBlkGroupServiceId, slot, victorios::sys::FaultReason::ProcessExit, nowTick)) {
            g_console.writeString("[VICTORIOS] WARN: blk crash fault report skipped\n");
        }
    }
    const size_t epIdx      = st.objectTable.findEndpointIndex(bs.liveEpId);
    const bool validEp      = epIdx < victorios::ipc::kMaxEndpoints;
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    victorios::smp::OptionalPreDisabledLockGuard epGuard(st.endpointLocks[validEp ? epIdx : 0U], validEp);
    victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
    victorios::smp::ScopedPreDisabledLockGuard cnodeGuard(st.cnodeLock);
    const uint32_t revokeSlots[] { 1U, 3U, 4U };
    for (const uint32_t capSlot : revokeSlots) {
        if (!revokeBlkSlotIfPresent(cnode, capSlot)) {
            failBoot("[VICTORIOS] Primary blk cap revoke: FAIL\n");
        }
    }
    victorios::ipc::Endpoint* const ep = validEp ? st.objectTable.endpointAt(epIdx) : nullptr;
    if ((ep != nullptr) && !ep->unlinkThread(&tcb)) {
        tcb.pendingSend      = nullptr;
        tcb.pendingIpc       = nullptr;
        tcb.waitingForReply  = false;
        tcb.awaitedServerTid = victorios::sched::kInvalidTid;
    }
    if (tcb.state != victorios::sched::ThreadState::Exited) {
        st.scheduler.exitThread(&tcb, -1LL);
    }
}

/// @brief Unregister `EDAC` and enqueue `PML4` destruction for an unscheduled `blk.elf` slot.
/// @param tcb Unscheduled block server thread control block.
/// @satisfies VICTORIOS-REDUND-006-02
void rollbackUnscheduledBlkSlot(victorios::sched::ThreadControlBlock& tcb) noexcept
{
    if (tcb.pml4Physical == 0ULL) {
        return;
    }
    edacUnregisterAddressSpace(tcb.pml4Physical);
    enqueueDestroyPml4(tcb.pml4Physical);
    tcb.pml4Physical = 0ULL;
}

/// @brief Finish Primary `blk.elf` sibling, FPU, scheduler, and `EDAC` teardown after off-CPU drain.
/// @param slot Revoked slot index (`0` or `1`).
/// @return True when Primary and all siblings are off-CPU and reclaimed.
/// @satisfies VICTORIOS-REDUND-006-02
bool finalizePrimaryBlkTeardown(uint8_t slot) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = blkThreadForSlot(slot);
    const uint64_t oldPml4                    = tcb.pml4Physical;
    if (!drainM6ServerSiblings(oldPml4, -1LL)) {
        return false;
    }
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&tcb);
        if (!st.scheduler.removeExitedThread(tcb.tid)) {
            g_console.writeString("[VICTORIOS] WARN: primary blk already removed\n");
        }
    }
    rollbackUnscheduledBlkSlot(tcb);
    return true;
}

/// @brief Open promoted Standby `blk.elf` output gates and wake it so `handleIpcReceive` returns `-EINTR`.
/// @param newActiveSlot Slot index promoted into `ActivePrimary` (`0` or `1`).
/// @param armRespawn True when bounded Hot-Standby respawn must run next.
/// @satisfies VICTORIOS-REDUND-006-02
void promoteStandbyBlkReplica(uint8_t newActiveSlot, bool armRespawn) noexcept
{
    KernelState& st                           = kernelState();
    BlkStandbyStorage& bs                     = kernelBss().blkStandby;
    victorios::sched::ThreadControlBlock& tcb = blkThreadForSlot(newActiveSlot);
    victorios::ipc::CNode& cnode              = blkCNodeForSlot(newActiveSlot);
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
        const bool gateOk = revokeBlkSlotIfPresent(cnode, 1U)
            && cnode.insert(
                1U, makeBlkStandbyCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, bs.liveEpId))
            && grantStandbyBlkHardwareCaps(cnode);
        if (!gateOk) {
            failBoot("[VICTORIOS] Standby blk gate promote: FAIL\n");
        }
        __atomic_store_n(&bs.activeSlotAtomic, newActiveSlot, __ATOMIC_RELEASE);
        __atomic_store_n(&bs.promotedAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        __atomic_store_n(&bs.failoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        if (armRespawn) {
            __atomic_store_n(&bs.respawnPending, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        }
        tcb.wakeTimedOut = false;
        if ((tcb.state == victorios::sched::ThreadState::Blocked) && !st.scheduler.wakeThread(tcb.tid)) {
            failBoot("[VICTORIOS] Standby blk wake: FAIL\n");
        }
    }
    kickAllAps();
    g_console.writeString("[VICTORIOS] Live blk Active-Standby failover: OK\n");
}

/// @brief Check whether a promoted block server released `standbyEpId` so respawn can bind it safely.
/// @param activeSlot Currently promoted `blk.elf` slot index.
/// @param deadSlot Reclaimed slot index awaiting respawn.
/// @return True when `deadSlot` is clean and `activeSlot` cleared its old IPC pointers.
/// @satisfies VICTORIOS-REDUND-006-02
bool canSafelyRespawnBlkSlot(uint8_t activeSlot, uint8_t deadSlot) noexcept
{
    KernelState& st                                    = kernelState();
    const BlkStandbyStorage& bs                        = kernelBss().blkStandby;
    const victorios::sched::ThreadControlBlock& active = blkThreadForSlot(activeSlot);
    const victorios::sched::ThreadControlBlock& dead   = blkThreadForSlot(deadSlot);
    if ((dead.pml4Physical != 0ULL) || (__atomic_load_n(&dead.onCpu, __ATOMIC_ACQUIRE) != 0U)) {
        return false;
    }
    const size_t epIdx      = st.objectTable.findEndpointIndex(bs.standbyEpId);
    const bool validEp      = epIdx < victorios::ipc::kMaxEndpoints;
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    victorios::smp::OptionalPreDisabledLockGuard epGuard(st.endpointLocks[validEp ? epIdx : 0U], validEp);
    victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
    const victorios::ipc::Endpoint* const ep = validEp ? st.objectTable.endpointAt(epIdx) : nullptr;
    return (active.state != victorios::sched::ThreadState::Exited)
        && ((ep == nullptr) || ((ep->receiveWaiterCount() == 0U) && (ep->sendWaiterCount() == 0U)));
}

/// @brief Hand a crashed sole-survivor `blk.elf` back to `InitSupervisor` when respawn budget is spent.
/// @param activeSlot Currently active promoted slot index.
/// @satisfies VICTORIOS-REDUND-006-02
void handleExhaustedBlkStandbyCrash(uint8_t activeSlot) noexcept
{
    KernelState& st                           = kernelState();
    BlkStandbyStorage& bs                     = kernelBss().blkStandby;
    victorios::sched::ThreadControlBlock& tcb = blkThreadForSlot(activeSlot);
    bool crashed                              = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        crashed = (tcb.state == victorios::sched::ThreadState::Exited) && (tcb.exitCode != 0LL);
    }
    if (!crashed || (__atomic_load_n(&tcb.onCpu, __ATOMIC_ACQUIRE) != 0U) || !finalizePrimaryBlkTeardown(activeSlot)) {
        return;
    }
    if (activeSlot == 1U) {
        const BlkStandbyLaunchSpec spec { bs.mod, bs.liveEpId, bs.vfsFrameId, bs.ramdiskFrameId };
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
        const bool restored = populateClosedBlkStandbyCNode(st.m6CNodes[1], spec)
            && revokeBlkSlotIfPresent(st.m6CNodes[1], 1U)
            && st.m6CNodes[1].insert(
                1U, makeBlkStandbyCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, bs.liveEpId))
            && grantStandbyBlkHardwareCaps(st.m6CNodes[1]);
        if (!restored) {
            failBoot("[VICTORIOS] Blk cold-restart CNode restore: FAIL\n");
        }
        st.m6Threads[1].state        = victorios::sched::ThreadState::Exited;
        st.m6Threads[1].exitCode     = -1LL;
        st.m6Threads[1].pml4Physical = 0ULL;
    }
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.blkFailover.reset();
    }
    __atomic_store_n(&bs.activeAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.promotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.activeSlotAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
}

/// @brief Arm and schedule a newly spawned Hot-Standby `blk.elf` replica.
/// @param deadSlot Reclaimed slot index receiving the new standby.
/// @param dead Thread control block of the replacement standby.
/// @return True when armed and queued cleanly.
/// @satisfies VICTORIOS-REDUND-006-02
bool finishBlkStandbyRespawn(uint8_t deadSlot, victorios::sched::ThreadControlBlock& dead) noexcept
{
    KernelState& st = kernelState();
    configureProtectedServerThread(dead, blkPcidForSlot(deadSlot), false);
    edacRegisterUserPages(dead.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    bool armed             = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        armed = kernelBss().redundancyTable.replenishStandby(
                    kBlkGroupServiceId, deadSlot, dead.tid, dead.pml4Physical, nowTick)
            && st.blkFailover.completeStandbyRespawn(dead.pml4Physical);
    }
    if (!armed) {
        return false;
    }
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    if (!st.scheduler.addThread(&dead)) {
        failBoot("[VICTORIOS] Standby blk respawn sched: FAIL\n");
    }
    return true;
}

/// @brief Respawn a fresh output-gated Hot-Standby `blk.elf` replica on clean frames after failover.
/// @param userSpace Active user address-space helper.
/// @satisfies VICTORIOS-REDUND-006-02
void tryRespawnBlkStandby(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept
{
    KernelState& st       = kernelState();
    BlkStandbyStorage& bs = kernelBss().blkStandby;
    bool eligible         = false;
    uint8_t activeSlot    = 0U;
    uint8_t deadSlot      = 1U;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        eligible   = st.blkFailover.canRespawnStandby() && (bs.mod != nullptr);
        activeSlot = st.blkFailover.activeSlot();
        deadSlot   = st.blkFailover.standbySlot();
    }
    if (!eligible) {
        __atomic_store_n(&bs.respawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        handleExhaustedBlkStandbyCrash(activeSlot);
        return;
    }
    if (!canSafelyRespawnBlkSlot(activeSlot, deadSlot)) {
        return;
    }
    const BlkStandbyLaunchSpec spec { bs.mod, bs.liveEpId, bs.vfsFrameId, bs.ramdiskFrameId };
    victorios::ipc::CNode& deadCNode           = blkCNodeForSlot(deadSlot);
    victorios::sched::ThreadControlBlock& dead = blkThreadForSlot(deadSlot);
    const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, bs.mod, &deadCNode,
        blkKernelStackTopForSlot(deadSlot) };
    if (!populateClosedBlkStandbyCNode(deadCNode, spec) || !initUserModuleThread(dead, userSpace, initSpec)
        || !finishBlkStandbyRespawn(deadSlot, dead)) {
        rollbackUnscheduledBlkSlot(dead);
        __atomic_store_n(&bs.respawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        return;
    }
    __atomic_store_n(&bs.promotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.respawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    kickAllAps();
    g_console.writeString("[VICTORIOS] Live blk Hot-Standby respawned: OK\n");
}

/// @brief Check whether `blk.elf` replicas are quiescent and consume one scrub fault shot.
/// @param curSlot Currently active block server slot index.
/// @param outActivePml4 Output active `PML4` physical address when ready to plant.
/// @return True when ready to plant the scrub fault now.
/// @satisfies VICTORIOS-REDUND-006-02
bool readyToPlantBlkFault(uint8_t curSlot, uint64_t& outActivePml4) noexcept
{
    KernelState& st = kernelState();
    if (isVotedVfsActive()) {
        uint64_t rounds = 0ULL;
        {
            victorios::smp::ScopedLockGuard guard(st.redundancyLock);
            rounds = st.votedVfsProxy.votedRounds();
        }
        if (rounds < 1ULL) {
            return false;
        }
    }
    const victorios::sched::ThreadControlBlock& activeTcb  = blkThreadForSlot(curSlot);
    const victorios::sched::ThreadControlBlock& standbyTcb = blkThreadForSlot(static_cast<uint8_t>(1U - curSlot));
    bool bothQuiescent                                     = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        bothQuiescent = (activeTcb.state == victorios::sched::ThreadState::Blocked)
            && (standbyTcb.state == victorios::sched::ThreadState::Blocked);
    }
    if (!bothQuiescent || (st.activePageBackend == nullptr)) {
        return false;
    }
    st.drvLiveFaultInjectMode = victorios::sys::LiveFaultInjectMode::None;
    outActivePml4             = activeTcb.pml4Physical;
    return true;
}

/// @brief Remove, discard FPU state, and roll back one `blk.elf` slot after AP drain.
/// @param tcb Block server thread control block to reclaim.
/// @satisfies VICTORIOS-REDUND-006-02
void reclaimBlkSlotAfterDrain(victorios::sched::ThreadControlBlock& tcb) noexcept
{
    if (tcb.pml4Physical == 0ULL) {
        return;
    }
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&tcb);
        if (!st.scheduler.removeExitedThread(tcb.tid)) {
            g_console.writeString("[VICTORIOS] WARN: standby blk already removed\n");
        }
    }
    rollbackUnscheduledBlkSlot(tcb);
}

} // namespace

/// @brief Return the currently active `blk.elf` replica slot index (`0` or `1`).
/// @satisfies VICTORIOS-REDUND-006-03
uint8_t activeBlkSlot() noexcept
{
    return __atomic_load_n(&kernelBss().blkStandby.activeSlotAtomic, __ATOMIC_ACQUIRE);
}

/// @brief Return the `ThreadControlBlock` bound to `blk.elf` replica slot `slot`.
/// @satisfies VICTORIOS-REDUND-006-03
victorios::sched::ThreadControlBlock& blkThreadForSlot(uint8_t slot) noexcept
{
    return slot == 0U ? kernelState().m6Threads[1] : kernelBss().blkStandby.thread;
}

/// @brief Return true when the currently active `blk.elf` replica has exited.
/// @satisfies VICTORIOS-REDUND-006-03
bool isActiveBlkExited() noexcept
{
    victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
    return blkThreadForSlot(activeBlkSlot()).state == victorios::sched::ThreadState::Exited;
}

/// @brief Return true when the currently active `blk.elf` replica exited with status zero.
/// @satisfies VICTORIOS-REDUND-006-03
bool didActiveBlkExitZero() noexcept
{
    victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
    const victorios::sched::ThreadControlBlock& tcb = blkThreadForSlot(activeBlkSlot());
    return (tcb.state == victorios::sched::ThreadState::Exited) && (tcb.exitCode == 0LL);
}

/// @brief Return true atomically when a Hot-Standby `blk.elf` replica is active for this `M6` pass.
/// @satisfies VICTORIOS-REDUND-006-03
bool isBlkStandbyActive() noexcept
{
    return __atomic_load_n(&kernelBss().blkStandby.activeAtomic, __ATOMIC_ACQUIRE) != 0U;
}

/// @brief Return true atomically once Hot-Standby `blk.elf` owns `blkStandby.liveEpId`.
/// @satisfies VICTORIOS-REDUND-006-03
bool isBlkStandbyPromoted() noexcept
{
    return __atomic_load_n(&kernelBss().blkStandby.promotedAtomic, __ATOMIC_ACQUIRE) != 0U;
}

/// @brief Spawn the output-gated Hot-Standby `blk.elf` replica when group `2` configures a standby.
/// @satisfies VICTORIOS-REDUND-006-03
bool initBlkStandbyReplica(
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const BlkStandbyLaunchSpec& spec) noexcept
{
    KernelState& st       = kernelState();
    BlkStandbyStorage& bs = kernelBss().blkStandby;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.blkFailover.reset();
    }
    __atomic_store_n(&bs.activeAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.promotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.activeSlotAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.failoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.respawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    bs.liveEpId       = spec.blkEpId;
    bs.mod            = spec.blkMod;
    bs.vfsFrameId     = spec.vfsBlkFrameId;
    bs.ramdiskFrameId = spec.ramdiskFrameId;
    if ((spec.blkMod == nullptr) || !isBlkStandbyConfigured()) {
        return true;
    }
    if (((bs.standbyEpId == 0ULL) && (st.objectTable.createEndpoint(bs.standbyEpId) == nullptr))
        || !populateClosedBlkStandbyCNode(bs.cnode, spec)) {
        return false;
    }
    const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, spec.blkMod, &bs.cnode,
        bs.kernelStack.top() };
    if (!initUserModuleThread(bs.thread, userSpace, initSpec)) {
        rollbackUnscheduledBlkSlot(bs.thread);
        return false;
    }
    configureProtectedServerThread(bs.thread, kBlkStandbyPcid, false);
    edacRegisterUserPages(bs.thread.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    bool armed = registerLiveBlkPairInTable();
    if (armed) {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        armed = st.blkFailover.arm(st.m6Threads[1].pml4Physical, bs.thread.pml4Physical);
    }
    if (!armed) {
        rollbackUnscheduledBlkSlot(bs.thread);
        return false;
    }
    __atomic_store_n(&bs.activeAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    return true;
}

/// @brief Execute revoke-before-promote failover and bounded standby respawn for `blk.elf`.
/// @satisfies VICTORIOS-REDUND-006-03
void serviceBlkStandbyFailover(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept
{
    KernelState& st = kernelState();
    if (!isBlkStandbyActive()) {
        return;
    }
    if (isBlkStandbyPromoted()) {
        tryRespawnBlkStandby(userSpace);
        return;
    }
    const uint8_t curSlot                        = activeBlkSlot();
    victorios::sched::ThreadControlBlock& curTcb = blkThreadForSlot(curSlot);
    bool primaryCrash                            = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        primaryCrash = (curTcb.state == victorios::sched::ThreadState::Exited) && (curTcb.exitCode != 0LL);
    }
    bool primaryOnCpu                 = __atomic_load_n(&curTcb.onCpu, __ATOMIC_ACQUIRE) != 0U;
    bool reportCrash                  = false;
    victorios::sys::FailoverStep step = victorios::sys::FailoverStep::None;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        step = st.blkFailover.pollFailover(primaryCrash, true, reportCrash);
    }
    if (step == victorios::sys::FailoverStep::RevokePrimary) {
        revokePrimaryBlkStage(curSlot, reportCrash);
        primaryOnCpu = __atomic_load_n(&curTcb.onCpu, __ATOMIC_ACQUIRE) != 0U;
    }
    if (((step != victorios::sys::FailoverStep::RevokePrimary)
            && (step != victorios::sys::FailoverStep::WaitPrimaryOffCpu))
        || primaryOnCpu || !finalizePrimaryBlkTeardown(curSlot)) {
        return;
    }
    uint8_t newActiveSlot = curSlot;
    bool armRespawn       = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        step          = st.blkFailover.pollFailover(primaryCrash, false, reportCrash);
        newActiveSlot = st.blkFailover.activeSlot();
        armRespawn    = st.blkFailover.canRespawnStandby();
    }
    if (step == victorios::sys::FailoverStep::PromoteStandby) {
        promoteStandbyBlkReplica(newActiveSlot, armRespawn);
    }
}

/// @brief Inject a live scrub `EDAC UE` fault into the quiescent Primary `blk.elf` when armed.
/// @satisfies VICTORIOS-REDUND-006-03
void maybeInjectLiveBlkUeFault() noexcept
{
    if ((kernelState().drvLiveFaultInjectMode != victorios::sys::LiveFaultInjectMode::BlkScrub) || !isBlkStandbyActive()
        || isBlkStandbyPromoted()) {
        return;
    }
    uint64_t primaryPml4 = 0ULL;
    if (!readyToPlantBlkFault(activeBlkSlot(), primaryPml4)) {
        return;
    }
    if (!plantServerUeForScrub(primaryPml4)) {
        failBoot("[VICTORIOS] Live blk Primary EDAC fault plant (scrub): FAIL\n");
    }
    g_console.writeString("[VICTORIOS] Live blk Primary EDAC fault planted (scrub): OK\n");
}

/// @brief Stop an unpromoted Hot-Standby `blk.elf` replica before APs drain at Milestone 6 shutdown.
/// @satisfies VICTORIOS-REDUND-006-02
void shutdownUnpromotedBlkStandby() noexcept
{
    KernelState& st       = kernelState();
    BlkStandbyStorage& bs = kernelBss().blkStandby;
    if (!isBlkStandbyActive() || isBlkStandbyPromoted()) {
        return;
    }
    victorios::sys::FailoverStep step = victorios::sys::FailoverStep::None;
    uint8_t standbySlot               = 1U;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        standbySlot = st.blkFailover.standbySlot();
        step        = st.blkFailover.pollShutdown(true);
    }
    if (step != victorios::sys::FailoverStep::StopStandby) {
        return;
    }
    victorios::sched::ThreadControlBlock& tcb = blkThreadForSlot(standbySlot);
    const size_t epIdx                        = st.objectTable.findEndpointIndex(bs.standbyEpId);
    const bool validEp                        = epIdx < victorios::ipc::kMaxEndpoints;
    const uint64_t savedIrq                   = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    victorios::smp::OptionalPreDisabledLockGuard epGuard(st.endpointLocks[validEp ? epIdx : 0U], validEp);
    victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
    victorios::ipc::Endpoint* const ep = validEp ? st.objectTable.endpointAt(epIdx) : nullptr;
    if ((ep != nullptr) && !ep->unlinkThread(&tcb)) {
        tcb.pendingSend      = nullptr;
        tcb.pendingIpc       = nullptr;
        tcb.waitingForReply  = false;
        tcb.awaitedServerTid = victorios::sched::kInvalidTid;
    }
    if (tcb.state != victorios::sched::ThreadState::Exited) {
        st.scheduler.exitThread(&tcb, 0LL);
    }
}

/// @brief Reclaim standby `blk.elf` `EDAC`, scheduler, FPU, and `PML4` state after APs return to idle.
/// @satisfies VICTORIOS-REDUND-006-03
void reclaimBlkStandbyAfterDrain() noexcept
{
    KernelState& st       = kernelState();
    BlkStandbyStorage& bs = kernelBss().blkStandby;
    if (!isBlkStandbyActive()) {
        return;
    }
    reclaimBlkSlotAfterDrain(bs.thread);
    if (activeBlkSlot() == 1U) {
        reclaimBlkSlotAfterDrain(st.m6Threads[1]);
    }
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.blkFailover.reset();
    }
    __atomic_store_n(&bs.activeAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.promotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.activeSlotAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.failoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&bs.respawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
}

} // namespace victorios::kernel
