#include "KernelDeclarations.hpp"

/// @brief Live Active-Standby `(1, 1, 1)` Ring-3 `drv.elf` standby provisioning and failover controller.
namespace victorios::kernel {

namespace {

/// @brief Logical service identifier for `drv.elf`.
inline constexpr uint32_t kDrvGroupServiceId = 1U;

/// @brief Hardware `PCID` reserved for the Hot-Standby `drv.elf` address space.
inline constexpr uint16_t kDrvStandbyPcid = 8U;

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
    if (!st.redundancyInitialized) {
        return false;
    }
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    const victorios::sys::RedundancyGroup* const grp = kernelBss().redundancyTable.findGroup(kDrvGroupServiceId);
    return (grp != nullptr) && grp->active && (grp->spec.standbys >= 1U) && (grp->spec.voters == 1U);
}

/// @brief Populate output-gated base capabilities into `st.drvStandbyCNode`.
/// @param spec Driver standby launch resources.
/// @return True when all capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-003-06
bool populateClosedStandbyCNode(const DrvStandbyLaunchSpec& spec) noexcept
{
    KernelState& st        = kernelState();
    st.drvStandbyCNode     = victorios::ipc::CNode {};
    constexpr uint32_t kRw = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    const uint64_t cmos    = victorios::ipc::encodeIoPortRange(victorios::hal::kCmosIndexPort, 2U);
    return st.drvStandbyCNode.insert(1U,
               makeStandbyCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, st.drvStandbyEpId))
        && st.drvStandbyCNode.insert(
            2U, makeStandbyCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, spec.vfsDrvFrameId))
        && st.drvStandbyCNode.insert(3U,
            makeStandbyCap(
                victorios::ipc::CapabilityKind::MemoryFrame, victorios::ipc::kRightRead, spec.ramdiskFrameId))
        && st.drvStandbyCNode.insert(4U, makeStandbyCap(victorios::ipc::CapabilityKind::IoPort, kRw, cmos));
}

/// @brief Grant `PS/2` and optional `GOP` framebuffer capabilities when promoting Standby `drv.elf`.
/// @return True when all hardware output capabilities inserted cleanly.
/// @satisfies VICTORIOS-REDUND-003-06
bool grantStandbyHardwareOutputCaps() noexcept
{
    KernelState& st        = kernelState();
    constexpr uint32_t kRw = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
    const bool ps2Ok       = st.drvStandbyCNode.insert(7U,
                                 makeStandbyCap(victorios::ipc::CapabilityKind::IoPort, kRw,
                                     victorios::ipc::encodeIoPortRange(0x0060U, 1U)))
        && st.drvStandbyCNode.insert(8U,
            makeStandbyCap(
                victorios::ipc::CapabilityKind::IoPort, kRw, victorios::ipc::encodeIoPortRange(0x0064U, 1U)));
    if (!ps2Ok) {
        return false;
    }
    if ((st.fbMmioFrameId == 0ULL) || (st.fbInfoFrameId == 0ULL)) {
        return true;
    }
    return st.drvStandbyCNode.insert(5U,
               makeStandbyCap(victorios::ipc::CapabilityKind::MemoryFrame, victorios::ipc::kRightAll, st.fbMmioFrameId))
        && st.drvStandbyCNode.insert(6U,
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
    if (existing == nullptr) {
        return false;
    }
    const victorios::sys::RedundancyGroupSpec spec = existing->spec;
    const uint32_t cpus                            = st.configuredCpuCount == 0U ? 1U : st.configuredCpuCount;
    const uint64_t nowTick                         = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    return table.configureGroup(spec, cpus)
        && table.attachReplica(kDrvGroupServiceId, 0U, st.m6Threads[0].tid, st.m6Threads[0].pml4Physical, nowTick)
        && table.attachReplica(
            kDrvGroupServiceId, 1U, st.drvStandbyThread.tid, st.drvStandbyThread.pml4Physical, nowTick);
}

/// @brief Revoke Primary `drv.elf` endpoint and device capabilities and stop the thread.
/// @param reportCrashFault True once when non-`UE` crash reporting is required.
/// @satisfies VICTORIOS-REDUND-003-06
void revokePrimaryDrvStage(bool reportCrashFault) noexcept
{
    KernelState& st = kernelState();
    if (reportCrashFault) {
        const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        if (!kernelBss().redundancyTable.reportReplicaFault(
                kDrvGroupServiceId, 0U, victorios::sys::FaultReason::ProcessExit, nowTick)) {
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
    for (const uint32_t slot : revokeSlots) {
        if (!revokeSlotIfPresent(st.m6CNodes[0], slot)) {
            failBoot("[VICTORIOS] Primary drv cap revoke: FAIL\n");
        }
    }
    victorios::ipc::Endpoint* const ep = validEp ? st.objectTable.endpointAt(epIdx) : nullptr;
    if ((ep != nullptr) && !ep->unlinkThread(&st.m6Threads[0])) {
        st.m6Threads[0].pendingSend      = nullptr;
        st.m6Threads[0].pendingIpc       = nullptr;
        st.m6Threads[0].waitingForReply  = false;
        st.m6Threads[0].awaitedServerTid = victorios::sched::kInvalidTid;
    }
    if (st.m6Threads[0].state != victorios::sched::ThreadState::Exited) {
        st.scheduler.exitThread(&st.m6Threads[0], -1LL);
    }
}

/// @brief Finish Primary `drv.elf` sibling, FPU, scheduler, and `EDAC` teardown after off-CPU drain.
/// @return True when Primary and all siblings are off-CPU and reclaimed.
/// @satisfies VICTORIOS-REDUND-003-06
bool finalizePrimaryDrvTeardown() noexcept
{
    KernelState& st        = kernelState();
    const uint64_t oldPml4 = st.m6Threads[0].pml4Physical;
    if (!drainM6ServerSiblings(oldPml4, -1LL)) {
        return false;
    }
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&st.m6Threads[0]);
        if (!st.scheduler.removeExitedThread(st.m6Threads[0].tid)) {
            g_console.writeString("[VICTORIOS] WARN: primary drv already removed\n");
        }
    }
    if (oldPml4 != 0ULL) {
        edacUnregisterAddressSpace(oldPml4);
        enqueueDestroyPml4(oldPml4);
        st.m6Threads[0].pml4Physical = 0ULL;
    }
    return true;
}

/// @brief Open promoted Standby `drv.elf` output gates and wake it so `handleIpcReceive` returns `-EINTR`.
/// @satisfies VICTORIOS-REDUND-003-07
void promoteStandbyDrvReplica() noexcept
{
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        victorios::smp::ScopedLockGuard cnodeGuard(st.cnodeLock);
        const bool gateOk = revokeSlotIfPresent(st.drvStandbyCNode, 1U)
            && st.drvStandbyCNode.insert(
                1U, makeStandbyCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, st.drvLiveEpId))
            && grantStandbyHardwareOutputCaps();
        if (!gateOk) {
            failBoot("[VICTORIOS] Standby drv gate promote: FAIL\n");
        }
        __atomic_store_n(&st.drvStandbyPromotedAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        if ((st.drvStandbyThread.state == victorios::sched::ThreadState::Blocked)
            && !st.scheduler.wakeThread(st.drvStandbyThread.tid)) {
            failBoot("[VICTORIOS] Standby drv wake: FAIL\n");
        }
    }
    kickAllAps();
    g_console.writeString("[VICTORIOS] Live drv Active-Standby failover: OK\n");
}

/// @brief Flip fault bits inside one tracked `drv.elf` page slot according to its codec.
/// @param slot Tracked `EDAC` slot descriptor.
/// @param backend Active physical page backend.
/// @return True when fault bits were injected cleanly.
/// @satisfies VICTORIOS-REDUND-003-09
bool corruptSlotWords(const victorios::mm::EdacPageSlot& slot, KernelPageBackend& backend) noexcept
{
    uint64_t* const words = static_cast<uint64_t*>(backend.physToVirt(slot.physAddr));
    if (words == nullptr) {
        return false;
    }
    if (slot.codec == victorios::mm::EdacCodec::SecDed64) {
        words[3] ^= (1ULL << 5U) | (1ULL << 37U);
        return true;
    }
    if (slot.codec == victorios::mm::EdacCodec::ReplicaCrc) {
        uint64_t* const repWords = static_cast<uint64_t*>(backend.physToVirt(slot.replicaPhys));
        if (repWords == nullptr) {
            return false;
        }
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

/// @brief Plant fault bits silently into one readable Primary `drv.elf` page for timer-scrub detection.
/// @param primaryPml4 Primary `drv.elf` `PML4` physical address.
/// @return True when a tracked slot was corrupted without invoking verification directly.
/// @satisfies VICTORIOS-REDUND-003-09
bool plantDrvUeForScrub(uint64_t primaryPml4) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    const victorios::mm::EdacPageSlot* fallback = nullptr;
    for (size_t i = 0U; i < kEdacMaxTrackedPages; ++i) {
        const victorios::mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotAt(i);
        if (!isBaseDrvFaultSlot(slot, primaryPml4)) {
            continue;
        }
        if (slot->readOnly) {
            return corruptSlotWords(*slot, *st.activePageBackend);
        }
        if ((fallback == nullptr) && slot->sealed) {
            fallback = slot;
        }
    }
    return (fallback != nullptr) && corruptSlotWords(*fallback, *st.activePageBackend);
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
    __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    st.drvLiveEpId    = spec.drvEpId;
    st.drvStandbyEpId = 0ULL;
    if ((spec.drvMod == nullptr) || !isDrvStandbyConfigured()) {
        return true;
    }
    if ((st.objectTable.createEndpoint(st.drvStandbyEpId) == nullptr) || !populateClosedStandbyCNode(spec)) {
        return false;
    }
    const UserModuleInitSpec initSpec { st.nextUserTid++, st.kernelPml4Phys, spec.drvMod, &st.drvStandbyCNode,
        kernelBss().drvStandbyKernelStack.top() };
    if (!initUserModuleThread(st.drvStandbyThread, userSpace, initSpec)) {
        return false;
    }
    configureProtectedServerThread(st.drvStandbyThread, kDrvStandbyPcid, false);
    edacRegisterUserPages(st.drvStandbyThread.pml4Physical, victorios::mm::EdacDomain::Servers, "");
    if (!registerLiveDrvPairInTable()) {
        return false;
    }
    bool armed = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        armed = st.drvFailover.arm(st.m6Threads[0].pml4Physical, st.drvStandbyThread.pml4Physical);
    }
    if (!armed) {
        return false;
    }
    __atomic_store_n(&st.drvStandbyActiveAtomic, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    return true;
}

/// @brief Execute revoke-before-promote failover for `drv.elf` when pending `EDAC` `UE` or crash triggers.
/// @satisfies VICTORIOS-REDUND-003-07
void serviceDrvStandbyFailover() noexcept
{
    KernelState& st = kernelState();
    if (!isDrvStandbyActive() || isDrvStandbyPromoted()) {
        return;
    }
    bool primaryCrash = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        primaryCrash
            = (st.m6Threads[0].state == victorios::sched::ThreadState::Exited) && (st.m6Threads[0].exitCode != 0LL);
    }
    bool primaryOnCpu                 = __atomic_load_n(&st.m6Threads[0].onCpu, __ATOMIC_ACQUIRE) != 0U;
    bool reportCrash                  = false;
    victorios::sys::FailoverStep step = victorios::sys::FailoverStep::None;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        step = st.drvFailover.pollFailover(primaryCrash, true, reportCrash);
    }
    if (step == victorios::sys::FailoverStep::RevokePrimary) {
        revokePrimaryDrvStage(reportCrash);
        primaryOnCpu = __atomic_load_n(&st.m6Threads[0].onCpu, __ATOMIC_ACQUIRE) != 0U;
    }
    if (((step != victorios::sys::FailoverStep::RevokePrimary)
            && (step != victorios::sys::FailoverStep::WaitPrimaryOffCpu))
        || primaryOnCpu || !finalizePrimaryDrvTeardown()) {
        return;
    }
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        step = st.drvFailover.pollFailover(primaryCrash, false, reportCrash);
    }
    if (step == victorios::sys::FailoverStep::PromoteStandby) {
        promoteStandbyDrvReplica();
    }
}

/// @brief Inject a live uncorrectable `EDAC` fault into the quiescent Primary `drv.elf` when armed.
/// @satisfies VICTORIOS-REDUND-003-07
void maybeInjectLiveDrvUeFault() noexcept
{
    KernelState& st = kernelState();
    if ((st.drvLiveFaultInjectMode == victorios::sys::LiveFaultInjectMode::None) || !isDrvStandbyActive()
        || isDrvStandbyPromoted()) {
        return;
    }
    bool bothQuiescent = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        bothQuiescent = (st.m6Threads[0].state == victorios::sched::ThreadState::Blocked)
            && (st.drvStandbyThread.state == victorios::sched::ThreadState::Blocked);
    }
    if (!bothQuiescent || (st.activePageBackend == nullptr)) {
        return;
    }
    const victorios::sys::LiveFaultInjectMode mode = st.drvLiveFaultInjectMode;
    st.drvLiveFaultInjectMode                      = victorios::sys::LiveFaultInjectMode::None;
    const uint64_t primaryPml4                     = st.m6Threads[0].pml4Physical;
    if (mode == victorios::sys::LiveFaultInjectMode::PageFault) {
        if (!plantDrvUeForPageFault(primaryPml4, st.m6Threads[0].userStackTop)) {
            failBoot("[VICTORIOS] Live drv Primary EDAC fault plant (pf): FAIL\n");
        }
        g_console.writeString("[VICTORIOS] Live drv Primary EDAC fault planted (pf): OK\n");
        return;
    }
    if (!plantDrvUeForScrub(primaryPml4)) {
        failBoot("[VICTORIOS] Live drv Primary EDAC fault plant (scrub): FAIL\n");
    }
    g_console.writeString("[VICTORIOS] Live drv Primary EDAC fault planted (scrub): OK\n");
}

/// @brief Stop an unpromoted Hot-Standby `drv.elf` replica before APs drain at Milestone 6 shutdown.
/// @satisfies VICTORIOS-REDUND-003-07
void shutdownUnpromotedDrvStandby() noexcept
{
    KernelState& st = kernelState();
    if (!isDrvStandbyActive() || isDrvStandbyPromoted()) {
        return;
    }
    victorios::sys::FailoverStep step = victorios::sys::FailoverStep::None;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        step = st.drvFailover.pollShutdown(true);
    }
    if (step != victorios::sys::FailoverStep::StopStandby) {
        return;
    }
    const size_t epIdx      = st.objectTable.findEndpointIndex(st.drvStandbyEpId);
    const bool validEp      = epIdx < victorios::ipc::kMaxEndpoints;
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    victorios::smp::OptionalPreDisabledLockGuard epGuard(st.endpointLocks[validEp ? epIdx : 0U], validEp);
    victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
    victorios::ipc::Endpoint* const ep = validEp ? st.objectTable.endpointAt(epIdx) : nullptr;
    if ((ep != nullptr) && !ep->unlinkThread(&st.drvStandbyThread)) {
        st.drvStandbyThread.pendingSend      = nullptr;
        st.drvStandbyThread.pendingIpc       = nullptr;
        st.drvStandbyThread.waitingForReply  = false;
        st.drvStandbyThread.awaitedServerTid = victorios::sched::kInvalidTid;
    }
    if (st.drvStandbyThread.state != victorios::sched::ThreadState::Exited) {
        st.scheduler.exitThread(&st.drvStandbyThread, 0LL);
    }
}

/// @brief Reclaim standby `drv.elf` `EDAC`, scheduler, FPU, and `PML4` state after APs return to idle.
/// @satisfies VICTORIOS-REDUND-003-07
void reclaimDrvStandbyAfterDrain() noexcept
{
    KernelState& st = kernelState();
    if (!isDrvStandbyActive()) {
        return;
    }
    if (__atomic_load_n(&st.drvStandbyThread.onCpu, __ATOMIC_ACQUIRE) != 0U) {
        failBoot("[VICTORIOS] Standby drv still on CPU after drain\n");
    }
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        discardFpuOwnerIfMatching(&st.drvStandbyThread);
        if (!st.scheduler.removeExitedThread(st.drvStandbyThread.tid)) {
            g_console.writeString("[VICTORIOS] WARN: standby drv already removed\n");
        }
    }
    if (st.drvStandbyThread.pml4Physical != 0ULL) {
        edacUnregisterAddressSpace(st.drvStandbyThread.pml4Physical);
        enqueueDestroyPml4(st.drvStandbyThread.pml4Physical);
        st.drvStandbyThread.pml4Physical = 0ULL;
    }
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        st.drvFailover.reset();
    }
    __atomic_store_n(&st.drvStandbyActiveAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvStandbyPromotedAtomic, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.drvFailoverPending, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
}

} // namespace victorios::kernel
