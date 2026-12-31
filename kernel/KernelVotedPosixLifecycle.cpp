#include "KernelDeclarations.hpp"

/// @brief Provisioning, quarantine, shutdown, fault injection, and reclamation for Active-Standby `posix.elf`.
namespace victorios::kernel {

namespace {

/// @brief Logical service identifier for `posix.elf`.
inline constexpr uint32_t kPosixGroupServiceId = 5U;

/// @brief Hardware `PCID` reserved for Hot-Standby `posix.elf` (`slot 1`).
inline constexpr uint16_t kVotedPosixStandbyPcid = 146U;

/// @brief Construct a capability descriptor for replicated `posix.elf` CNodes.
/// @param kind Capability object kind.
/// @param rights Permission bitmask.
/// @param objectId Kernel object identifier.
/// @param badge Optional endpoint badge.
/// @return Constructed `Capability`.
/// @satisfies VICTORIOS-REDUND-007-02
victorios::ipc::Capability makeVotedPosixCap(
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
/// @satisfies VICTORIOS-REDUND-007-02
uint64_t lookupPosixFramePhys(uint64_t frameId) noexcept
{
    const victorios::ipc::SharedFrame* const f = kernelState().objectTable.findFrame(frameId);
    return f != nullptr ? f->physicalAddress : 0ULL;
}

/// @brief Allocate or zero-reuse one private 8 kB `SharedIpcBuffer` slot.
/// @param pageBackend Active physical page backend.
/// @param physSlot Reference to physical address storage.
/// @param frameIdSlot Reference to registered `ObjectTable` frame ID storage.
/// @return True when allocated or reset cleanly.
/// @satisfies VICTORIOS-REDUND-007-02
bool ensureSinglePosixBuf(const KernelPageBackend& pageBackend, uint64_t& physSlot, uint64_t& frameIdSlot) noexcept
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
/// @return True when all endpoints and frames are ready.
/// @satisfies VICTORIOS-REDUND-007-02
bool ensureVotedPosixResources(const KernelPageBackend& pageBackend) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    if (((p.vfsProxyEpId == 0ULL) && (st.objectTable.createEndpoint(p.vfsProxyEpId) == nullptr))
        || ((p.netProxyEpId == 0ULL) && (st.objectTable.createEndpoint(p.netProxyEpId) == nullptr))
        || ((p.initProxyEpId == 0ULL) && (st.objectTable.createEndpoint(p.initProxyEpId) == nullptr))) {
        return false;
    }
    for (uint8_t r = 0U; r < victorios::sys::kMaxPosixReplicas; ++r) {
        if ((p.replicaEpIds[r] == 0ULL) && (st.objectTable.createEndpoint(p.replicaEpIds[r]) == nullptr)) {
            return false;
        }
        if (!ensureSinglePosixBuf(pageBackend, p.vfsBufPhys[r], p.vfsBufFrameIds[r])
            || !ensureSinglePosixBuf(pageBackend, p.netBufPhys[r], p.netBufFrameIds[r])) {
            return false;
        }
    }
    return true;
}

/// @brief Revoke startup `posix.elf` core and worker slots before deterministic wiring.
/// @param cnode Primary `posix.elf` capability table.
/// @return True when every existing slot revoked cleanly.
/// @satisfies VICTORIOS-REDUND-007-10
bool revokePosixStartupSlots(victorios::ipc::CNode& cnode) noexcept
{
    for (uint32_t s = 1U; s <= 7U; ++s) {
        if ((cnode.lookup(s) != nullptr) && !cnode.revoke(s)) {
            return false;
        }
    }
    for (uint32_t s = 192U; s <= 203U; ++s) {
        if ((cnode.lookup(s) != nullptr) && !cnode.revoke(s)) {
            return false;
        }
    }
    return true;
}

/// @brief Insert core endpoint and IPC buffer slots `1..7` into a `posix.elf` CNode.
/// @param cnode Target replica CNode.
/// @param slot Replica slot index (`0` or `1`).
/// @return True when every core capability inserted cleanly.
/// @satisfies VICTORIOS-REDUND-007-10
bool insertPosixCoreCaps(victorios::ipc::CNode& cnode, uint8_t slot) noexcept
{
    const KernelState& st                         = kernelState();
    const VotedPosixStorage& p                    = kernelBss().votedPosix;
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kEp  = victorios::ipc::CapabilityKind::Endpoint;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    return cnode.insert(1U, makeVotedPosixCap(kEp, victorios::ipc::kRightAll, p.replicaEpIds[slot], 0ULL))
        && cnode.insert(2U, makeVotedPosixCap(kEp, victorios::ipc::kRightWrite, p.vfsProxyEpId, 0x03ULL))
        && cnode.insert(3U, makeVotedPosixCap(kMem, kRw, st.clientPoolFrameIds[0], 0ULL))
        && cnode.insert(4U, makeVotedPosixCap(kMem, kRw, p.vfsBufFrameIds[slot], 0ULL))
        && cnode.insert(5U, makeVotedPosixCap(kEp, victorios::ipc::kRightWrite, p.netProxyEpId, 0x04ULL))
        && cnode.insert(6U, makeVotedPosixCap(kMem, kRw, p.netBufFrameIds[slot], 0ULL))
        && cnode.insert(7U, makeVotedPosixCap(kEp, victorios::ipc::kRightWrite, p.initProxyEpId, 0x7FULL));
}

/// @brief Wire slots `1..7` and client pool slots `10..137`, omitting workers `192..203` for determinism.
/// @param cnode Target replica CNode.
/// @param slot Replica slot index (`0` or `1`).
/// @param resetFresh True to clear `cnode` first (`slot 1`).
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-007-02
bool populateVotedPosixCNode(victorios::ipc::CNode& cnode, uint8_t slot, bool resetFresh) noexcept
{
    const KernelState& st = kernelState();
    if (resetFresh) {
        cnode = victorios::ipc::CNode {};
    } else if (!revokePosixStartupSlots(cnode)) {
        return false;
    } else {
        // Keep existing non-worker slots when re-wiring primary slot 0.
    }
    if (!insertPosixCoreCaps(cnode, slot)) {
        return false;
    }
    if (!resetFresh) {
        return true;
    }
    constexpr uint32_t kRw                        = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    constexpr victorios::ipc::CapabilityKind kMem = victorios::ipc::CapabilityKind::MemoryFrame;
    for (size_t s = 0U; s < kMaxClientPoolSlots; ++s) {
        if (!cnode.insert(
                static_cast<uint32_t>(10U + s), makeVotedPosixCap(kMem, kRw, st.clientPoolFrameIds[s], 0ULL))) {
            return false;
        }
    }
    return true;
}

/// @brief Reset all runtime flags, replay logs, and launch descriptors for `votedPosix`.
/// @param spec Launch resources for `posix.elf` replication.
/// @satisfies VICTORIOS-REDUND-007-02
void resetVotedPosixRuntime(const VotedPosixLaunchSpec& spec) noexcept
{
    VotedPosixStorage& p = kernelBss().votedPosix;
    p.frontDoorEpId      = spec.posixEpId;
    p.realVfsEpId        = spec.vfsEpId;
    p.realNetEpId        = spec.netEpId;
    p.realInitEpId       = spec.initEpId;
    p.realVfsBufPhys     = lookupPosixFramePhys(spec.posixVfsFrameId);
    p.realNetBufPhys     = lookupPosixFramePhys(spec.posixNetFrameId);
    p.outboundLog.reset();
    p.syscallLog.reset();
    __atomic_store_n(&p.activeAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.replicaCountAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.roundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.outboundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.roundActive, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.isLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.activeSlotPml4, 0ULL, __ATOMIC_RELEASE);
    __atomic_store_n(&p.pendingQuarantineMask, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.faultPlantedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.startupReady, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
}

/// @brief Spawn the isolated Hot-Standby `posix.elf` replica (`slot 1`) and register `EDAC`.
/// @param userSpace Active user address-space helper.
/// @param posixMod Boot module descriptor for `posix.elf`.
/// @return True when standby address space and capabilities initialised cleanly.
/// @satisfies VICTORIOS-REDUND-007-02
bool spawnStandbyPosixReplica(
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const victorios::boot::BootModule* posixMod) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    if (!populateVotedPosixCNode(p.cnode, 1U, true)) {
        return false;
    }
    const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, posixMod, &p.cnode, p.kernelStack.top() };
    if (!initUserModuleThread(p.thread, userSpace, initSpec)) {
        if (p.thread.pml4Physical != 0ULL) {
            enqueueDestroyPml4(p.thread.pml4Physical);
            p.thread.pml4Physical = 0ULL;
        }
        return false;
    }
    configureProtectedServerThread(p.thread, kVotedPosixStandbyPcid, false);
    edacRegisterUserPages(p.thread.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    return true;
}

/// @brief Unlink and exit one replicated `posix.elf` thread slot.
/// @param slot Replica slot index (`0` or `1`).
/// @param exitCode Exit status passed to `scheduler.exitThread`.
/// @satisfies VICTORIOS-REDUND-007-03
void stopVotedPosixReplica(uint8_t slot, int64_t exitCode) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = slot == 0U ? st.m6Threads[4] : kernelBss().votedPosix.thread;
    const uint64_t epId                       = kernelBss().votedPosix.replicaEpIds[slot];

    const size_t epIdx      = st.objectTable.findEndpointIndex(epId);
    const bool validEp      = epIdx < victorios::ipc::kMaxEndpoints;
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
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

/// @brief Reclaim one drained `posix.elf` replica slot's FPU, scheduler, and `EDAC` address space.
/// @param slot Replica slot index (`0` or `1`).
/// @satisfies VICTORIOS-REDUND-007-03
void reclaimSingleVotedPosixReplica(uint8_t slot) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock& tcb = slot == 0U ? st.m6Threads[4] : kernelBss().votedPosix.thread;
    if (tcb.pml4Physical == 0ULL) {
        return;
    }
    if (__atomic_load_n(&tcb.onCpu, __ATOMIC_ACQUIRE) != 0U) {
        failBoot("[VICTORIOS] Voted POSIX replica still on CPU after drain\n");
    }
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&tcb);
        (void)st.scheduler.removeExitedThread(tcb.tid);
    }
    edacUnregisterAddressSpace(tcb.pml4Physical);
    enqueueDestroyPml4(tcb.pml4Physical);
    tcb.pml4Physical = 0ULL;
}

} // namespace

/// @brief Attach primary and standby `posix.elf` replicas to `redundancyTable` and `votedPosix.proxy`.
/// @param grpSpec Active redundancy group specification (`group 5`).
/// @return True when both replicas registered cleanly.
/// @satisfies VICTORIOS-REDUND-007-10
bool attachVotedPosixGroup(const victorios::sys::RedundancyGroupSpec& grpSpec) noexcept
{
    KernelState& st        = kernelState();
    VotedPosixStorage& p   = kernelBss().votedPosix;
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    const uint32_t cpus    = st.configuredCpuCount == 0U ? 1U : st.configuredCpuCount;
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    return p.proxy.configure(
               grpSpec.serviceId, grpSpec.voters, grpSpec.quorum, grpSpec.standbys, grpSpec.simplexFallback)
        && kernelBss().redundancyTable.configureGroup(grpSpec, cpus)
        && kernelBss().redundancyTable.attachReplica(
            kPosixGroupServiceId, 0U, st.m6Threads[4].tid, st.m6Threads[4].pml4Physical, nowTick)
        && kernelBss().redundancyTable.attachReplica(
            kPosixGroupServiceId, 1U, p.thread.tid, p.thread.pml4Physical, nowTick);
}

/// @brief Roll back standby `posix.elf` address space on launch failure.
/// @satisfies VICTORIOS-REDUND-007-10
void rollbackStandbyPosixSpace() noexcept
{
    VotedPosixStorage& p = kernelBss().votedPosix;
    edacUnregisterAddressSpace(p.thread.pml4Physical);
    enqueueDestroyPml4(p.thread.pml4Physical);
    p.thread.pml4Physical = 0ULL;
}

/// @brief Provision Active-Standby `(1, 1, 1)` `posix.elf` replicas when `group 5` is configured.
/// @satisfies VICTORIOS-REDUND-007-02
bool initVotedPosixReplicas(KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const VotedPosixLaunchSpec& spec) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    resetVotedPosixRuntime(spec);
    if ((spec.posixMod == nullptr) || !st.redundancyInitialized) {
        return true;
    }
    victorios::sys::RedundancyGroupSpec grpSpec {};
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        p.proxy.reset();
        const victorios::sys::RedundancyGroup* const grp = kernelBss().redundancyTable.findGroup(kPosixGroupServiceId);
        if ((grp == nullptr) || !grp->active || (grp->spec.voters != 1U) || (grp->spec.standbys < 1U)) {
            return true;
        }
        grpSpec = grp->spec;
    }
    grpSpec.heartbeatTimeoutTicks = 0ULL;
    grpSpec.inflightTimeoutTicks  = 0ULL;
    if (!ensureVotedPosixResources(pageBackend) || !spawnStandbyPosixReplica(userSpace, spec.posixMod)) {
        return false;
    }
    if (!populateVotedPosixCNode(st.m6CNodes[4], 0U, false) || !attachVotedPosixGroup(grpSpec)) {
        rollbackStandbyPosixSpace();
        return false;
    }
    __atomic_store_n(&p.replicaCountAtomic, victorios::sys::kMaxPosixReplicas, __ATOMIC_RELEASE);
    __atomic_store_n(&p.activeAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    return true;
}

/// @brief Return true atomically when live Active-Standby `posix.elf` replication is enabled.
/// @satisfies VICTORIOS-REDUND-007-08
bool isVotedPosixActive() noexcept
{
    return __atomic_load_n(&kernelBss().votedPosix.activeAtomic, __ATOMIC_ACQUIRE) != 0U;
}

/// @brief Return true atomically when `epId` is the intercepted `posix.elf` front door.
/// @satisfies VICTORIOS-REDUND-007-08
bool isVotedPosixFrontDoorEndpoint(uint64_t epId) noexcept
{
    return (epId != 0ULL) && isVotedPosixActive() && (epId == kernelBss().votedPosix.frontDoorEpId);
}

/// @brief Return true atomically when `epId` is an outbound proxy endpoint for `posix.elf`.
/// @satisfies VICTORIOS-REDUND-007-08
bool isVotedPosixOutboundProxyEndpoint(uint64_t epId) noexcept
{
    const VotedPosixStorage& p = kernelBss().votedPosix;
    return (epId != 0ULL) && isVotedPosixActive()
        && ((epId == p.vfsProxyEpId) || (epId == p.netProxyEpId) || (epId == p.initProxyEpId));
}

/// @brief Return true when `pml4Phys` belongs to an active replicated `posix.elf` slot.
/// @satisfies VICTORIOS-REDUND-007-08
bool isVotedPosixReplicaPml4(uint64_t pml4Phys) noexcept
{
    if ((pml4Phys == 0ULL) || !isVotedPosixActive()) {
        return false;
    }
    return (kernelState().m6Threads[4].pml4Physical == pml4Phys)
        || (kernelBss().votedPosix.thread.pml4Physical == pml4Phys);
}

/// @brief Add the standby `posix.elf` replica thread to the global scheduler.
/// @satisfies VICTORIOS-REDUND-007-08
bool registerVotedPosixInScheduler() noexcept
{
    if (!isVotedPosixActive()) {
        return true;
    }
    return kernelState().scheduler.addThread(&kernelBss().votedPosix.thread);
}

/// @brief Quarantine the `posix.elf` replica owning `pml4Phys` under `st.redundancyLock`.
/// @satisfies VICTORIOS-REDUND-007-03
uint8_t notifyVotedPosixEdacUeUnlocked(const KernelState& st, uint64_t pml4Phys) noexcept
{
    VotedPosixStorage& p = kernelBss().votedPosix;
    if ((__atomic_load_n(&p.activeAtomic, __ATOMIC_ACQUIRE) == 0U) || (pml4Phys == 0ULL)) {
        return 0U;
    }
    for (uint8_t slot = 0U; slot < victorios::sys::kMaxPosixReplicas; ++slot) {
        const victorios::sched::ThreadControlBlock& tcb = slot == 0U ? st.m6Threads[4] : p.thread;
        if (tcb.pml4Physical == pml4Phys) {
            bool promoted = false;
            return p.proxy.quarantineSlot(slot, promoted) ? static_cast<uint8_t>(1U << static_cast<unsigned int>(slot))
                                                          : static_cast<uint8_t>(0U);
        }
    }
    return 0U;
}

/// @brief Tear down any quarantined `posix.elf` replica slot safely off-CPU.
/// @satisfies VICTORIOS-REDUND-007-03
void serviceVotedPosixQuarantine() noexcept
{
    if (!isVotedPosixActive()) {
        return;
    }
    VotedPosixStorage& p = kernelBss().votedPosix;
    const uint8_t mask   = __atomic_exchange_n(&p.pendingQuarantineMask, static_cast<uint8_t>(0U), __ATOMIC_ACQ_REL);
    if (mask == 0U) {
        return;
    }
    uint8_t retryMask = 0U;
    for (uint8_t r = 0U; r < victorios::sys::kMaxPosixReplicas; ++r) {
        if ((static_cast<unsigned int>(mask) & (1U << static_cast<unsigned int>(r))) == 0U) {
            continue;
        }
        stopVotedPosixReplica(r, -1LL);
        victorios::sched::ThreadControlBlock& tcb = r == 0U ? kernelState().m6Threads[4] : p.thread;
        if (tcb.pml4Physical == 0ULL) {
            continue;
        }
        if ((__atomic_load_n(&tcb.onCpu, __ATOMIC_ACQUIRE) == 0U) && drainM6ServerSiblings(tcb.pml4Physical, -1LL)) {
            reclaimSingleVotedPosixReplica(r);
            writeKernelConsole("[VICTORIOS] Live posix Active-Standby failover: OK\n");
        } else {
            retryMask
                = static_cast<uint8_t>(static_cast<unsigned int>(retryMask) | (1U << static_cast<unsigned int>(r)));
        }
    }
    if (retryMask != 0U) {
        __atomic_or_fetch(&p.pendingQuarantineMask, retryMask, __ATOMIC_RELEASE);
    }
}

/// @brief Return true while any non-quarantined replicated `posix.elf` slot has not exited.
/// @satisfies VICTORIOS-REDUND-007-08
bool isVotedPosixEnsembleActive() noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    for (uint8_t r = 0U; r < victorios::sys::kMaxPosixReplicas; ++r) {
        victorios::sys::PosixReplicaState state = victorios::sys::PosixReplicaState::Unused;
        {
            victorios::smp::ScopedLockGuard guard(st.redundancyLock);
            state = p.proxy.stateOf(r);
        }
        if ((state == victorios::sys::PosixReplicaState::Unused)
            || (state == victorios::sys::PosixReplicaState::Quarantined)) {
            continue;
        }
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock& tcb = r == 0U ? st.m6Threads[4] : p.thread;
        if (tcb.state != victorios::sched::ThreadState::Exited) {
            return true;
        }
    }
    return false;
}

/// @brief Return true when every non-quarantined replicated `posix.elf` slot exited zero.
/// @satisfies VICTORIOS-REDUND-007-08
bool didVotedPosixExitZero() noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    for (uint8_t r = 0U; r < victorios::sys::kMaxPosixReplicas; ++r) {
        victorios::sys::PosixReplicaState state = victorios::sys::PosixReplicaState::Unused;
        {
            victorios::smp::ScopedLockGuard guard(st.redundancyLock);
            state = p.proxy.stateOf(r);
        }
        if ((state == victorios::sys::PosixReplicaState::Unused)
            || (state == victorios::sys::PosixReplicaState::Quarantined)) {
            continue;
        }
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock& tcb = r == 0U ? st.m6Threads[4] : p.thread;
        if ((tcb.state != victorios::sched::ThreadState::Exited) || (tcb.exitCode != 0LL)) {
            return false;
        }
    }
    return true;
}

/// @brief Stop any remaining un-exited replicated `posix.elf` threads before AP drain.
/// @satisfies VICTORIOS-REDUND-007-03
void shutdownUnpromotedVotedPosixReplicas() noexcept
{
    if (!isVotedPosixActive()) {
        return;
    }
    for (uint8_t r = 0U; r < victorios::sys::kMaxPosixReplicas; ++r) {
        stopVotedPosixReplica(r, 0LL);
    }
}

/// @brief Inject a live scrub `EDAC UE` fault into Primary `posix.elf` slot `0` when armed.
/// @satisfies VICTORIOS-REDUND-007-03
void maybeInjectLiveVotedPosixUeFault() noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    if ((st.drvLiveFaultInjectMode != victorios::sys::LiveFaultInjectMode::PosixStandbyUe) || !isVotedPosixActive()
        || (__atomic_load_n(&p.faultPlantedAtomic, __ATOMIC_ACQUIRE) != 0U)) {
        return;
    }
    uint64_t rounds = 0ULL;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        rounds = p.proxy.completedRounds();
    }
    if (rounds < 2ULL) {
        return;
    }
    bool bothBlocked = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        bothBlocked = (st.m6Threads[4].state == victorios::sched::ThreadState::Blocked)
            && (p.thread.state == victorios::sched::ThreadState::Blocked);
    }
    if (!bothBlocked) {
        return;
    }
    st.drvLiveFaultInjectMode = victorios::sys::LiveFaultInjectMode::None;
    __atomic_store_n(&p.faultPlantedAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    if (!plantServerUeForScrub(st.m6Threads[4].pml4Physical)) {
        failBoot("[VICTORIOS] Live posix Primary EDAC fault plant (scrub): FAIL\n");
    }
    writeKernelConsole("[VICTORIOS] Live posix Primary EDAC fault planted (scrub): OK\n");
}

/// @brief Reclaim standby `posix.elf` `EDAC`, scheduler, FPU, and `PML4` state after AP drain.
/// @satisfies VICTORIOS-REDUND-007-03
void reclaimVotedPosixAfterDrain() noexcept
{
    if (!isVotedPosixActive()) {
        return;
    }
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    bool slot0Q          = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        slot0Q = (p.proxy.stateOf(0U) == victorios::sys::PosixReplicaState::Quarantined);
    }
    if (slot0Q && (st.m6Threads[4].pml4Physical != 0ULL)) {
        reclaimSingleVotedPosixReplica(0U);
    }
    reclaimSingleVotedPosixReplica(1U);
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        p.proxy.reset();
    }
    p.outboundLog.reset();
    p.syscallLog.reset();
    __atomic_store_n(&p.activeAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.replicaCountAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.pendingQuarantineMask, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.roundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.outboundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.roundActive, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.isLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.activeSlotPml4, 0ULL, __ATOMIC_RELEASE);
    __atomic_store_n(&p.startupReady, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
}

} // namespace victorios::kernel
