#include "KernelDeclarations.hpp"

/// @brief Live Active-Standby `(1, 1, 1)` Ring-3 `drv.elf` standby provisioning and failover controller.
namespace victorios::kernel {

namespace {

/// @brief Logical service identifier for `drv.elf`.
inline constexpr uint32_t kDrvGroupServiceId = 1U;

/// @brief Hardware `PCID` reserved for the Hot-Standby `drv.elf` address space.
inline constexpr uint16_t kDrvStandbyPcid = 136U;

/// @brief Construct a capability descriptor for `drvStandbyCNode`.
/// @param kind Capability object kind.
/// @param rights Permission bitmask.
/// @param objectId Kernel object identifier.
/// @return Initialised `Capability`.
/// @satisfies VICTORIOS-REDUND-003-06
victorios::ipc::Capability makeStandbyCap(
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
/// @satisfies VICTORIOS-REDUND-003-06
bool revokeSlotIfPresent(victorios::ipc::CNode& cnode, uint32_t slot) noexcept
{
    return (cnode.lookup(slot) == nullptr) || cnode.revoke(slot);
}

/// @brief Check whether group `1` (`drv`) is configured with at least one hot standby.
/// @return True when group `1` requests a live `drv.elf` standby.
/// @satisfies VICTORIOS-REDUND-003-06
bool isDrvStandbyConfigured() noexcept
{
    KernelState& st = kernelState();
    if (!st.redundancyInitialized)
        return false;
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    const victorios::sys::RedundancyGroup* const grp = kernelBss().redundancyTable.findGroup(kDrvGroupServiceId);
    return (grp != nullptr) && grp->active && (grp->spec.standbys >= 1U) && (grp->spec.voters == 1U);
}

/// @brief Return the root capability table bound to `drv.elf` slot `slot`.
/// @param slot Replica slot index (`0` or `1`).
/// @return Mutable CNode reference.
/// @satisfies VICTORIOS-REDUND-004-04
victorios::ipc::CNode& drvCNodeForSlot(uint8_t slot) noexcept
{
    KernelState& st = kernelState();
    return slot == 0U ? st.m6CNodes[0] : st.drvStandbyCNode;
}

/// @brief Return the kernel stack top reserved for `drv.elf` slot `slot`.
/// @param slot Replica slot index (`0` or `1`).
/// @return Stack top virtual address.
/// @satisfies VICTORIOS-REDUND-004-04
uint64_t drvKernelStackTopForSlot(uint8_t slot) noexcept
{
    KernelBssStorage& bss = kernelBss();
    return slot == 0U ? bss.m6KernelStacks[0].top() : bss.drvStandbyKernelStack.top();
}

/// @brief Return the hardware `PCID` assigned to `drv.elf` slot `slot`.
/// @param slot Replica slot index (`0` or `1`).
/// @return Non-zero `PCID`.
/// @satisfies VICTORIOS-REDUND-004-04
uint16_t drvPcidForSlot(uint8_t slot) noexcept
{
    return slot == 0U ? static_cast<uint16_t>(1U) : kDrvStandbyPcid;
}

/// @brief Populate output-gated base capabilities into the standby `drv.elf` CNode.
/// @param cnode Target standby capability table.
/// @param spec Driver standby launch resources.
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-003-06
bool populateClosedStandbyCNode(victorios::ipc::CNode& cnode, const DrvStandbyLaunchSpec& spec) noexcept
{
    KernelState& st        = kernelState();
    cnode                  = victorios::ipc::CNode {};
    constexpr uint32_t kRw = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    const uint64_t cmos    = victorios::ipc::encodeIoPortRange(victorios::hal::kCmosIndexPort, 2U);
    return cnode.insert(1U,
               makeStandbyCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, st.drvStandbyEpId))
        && cnode.insert(2U, makeStandbyCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, spec.vfsDrvFrameId))
        && cnode.insert(3U,
            makeStandbyCap(
                victorios::ipc::CapabilityKind::MemoryFrame, victorios::ipc::kRightRead, spec.ramdiskFrameId))
        && cnode.insert(4U, makeStandbyCap(victorios::ipc::CapabilityKind::IoPort, kRw, cmos));
}

/// @brief Grant `PS/2` and optional `GOP` framebuffer capabilities when promoting Standby `drv.elf`.
/// @param cnode Capability table of the promoted replica slot.
/// @return True when all hardware output capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-003-06
bool grantStandbyHardwareOutputCaps(victorios::ipc::CNode& cnode) noexcept
{
    KernelState& st        = kernelState();
    constexpr uint32_t kRw = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    const bool ps2Ok       = cnode.insert(7U,
                                 makeStandbyCap(victorios::ipc::CapabilityKind::IoPort, kRw,
                                     victorios::ipc::encodeIoPortRange(0x0060U, 1U)))
        && cnode.insert(8U,
            makeStandbyCap(
                victorios::ipc::CapabilityKind::IoPort, kRw, victorios::ipc::encodeIoPortRange(0x0064U, 1U)));
    if (!ps2Ok) {
        return false;
    }
    if ((st.fbMmioFrameId == 0ULL) || (st.fbInfoFrameId == 0ULL)) {
        return true;
    }
    return cnode.insert(5U,
               makeStandbyCap(victorios::ipc::CapabilityKind::MemoryFrame, victorios::ipc::kRightAll, st.fbMmioFrameId))
        && cnode.insert(6U,
            makeStandbyCap(victorios::ipc::CapabilityKind::MemoryFrame, victorios::ipc::kRightRead, st.fbInfoFrameId));
}

/// @brief Attach the live Primary and Hot-Standby `drv.elf` replicas to `redundancyTable`.
/// @return True when both replicas registered cleanly.
/// @satisfies VICTORIOS-REDUND-003-06
bool registerLiveDrvPairInTable() noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    victorios::sys::RedundancyGroupTable<victorios::sys::kMaxRedundancyGroups>& table = kernelBss().redundancyTable;
    const victorios::sys::RedundancyGroup* const existing = table.findGroup(kDrvGroupServiceId);
    if (existing == nullptr)
        return false;
    const victorios::sys::RedundancyGroupSpec spec = existing->spec;
    const uint32_t cpus                            = st.configuredCpuCount == 0U ? 1U : st.configuredCpuCount;
    const uint64_t nowTick                         = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    return table.configureGroup(spec, cpus)
        && table.attachReplica(kDrvGroupServiceId, 0U, st.m6Threads[0].tid, st.m6Threads[0].pml4Physical, nowTick)
        && table.attachReplica(
            kDrvGroupServiceId, 1U, st.drvStandbyThread.tid, st.drvStandbyThread.pml4Physical, nowTick);
}

/// @brief Revoke Primary `drv.elf` endpoint and device capabilities and stop the active thread.
/// @param slot Active slot index being revoked (`0` or `1`).
/// @param reportCrashFault True once when non-`UE` crash reporting is required.
/// @satisfies VICTORIOS-REDUND-003-06
void revokePrimaryDrvStage(uint8_t slot, bool reportCrashFault) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = drvThreadForSlot(slot);
    victorios::ipc::CNode& cnode              = drvCNodeForSlot(slot);
    if (reportCrashFault) {
        const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        if (!kernelBss().redundancyTable.reportReplicaFault(
                kDrvGroupServiceId, slot, victorios::sys::FaultReason::ProcessExit, nowTick)) {
            g_console.writeString("[VICTORIOS] WARN: drv crash fault report skipped\n");
        }
    }
    const size_t epIdx      = st.objectTable.findEndpointIndex(st.drvLiveEpId);
    const bool validEp      = epIdx < victorios::ipc::kMaxEndpoints;
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    victorios::smp::OptionalPreDisabledLockGuard epGuard(st.endpointLocks[validEp ? epIdx : 0U], validEp);
    victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
    victorios::smp::ScopedPreDisabledLockGuard cnodeGuard(st.cnodeLock);
    const uint32_t revokeSlots[] { 1U, 4U, 5U, 6U, 7U, 8U };
    for (const uint32_t capSlot : revokeSlots) {
        if (!revokeSlotIfPresent(cnode, capSlot))
            failBoot("[VICTORIOS] Primary drv cap revoke: FAIL\n");
    }
    victorios::ipc::Endpoint* const ep = validEp ? st.objectTable.endpointAt(epIdx) : nullptr;
    if ((ep != nullptr) && !ep->unlinkThread(&tcb)) {
        tcb.pendingSend      = nullptr;
        tcb.pendingIpc       = nullptr;
        tcb.waitingForReply  = false;
        tcb.awaitedServerTid = victorios::sched::kInvalidTid;
    }
    if (tcb.state != victorios::sched::ThreadState::Exited)
        st.scheduler.exitThread(&tcb, -1LL);
}

/// @brief Unregister `EDAC` and enqueue `PML4` destruction for an unscheduled `drv.elf` slot.
/// @param tcb Unscheduled driver thread control block.
/// @satisfies VICTORIOS-REDUND-003-07
void rollbackUnscheduledDrvSlot(victorios::sched::ThreadControlBlock& tcb) noexcept
{
    if (tcb.pml4Physical == 0ULL)
        return;
    edacUnregisterAddressSpace(tcb.pml4Physical);
    enqueueDestroyPml4(tcb.pml4Physical);
    tcb.pml4Physical = 0ULL;
}

/// @brief Finish Primary `drv.elf` sibling, FPU, scheduler, and `EDAC` teardown after off-CPU drain.
/// @param slot Revoked slot index (`0` or `1`).
/// @return True when Primary and all siblings are off-CPU and reclaimed.
/// @satisfies VICTORIOS-REDUND-003-06
bool finalizePrimaryDrvTeardown(uint8_t slot) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = drvThreadForSlot(slot);
    const uint64_t oldPml4                    = tcb.pml4Physical;
    if (!drainM6ServerSiblings(oldPml4, -1LL))
        return false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&tcb);
        if (!st.scheduler.removeExitedThread(tcb.tid))
            g_console.writeString("[VICTORIOS] WARN: primary drv already removed\n");
    }
    rollbackUnscheduledDrvSlot(tcb);
    return true;
}

/// @brief Open promoted Standby `drv.elf` output gates and wake it so `handleIpcReceive` returns `-EINTR`.
/// @param newActiveSlot Slot index promoted into `ActivePrimary` (`0` or `1`).
/// @param armRespawn True when bounded Hot-Standby respawn must run next.
/// @satisfies VICTORIOS-REDUND-003-07
void promoteStandbyDrvReplica(uint8_t newActiveSlot, bool armRespawn) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = drvThreadForSlot(newActiveSlot);
    victorios::ipc::CNode& cnode              = drvCNodeForSlot(newActiveSlot);
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
        const bool gateOk = revokeSlotIfPresent(cnode, 1U)
            && cnode.insert(
                1U, makeStandbyCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, st.drvLiveEpId))
            && grantStandbyHardwareOutputCaps(cnode);
        if (!gateOk)
            failBoot("[VICTORIOS] Standby drv gate promote: FAIL\n");
        __atomic_store_n(&st.drvActiveSlotAtomic, newActiveSlot, __ATOMIC_RELEASE);
        __atomic_store_n(&st.drvStandbyPromotedAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        if (armRespawn)
            __atomic_store_n(&st.drvRespawnPending, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        tcb.wakeTimedOut = false;
        if ((tcb.state == victorios::sched::ThreadState::Blocked) && !st.scheduler.wakeThread(tcb.tid))
            failBoot("[VICTORIOS] Standby drv wake: FAIL\n");
    }
    kickAllAps();
    g_console.writeString("[VICTORIOS] Live drv Active-Standby failover: OK\n");
}

/// @brief Check whether a promoted driver has released `drvStandbyEpId` so respawn can bind it safely.
/// @param activeSlot Currently promoted `drv.elf` slot index.
/// @param deadSlot Reclaimed slot index awaiting respawn.
/// @return True when `deadSlot` is clean and `activeSlot` cleared its old IPC pointers.
/// @satisfies VICTORIOS-REDUND-004-04
bool canSafelyRespawnSlot(uint8_t activeSlot, uint8_t deadSlot) noexcept
{
    KernelState& st                                    = kernelState();
    const victorios::sched::ThreadControlBlock& active = drvThreadForSlot(activeSlot);
    const victorios::sched::ThreadControlBlock& dead   = drvThreadForSlot(deadSlot);
    if ((dead.pml4Physical != 0ULL) || (__atomic_load_n(&dead.onCpu, __ATOMIC_ACQUIRE) != 0U)) {
        return false;
    }
    const size_t epIdx      = st.objectTable.findEndpointIndex(st.drvStandbyEpId);
    const bool validEp      = epIdx < victorios::ipc::kMaxEndpoints;
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    victorios::smp::OptionalPreDisabledLockGuard epGuard(st.endpointLocks[validEp ? epIdx : 0U], validEp);
    victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
    const victorios::ipc::Endpoint* const ep = validEp ? st.objectTable.endpointAt(epIdx) : nullptr;
    return (active.state != victorios::sched::ThreadState::Exited)
        && ((ep == nullptr) || ((ep->receiveWaiterCount() == 0U) && (ep->sendWaiterCount() == 0U)));
}

/// @brief Hand a crashed sole-survivor `drv.elf` back to `InitSupervisor` when respawn budget is spent.
/// @param activeSlot Currently active promoted slot index.
/// @satisfies VICTORIOS-REDUND-003-07
void handleExhaustedStandbyCrash(uint8_t activeSlot) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = drvThreadForSlot(activeSlot);
    bool crashed                              = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        crashed = (tcb.state == victorios::sched::ThreadState::Exited) && (tcb.exitCode != 0LL);
    }
    if (!crashed || (__atomic_load_n(&tcb.onCpu, __ATOMIC_ACQUIRE) != 0U) || !finalizePrimaryDrvTeardown(activeSlot))
        return;
    if (activeSlot == 1U) {
        const DrvStandbyLaunchSpec spec { st.drvStandbyMod, st.drvLiveEpId, st.drvVfsFrameId, st.drvRamdiskFrameId };
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
        const bool restored = populateClosedStandbyCNode(st.m6CNodes[0], spec)
            && revokeSlotIfPresent(st.m6CNodes[0], 1U)
            && st.m6CNodes[0].insert(
                1U, makeStandbyCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, st.drvLiveEpId))
            && grantStandbyHardwareOutputCaps(st.m6CNodes[0]);
        if (!restored)
            failBoot("[VICTORIOS] Drv cold-restart CNode restore: FAIL\n");
        st.m6Threads[0].state        = victorios::sched::ThreadState::Exited;
        st.m6Threads[0].exitCode     = -1LL;
        st.m6Threads[0].pml4Physical = 0ULL;
    }
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.drvFailover.reset();
    }
    __atomic_store_n(&st.drvStandbyActiveAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvStandbyPromotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvActiveSlotAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
}

/// @brief Arm and schedule a newly spawned Hot-Standby `drv.elf` replica.
/// @param deadSlot Reclaimed slot index receiving the new standby.
/// @param dead Thread control block of the replacement standby.
/// @return True when armed and queued cleanly.
/// @satisfies VICTORIOS-REDUND-003-06
bool finishStandbyRespawn(uint8_t deadSlot, victorios::sched::ThreadControlBlock& dead) noexcept
{
    KernelState& st = kernelState();
    configureProtectedServerThread(dead, drvPcidForSlot(deadSlot), false);
    edacRegisterUserPages(dead.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    bool armed             = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        armed = kernelBss().redundancyTable.replenishStandby(
                    kDrvGroupServiceId, deadSlot, dead.tid, dead.pml4Physical, nowTick)
            && st.drvFailover.completeStandbyRespawn(dead.pml4Physical);
    }
    if (!armed)
        return false;
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    if (!st.scheduler.addThread(&dead))
        failBoot("[VICTORIOS] Standby drv respawn sched: FAIL\n");
    return true;
}

/// @brief Respawn a fresh output-gated Hot-Standby `drv.elf` replica on clean frames after failover.
/// @param userSpace Active user address-space helper.
/// @satisfies VICTORIOS-REDUND-004-04
void tryRespawnDrvStandby(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept
{
    KernelState& st    = kernelState();
    bool eligible      = false;
    uint8_t activeSlot = 0U;
    uint8_t deadSlot   = 1U;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        eligible   = st.drvFailover.canRespawnStandby() && (st.drvStandbyMod != nullptr);
        activeSlot = st.drvFailover.activeSlot();
        deadSlot   = st.drvFailover.standbySlot();
    }
    if (!eligible) {
        __atomic_store_n(&st.drvRespawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        handleExhaustedStandbyCrash(activeSlot);
        return;
    }
    if (!canSafelyRespawnSlot(activeSlot, deadSlot))
        return;
    const DrvStandbyLaunchSpec spec { st.drvStandbyMod, st.drvLiveEpId, st.drvVfsFrameId, st.drvRamdiskFrameId };
    victorios::ipc::CNode& deadCNode           = drvCNodeForSlot(deadSlot);
    victorios::sched::ThreadControlBlock& dead = drvThreadForSlot(deadSlot);
    const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, st.drvStandbyMod, &deadCNode,
        drvKernelStackTopForSlot(deadSlot) };
    if (!populateClosedStandbyCNode(deadCNode, spec) || !initUserModuleThread(dead, userSpace, initSpec)
        || !finishStandbyRespawn(deadSlot, dead)) {
        rollbackUnscheduledDrvSlot(dead);
        __atomic_store_n(&st.drvRespawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        return;
    }
    __atomic_store_n(&st.drvStandbyPromotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvRespawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    kickAllAps();
    g_console.writeString("[VICTORIOS] Live drv Hot-Standby respawned: OK\n");
}

/// @brief Flip fault bits inside one tracked `drv.elf` page slot according to its codec.
/// @param slot Tracked `EDAC` slot descriptor.
/// @param backend Active physical page backend.
/// @return True when fault bits were injected cleanly.
/// @satisfies VICTORIOS-REDUND-003-09
bool corruptSlotWords(const victorios::mm::EdacPageSlot& slot, KernelPageBackend& backend) noexcept
{
    uint64_t* const words = static_cast<uint64_t*>(backend.physToVirt(slot.physAddr));
    if (words == nullptr)
        return false;
    if (slot.codec == victorios::mm::EdacCodec::SecDed64) {
        words[3] ^= (1ULL << 5U) | (1ULL << 37U);
        return true;
    }
    if (slot.codec == victorios::mm::EdacCodec::ReplicaCrc) {
        uint64_t* const repWords = static_cast<uint64_t*>(backend.physToVirt(slot.replicaPhys));
        if (repWords == nullptr)
            return false;
        words[3] ^= (1ULL << 5U);
        repWords[3] ^= (1ULL << 5U);
        return true;
    }
    words[3] ^= (1ULL << 5U);
    return true;
}

/// @brief Check basic eligibility of a Primary `drv.elf` tracker slot for live fault planting.
/// @param slot Candidate tracker slot pointer.
/// @param primaryPml4 Primary `drv.elf` `PML4` physical address.
/// @return True when non-null, owned, non-executable, and using a corruptible codec.
/// @satisfies VICTORIOS-REDUND-003-09
bool isBaseDrvFaultSlot(const victorios::mm::EdacPageSlot* slot, uint64_t primaryPml4) noexcept
{
    return (slot != nullptr) && (slot->pml4Phys == primaryPml4) && (slot->physAddr != 0ULL)
        && victorios::sys::isCorruptibleEdacCodec(slot->codec)
        && ((slot->origFlags & victorios::mm::kFlagNoExecute) != 0ULL);
}

/// @brief Find the lowest-address active unsealed writable non-stack slot of Primary `drv.elf`.
/// @param primaryPml4 Primary `drv.elf` `PML4` physical address.
/// @param stackFloor Lower virtual bound excluding user stack pages, or zero.
/// @return Matching tracker slot index, or `-1` when none qualifies.
/// @satisfies VICTORIOS-REDUND-003-09
int32_t findDrvPageFaultSlot(uint64_t primaryPml4, uint64_t stackFloor) noexcept
{
    int32_t bestIdx   = -1;
    uint64_t bestVirt = ~0ULL;
    for (size_t i = 0U; i < kEdacMaxTrackedPages; ++i) {
        const victorios::mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotAt(i);
        if (!isBaseDrvFaultSlot(slot, primaryPml4) || slot->readOnly || slot->sealed) {
            continue;
        }
        if ((stackFloor != 0ULL) && (slot->virtAddr >= stackFloor)) {
            continue;
        }
        if (slot->virtAddr < bestVirt) {
            bestVirt = slot->virtAddr;
            bestIdx  = static_cast<int32_t>(i);
        }
    }
    return bestIdx;
}

/// @brief Re-encode, seal, TLB-shootdown, and silently corrupt an active Primary `drv.elf` data page.
/// @param primaryPml4 Primary `drv.elf` `PML4` physical address.
/// @param userStackTop Initial user stack top used to exclude stack pages.
/// @return True when the sealed target page was corrupted for real `#PF` detection.
/// @satisfies VICTORIOS-REDUND-003-09
bool plantDrvUeForPageFault(uint64_t primaryPml4, uint64_t userStackTop) noexcept
{
    KernelState& st            = kernelState();
    constexpr uint64_t kMargin = 16ULL * victorios::mm::kPageSize4K;
    const uint64_t stackPage   = userStackTop & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t stackFloor  = (stackPage > kMargin) ? (stackPage - kMargin) : 0ULL;
    uint64_t targetVirt        = 0ULL;
    bool planted               = false;
    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(primaryPml4));
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        const int32_t slotIdx = findDrvPageFaultSlot(primaryPml4, stackFloor);
        if (slotIdx < 0) {
            return false;
        }
        const size_t idx                = static_cast<size_t>(slotIdx);
        victorios::mm::EdacPageSlot* sl = kernelBss().edacTracker.slotMutAt(idx);
        const uint64_t sealedFlags      = victorios::mm::computeSealedPteFlags(sl->origFlags, sl->enforce);
        victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
        if (!kernelBss().edacTracker.reencodeSlot(idx, *st.activePageBackend)
            || !mapper.updateLeaf4KFlags(primaryPml4, sl->virtAddr, sl->physAddr, sealedFlags)) {
            return false;
        }
        sl->sealed = true;
        targetVirt = sl->virtAddr;
        planted    = corruptSlotWords(*sl, *st.activePageBackend);
    }
    if (planted) {
        broadcastTlbShootdownRange(primaryPml4, targetVirt, 1ULL);
    }
    return planted;
}

} // namespace

/// @brief Return the currently active `drv.elf` replica slot index (`0` or `1`).
/// @satisfies VICTORIOS-REDUND-004-04
uint8_t activeDrvSlot() noexcept
{
    return __atomic_load_n(&kernelState().drvActiveSlotAtomic, __ATOMIC_ACQUIRE);
}

/// @brief Return the `ThreadControlBlock` bound to `drv.elf` replica slot `slot`.
/// @satisfies VICTORIOS-REDUND-004-04
victorios::sched::ThreadControlBlock& drvThreadForSlot(uint8_t slot) noexcept
{
    KernelState& st = kernelState();
    return slot == 0U ? st.m6Threads[0] : st.drvStandbyThread;
}

/// @brief Return true when the currently active `drv.elf` replica has exited.
/// @satisfies VICTORIOS-REDUND-004-04
bool isActiveDrvExited() noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    return drvThreadForSlot(activeDrvSlot()).state == victorios::sched::ThreadState::Exited;
}

/// @brief Return true when the currently active `drv.elf` replica exited with status zero.
/// @satisfies VICTORIOS-REDUND-004-04
bool didActiveDrvExitZero() noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    const victorios::sched::ThreadControlBlock& tcb = drvThreadForSlot(activeDrvSlot());
    return (tcb.state == victorios::sched::ThreadState::Exited) && (tcb.exitCode == 0LL);
}

/// @brief Return true atomically when a Hot-Standby `drv.elf` replica is active for this `M6` pass.
/// @satisfies VICTORIOS-REDUND-003-07
bool isDrvStandbyActive() noexcept
{
    return __atomic_load_n(&kernelState().drvStandbyActiveAtomic, __ATOMIC_ACQUIRE) != 0U;
}

/// @brief Return true atomically once Hot-Standby `drv.elf` owns `drvLiveEpId`.
/// @satisfies VICTORIOS-REDUND-003-07
bool isDrvStandbyPromoted() noexcept
{
    return __atomic_load_n(&kernelState().drvStandbyPromotedAtomic, __ATOMIC_ACQUIRE) != 0U;
}

/// @brief Spawn the output-gated Hot-Standby `drv.elf` replica when group `1` configures a standby.
/// @satisfies VICTORIOS-REDUND-003-07
bool initDrvStandbyReplica(
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const DrvStandbyLaunchSpec& spec) noexcept
{
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.drvFailover.reset();
    }
    __atomic_store_n(&st.drvStandbyActiveAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvStandbyPromotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvActiveSlotAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvRespawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    st.drvLiveEpId             = spec.drvEpId;
    st.drvStandbyMod           = spec.drvMod;
    st.drvVfsFrameId           = spec.vfsDrvFrameId;
    st.drvRamdiskFrameId       = spec.ramdiskFrameId;
    st.drvDoubleScrubRemaining = (st.drvLiveFaultInjectMode == victorios::sys::LiveFaultInjectMode::DoubleScrub)
        ? static_cast<uint8_t>(2U)
        : static_cast<uint8_t>(0U);
    if ((spec.drvMod == nullptr) || !isDrvStandbyConfigured())
        return true;
    if (((st.drvStandbyEpId == 0ULL) && (st.objectTable.createEndpoint(st.drvStandbyEpId) == nullptr))
        || !populateClosedStandbyCNode(st.drvStandbyCNode, spec)) {
        return false;
    }
    const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, spec.drvMod, &st.drvStandbyCNode,
        kernelBss().drvStandbyKernelStack.top() };
    if (!initUserModuleThread(st.drvStandbyThread, userSpace, initSpec)) {
        rollbackUnscheduledDrvSlot(st.drvStandbyThread);
        return false;
    }
    configureProtectedServerThread(st.drvStandbyThread, kDrvStandbyPcid, false);
    edacRegisterUserPages(st.drvStandbyThread.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    bool armed = registerLiveDrvPairInTable();
    if (armed) {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        armed = st.drvFailover.arm(st.m6Threads[0].pml4Physical, st.drvStandbyThread.pml4Physical);
    }
    if (!armed) {
        rollbackUnscheduledDrvSlot(st.drvStandbyThread);
        return false;
    }
    __atomic_store_n(&st.drvStandbyActiveAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    return true;
}

/// @brief Execute revoke-before-promote failover and bounded standby respawn for `drv.elf`.
/// @satisfies VICTORIOS-REDUND-003-07
void serviceDrvStandbyFailover(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept
{
    KernelState& st = kernelState();
    if (!isDrvStandbyActive())
        return;
    if (isDrvStandbyPromoted()) {
        tryRespawnDrvStandby(userSpace);
        return;
    }
    const uint8_t curSlot                        = activeDrvSlot();
    victorios::sched::ThreadControlBlock& curTcb = drvThreadForSlot(curSlot);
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
        step = st.drvFailover.pollFailover(primaryCrash, true, reportCrash);
    }
    if (step == victorios::sys::FailoverStep::RevokePrimary) {
        revokePrimaryDrvStage(curSlot, reportCrash);
        primaryOnCpu = __atomic_load_n(&curTcb.onCpu, __ATOMIC_ACQUIRE) != 0U;
    }
    if (((step != victorios::sys::FailoverStep::RevokePrimary)
            && (step != victorios::sys::FailoverStep::WaitPrimaryOffCpu))
        || primaryOnCpu || !finalizePrimaryDrvTeardown(curSlot)) {
        return;
    }
    uint8_t newActiveSlot = curSlot;
    bool armRespawn       = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        step          = st.drvFailover.pollFailover(primaryCrash, false, reportCrash);
        newActiveSlot = st.drvFailover.activeSlot();
        armRespawn    = st.drvFailover.canRespawnStandby();
    }
    if (step == victorios::sys::FailoverStep::PromoteStandby)
        promoteStandbyDrvReplica(newActiveSlot, armRespawn);
}

/// @brief Return true when `mode` injects a kernel-side `EDAC` fault into `drv.elf`.
/// @param mode Armed fault-injection mode.
/// @return True for `Scrub`, `PageFault`, or `DoubleScrub`.
/// @satisfies VICTORIOS-REDUND-003-09
bool isEdacFaultInjectMode(victorios::sys::LiveFaultInjectMode mode) noexcept
{
    return (mode == victorios::sys::LiveFaultInjectMode::Scrub)
        || (mode == victorios::sys::LiveFaultInjectMode::PageFault)
        || (mode == victorios::sys::LiveFaultInjectMode::DoubleScrub);
}

/// @brief Check whether `drv.elf` replicas are quiescent and consume one fault-injection shot.
/// @param mode Active fault-injection mode.
/// @param curSlot Currently active driver slot index.
/// @param outActivePml4 Output active `PML4` physical address when ready to plant.
/// @param outActiveStackTop Output active user stack top address.
/// @return True when ready to plant the fault now.
/// @satisfies VICTORIOS-REDUND-003-09
bool readyToPlantDrvFault(victorios::sys::LiveFaultInjectMode mode, uint8_t curSlot, uint64_t& outActivePml4,
    uint64_t& outActiveStackTop) noexcept
{
    KernelState& st = kernelState();
    if ((mode == victorios::sys::LiveFaultInjectMode::DoubleScrub)
        && ((st.drvDoubleScrubRemaining == 0U) || (curSlot != static_cast<uint8_t>(2U - st.drvDoubleScrubRemaining)))) {
        return false;
    }
    const victorios::sched::ThreadControlBlock& activeTcb  = drvThreadForSlot(curSlot);
    const victorios::sched::ThreadControlBlock& standbyTcb = drvThreadForSlot(static_cast<uint8_t>(1U - curSlot));
    bool bothQuiescent                                     = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        bothQuiescent = (activeTcb.state == victorios::sched::ThreadState::Blocked)
            && (standbyTcb.state == victorios::sched::ThreadState::Blocked);
    }
    if (!bothQuiescent || (st.activePageBackend == nullptr))
        return false;
    if (mode == victorios::sys::LiveFaultInjectMode::DoubleScrub) {
        --st.drvDoubleScrubRemaining;
        if (st.drvDoubleScrubRemaining == 0U)
            st.drvLiveFaultInjectMode = victorios::sys::LiveFaultInjectMode::None;
    } else {
        st.drvLiveFaultInjectMode = victorios::sys::LiveFaultInjectMode::None;
    }
    outActivePml4     = activeTcb.pml4Physical;
    outActiveStackTop = activeTcb.userStackTop;
    return true;
}

/// @brief Plant fault bits silently into one readable server page for timer-scrub detection.
/// @satisfies VICTORIOS-REDUND-003-09
bool plantServerUeForScrub(uint64_t targetPml4) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    const victorios::mm::EdacPageSlot* fallback = nullptr;
    for (size_t i = 0U; i < kEdacMaxTrackedPages; ++i) {
        const victorios::mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotAt(i);
        if (!isBaseDrvFaultSlot(slot, targetPml4))
            continue;
        if (slot->readOnly)
            return corruptSlotWords(*slot, *st.activePageBackend);
        if ((fallback == nullptr) && slot->sealed)
            fallback = slot;
    }
    return (fallback != nullptr) && corruptSlotWords(*fallback, *st.activePageBackend);
}

/// @brief Inject a live uncorrectable `EDAC` fault into the quiescent active `drv.elf` when armed.
/// @satisfies VICTORIOS-REDUND-003-07
void maybeInjectLiveDrvUeFault() noexcept
{
    const victorios::sys::LiveFaultInjectMode mode = kernelState().drvLiveFaultInjectMode;
    if (!isEdacFaultInjectMode(mode) || !isDrvStandbyActive() || isDrvStandbyPromoted())
        return;
    uint64_t primaryPml4  = 0ULL;
    uint64_t userStackTop = 0ULL;
    if (!readyToPlantDrvFault(mode, activeDrvSlot(), primaryPml4, userStackTop))
        return;
    if (mode == victorios::sys::LiveFaultInjectMode::PageFault) {
        if (!plantDrvUeForPageFault(primaryPml4, userStackTop))
            failBoot("[VICTORIOS] Live drv Primary EDAC fault plant (pf): FAIL\n");
        g_console.writeString("[VICTORIOS] Live drv Primary EDAC fault planted (pf): OK\n");
        return;
    }
    if (!plantServerUeForScrub(primaryPml4))
        failBoot("[VICTORIOS] Live drv Primary EDAC fault plant (scrub): FAIL\n");
    g_console.writeString("[VICTORIOS] Live drv Primary EDAC fault planted (scrub): OK\n");
}

/// @brief Stop an unpromoted Hot-Standby `drv.elf` replica before APs drain at Milestone 6 shutdown.
/// @satisfies VICTORIOS-REDUND-003-07
void shutdownUnpromotedDrvStandby() noexcept
{
    KernelState& st = kernelState();
    if (!isDrvStandbyActive() || isDrvStandbyPromoted())
        return;
    victorios::sys::FailoverStep step = victorios::sys::FailoverStep::None;
    uint8_t standbySlot               = 1U;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        standbySlot = st.drvFailover.standbySlot();
        step        = st.drvFailover.pollShutdown(true);
    }
    if (step != victorios::sys::FailoverStep::StopStandby)
        return;
    victorios::sched::ThreadControlBlock& tcb = drvThreadForSlot(standbySlot);
    const size_t epIdx                        = st.objectTable.findEndpointIndex(st.drvStandbyEpId);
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
    if (tcb.state != victorios::sched::ThreadState::Exited)
        st.scheduler.exitThread(&tcb, 0LL);
}

/// @brief Reclaim a single drained `drv.elf` slot's FPU, scheduler, and `EDAC` address space.
/// @param tcb Target driver thread control block.
/// @satisfies VICTORIOS-REDUND-004-04
void reclaimDrvSlotAfterDrain(victorios::sched::ThreadControlBlock& tcb) noexcept
{
    if (tcb.pml4Physical == 0ULL)
        return;
    if (__atomic_load_n(&tcb.onCpu, __ATOMIC_ACQUIRE) != 0U)
        failBoot("[VICTORIOS] Standby drv still on CPU after drain\n");
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&tcb);
        if (!st.scheduler.removeExitedThread(tcb.tid))
            g_console.writeString("[VICTORIOS] WARN: standby drv already removed\n");
    }
    rollbackUnscheduledDrvSlot(tcb);
}

/// @brief Reclaim standby `drv.elf` `EDAC`, scheduler, FPU, and `PML4` state after APs return to idle.
/// @satisfies VICTORIOS-REDUND-003-07
void reclaimDrvStandbyAfterDrain() noexcept
{
    KernelState& st = kernelState();
    if (!isDrvStandbyActive())
        return;
    reclaimDrvSlotAfterDrain(st.drvStandbyThread);
    if (activeDrvSlot() == 1U)
        reclaimDrvSlotAfterDrain(st.m6Threads[0]);
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.drvFailover.reset();
    }
    __atomic_store_n(&st.drvStandbyActiveAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvStandbyPromotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvActiveSlotAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvRespawnPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
}

} // namespace victorios::kernel
