#include "KernelDeclarations.hpp"

/// @brief Ring-0 software `EDAC` boot screening, fault healing, scrubbing, and frame migration.
namespace victorios::kernel {

/// @brief Local alias for compact memory-management references.
namespace mm = victorios::mm;
/// @brief Local alias for compact SMP locking references.
namespace smp = victorios::smp;

namespace {

/// @brief Known canary value guarded by `KernelState::edacKernelCanary`.
inline constexpr uint64_t kEdacCanaryMagic = 0x564943544F52494FULL;

/// @brief Maximum tracked pages registered per single user address space to prevent slot exhaustion.
inline constexpr size_t kEdacMaxPagesPerProcess = 24U;

/// @brief `POSIX` `si_code` for hardware/memory-error action-required `SIGBUS` (`BUS_MCEERR_AR`).
inline constexpr int32_t kSigBusMceErrAr = 4;

/// @brief Attach the static or dynamic bad-frame quarantine bitmap to `pmm`.
/// @param bootInfo Validated boot handoff structure.
/// @param pmm Active physical frame allocator.
/// @satisfies VICTORIOS-EDAC-003-01
void attachEdacQuarantine(const victorios::boot::BootInfo* bootInfo, victorios::mm::PhysicalAllocator& pmm) noexcept
{
    KernelBssStorage& bss    = kernelBss();
    const size_t totalFrames = pmm.totalFrames();
    const size_t needBytes   = (totalFrames / 8U) + ((totalFrames % 8U) != 0U ? 1U : 0U);
    victorios::types::Span<uint8_t> span(bss.pmmQuarantineBitmap, sizeof(bss.pmmQuarantineBitmap));
    if ((needBytes > sizeof(bss.pmmQuarantineBitmap)) && (bootInfo != nullptr)) {
        const size_t needPages
            = (needBytes / victorios::mm::kPageSize4K) + ((needBytes % victorios::mm::kPageSize4K) != 0U ? 1U : 0U);
        const uint64_t dynPhys = pmm.allocateContiguousFrames(needPages);
        if (dynPhys != 0ULL)
            span = victorios::types::Span<uint8_t>(addrToPtr<uint8_t>(bootInfo->hhdmOffset + dynPhys), needBytes);
    }
    if (!pmm.attachQuarantineBitmap(span, 0ULL))
        writeKernelConsole("[VICTORIOS] EDAC quarantine attach: FAIL\n");
}

/// @brief Enqueue and deliver `SIGBUS` for an uncorrectable `EDAC` fault on a normal user thread.
/// @param cur Active faulting thread.
/// @param frame Saved interrupt frame.
/// @param pageVirt 4 kB-aligned faulting virtual address.
/// @satisfies VICTORIOS-EDAC-003-01
void deliverUserEdacSigBus(victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame,
    uint64_t pageVirt) noexcept
{
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables))
        return;
    victorios::sys::PendingSigInfo info {};
    info.sig         = victorios::abi::kAbiSigBus;
    info.code        = kSigBusMceErrAr;
    info.valueOrAddr = pageVirt;
    {
        victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - signal queue may be full
        [[maybe_unused]] const bool qOk = kernelState().signalTables[cur->signalTableIdx].enqueueSignal(info);
    }
    deliverPendingSignalFromInterrupt(cur, frame);
}

/// @brief Apply uncorrectable error action according to the faulting slot policy.
/// @param cur Active faulting thread.
/// @param frame Saved interrupt frame.
/// @param pageVirt 4 kB-aligned faulting virtual address.
/// @param policy Configured `EdacUePolicy`.
/// @satisfies VICTORIOS-EDAC-003-01
void handleEdacUeAction(victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame,
    uint64_t pageVirt, victorios::mm::EdacUePolicy policy) noexcept
{
    const bool isUser  = (cur != nullptr) && cur->isUser;
    const bool cutover = isUser && redundancyNotifyEdacUe(cur->pml4Physical);
    if (cutover)
        writeKernelConsole("[VICTORIOS] EDAC #PF UE->redundancy cutover: OK\n");
    if (victorios::sys::shouldPanicOnEdacUe(policy, cutover))
        failBoot("[VICTORIOS] PANIC: uncorrectable software EDAC error\n");
    const bool fatalServer = isUser && cur->isProtectedServer && (policy == mm::EdacUePolicy::SigBus);
    if (cutover || fatalServer)
        terminateForFatalSignal(cur, victorios::sys::kSigNumBus);
    if (policy == mm::EdacUePolicy::SigBus) {
        deliverUserEdacSigBus(cur, frame, pageVirt);
        return;
    }
    writeKernelConsole("[VICTORIOS] EDAC UE logged\n");
}

/// @brief Return true when a `#PF` hit a stale `TLB` entry for an already-unsealed `EDAC` page.
/// @param pml4Phys Owning `PML4` physical address (caller holds `vmLockForPml4(pml4Phys)`).
/// @param pageVirt 4 kB-aligned faulting virtual address.
/// @param phys Backing physical frame address from the live leaf `PTE`.
/// @param flags Live leaf `PTE` flags (already known to lack `kFlagEdacSealed`).
/// @param errCode Hardware `#PF` error code.
/// @return True when the live leaf permits the access and the slot is no longer sealed.
/// @satisfies VICTORIOS-EDAC-003-01
static bool isStaleEdacTlbFaultLocked(
    uint64_t pml4Phys, uint64_t pageVirt, uint64_t phys, uint64_t flags, uint64_t errCode) noexcept
{
    constexpr uint64_t kPermBase = mm::kFlagPresent | mm::kFlagUser;
    if ((flags & kPermBase) != kPermBase)
        return false;
    const bool isWrite = (errCode & 2ULL) != 0ULL;
    const bool isFetch = (errCode & 16ULL) != 0ULL;
    const bool allowed = isWrite ? (((flags & mm::kFlagWritable) != 0ULL) && !isFetch)
                                 : (((errCode & 1ULL) == 0ULL) && (!isFetch || ((flags & mm::kFlagNoExecute) == 0ULL)));
    if (!allowed)
        return false;
    smp::ScopedLockGuard edacGuard(kernelState().edacLock);
    const int32_t slotIdx = kernelBss().edacTracker.findSlot(pml4Phys, pageVirt);
    if (slotIdx < 0)
        return false;
    const mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotAt(static_cast<size_t>(slotIdx));
    return (slot != nullptr) && (slot->physAddr == phys) && !slot->sealed && !slot->resealing;
}

/// @brief Return true when `#PF` arguments belong to an active user space under initialised `EDAC`.
/// @param cur Active faulting thread.
/// @param cr2 Faulting virtual address.
/// @return True when safe to inspect the leaf `PTE` for `EDAC` sealing or stale `TLB` recovery.
/// @satisfies VICTORIOS-EDAC-003-01
static bool isEdacFaultEligible(const victorios::sched::ThreadControlBlock* cur, uint64_t cr2) noexcept
{
    const KernelState& st = kernelState();
    return st.edacInitialized && (cur != nullptr) && cur->isUser && (cur->pml4Physical != 0ULL)
        && (cr2 < victorios::mm::kUserCanonicalLimit) && (st.activePageBackend != nullptr);
}

/// @brief Check whether a user page address is excluded from automatic `EDAC` sealing.
/// @param virt 4 kB-aligned virtual page address.
/// @return True for `vDSO` or shared `IPC` buffer window addresses.
/// @satisfies VICTORIOS-EDAC-003-01
bool isEdacExcludedVirt(uint64_t virt) noexcept
{
    return (virt == mm::kUserVdsoPageAddr) || ((virt >= mm::kUserIpcBufferBase) && (virt < mm::kUserIpcBufferLimit));
}

} // namespace

/// @brief Initialise permanent quarantine storage, parse `/etc/edac.conf`, and screen free `DRAM` frames.
/// @satisfies VICTORIOS-EDAC-003-01
void initEdacSubsystem(const victorios::boot::BootInfo* bootInfo, victorios::types::Span<const uint8_t> tarSpan,
    mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept
{
    KernelState& st = kernelState();
    attachEdacQuarantine(bootInfo, pmm);
    const mm::EdacBuildCaps caps = mm::defaultBuildCaps();
    st.edacConfig                = mm::EdacConfigParser::defaultConfig(caps);
    victorios::fs::TarEntryView confEntry {};
    if (!tarSpan.empty() && victorios::fs::TarArchive::findEntry(tarSpan, "etc/edac.conf", confEntry)) {
        mm::EdacRuntimeConfig parsed {};
        if (mm::EdacConfigParser::parse(confEntry.data, caps, parsed))
            st.edacConfig = parsed;
    }
    for (size_t i = 0U; i < st.edacConfig.badRangeCount; ++i) {
        const uint64_t s = st.edacConfig.badRanges[i].startPhys;
        const uint64_t e = st.edacConfig.badRanges[i].endPhys;
        {
            smp::ScopedLockGuard pmmGuard(st.pmmLock);
            // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent range quarantine
            [[maybe_unused]] const size_t n = pmm.quarantineRange(s, e);
        }
        smp::ScopedLockGuard edacGuard(st.edacLock);
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - bounded set ignores excess
        [[maybe_unused]] const bool rOk = kernelBss().edacBadRamSet.addRange(s, e);
    }
    edacImportBootAndPersistedBadRam(bootInfo, tarSpan, pmm);
    runBootDramScreen(pmm, pageBackend);
    edacInitKernelRoScrubber(bootInfo, pageBackend);
    {
        smp::ScopedLockGuard edacGuard(st.edacLock);
        st.edacKernelCanary.write(kEdacCanaryMagic);
    }
    st.edacInitialized = true;
    writeKernelConsole("[VICTORIOS] EDAC: OK\n");
}

/// @brief Check whether a leaf page entry qualifies for automatic `EDAC` registration.
/// @param virt 4 kB-aligned virtual page address.
/// @param flags Leaf page-table flags.
/// @param enforce Active enforcement mode.
/// @param roRegistered Read-only pages already registered for the target address space.
/// @return True when registration accepts the page.
/// @satisfies VICTORIOS-EDAC-003-01
bool isEligibleEdacLeaf(uint64_t virt, uint64_t flags, mm::EdacEnforce enforce, size_t roRegistered) noexcept
{
    if (isEdacExcludedVirt(virt) || ((flags & mm::kFlagUser) == 0ULL)
        || ((flags & (mm::kFlagCow | mm::kFlagShared)) != 0ULL)) {
        return false;
    }
    const bool isRo = (flags & mm::kFlagWritable) == 0ULL;
    if (enforce == mm::EdacEnforce::ScrubRo) {
        return isRo;
    }
    return !isRo || (roRegistered < (kEdacMaxPagesPerProcess / 2U));
}

/// @brief Register and optionally seal one leaf page in the `EDAC` tracker (caller holds `vmLock`).
/// @param mapper Page table mapper bound to the active backend.
/// @param spec Registration parameters.
/// @param outSealed Set true when a leaf PTE was sealed and requires an SMP `TLB` shootdown.
/// @return True when registered cleanly.
/// @satisfies VICTORIOS-EDAC-003-01
bool registerAndSealEdacLeaf(
    const mm::PageTableMapper<KernelPageBackend>& mapper, const mm::EdacPageRegSpec& spec, bool& outSealed) noexcept
{
    outSealed       = false;
    KernelState& st = kernelState();
    smp::ScopedLockGuard edacGuard(st.edacLock);
    const int32_t slotIdx = kernelBss().edacTracker.registerPage(spec, *st.activePageBackend);
    if (slotIdx < 0)
        return false;
    const bool shouldSeal = (spec.policy.enforce == mm::EdacEnforce::StrictTrap)
        || ((spec.policy.enforce == mm::EdacEnforce::ColdSeal) && !spec.readOnly);
    if (shouldSeal) {
        const uint64_t sealedFlags = victorios::mm::computeSealedPteFlags(spec.origFlags, spec.policy.enforce);
        if (mapper.updateLeaf4KFlags(spec.pml4Phys, spec.virtAddr, spec.physAddr, sealedFlags)) {
            kernelBss().edacTracker.slotMutAt(static_cast<size_t>(slotIdx))->sealed = true;
            outSealed                                                               = true;
        }
    }
    return true;
}

/// @brief Register eligible user pages of `pml4Phys` under the resolved domain or program policy.
/// @satisfies VICTORIOS-EDAC-003-01
void edacRegisterUserPages(
    uint64_t pml4Phys, victorios::mm::EdacDomain domain, victorios::types::StringView programPath) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (pml4Phys == 0ULL) || (st.activePageBackend == nullptr))
        return;
    const mm::EdacDomainPolicy policy = mm::EdacConfigParser::resolvePolicy(st.edacConfig, domain, programPath);
    if (policy.codec == mm::EdacCodec::Off)
        return;
    mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    size_t sealedCount = 0U;
    {
        smp::ScopedLockGuard vmGuard(vmLockForPml4(pml4Phys));
        size_t registered   = 0U;
        size_t roRegistered = 0U;
        mapper.forEachLeaf4K(
            pml4Phys, mm::kKernelPml4StartIndex, [&](uint64_t virt, uint64_t phys, uint64_t flags) noexcept {
                if ((registered >= kEdacMaxPagesPerProcess)
                    || !isEligibleEdacLeaf(virt, flags, policy.enforce, roRegistered))
                    return;
                const bool isRo = (flags & mm::kFlagWritable) == 0ULL;
                const mm::EdacPageRegSpec spec { pml4Phys, virt, phys, flags, policy, domain, isRo };
                bool didSeal = false;
                if (registerAndSealEdacLeaf(mapper, spec, didSeal)) {
                    ++registered;
                    if (isRo) {
                        ++roRegistered;
                    }
                    if (didSeal) {
                        ++sealedCount;
                    }
                }
            });
    }
    if (sealedCount > 0U) {
        broadcastTlbShootdownRange(pml4Phys, 0ULL, 1ULL);
    }
}

/// @brief Record `strict_trap` step state in `cur` when a Ring-3 fault unseals a tracked page.
/// @param cur Active faulting thread.
/// @param frame Saved interrupt frame.
/// @param slot Active tracker slot.
/// @param slotIdx Index of `slot`.
/// @satisfies VICTORIOS-EDAC-003-05
void armStrictTrapStepIfNeeded(victorios::sched::ThreadControlBlock* cur,
    victorios::arch::x86_64::InterruptFrame* frame, const victorios::mm::EdacPageSlot* slot, int32_t slotIdx) noexcept
{
    if ((slot->enforce != mm::EdacEnforce::StrictTrap) || ((frame->cs & 3ULL) != 3ULL) || (cur == nullptr)) {
        return;
    }
    const uint32_t uSlot = static_cast<uint32_t>(slotIdx);
    for (uint8_t i = 0U; (i < cur->edacStepCount) && (i < mm::EdacStepWindow::kMaxStepPages); ++i) {
        if ((cur->edacStepSlots[i] == uSlot) && (cur->edacStepVirts[i] == slot->virtAddr)) {
            frame->rflags |= (1ULL << 8U);
            return;
        }
    }
    if (cur->edacStepCount == 0U) {
        cur->edacStepUserHadTf = ((frame->rflags & (1ULL << 8U)) != 0ULL);
    }
    if (cur->edacStepCount >= mm::EdacStepWindow::kMaxStepPages) {
        // Evict oldest entry to background reseal so multi-page instructions cannot wedge.
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent pending mark
        [[maybe_unused]] const bool qOk = kernelBss().edacTracker.markColdResealPending(cur->edacStepSlots[0]);
        for (size_t i = 1U; i < mm::EdacStepWindow::kMaxStepPages; ++i) {
            cur->edacStepSlots[i - 1U] = cur->edacStepSlots[i];
            cur->edacStepVirts[i - 1U] = cur->edacStepVirts[i];
        }
        cur->edacStepCount = static_cast<uint8_t>(mm::EdacStepWindow::kMaxStepPages - 1U);
    }
    cur->edacStepSlots[cur->edacStepCount] = uSlot;
    cur->edacStepVirts[cur->edacStepCount] = slot->virtAddr;
    ++cur->edacStepCount;
    frame->rflags |= (1ULL << 8U);
}

/// @brief Outcome of resolving one `EDAC`-sealed page fault under `vmLock` and `edacLock`.
/// @satisfies VICTORIOS-EDAC-003-05
struct EdacFaultResult {
    /// @brief True when the fault belonged to a tracked `EDAC` page.
    bool handled { false };
    /// @brief Verification status observed on the faulting page.
    victorios::mm::EdacStatus status { victorios::mm::EdacStatus::Clean };
    /// @brief Action policy for uncorrectable errors.
    victorios::mm::EdacUePolicy uePol { victorios::mm::EdacUePolicy::SigBus };
    /// @brief True when frame migration drains after unlocking.
    bool needsDrain { false };
};

/// @brief Verify, heal, and unseal one `EDAC`-sealed leaf (caller holds `vmLock`).
/// @param cur Active faulting thread.
/// @param frame Saved interrupt frame.
/// @param pageVirt 4 kB-aligned faulting virtual address.
/// @param phys Backing physical frame address.
/// @return Resolution summary.
/// @satisfies VICTORIOS-EDAC-003-05
EdacFaultResult resolveSealedLeafLocked(victorios::sched::ThreadControlBlock* cur,
    victorios::arch::x86_64::InterruptFrame* frame, uint64_t pageVirt, uint64_t phys) noexcept
{
    KernelState& st = kernelState();
    EdacFaultResult res {};
    smp::ScopedLockGuard edacGuard(st.edacLock);
    const int32_t slotIdx = kernelBss().edacTracker.findSlot(cur->pml4Physical, pageVirt);
    if (slotIdx < 0)
        return res;
    mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotMutAt(static_cast<size_t>(slotIdx));
    if ((slot == nullptr) || (slot->physAddr != phys))
        return res;
    if (slot->readOnly && ((frame->errorCode & 2ULL) != 0ULL) && (slot->enforce != mm::EdacEnforce::StrictTrap))
        return res;
    if (slot->resealing) {
        res.handled
            = edacUnsealWritableSlotLocked(static_cast<size_t>(slotIdx), cur->pml4Physical, pageVirt, phys, slot);
        res.uePol  = slot->onUe;
        res.status = mm::EdacStatus::Clean;
        return res;
    }
    res.handled = true;
    res.uePol   = slot->onUe;
    res.status  = kernelBss().edacTracker.verifyAndHealSlot(
        static_cast<size_t>(slotIdx), *st.activePageBackend, st.edacConfig.scrubClflush);
    if (res.status == mm::EdacStatus::Uncorrectable)
        return res;
    mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    const uint64_t openFlags = mm::computeUnsealedPteFlags(slot->origFlags);
    if (!mapper.updateLeaf4KFlags(cur->pml4Physical, pageVirt, phys, openFlags))
        return res;
    slot->sealed = false;
    kernelBss().edacTracker.resetColdSealIdle(static_cast<size_t>(slotIdx));
    asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
    armStrictTrapStepIfNeeded(cur, frame, slot, slotIdx);
    res.needsDrain = slot->migrationPending || slot->replicaMigrationPending;
    return res;
}

/// @brief Attempt to verify, heal, and unseal an `EDAC`-sealed page on `#PF`.
/// @satisfies VICTORIOS-EDAC-003-05
bool tryResolveEdacPageFault(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame, uint64_t cr2) noexcept
{
    if (!isEdacFaultEligible(cur, cr2))
        return false;
    KernelState& st                                        = kernelState();
    const uint64_t pageVirt                                = cr2 & ~(mm::kPageSize4K - 1ULL);
    smp::SpinLock<smp::LockLevel::L2_AddressSpace>& vmLock = vmLockForPml4(cur->pml4Physical);
    vmLock.lock();
    mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    if (!mapper.peekLeaf4K(cur->pml4Physical, pageVirt, phys, flags)) {
        vmLock.unlock();
        return false;
    }
    if ((flags & mm::kFlagEdacSealed) == 0ULL) {
        const bool stale = isStaleEdacTlbFaultLocked(cur->pml4Physical, pageVirt, phys, flags, frame->errorCode);
        if (stale)
            asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
        vmLock.unlock();
        return stale;
    }
    const EdacFaultResult res = resolveSealedLeafLocked(cur, frame, pageVirt, phys);
    vmLock.unlock();
    if (!res.handled)
        return false;
    if (res.status == mm::EdacStatus::Uncorrectable) {
        handleEdacUeAction(cur, frame, pageVirt, res.uePol);
        return (frame->cs & 3ULL) == 3ULL;
    }
    if (res.needsDrain)
        edacDrainPendingMigrations();
    return true;
}

/// @brief Return true when `sl` is active, resealing, and matches the pre-shootdown snapshot.
/// @param sl Candidate tracker slot pointer.
/// @param pml4Phys Expected owning `PML4` address.
/// @param pageVirt Expected virtual page address.
/// @param phys Expected backing physical frame address.
/// @return True when all identity fields match.
/// @satisfies VICTORIOS-EDAC-003-07
static bool slotMatchesSealSnapshot(
    const mm::EdacPageSlot* sl, uint64_t pml4Phys, uint64_t pageVirt, uint64_t phys) noexcept
{
    return (sl != nullptr) && sl->active && sl->resealing && (sl->pml4Phys == pml4Phys) && (sl->virtAddr == pageVirt)
        && (sl->physAddr == phys);
}

/// @brief Seal, shoot down across SMP cores, and re-encode one `strict_trap` page (`IF=1`).
/// @param pml4Phys Owning `PML4` physical address.
/// @param slotIdx Tracker slot index to re-seal.
/// @param pageVirt Expected 4 kB-aligned virtual address.
/// @satisfies VICTORIOS-EDAC-003-05
static void resealOneStrictTrapPage(uint64_t pml4Phys, size_t slotIdx, uint64_t pageVirt) noexcept
{
    KernelState& st = kernelState();
    mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t phys = 0ULL;
    {
        smp::ScopedLockGuard vmGuard(vmLockForPml4(pml4Phys));
        smp::ScopedLockGuard edacGuard(st.edacLock);
        mm::EdacPageSlot* const sl = kernelBss().edacTracker.slotMutAt(slotIdx);
        if ((sl == nullptr) || !sl->active || (sl->pml4Phys != pml4Phys) || (sl->virtAddr != pageVirt) || sl->sealed) {
            return;
        }
        const uint64_t sealedFlags = mm::computeSealedPteFlags(sl->origFlags, sl->enforce);
        if (!mapper.updateLeaf4KFlags(pml4Phys, pageVirt, sl->physAddr, sealedFlags)) {
            return;
        }
        sl->resealing = true;
        phys          = sl->physAddr;
    }
    broadcastTlbShootdownRange(pml4Phys, pageVirt, 1ULL);
    smp::ScopedLockGuard vmGuard(vmLockForPml4(pml4Phys));
    smp::ScopedLockGuard edacGuard(st.edacLock);
    mm::EdacPageSlot* const sl = kernelBss().edacTracker.slotMutAt(slotIdx);
    if (!slotMatchesSealSnapshot(sl, pml4Phys, pageVirt, phys)) {
        return;
    }
    if (kernelBss().edacTracker.reencodeSlot(slotIdx, *st.activePageBackend)) {
        sl->resealing = false;
        sl->sealed    = true;
        kernelBss().edacTracker.recordStrictTrapStep();
        return;
    }
    const uint64_t openFlags = mm::computeUnsealedPteFlags(sl->origFlags);
    // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback unseal on encode failure
    [[maybe_unused]] const bool restored = mapper.updateLeaf4KFlags(pml4Phys, pageVirt, phys, openFlags);
    sl->resealing                        = false;
}

/// @brief Seal, shoot down, and re-encode every page in `cur`'s `strict_trap` step window (`IF=1`).
/// @satisfies VICTORIOS-EDAC-003-05
bool resealThreadEdacStepWindow(victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !st.edacInitialized || (st.activePageBackend == nullptr) || (cur->edacStepCount == 0U)) {
        return false;
    }
    uint32_t slots[mm::EdacStepWindow::kMaxStepPages] {};
    uint64_t virts[mm::EdacStepWindow::kMaxStepPages] {};
    const uint8_t count = cur->edacStepCount < mm::EdacStepWindow::kMaxStepPages
        ? cur->edacStepCount
        : static_cast<uint8_t>(mm::EdacStepWindow::kMaxStepPages);
    for (uint8_t i = 0U; i < count; ++i) {
        slots[i] = cur->edacStepSlots[i];
        virts[i] = cur->edacStepVirts[i];
    }
    const bool hadUserTf   = cur->edacStepUserHadTf;
    cur->edacStepCount     = 0U;
    cur->edacStepUserHadTf = false;
    for (uint8_t i = 0U; i < count; ++i) {
        resealOneStrictTrapPage(cur->pml4Physical, static_cast<size_t>(slots[i]), virts[i]);
    }
    return hadUserTf;
}

/// @brief Re-encode and re-seal `strict_trap` pages on single-step `#DB` (vector 1).
/// @satisfies VICTORIOS-EDAC-003-05
bool handleEdacDebugStep(victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock* cur = st.scheduler.currentThreadForCpu(currentCpuId());
    if (!st.edacInitialized || (cur == nullptr) || ((frame->cs & 3ULL) != 3ULL) || (cur->edacStepCount == 0U)) {
        return false;
    }
    asm volatile("sti" : : : "memory");
    const bool hadUserTf = resealThreadEdacStepWindow(cur);
    asm volatile("cli" : : : "memory");
    if (hadUserTf) {
        return false;
    }
    frame->rflags &= ~(1ULL << 8U);
    return true;
}

/// @brief Unregister a single unmapped virtual page from the `EDAC` tracker.
/// @satisfies VICTORIOS-EDAC-003-05
void edacUnregisterPage(uint64_t pml4Phys, uint64_t pageVirt) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr))
        return;
    smp::ScopedLockGuard edacGuard(st.edacLock);
    // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - best-effort unregistration
    [[maybe_unused]] const bool ok = kernelBss().edacTracker.unregisterPage(pml4Phys, pageVirt, *st.activePageBackend);
}

/// @brief Unregister every tracked page belonging to an exiting `PML4` address space.
/// @satisfies VICTORIOS-EDAC-003-05
void edacUnregisterAddressSpace(uint64_t pml4Phys) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr) || (pml4Phys == 0ULL))
        return;
    smp::ScopedLockGuard edacGuard(st.edacLock);
    // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - best-effort teardown
    [[maybe_unused]] const size_t n = kernelBss().edacTracker.unregisterAddressSpace(pml4Phys, *st.activePageBackend);
}

/// @brief Process hardware `EDAC` telemetry forwarding and frame quarantine from `drv.elf`.
/// @param cur Active calling thread.
/// @param frame Saved syscall register frame (`arg2` cumulative `CE`, `arg3` bad frame physical address).
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-EDAC-003-07
static int64_t handlePlatformEdacForward(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!isDrvServerThread(cur))
        return victorios::abi::kErrPerm;
    KernelState& st = kernelState();
    uint64_t curCe  = __atomic_load_n(&st.hwEdacForwardedCe, __ATOMIC_RELAXED);
    for (uint32_t attempt = 0U; (attempt < 16U) && (frame->arg2 > curCe); ++attempt)
        if (__atomic_compare_exchange_n(
                &st.hwEdacForwardedCe, &curCe, frame->arg2, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            break;
    const uint64_t badPhys = frame->arg3;
    if ((badPhys != 0ULL) && ((badPhys & (mm::kPageSize4K - 1ULL)) == 0ULL) && (st.activePageBackend != nullptr)) {
        smp::ScopedLockGuard pmmGuard(st.pmmLock);
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent quarantine
        [[maybe_unused]] const bool qOk = st.activePageBackend->allocator->quarantineFrame(badPhys);
    }
    return 0LL;
}

/// @brief Copy live `EdacTelemetry` counters into the Ring-3 buffer requested by `SyscallNumber::EdacInfo`.
/// @satisfies VICTORIOS-EDAC-003-05
int64_t handleEdacInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr))
        return victorios::abi::kErrInvalidArg;
    if (frame->arg0 == 0ULL)
        return (frame->arg1 == 1ULL) ? handlePlatformEdacForward(cur, frame) : 0LL;
    if (frame->arg1 == 1ULL)
        return handleEdacBadFramesQuery(cur, frame);
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, sizeof(victorios::abi::EdacTelemetry)))
        return victorios::abi::kErrFault;
    uint64_t quarantined = 0ULL;
    {
        smp::ScopedLockGuard pmmGuard(st.pmmLock);
        quarantined = st.activePageBackend->allocator->quarantinedFrames();
    }
    victorios::abi::EdacTelemetry info {};
    {
        smp::ScopedLockGuard edacGuard(st.edacLock);
        info = kernelBss().edacTracker.telemetry(quarantined, mm::EdacConfigParser::encodeActiveFlags(st.edacConfig));
    }
    info.totalCe += __atomic_load_n(&st.hwEdacForwardedCe, __ATOMIC_RELAXED);
    return copyToUser(frame->arg0, &info, sizeof(info)) ? 0LL : victorios::abi::kErrFault;
}
} // namespace victorios::kernel
