#include "KernelDeclarations.hpp"

/// @brief Provisioning, quarantine, shutdown, and reclamation lifecycle for voted `net.elf` replicas.
namespace victorios::kernel {

namespace {

/// @brief Logical service identifier for `net.elf`.
inline constexpr uint32_t kNetGroupServiceId = 4U;

/// @brief Base hardware `PCID` reserved for extra voted `net.elf` replicas (`1..3`, disjoint from fork pool).
inline constexpr uint16_t kVotedNetBasePcid = 137U;

/// @brief Return the root capability table bound to voted `net.elf` slot `slot` (`0..3`).
/// @param slot Replica slot index.
/// @return Mutable CNode reference.
/// @satisfies VICTORIOS-REDUND-004-02
victorios::ipc::CNode& votedNetCNodeForSlot(uint8_t slot) noexcept
{
    return slot == 0U ? kernelState().m6CNodes[3] : kernelBss().votedNetCNodes[slot - 1U];
}

/// @brief Construct a capability descriptor for voted `net.elf` CNodes.
/// @param kind Capability object kind.
/// @param rights Permission bitmask.
/// @param objectId Kernel object identifier.
/// @return Constructed `Capability`.
/// @satisfies VICTORIOS-REDUND-004-02
victorios::ipc::Capability makeVotedCap(
    victorios::ipc::CapabilityKind kind, uint32_t rights, uint64_t objectId) noexcept
{
    return victorios::ipc::Capability {
        .kind     = kind,
        .rights   = victorios::ipc::CapabilityRights { rights },
        .objectId = objectId,
        .badge    = 0ULL,
    };
}

/// @brief Resolve the physical address of a registered `ObjectTable` frame ID.
/// @param frameId Registered frame object ID.
/// @return Physical base address, or zero when absent.
/// @satisfies VICTORIOS-REDUND-004-02
uint64_t lookupFramePhys(uint64_t frameId) noexcept
{
    const victorios::ipc::SharedFrame* const f = kernelState().objectTable.findFrame(frameId);
    return f != nullptr ? f->physicalAddress : 0ULL;
}

/// @brief Allocate or zero-reuse private endpoints and `SharedIpcBuffer` pools for `replicaCount` replicas.
/// @param pageBackend Active physical page backend.
/// @param replicaCount Number of replicas (`3` or `4`).
/// @return True when all endpoints and buffers are ready.
/// @satisfies VICTORIOS-REDUND-004-02
bool ensureVotedNetResources(const KernelPageBackend& pageBackend, uint8_t replicaCount) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    for (uint8_t r = 0U; r < replicaCount; ++r) {
        if ((bss.votedNetEpIds[r] == 0ULL) && (st.objectTable.createEndpoint(bss.votedNetEpIds[r]) == nullptr)) {
            return false;
        }
        for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers; ++w) {
            if (bss.votedNetBufPhys[r][w] == 0ULL) {
                const uint64_t phys = pageBackend.allocateZeroedIpcBuffer();
                if ((phys == 0ULL)
                    || !st.objectTable.registerFrame(
                        phys, sizeof(victorios::ipc::SharedIpcBuffer), bss.votedNetBufFrameIds[r][w])) {
                    return false;
                }
                bss.votedNetBufPhys[r][w] = phys;
            } else {
                void* const virt = pageBackend.physToVirt(bss.votedNetBufPhys[r][w]);
                if (virt != nullptr) {
                    memset(virt, 0, sizeof(victorios::ipc::SharedIpcBuffer));
                }
            }
        }
    }
    return true;
}

/// @brief Replace endpoint and buffer capabilities in a voted `net.elf` replica CNode.
/// @param cnode Target replica CNode.
/// @param slot Replica slot index (`0..3`).
/// @param resetFresh True to clear `cnode` first (non-hardware-owning replicas `1..3`).
/// @return True when all private endpoint and buffer capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-004-02
bool populateVotedReplicaCNode(victorios::ipc::CNode& cnode, uint8_t slot, bool resetFresh) noexcept
{
    KernelBssStorage& bss = kernelBss();
    if (resetFresh) {
        cnode = victorios::ipc::CNode {};
    } else {
        const uint32_t oldSlots[] { 1U, 2U, 6U, 7U, 8U };
        for (const uint32_t s : oldSlots) {
            if ((cnode.lookup(s) != nullptr) && !cnode.revoke(s)) {
                return false;
            }
        }
    }
    constexpr uint32_t kRw = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    if (!cnode.insert(1U,
            makeVotedCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, bss.votedNetEpIds[slot]))
        || !cnode.insert(
            2U, makeVotedCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, bss.votedNetBufFrameIds[slot][0]))) {
        return false;
    }
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers - 1U; ++w) {
        if (!cnode.insert(static_cast<uint32_t>(6U + w),
                makeVotedCap(
                    victorios::ipc::CapabilityKind::MemoryFrame, kRw, bss.votedNetBufFrameIds[slot][w + 1U]))) {
            return false;
        }
    }
    return true;
}

/// @brief Unregister `EDAC` and enqueue `PML4` destruction for unscheduled extra `net.elf` replicas.
/// @param count Number of extra replicas (`1..count-1`) to roll back.
/// @satisfies VICTORIOS-REDUND-004-02
void rollbackSpawnedVotedNetReplicas(uint8_t count) noexcept
{
    for (uint8_t r = 1U; r < count; ++r) {
        victorios::sched::ThreadControlBlock& t = votedNetThreadForSlot(r);
        if (t.pml4Physical != 0ULL) {
            edacUnregisterAddressSpace(t.pml4Physical);
            enqueueDestroyPml4(t.pml4Physical);
            t.pml4Physical = 0ULL;
        }
    }
}

/// @brief Spawn extra non-hardware-owning `net.elf` replicas (`1..replicaCount-1`).
/// @param userSpace Active user address-space helper.
/// @param netMod Network server boot module descriptor.
/// @param replicaCount Total replica count (`3` or `4`).
/// @return True when all extra replicas loaded cleanly.
/// @satisfies VICTORIOS-REDUND-004-02
bool spawnExtraVotedNetReplicas(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* netMod, uint8_t replicaCount) noexcept
{
    KernelState& st = kernelState();
    for (uint8_t r = 1U; r < replicaCount; ++r) {
        victorios::ipc::CNode& cnode            = votedNetCNodeForSlot(r);
        victorios::sched::ThreadControlBlock& t = votedNetThreadForSlot(r);
        if (!populateVotedReplicaCNode(cnode, r, true)) {
            rollbackSpawnedVotedNetReplicas(r);
            return false;
        }
        const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, netMod, &cnode,
            kernelBss().votedNetKernelStacks[r - 1U].top() };
        if (!initUserModuleThread(t, userSpace, initSpec)) {
            rollbackSpawnedVotedNetReplicas(static_cast<uint8_t>(r + 1U));
            return false;
        }
        configureProtectedServerThread(t, static_cast<uint16_t>(kVotedNetBasePcid + r), false);
        edacRegisterUserPages(t.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    }
    return true;
}

/// @brief Register and attach all voted `net.elf` replicas in `redundancyTable` and `votedNetProxy`.
/// @param grpSpec Group specification for `group 4`.
/// @param replicaCount Total replica count (`3` or `4`).
/// @return True when group and proxy configured cleanly.
/// @satisfies VICTORIOS-REDUND-004-02
bool attachVotedNetGroup(const victorios::sys::RedundancyGroupSpec& grpSpec, uint8_t replicaCount) noexcept
{
    KernelState& st        = kernelState();
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    const uint32_t cpus    = st.configuredCpuCount == 0U ? 1U : st.configuredCpuCount;
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    if (!kernelBss().redundancyTable.configureGroup(grpSpec, cpus)
        || !st.votedNetProxy.configure(
            grpSpec.serviceId, grpSpec.voters, grpSpec.quorum, grpSpec.standbys, grpSpec.simplexFallback)) {
        return false;
    }
    for (uint8_t r = 0U; r < replicaCount; ++r) {
        const victorios::sched::ThreadControlBlock& t = votedNetThreadForSlot(r);
        if (!kernelBss().redundancyTable.attachReplica(kNetGroupServiceId, r, t.tid, t.pml4Physical, nowTick)) {
            return false;
        }
    }
    return true;
}

/// @brief Clear voted-net runtime atomics and copy caller-side shared buffer physical addresses.
/// @param spec Launch resources for the voted network ensemble.
/// @satisfies VICTORIOS-REDUND-004-05
void resetVotedNetRuntime(const VotedNetLaunchSpec& spec) noexcept
{
    KernelState& st = kernelState();
    __atomic_store_n(&st.votedNetActiveAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedNetReplicaCountAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedNetPendingQuarantineMask, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedNetRoundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    st.votedNetFrontDoorEpId    = spec.frontDoorEpId;
    st.votedNetCallerBufPhys[0] = lookupFramePhys(spec.posixNetFrameId);
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers - 1U; ++w) {
        st.votedNetCallerBufPhys[w + 1U] = lookupFramePhys(spec.extraNetFrameIds[w]);
    }
}

/// @brief Reclaim a single drained voted `net.elf` replica (`1..3`).
/// @param slot Replica slot index (`1..3`).
/// @satisfies VICTORIOS-REDUND-004-05
void reclaimSingleVotedReplica(uint8_t slot) noexcept
{
    victorios::sched::ThreadControlBlock& tcb = votedNetThreadForSlot(slot);
    if (tcb.pml4Physical == 0ULL) {
        return;
    }
    if (__atomic_load_n(&tcb.onCpu, __ATOMIC_ACQUIRE) != 0U) {
        failBoot("[VICTORIOS] Voted net replica still on CPU after drain\n");
    }
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&tcb);
        if (!st.scheduler.removeExitedThread(tcb.tid)) {
            writeKernelConsole("[VICTORIOS] WARN: voted net replica already removed\n");
        }
    }
    edacUnregisterAddressSpace(tcb.pml4Physical);
    enqueueDestroyPml4(tcb.pml4Physical);
    tcb.pml4Physical = 0ULL;
}

/// @brief Stop and unlink one voted `net.elf` replica thread safely (`L3` -> `L4`).
/// @param slot Replica slot index (`0..3`).
/// @param exitCode Exit status recorded for the terminated replica.
/// @satisfies VICTORIOS-REDUND-004-05
void stopVotedReplica(uint8_t slot, int64_t exitCode) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = votedNetThreadForSlot(slot);
    const size_t epIdx                        = st.objectTable.findEndpointIndex(kernelBss().votedNetEpIds[slot]);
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
        st.scheduler.exitThread(&tcb, exitCode);
    }
}

/// @brief If hardware-owner slot `0` died abnormally and is off CPU, unregister its `EDAC` pages.
/// @satisfies VICTORIOS-REDUND-004-11
void reclaimDeadOwnerSlotZero() noexcept
{
    KernelState& st                          = kernelState();
    victorios::sched::ThreadControlBlock& t0 = votedNetThreadForSlot(0U);
    bool dead0                               = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        dead0 = (t0.state == victorios::sched::ThreadState::Exited) && (t0.exitCode != 0LL);
    }
    if (dead0 && (__atomic_load_n(&t0.onCpu, __ATOMIC_ACQUIRE) == 0U) && (t0.pml4Physical != 0ULL)) {
        edacUnregisterAddressSpace(t0.pml4Physical);
    }
}

} // namespace

/// @brief Return the `ThreadControlBlock` bound to voted `net.elf` slot `slot` (`0..3`).
/// @param slot Replica slot index (`0..3`).
/// @return Mutable thread control block reference.
/// @satisfies VICTORIOS-REDUND-004-02
victorios::sched::ThreadControlBlock& votedNetThreadForSlot(uint8_t slot) noexcept
{
    return slot == 0U ? kernelState().m6Threads[3] : kernelBss().votedNetThreads[slot - 1U];
}

/// @brief Return true atomically when live voted `net.elf` IPC is active.
/// @satisfies VICTORIOS-REDUND-004-05
bool isVotedNetActive() noexcept
{
    return __atomic_load_n(&kernelState().votedNetActiveAtomic, __ATOMIC_ACQUIRE) != 0U;
}

/// @brief Return true atomically when `epId` is the intercepted voted `net.elf` front door.
/// @satisfies VICTORIOS-REDUND-004-05
bool isVotedFrontDoorEndpoint(uint64_t epId) noexcept
{
    const KernelState& st = kernelState();
    return (epId != 0ULL) && isVotedNetActive() && (epId == st.votedNetFrontDoorEpId);
}

/// @brief Return true when `pml4Phys` belongs to any active voted `net.elf` replica.
/// @satisfies VICTORIOS-REDUND-004-05
bool isVotedNetReplicaPml4(uint64_t pml4Phys) noexcept
{
    if (pml4Phys == 0ULL) {
        return false;
    }
    const uint8_t count = __atomic_load_n(&kernelState().votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; (r < count) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
        if (votedNetThreadForSlot(r).pml4Physical == pml4Phys) {
            return true;
        }
    }
    return false;
}

/// @brief Quarantine the voted `net.elf` slot owning `pml4Phys` (caller holds `st.redundancyLock`).
/// @param st Global kernel state owning `redundancyLock` and `votedNetProxy`.
/// @param pml4Phys Physical `PML4` address experiencing an uncorrectable `EDAC` fault.
/// @return Bitmask of the quarantined slot, or zero when unmatched or already quarantined.
/// @satisfies VICTORIOS-REDUND-004-05
uint8_t notifyVotedNetEdacUeUnlocked(KernelState& st, uint64_t pml4Phys) noexcept VICTORIOS_REQUIRES(st.redundancyLock)
{
    if ((pml4Phys == 0ULL) || !isVotedNetActive()) {
        return 0U;
    }
    const uint8_t count = __atomic_load_n(&st.votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; (r < count) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
        if (votedNetThreadForSlot(r).pml4Physical == pml4Phys) {
            return st.votedNetProxy.quarantineSlotForEdac(r);
        }
    }
    return 0U;
}

/// @brief Provision isolated Lockstep or `TMR` `net.elf` replicas when `group 4` configures `V >= 2`.
/// @satisfies VICTORIOS-REDUND-004-02
bool initVotedNetReplicas(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const VotedNetLaunchSpec& spec) noexcept
{
    KernelState& st = kernelState();
    resetVotedNetRuntime(spec);
    if ((spec.netMod == nullptr) || !st.redundancyInitialized) {
        return true;
    }
    victorios::sys::RedundancyGroupSpec grpSpec {};
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.votedNetProxy.reset();
        const victorios::sys::RedundancyGroup* const grp = kernelBss().redundancyTable.findGroup(kNetGroupServiceId);
        if ((grp == nullptr) || !grp->active || (grp->spec.voters < 2U)) {
            return true;
        }
        grpSpec = grp->spec;
    }
    // Synchronous voting verifies liveness on every round; suppress idle timeouts on net replicas.
    grpSpec.heartbeatTimeoutTicks = 0ULL;
    grpSpec.inflightTimeoutTicks  = 0ULL;
    const uint8_t replicaCount    = static_cast<uint8_t>(grpSpec.voters + grpSpec.standbys);
    if ((replicaCount > victorios::sys::kMaxRedundancyReplicas) || !ensureVotedNetResources(pageBackend, replicaCount)
        || !kernelRandomBytes(st.votedNetEntropySeed, sizeof(st.votedNetEntropySeed))
        || !spawnExtraVotedNetReplicas(userSpace, spec.netMod, replicaCount)) {
        return false;
    }
    if (!populateVotedReplicaCNode(st.m6CNodes[3], 0U, false) || !attachVotedNetGroup(grpSpec, replicaCount)) {
        rollbackSpawnedVotedNetReplicas(replicaCount);
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.votedNetProxy.reset();
        return false;
    }
    __atomic_store_n(&st.votedNetReplicaCountAtomic, replicaCount, __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedNetActiveAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    return true;
}

/// @brief Add extra voted `net.elf` replica threads to the global scheduler.
/// @satisfies VICTORIOS-REDUND-004-11
bool registerVotedNetInScheduler() noexcept
{
    if (!isVotedNetActive()) {
        return true;
    }
    KernelState& st     = kernelState();
    const uint8_t count = __atomic_load_n(&st.votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 1U; r < count; ++r) {
        if (!st.scheduler.addThread(&votedNetThreadForSlot(r))) {
            return false;
        }
    }
    return true;
}

/// @brief Revoke `NIC` `MMIO`, `DMA`, and `IRQ` capability slots (`3..5`) from replica `slot`.
/// @param slot Replica slot index relinquishing hardware ownership.
/// @satisfies VICTORIOS-REDUND-004-05
void revokeVotedNetHwCaps(uint8_t slot) noexcept
{
    KernelState& st              = kernelState();
    victorios::ipc::CNode& cnode = votedNetCNodeForSlot(slot);
    victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
    const uint32_t hwSlots[] { 3U, 4U, 5U };
    for (const uint32_t s : hwSlots) {
        if (cnode.lookup(s) != nullptr) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort NIC capability revocation
            (void)cnode.revoke(s);
        }
    }
}

/// @brief Grant `NIC` `MMIO`, `DMA`, and `IRQ` capability slots (`3..5`) to healthy survivor `newOwner`.
/// @param newOwner Healthy replica slot assuming hardware ownership.
/// @return True when required hardware capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-004-11
bool grantVotedNetHwCaps(uint8_t newOwner) noexcept
{
    KernelState& st = kernelState();
    if ((st.nicMmioFrameId == 0ULL) || (st.nicDmaFrameId == 0ULL)) {
        return true;
    }
    const bool hasIrq = st.ioApicReady && (st.nicIrqGsi < victorios::arch::x86_64::kMaxIoApicIrqs);
    if (hasIrq) {
        victorios::smp::ScopedLockGuard ioGuard(st.ioApicLock);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - mask GSI before transferring IRQ capability
        (void)st.ioApic.maskGsi(st.nicIrqGsi);
        __atomic_store_n(&st.irqPendingCount[st.nicIrqGsi], 0ULL, __ATOMIC_RELEASE);
    }
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    victorios::ipc::CNode& cnode                  = votedNetCNodeForSlot(newOwner);
    victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
    if (!cnode.insert(3U, makeVotedCap(kMem, kRw, st.nicMmioFrameId))
        || !cnode.insert(4U, makeVotedCap(kMem, kRw, st.nicDmaFrameId))) {
        return false;
    }
    if (hasIrq
        && !cnode.insert(
            5U, makeVotedCap(victorios::ipc::CapabilityKind::Irq, kRw, victorios::ipc::encodeIrqGsi(st.nicIrqGsi)))) {
        return false;
    }
    return true;
}

/// @brief Promote a surviving healthy replica to `NIC` hardware owner after `oldOwner` is revoked.
/// @param oldOwner Quarantined replica slot whose `NIC` capabilities were already revoked.
/// @satisfies VICTORIOS-REDUND-004-11
void tryPromoteHealthyVotedNetOwner(uint8_t oldOwner) noexcept
{
    KernelState& st  = kernelState();
    uint8_t newOwner = static_cast<uint8_t>(victorios::sys::kMaxRedundancyReplicas);
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        if (st.votedNetProxy.hardwareOwnerSlot() == oldOwner) {
            newOwner = st.votedNetProxy.selectHealthyOwnerCandidate();
        }
    }
    if (newOwner >= victorios::sys::kMaxRedundancyReplicas) {
        return;
    }
    bool alive = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        alive = (votedNetThreadForSlot(newOwner).state != victorios::sched::ThreadState::Exited);
    }
    if (!alive || !grantVotedNetHwCaps(newOwner)) {
        return;
    }
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    (void)st.votedNetProxy.transferHardwareOwner(newOwner);
}

/// @brief Tear down one quarantined voted `net.elf` replica and report whether it stayed on CPU.
/// @param slot Replica slot index to stop and reclaim.
/// @param isOwner True when `slot` owns the `NIC` hardware capabilities.
/// @return True when retry is required because `slot` is still executing on a CPU.
/// @satisfies VICTORIOS-REDUND-004-11
bool quarantineSingleVotedNetSlot(uint8_t slot, bool isOwner) noexcept
{
    stopVotedReplica(slot, -1LL);
    if (__atomic_load_n(&votedNetThreadForSlot(slot).onCpu, __ATOMIC_ACQUIRE) != 0U) {
        return true;
    }
    if (isOwner) {
        revokeVotedNetHwCaps(slot);
    }
    if (slot == 0U) {
        reclaimDeadOwnerSlotZero();
        writeKernelConsole(isOwner ? "[VICTORIOS] Live voted net owner slot 0 revoked: OK\n"
                                   : "[VICTORIOS] Live voted net replica quarantined: OK\n");
    } else {
        reclaimSingleVotedReplica(slot);
        writeKernelConsole("[VICTORIOS] Live voted net replica quarantined: OK\n");
    }
    if (isOwner) {
        tryPromoteHealthyVotedNetOwner(slot);
    }
    return false;
}

/// @brief Tear down and reclaim any dissenting or EDAC-faulted voted `net.elf` replicas.
/// @satisfies VICTORIOS-REDUND-004-11
void serviceVotedNetQuarantine() noexcept
{
    if (!isVotedNetActive()) {
        return;
    }
    KernelState& st = kernelState();
    if (__atomic_load_n(&st.votedNetPendingQuarantineMask, __ATOMIC_ACQUIRE) == 0U) {
        return;
    }
    static uint8_t s_quarantineBusy = 0U;
    uint8_t expected                = 0U;
    if (!__atomic_compare_exchange_n(
            &s_quarantineBusy, &expected, static_cast<uint8_t>(1U), false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
        return;
    }
    victorios::types::ScopeExit releaseBusy(
        []() noexcept { __atomic_store_n(&s_quarantineBusy, static_cast<uint8_t>(0U), __ATOMIC_RELEASE); });
    const uint8_t activeMask = __atomic_load_n(&st.votedNetPendingQuarantineMask, __ATOMIC_ACQUIRE);
    uint8_t curOwner         = 0U;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        curOwner = st.votedNetProxy.hardwareOwnerSlot();
    }
    const uint8_t cnt   = __atomic_load_n(&st.votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    uint8_t clearedMask = 0U;
    for (uint8_t r = 0U; r < cnt; ++r) {
        const unsigned int bit = 1U << static_cast<unsigned int>(r);
        if ((r != curOwner) && ((static_cast<unsigned int>(activeMask) & bit) != 0U)
            && !quarantineSingleVotedNetSlot(r, false)) {
            clearedMask = static_cast<uint8_t>(static_cast<unsigned int>(clearedMask) | bit);
        }
    }
    const unsigned int ownerBit = 1U << static_cast<unsigned int>(curOwner);
    if ((curOwner < cnt) && ((static_cast<unsigned int>(activeMask) & ownerBit) != 0U)
        && !quarantineSingleVotedNetSlot(curOwner, true)) {
        clearedMask = static_cast<uint8_t>(static_cast<unsigned int>(clearedMask) | ownerBit);
    }
    const uint8_t keepMask = static_cast<uint8_t>(~static_cast<unsigned int>(clearedMask));
    __atomic_and_fetch(&st.votedNetPendingQuarantineMask, keepMask, __ATOMIC_ACQ_REL);
}

/// @brief Return true while any non-quarantined voted `net.elf` replica has not yet exited.
/// @satisfies VICTORIOS-REDUND-004-11
bool isVotedNetEnsembleActive() noexcept
{
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; r < cnt; ++r) {
        victorios::sys::VotedReplicaState state = victorios::sys::VotedReplicaState::Unused;
        {
            victorios::smp::ScopedLockGuard guard(st.redundancyLock);
            state = st.votedNetProxy.stateOf(r);
        }
        if (state == victorios::sys::VotedReplicaState::Quarantined) {
            continue;
        }
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        if (votedNetThreadForSlot(r).state != victorios::sched::ThreadState::Exited) {
            return true;
        }
    }
    return false;
}

/// @brief Return true when every non-quarantined voted `net.elf` replica exited with status zero.
/// @satisfies VICTORIOS-REDUND-004-11
bool didVotedNetExitZero() noexcept
{
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; r < cnt; ++r) {
        victorios::sys::VotedReplicaState state = victorios::sys::VotedReplicaState::Unused;
        {
            victorios::smp::ScopedLockGuard guard(st.redundancyLock);
            state = st.votedNetProxy.stateOf(r);
        }
        if (state == victorios::sys::VotedReplicaState::Quarantined) {
            continue;
        }
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock& tcb = votedNetThreadForSlot(r);
        if ((tcb.state != victorios::sched::ThreadState::Exited) || (tcb.exitCode != 0LL)) {
            return false;
        }
    }
    return true;
}

/// @brief Stop any remaining un-exited voted `net.elf` replicas before AP drain at shutdown.
/// @satisfies VICTORIOS-REDUND-004-11
void shutdownUnpromotedVotedNetReplicas() noexcept
{
    if (!isVotedNetActive()) {
        return;
    }
    const uint8_t cnt = __atomic_load_n(&kernelState().votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; r < cnt; ++r) {
        stopVotedReplica(r, 0LL);
    }
}

/// @brief Inject a live scrub `EDAC UE` fault into voted `net.elf` voter slot `1` when armed.
/// @satisfies VICTORIOS-REDUND-005-08
void maybeInjectLiveVotedNetUeFault() noexcept
{
    KernelState& st = kernelState();
    if ((st.drvLiveFaultInjectMode != victorios::sys::LiveFaultInjectMode::NetEdacUe) || !isVotedNetActive()) {
        return;
    }
    const uint8_t cnt = __atomic_load_n(&st.votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    if (cnt < 3U) {
        return;
    }
    bool allQuiescent = true;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        for (uint8_t r = 0U; (r < cnt) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
            if (votedNetThreadForSlot(r).state != victorios::sched::ThreadState::Blocked) {
                allQuiescent = false;
                break;
            }
        }
    }
    if (!allQuiescent) {
        return;
    }
    st.drvLiveFaultInjectMode = victorios::sys::LiveFaultInjectMode::None;
    if (!plantServerUeForScrub(votedNetThreadForSlot(1U).pml4Physical)) {
        failBoot("[VICTORIOS] Live voted net EDAC fault plant (scrub): FAIL\n");
    }
    writeKernelConsole("[VICTORIOS] Live voted net EDAC fault planted (scrub): OK\n");
}

/// @brief Reclaim extra voted `net.elf` `EDAC`, scheduler, FPU, and `PML4` state after AP drain.
/// @satisfies VICTORIOS-REDUND-004-11
void reclaimVotedNetAfterDrain() noexcept
{
    if (!isVotedNetActive()) {
        return;
    }
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 1U; r < cnt; ++r) {
        revokeVotedNetHwCaps(r);
        reclaimSingleVotedReplica(r);
    }
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.votedNetProxy.reset();
    }
    __atomic_store_n(&st.votedNetActiveAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedNetReplicaCountAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedNetPendingQuarantineMask, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedNetRoundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
}

} // namespace victorios::kernel
