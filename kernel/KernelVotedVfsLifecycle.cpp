#include "KernelDeclarations.hpp"

/// @brief Provisioning, quarantine, shutdown, and reclamation lifecycle for replicated `vfs.elf`.
namespace victorios::kernel {

namespace {

/// @brief Logical service identifier for `vfs.elf`.
inline constexpr uint32_t kVfsGroupServiceId = 3U;

/// @brief Base hardware `PCID` reserved for extra replicated `vfs.elf` slots (`1..3`).
inline constexpr uint16_t kVotedVfsBasePcid = 141U;

/// @brief Return the root capability table bound to replicated `vfs.elf` slot `slot` (`0..3`).
/// @param slot Replica slot index.
/// @return Mutable CNode reference.
/// @satisfies VICTORIOS-REDUND-005-02
victorios::ipc::CNode& votedVfsCNodeForSlot(uint8_t slot) noexcept
{
    return slot == 0U ? kernelState().m6CNodes[2] : kernelBss().votedVfsCNodes[slot - 1U];
}

/// @brief Construct a capability descriptor for replicated `vfs.elf` CNodes.
/// @param kind Capability object kind.
/// @param rights Permission bitmask.
/// @param objectId Kernel object identifier.
/// @param badge Optional endpoint badge.
/// @return Constructed `Capability`.
/// @satisfies VICTORIOS-REDUND-005-02
victorios::ipc::Capability makeVotedVfsCap(
    victorios::ipc::CapabilityKind kind, uint32_t rights, uint64_t objectId, uint64_t badge) noexcept
{
    return victorios::ipc::Capability {
        .kind     = kind,
        .rights   = victorios::ipc::CapabilityRights { rights },
        .objectId = objectId,
        .badge    = badge,
    };
}

/// @brief Resolve the physical address of a registered `ObjectTable` frame ID.
/// @param frameId Registered frame object ID.
/// @return Physical base address, or zero when absent.
/// @satisfies VICTORIOS-REDUND-005-02
uint64_t lookupVfsFramePhys(uint64_t frameId) noexcept
{
    const victorios::ipc::SharedFrame* const f = kernelState().objectTable.findFrame(frameId);
    return f != nullptr ? f->physicalAddress : 0ULL;
}

/// @brief Allocate or zero-reuse one private 8 kB `SharedIpcBuffer` slot.
/// @param pageBackend Active physical page backend.
/// @param physSlot Reference to physical address storage.
/// @param frameIdSlot Reference to registered `ObjectTable` frame ID storage.
/// @return True when allocated or reset cleanly.
/// @satisfies VICTORIOS-REDUND-005-02
bool ensureSingleVfsBuf(const KernelPageBackend& pageBackend, uint64_t& physSlot, uint64_t& frameIdSlot) noexcept
{
    if (physSlot == 0ULL) {
        const uint64_t phys = pageBackend.allocateZeroedIpcBuffer();
        if ((phys == 0ULL)
            || !kernelState().objectTable.registerFrame(phys, sizeof(victorios::ipc::SharedIpcBuffer), frameIdSlot)) {
            return false;
        }
        physSlot = phys;
        return true;
    }
    void* const virt = pageBackend.physToVirt(physSlot);
    if (virt != nullptr) {
        memset(virt, 0, sizeof(victorios::ipc::SharedIpcBuffer));
    }
    return true;
}

/// @brief Allocate private endpoints, outbound proxy endpoints, and `SharedIpcBuffer` pools.
/// @param pageBackend Active physical page backend.
/// @param replicaCount Number of replicas (`2..4`).
/// @return True when all endpoints and frames are ready.
/// @satisfies VICTORIOS-REDUND-005-02
bool ensureVotedVfsResources(const KernelPageBackend& pageBackend, uint8_t replicaCount) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    if ((st.votedVfsDrvProxyEpId == 0ULL) && (st.objectTable.createEndpoint(st.votedVfsDrvProxyEpId) == nullptr)) {
        return false;
    }
    if ((st.votedVfsBlkProxyEpId == 0ULL) && (st.objectTable.createEndpoint(st.votedVfsBlkProxyEpId) == nullptr)) {
        return false;
    }
    for (uint8_t r = 0U; r < replicaCount; ++r) {
        if ((bss.votedVfsEpIds[r] == 0ULL) && (st.objectTable.createEndpoint(bss.votedVfsEpIds[r]) == nullptr)) {
            return false;
        }
        if (!ensureSingleVfsBuf(pageBackend, bss.votedVfsBufPhys[r], bss.votedVfsBufFrameIds[r])
            || !ensureSingleVfsBuf(pageBackend, bss.votedVfsDrvBufPhys[r], bss.votedVfsDrvBufFrameIds[r])
            || !ensureSingleVfsBuf(pageBackend, bss.votedVfsBlkBufPhys[r], bss.votedVfsBlkBufFrameIds[r])) {
            return false;
        }
    }
    return true;
}

/// @brief Wire slots `1..6` of a replicated `vfs.elf` CNode, omitting `7..9` for single-thread determinism.
/// @param cnode Target replica CNode.
/// @param slot Replica slot index (`0..3`).
/// @param resetFresh True to clear `cnode` first (extra replicas `1..3`).
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-005-02
bool populateVotedVfsCNode(victorios::ipc::CNode& cnode, uint8_t slot, bool resetFresh) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    if (resetFresh) {
        cnode = victorios::ipc::CNode {};
    } else {
        for (uint32_t s = 1U; s <= 9U; ++s) {
            if ((cnode.lookup(s) != nullptr) && !cnode.revoke(s)) {
                return false;
            }
        }
    }
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kEp  = victorios::ipc::CapabilityKind::Endpoint;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    return cnode.insert(1U, makeVotedVfsCap(kEp, victorios::ipc::kRightAll, bss.votedVfsEpIds[slot], 0ULL))
        && cnode.insert(2U, makeVotedVfsCap(kEp, victorios::ipc::kRightWrite, st.votedVfsDrvProxyEpId, 0x02ULL))
        && cnode.insert(3U, makeVotedVfsCap(kMem, kRw, bss.votedVfsBufFrameIds[slot], 0ULL))
        && cnode.insert(4U, makeVotedVfsCap(kMem, kRw, bss.votedVfsDrvBufFrameIds[slot], 0ULL))
        && cnode.insert(5U, makeVotedVfsCap(kEp, victorios::ipc::kRightWrite, st.votedVfsBlkProxyEpId, 0x05ULL))
        && cnode.insert(6U, makeVotedVfsCap(kMem, kRw, bss.votedVfsBlkBufFrameIds[slot], 0ULL));
}

/// @brief Unregister `EDAC` and enqueue `PML4` destruction for unscheduled extra `vfs.elf` replicas.
/// @param count Exclusive upper slot index (`1..count-1`) to roll back.
/// @satisfies VICTORIOS-REDUND-005-02
void rollbackSpawnedVotedVfsReplicas(uint8_t count) noexcept
{
    for (uint8_t r = 1U; r < count; ++r) {
        victorios::sched::ThreadControlBlock& t = votedVfsThreadForSlot(r);
        if (t.pml4Physical != 0ULL) {
            edacUnregisterAddressSpace(t.pml4Physical);
            enqueueDestroyPml4(t.pml4Physical);
            t.pml4Physical = 0ULL;
        }
    }
}

/// @brief Spawn extra isolated `vfs.elf` replicas (`1..replicaCount-1`).
/// @param userSpace Active user address-space helper.
/// @param vfsMod VFS server boot module descriptor.
/// @param replicaCount Total replica count (`2..4`).
/// @return True when all extra replicas loaded cleanly.
/// @satisfies VICTORIOS-REDUND-005-02
bool spawnExtraVotedVfsReplicas(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* vfsMod, uint8_t replicaCount) noexcept
{
    KernelState& st = kernelState();
    for (uint8_t r = 1U; r < replicaCount; ++r) {
        victorios::ipc::CNode& cnode            = votedVfsCNodeForSlot(r);
        victorios::sched::ThreadControlBlock& t = votedVfsThreadForSlot(r);
        if (!populateVotedVfsCNode(cnode, r, true)) {
            rollbackSpawnedVotedVfsReplicas(r);
            return false;
        }
        const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, vfsMod, &cnode,
            kernelBss().votedVfsKernelStacks[r - 1U].top() };
        if (!initUserModuleThread(t, userSpace, initSpec)) {
            rollbackSpawnedVotedVfsReplicas(static_cast<uint8_t>(r + 1U));
            return false;
        }
        configureProtectedServerThread(t, static_cast<uint16_t>(kVotedVfsBasePcid + r), false);
        edacRegisterUserPages(t.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    }
    return true;
}

/// @brief Register and attach all replicated `vfs.elf` slots in `redundancyTable` and `votedVfsProxy`.
/// @param grpSpec Group specification for `group 3`.
/// @param replicaCount Total replica count (`2..4`).
/// @return True when group and proxy configured cleanly.
/// @satisfies VICTORIOS-REDUND-005-02
bool attachVotedVfsGroup(const victorios::sys::RedundancyGroupSpec& grpSpec, uint8_t replicaCount) noexcept
{
    KernelState& st        = kernelState();
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    const uint32_t cpus    = st.configuredCpuCount == 0U ? 1U : st.configuredCpuCount;
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    if (!kernelBss().redundancyTable.configureGroup(grpSpec, cpus)
        || !st.votedVfsProxy.configure(
            grpSpec.serviceId, grpSpec.voters, grpSpec.quorum, grpSpec.standbys, grpSpec.simplexFallback)) {
        return false;
    }
    for (uint8_t r = 0U; r < replicaCount; ++r) {
        const victorios::sched::ThreadControlBlock& t = votedVfsThreadForSlot(r);
        if (!kernelBss().redundancyTable.attachReplica(kVfsGroupServiceId, r, t.tid, t.pml4Physical, nowTick)) {
            return false;
        }
    }
    return true;
}

/// @brief Clear voted-VFS runtime atomics and capture real endpoints and shared buffer addresses.
/// @param spec Launch resources for the replicated VFS ensemble.
/// @satisfies VICTORIOS-REDUND-005-02
void resetVotedVfsRuntime(const VotedVfsLaunchSpec& spec) noexcept
{
    KernelState& st = kernelState();
    __atomic_store_n(&st.votedVfsActiveAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsReplicaCountAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsRoundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsOutboundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsRoundActive, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsShutdownInProgress, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsWallClockFrozen, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsPendingQuarantineMask, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
    __atomic_store_n(&kernelBss().votedVfsStartupReady, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    st.votedVfsFrontDoorEpId    = spec.frontDoorEpId;
    st.votedVfsRealDrvEpId      = spec.drvEpId;
    st.votedVfsRealBlkEpId      = spec.blkEpId;
    st.votedVfsRealDrvBufPhys   = lookupVfsFramePhys(spec.vfsDrvFrameId);
    st.votedVfsRealBlkBufPhys   = lookupVfsFramePhys(spec.vfsBlkFrameId);
    st.votedVfsCallerBufPhys[0] = lookupVfsFramePhys(spec.posixVfsFrameId);
    for (size_t w = 0U; w < victorios::ipc::kMaxServerWorkers - 1U; ++w) {
        st.votedVfsCallerBufPhys[w + 1U] = lookupVfsFramePhys(spec.extraVfsFrameIds[w]);
    }
    kernelBss().votedVfsOutboundLog.reset();
}

/// @brief Stop and unlink one replicated `vfs.elf` thread safely (`L3` -> `L4`).
/// @param slot Replica slot index (`0..3`).
/// @param exitCode Exit status recorded for the terminated replica.
/// @satisfies VICTORIOS-REDUND-005-03
void stopVotedVfsReplica(uint8_t slot, int64_t exitCode) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = votedVfsThreadForSlot(slot);
    const size_t epIdx                        = st.objectTable.findEndpointIndex(kernelBss().votedVfsEpIds[slot]);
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

/// @brief Reclaim a single drained replicated `vfs.elf` slot (`0..3`).
/// @param slot Replica slot index.
/// @satisfies VICTORIOS-REDUND-005-03
void reclaimSingleVotedVfsReplica(uint8_t slot) noexcept
{
    victorios::sched::ThreadControlBlock& tcb = votedVfsThreadForSlot(slot);
    if (tcb.pml4Physical == 0ULL) {
        return;
    }
    if (__atomic_load_n(&tcb.onCpu, __ATOMIC_ACQUIRE) != 0U) {
        failBoot("[VICTORIOS] Voted VFS replica still on CPU after drain\n");
    }
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&tcb);
        if (!st.scheduler.removeExitedThread(tcb.tid)) {
            writeKernelConsole("[VICTORIOS] WARN: voted VFS replica already removed\n");
        }
    }
    edacUnregisterAddressSpace(tcb.pml4Physical);
    enqueueDestroyPml4(tcb.pml4Physical);
    tcb.pml4Physical = 0ULL;
}

/// @brief Check whether a `vfs.elf` replica fault-injection mode is currently armed.
/// @param mode Active fault-injection mode.
/// @return True for `VfsStandbyUe` or `VfsTmrUe`.
/// @satisfies VICTORIOS-REDUND-005-03
bool isVfsUeFaultMode(victorios::sys::LiveFaultInjectMode mode) noexcept
{
    return (mode == victorios::sys::LiveFaultInjectMode::VfsStandbyUe)
        || (mode == victorios::sys::LiveFaultInjectMode::VfsTmrUe);
}

} // namespace

/// @brief Return the `ThreadControlBlock` bound to replicated `vfs.elf` slot `slot` (`0..3`).
/// @satisfies VICTORIOS-REDUND-005-03
victorios::sched::ThreadControlBlock& votedVfsThreadForSlot(uint8_t slot) noexcept
{
    return slot == 0U ? kernelState().m6Threads[2] : kernelBss().votedVfsThreads[slot - 1U];
}

/// @brief Return true atomically when live replicated `vfs.elf` IPC is active.
/// @satisfies VICTORIOS-REDUND-005-03
bool isVotedVfsActive() noexcept
{
    return __atomic_load_n(&kernelState().votedVfsActiveAtomic, __ATOMIC_ACQUIRE) != 0U;
}

/// @brief Return true atomically when `epId` is the intercepted `vfs.elf` front door.
/// @satisfies VICTORIOS-REDUND-005-03
bool isVotedVfsFrontDoorEndpoint(uint64_t epId) noexcept
{
    return (epId != 0ULL) && isVotedVfsActive() && (epId == kernelState().votedVfsFrontDoorEpId);
}

/// @brief Return true atomically when `epId` is an outbound `drv`/`blk` proxy endpoint for `vfs.elf`.
/// @satisfies VICTORIOS-REDUND-005-03
bool isVotedVfsOutboundProxyEndpoint(uint64_t epId) noexcept
{
    const KernelState& st = kernelState();
    return (epId != 0ULL) && isVotedVfsActive()
        && ((epId == st.votedVfsDrvProxyEpId) || (epId == st.votedVfsBlkProxyEpId));
}

/// @brief Return true when `pml4Phys` belongs to any active replicated `vfs.elf` slot.
/// @satisfies VICTORIOS-REDUND-005-03
bool isVotedVfsReplicaPml4(uint64_t pml4Phys) noexcept
{
    if ((pml4Phys == 0ULL) || !isVotedVfsActive()) {
        return false;
    }
    const uint8_t cnt = __atomic_load_n(&kernelState().votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; (r < cnt) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
        if (votedVfsThreadForSlot(r).pml4Physical == pml4Phys) {
            return true;
        }
    }
    return false;
}

/// @brief Quarantine the replicated `vfs.elf` slot owning `pml4Phys` under `st.redundancyLock`.
/// @satisfies VICTORIOS-REDUND-005-09
uint8_t notifyVotedVfsEdacUeUnlocked(KernelState& st, uint64_t pml4Phys) noexcept VICTORIOS_REQUIRES(st.redundancyLock)
{
    if ((pml4Phys == 0ULL) || !isVotedVfsActive()) {
        return 0U;
    }
    const uint8_t cnt = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; (r < cnt) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
        if (votedVfsThreadForSlot(r).pml4Physical == pml4Phys) {
            return st.votedVfsProxy.quarantineSlotForEdac(r);
        }
    }
    return 0U;
}

/// @brief Provision isolated Active-Standby or `TMR` `vfs.elf` replicas when `group 3` configures `V + S >= 2`.
/// @satisfies VICTORIOS-REDUND-005-09
bool initVotedVfsReplicas(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const VotedVfsLaunchSpec& spec) noexcept
{
    KernelState& st = kernelState();
    resetVotedVfsRuntime(spec);
    if ((spec.vfsMod == nullptr) || !st.redundancyInitialized) {
        return true;
    }
    victorios::sys::RedundancyGroupSpec grpSpec {};
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.votedVfsProxy.reset();
        const victorios::sys::RedundancyGroup* const grp = kernelBss().redundancyTable.findGroup(kVfsGroupServiceId);
        if ((grp == nullptr) || !grp->active
            || (static_cast<unsigned int>(grp->spec.voters) + grp->spec.standbys < 2U)) {
            return true;
        }
        grpSpec = grp->spec;
    }
    // Synchronous call fan-out verifies liveness on every round; suppress idle timeouts.
    grpSpec.heartbeatTimeoutTicks = 0ULL;
    grpSpec.inflightTimeoutTicks  = 0ULL;
    const uint8_t replicaCount    = static_cast<uint8_t>(grpSpec.voters + grpSpec.standbys);
    if ((replicaCount > victorios::sys::kMaxRedundancyReplicas) || !ensureVotedVfsResources(pageBackend, replicaCount)
        || !kernelRandomBytes(st.votedVfsEntropySeed, sizeof(st.votedVfsEntropySeed))
        || !spawnExtraVotedVfsReplicas(userSpace, spec.vfsMod, replicaCount)) {
        return false;
    }
    if (!populateVotedVfsCNode(st.m6CNodes[2], 0U, false) || !attachVotedVfsGroup(grpSpec, replicaCount)) {
        rollbackSpawnedVotedVfsReplicas(replicaCount);
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.votedVfsProxy.reset();
        return false;
    }
    __atomic_store_n(&st.votedVfsReplicaCountAtomic, replicaCount, __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsActiveAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    return true;
}

/// @brief Add extra replicated `vfs.elf` threads to the global scheduler.
/// @satisfies VICTORIOS-REDUND-005-03
bool registerVotedVfsInScheduler() noexcept
{
    if (!isVotedVfsActive()) {
        return true;
    }
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 1U; r < cnt; ++r) {
        if (!st.scheduler.addThread(&votedVfsThreadForSlot(r))) {
            return false;
        }
    }
    return true;
}

/// @brief Tear down and reclaim any dissenting or EDAC-faulted replicated `vfs.elf` slots.
/// @satisfies VICTORIOS-REDUND-005-03
void serviceVotedVfsQuarantine() noexcept
{
    if (!isVotedVfsActive()) {
        return;
    }
    KernelState& st = kernelState();
    const uint8_t mask
        = __atomic_exchange_n(&st.votedVfsPendingQuarantineMask, static_cast<uint8_t>(0U), __ATOMIC_ACQ_REL);
    if (mask == 0U) {
        return;
    }
    const uint8_t cnt = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    uint8_t retryMask = 0U;
    for (uint8_t r = 0U; (r < cnt) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
        if ((static_cast<unsigned int>(mask) & (1U << static_cast<unsigned int>(r))) == 0U) {
            continue;
        }
        stopVotedVfsReplica(r, -1LL);
        const uint64_t pml4 = votedVfsThreadForSlot(r).pml4Physical;
        if ((__atomic_load_n(&votedVfsThreadForSlot(r).onCpu, __ATOMIC_ACQUIRE) == 0U)
            && drainM6ServerSiblings(pml4, -1LL)) {
            reclaimSingleVotedVfsReplica(r);
            writeKernelConsole("[VICTORIOS] Live voted VFS replica quarantined: OK\n");
        } else {
            retryMask
                = static_cast<uint8_t>(static_cast<unsigned int>(retryMask) | (1U << static_cast<unsigned int>(r)));
        }
    }
    if (retryMask != 0U) {
        __atomic_or_fetch(&st.votedVfsPendingQuarantineMask, retryMask, __ATOMIC_RELEASE);
    }
}

/// @brief Return true while any non-quarantined replicated `vfs.elf` slot has not yet exited.
/// @satisfies VICTORIOS-REDUND-005-09
bool isVotedVfsEnsembleActive() noexcept
{
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; r < cnt; ++r) {
        victorios::sys::VotedReplicaState state = victorios::sys::VotedReplicaState::Unused;
        {
            victorios::smp::ScopedLockGuard guard(st.redundancyLock);
            state = st.votedVfsProxy.stateOf(r);
        }
        if (state == victorios::sys::VotedReplicaState::Quarantined) {
            continue;
        }
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        if (votedVfsThreadForSlot(r).state != victorios::sched::ThreadState::Exited) {
            return true;
        }
    }
    return false;
}

/// @brief Return true when every non-quarantined replicated `vfs.elf` slot exited with status zero.
/// @satisfies VICTORIOS-REDUND-005-09
bool didVotedVfsExitZero() noexcept
{
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; r < cnt; ++r) {
        victorios::sys::VotedReplicaState state = victorios::sys::VotedReplicaState::Unused;
        {
            victorios::smp::ScopedLockGuard guard(st.redundancyLock);
            state = st.votedVfsProxy.stateOf(r);
        }
        if (state == victorios::sys::VotedReplicaState::Quarantined) {
            continue;
        }
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock& tcb = votedVfsThreadForSlot(r);
        if ((tcb.state != victorios::sched::ThreadState::Exited) || (tcb.exitCode != 0LL)) {
            return false;
        }
    }
    return true;
}

/// @brief Stop any remaining un-exited replicated `vfs.elf` threads before AP drain at shutdown.
/// @satisfies VICTORIOS-REDUND-005-09
void shutdownUnpromotedVotedVfsReplicas() noexcept
{
    if (!isVotedVfsActive()) {
        return;
    }
    const uint8_t cnt = __atomic_load_n(&kernelState().votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; r < cnt; ++r) {
        stopVotedVfsReplica(r, 0LL);
    }
}

/// @brief Inject a live scrub `EDAC UE` fault into a replicated `vfs.elf` slot when armed.
/// @satisfies VICTORIOS-REDUND-005-09
void maybeInjectLiveVotedVfsUeFault() noexcept
{
    KernelState& st                                = kernelState();
    const victorios::sys::LiveFaultInjectMode mode = st.drvLiveFaultInjectMode;
    if (!isVfsUeFaultMode(mode) || !isVotedVfsActive()) {
        return;
    }
    const uint8_t cnt     = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    const bool isTmr      = (mode == victorios::sys::LiveFaultInjectMode::VfsTmrUe);
    const uint8_t needCnt = isTmr ? static_cast<uint8_t>(3U) : static_cast<uint8_t>(2U);
    if (cnt < needCnt) {
        return;
    }
    uint64_t rounds = 0ULL;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        rounds = st.votedVfsProxy.votedRounds();
    }
    if (rounds < 2ULL) {
        return;
    }
    bool allQuiescent = true;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        for (uint8_t r = 0U; (r < cnt) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
            if (votedVfsThreadForSlot(r).state != victorios::sched::ThreadState::Blocked) {
                allQuiescent = false;
                break;
            }
        }
    }
    if (!allQuiescent) {
        return;
    }
    const uint8_t targetSlot  = isTmr ? static_cast<uint8_t>(1U) : static_cast<uint8_t>(0U);
    st.drvLiveFaultInjectMode = victorios::sys::LiveFaultInjectMode::None;
    if (!plantServerUeForScrub(votedVfsThreadForSlot(targetSlot).pml4Physical)) {
        failBoot("[VICTORIOS] Live voted VFS EDAC fault plant (scrub): FAIL\n");
    }
    writeKernelConsole("[VICTORIOS] Live voted VFS EDAC fault planted (scrub): OK\n");
}

/// @brief Reclaim extra replicated `vfs.elf` `EDAC`, scheduler, FPU, and `PML4` state after AP drain.
/// @satisfies VICTORIOS-REDUND-005-09
void reclaimVotedVfsAfterDrain() noexcept
{
    if (!isVotedVfsActive()) {
        return;
    }
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    bool slot0Q       = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        slot0Q = (st.votedVfsProxy.stateOf(0U) == victorios::sys::VotedReplicaState::Quarantined);
    }
    if (slot0Q && (votedVfsThreadForSlot(0U).pml4Physical != 0ULL)) {
        reclaimSingleVotedVfsReplica(0U);
    }
    for (uint8_t r = 1U; r < cnt; ++r) {
        reclaimSingleVotedVfsReplica(r);
    }
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.votedVfsProxy.reset();
    }
    __atomic_store_n(&st.votedVfsActiveAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsReplicaCountAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsPendingQuarantineMask, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsRoundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsRoundActive, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsShutdownInProgress, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsWallClockFrozen, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
    __atomic_store_n(&kernelBss().votedVfsStartupReady, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    kernelBss().votedVfsOutboundLog.reset();
}

} // namespace victorios::kernel
