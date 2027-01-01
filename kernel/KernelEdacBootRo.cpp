#include "KernelDeclarations.hpp"

/// @brief Pre-boot and persisted bad-RAM quarantine import and export helpers for software `EDAC`.
namespace victorios::kernel {

namespace {

/// @brief Quarantine one physical frame in `pmm` and record its address in `edacBadRamSet`.
/// @param pmm Active physical frame allocator.
/// @param phys Page-aligned physical frame address.
/// @satisfies VICTORIOS-EDAC-004-04
void quarantineAndRecordBadFrame(victorios::mm::PhysicalAllocator& pmm, uint64_t phys) noexcept
{
    if ((phys == 0ULL) || ((phys & 0xFFFULL) != 0ULL)) {
        return;
    }
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent frame quarantine
        [[maybe_unused]] const bool qOk = pmm.quarantineFrame(phys);
    }
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    edacRecordBadFrameLocked(phys);
}

/// @brief Import optional `etc/edac_badram.conf` from `ramdisk.tar` into `pmm` and `edacBadRamSet`.
/// @param tarSpan Read-only view of `ramdisk.tar`.
/// @param pmm Active physical frame allocator.
/// @satisfies VICTORIOS-EDAC-004-04
void importRamdiskBadRamConfig(
    victorios::types::Span<const uint8_t> tarSpan, victorios::mm::PhysicalAllocator& pmm) noexcept
{
    victorios::fs::TarEntryView badRamEntry {};
    if (tarSpan.empty() || !victorios::fs::TarArchive::findEntry(tarSpan, "etc/edac_badram.conf", badRamEntry)) {
        return;
    }
    victorios::boot::BootBadRamSet parsed {};
    if (!parsed.parseConfig(badRamEntry.data)) {
        return;
    }
    for (uint32_t i = 0U; i < parsed.count(); ++i) {
        quarantineAndRecordBadFrame(pmm, parsed.frameAt(i));
    }
}

} // namespace

/// @brief Record one quarantined 4 kB frame address in `edacBadRamSet` (caller holds `edacLock`).
/// @satisfies VICTORIOS-EDAC-004-04
void edacRecordBadFrameLocked(uint64_t phys) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - bounded set drops excess beyond 64 entries
    [[maybe_unused]] const bool ok = kernelBss().edacBadRamSet.addFrame(phys);
}

/// @brief Populate `edacBadRamSet` from `BootInfo` and `ramdisk.tar` before early `PMM` allocations.
/// @satisfies VICTORIOS-EDAC-004-04
void collectEarlyBadRamFrames(const victorios::boot::BootInfo* bootInfo) noexcept
{
    if (bootInfo == nullptr) {
        return;
    }
    victorios::boot::BootBadRamSet& set          = kernelBss().edacBadRamSet;
    const victorios::boot::BootBadRamSummary& br = bootInfo->badRam;
    if ((br.badFrameCount > 0U) && (br.badFrames != nullptr)) {
        for (uint32_t i = 0U; i < br.badFrameCount; ++i) {
            // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - bounded set drops excess beyond 64 entries
            [[maybe_unused]] const bool added = set.addFrame(br.badFrames[i]);
        }
    }
    const victorios::boot::BootModule* ramdiskMod = bootInfo->findModule("ramdisk.tar");
    if (ramdiskMod == nullptr) {
        return;
    }
    const victorios::types::Span<const uint8_t> tarSpan(
        addrToConstPtr<uint8_t>(ramdiskMod->virtualAddress), static_cast<size_t>(ramdiskMod->sizeBytes));
    victorios::fs::TarEntryView badRamEntry {};
    if (!tarSpan.empty() && victorios::fs::TarArchive::findEntry(tarSpan, "etc/edac_badram.conf", badRamEntry)) {
        victorios::boot::BootBadRamSet parsed {};
        if (parsed.parseConfig(badRamEntry.data)) {
            for (uint32_t i = 0U; i < parsed.count(); ++i) {
                // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - bounded set drops excess beyond 64 entries
                [[maybe_unused]] const bool added = set.addFrame(parsed.frameAt(i));
            }
        }
    }
}

/// @brief Import `UEFI` pre-scan counts, pre-scanned bad frames, and `etc/edac_badram.conf` into `pmm`.
/// @satisfies VICTORIOS-EDAC-004-04
void edacImportBootAndPersistedBadRam(const victorios::boot::BootInfo* bootInfo,
    victorios::types::Span<const uint8_t> tarSpan, victorios::mm::PhysicalAllocator& pmm) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    if (bootInfo != nullptr) {
        const victorios::boot::BootBadRamSummary& br = bootInfo->badRam;
        {
            victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
            bss.edacTracker.recordPreBootScreenCounts(br.preScreenedFrames, br.preBadFrames);
        }
        if ((br.badFrameCount > 0U) && (br.badFrames != nullptr)) {
            for (uint32_t i = 0U; i < br.badFrameCount; ++i) {
                quarantineAndRecordBadFrame(pmm, br.badFrames[i]);
            }
        }
        if ((br.preScreenedFrames > 0U) || (br.badFrameCount > 0U)) {
            g_console.writeString("[VICTORIOS] UEFI RAM pre-scan imported: OK\n");
        }
    }
    importRamdiskBadRamConfig(tarSpan, pmm);
}

/// @brief Snapshot and copy up to `maxOut` quarantined bad-frame addresses to user memory.
/// @param dstVirt Destination Ring-3 buffer address.
/// @param maxOut Maximum entries requested (`> 0`).
/// @return Count of copied entries, or `kErrFault` on user copy failure.
/// @satisfies VICTORIOS-EDAC-004-04
static int64_t copyOutBadFrames(uint64_t dstVirt, uint64_t maxOut) noexcept
{
    uint64_t snapshot[victorios::boot::kMaxBootBadFrames] {};
    uint32_t count = 0U;
    {
        victorios::smp::ScopedLockGuard edacGuard(kernelState().edacLock);
        const victorios::boot::BootBadRamSet& set = kernelBss().edacBadRamSet;
        count                                     = set.count() < maxOut ? set.count() : static_cast<uint32_t>(maxOut);
        for (uint32_t i = 0U; i < count; ++i) {
            snapshot[i] = set.frameAt(i);
        }
    }
    if ((count > 0U) && !copyToUser(dstVirt, snapshot, static_cast<size_t>(count) * sizeof(uint64_t))) {
        return victorios::abi::kErrFault;
    }
    return static_cast<int64_t>(count);
}

/// @brief Export quarantined bad 4 kB frame addresses to Ring-3 via `SyscallNumber::EdacInfo` (`arg1 == 1`).
/// @satisfies VICTORIOS-EDAC-004-04
int64_t handleEdacBadFramesQuery(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!isDrvServerThread(cur) && !isPosixServerThread(cur)) {
        return victorios::abi::kErrPerm;
    }
    if ((cur == nullptr) || !cur->isUser || (frame->arg0 == 0ULL)) {
        return victorios::abi::kErrInvalidArg;
    }
    const uint64_t maxOut
        = frame->arg2 < victorios::boot::kMaxBootBadFrames ? frame->arg2 : victorios::boot::kMaxBootBadFrames;
    if (maxOut == 0ULL) {
        return 0LL;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, maxOut * sizeof(uint64_t))) {
        return victorios::abi::kErrFault;
    }
    return copyOutBadFrames(frame->arg0, maxOut);
}

/// @brief Screen up to `bootScreenMaxFrames` free physical frames using `CLFLUSH` patterns.
/// @satisfies VICTORIOS-EDAC-004-04
void runBootDramScreen(victorios::mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    const uint32_t limit  = st.edacConfig.bootScreenMaxFrames;
    if ((st.edacConfig.bootScreen == victorios::mm::EdacBootScreen::Off) || (limit == 0U)) {
        return;
    }
    constexpr size_t kBatchSize = 16U;
    uint64_t passedBatch[kBatchSize] {};
    uint32_t screened = 0U;
    while (screened < limit) {
        size_t batchCount = 0U;
        while ((batchCount < kBatchSize) && (screened < limit)) {
            uint64_t phys = 0ULL;
            {
                victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
                phys = pmm.allocateFrame();
            }
            if (phys == 0ULL) {
                screened = limit;
                break;
            }
            void* const virt = pageBackend.physToVirt(phys);
            const bool passed
                = victorios::mm::DramFrameScreener<X86CacheFlushPolicy>::screenFrame(virt, st.edacConfig.bootScreen);
            {
                victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
                bss.edacTracker.recordBootScreenResult(passed);
                if (!passed) {
                    edacRecordBadFrameLocked(phys);
                }
            }
            ++screened;
            if (!passed) {
                victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
                // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent quarantine
                [[maybe_unused]] const bool qOk = pmm.quarantineFrame(phys);
            } else {
                passedBatch[batchCount++] = phys;
            }
        }
        victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
        for (size_t i = 0U; i < batchCount; ++i) {
            // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - return screened frame
            [[maybe_unused]] const bool freed = pmm.freeFrame(passedBatch[i]);
        }
    }
}

/// @brief Verify every registered immutable kernel page before enabling periodic scrubbing.
/// @return True when every registered page matched its reference digest.
/// @satisfies VICTORIOS-EDAC-005-02
static bool verifyInitialKernelRoLocked() noexcept
{
    KernelBssStorage& bss = kernelBss();
    const size_t roCount  = bss.edacKernelRoScrubber.pageCount();
    for (size_t i = 0U; i < roCount; ++i) {
        const uint64_t v = bss.edacKernelRoScrubber.virtAt(i);
        if (!bss.edacKernelRoScrubber.verifySlot(i, addrToConstPtr<void>(v), false)) {
            return false;
        }
    }
    return true;
}

/// @brief Check whether a tracker slot is an eligible live Ring-3 server `SECDED` read-only page.
/// @param sl Candidate tracker slot pointer.
/// @return True when `sl` can receive a single-bit `CE` fault for live migration verification.
/// @satisfies VICTORIOS-EDAC-005-02
static bool isCeMigrateTargetSlot(const victorios::mm::EdacPageSlot* sl) noexcept
{
    return (sl != nullptr) && (sl->pml4Phys != 0ULL) && (sl->domain == victorios::mm::EdacDomain::Servers)
        && (sl->codec == victorios::mm::EdacCodec::SecDed64) && sl->readOnly && (sl->physAddr != 0ULL);
}

/// @brief Compute the exclusive virtual end address for kernel immutable page scanning without wraparound.
/// @param bootInfo Validated boot handoff descriptor.
/// @param outEndVirt Output exclusive virtual end address.
/// @return True when range is non-empty and free of 64-bit overflow.
/// @satisfies VICTORIOS-EDAC-005-02
static bool computeKernelRoEndVirt(const victorios::boot::BootInfo* bootInfo, uint64_t& outEndVirt) noexcept
{
    if ((bootInfo == nullptr) || (bootInfo->kernelVirtualBase == 0ULL) || (bootInfo->kernelSizeBytes == 0ULL)
        || (bootInfo->kernelVirtualBase > (UINT64_MAX - bootInfo->kernelSizeBytes))) {
        return false;
    }
    const uint64_t endVirt = bootInfo->kernelVirtualBase + bootInfo->kernelSizeBytes;
    if (endVirt > (UINT64_MAX - victorios::mm::kPageSize4K)) {
        return false;
    }
    outEndVirt = endVirt;
    return true;
}

/// @brief Register immutable kernel `.text` and `.rodata` pages and verify initial `CRC32C` digests.
/// @satisfies VICTORIOS-EDAC-005-02
void edacInitKernelRoScrubber(const victorios::boot::BootInfo* bootInfo, KernelPageBackend& pageBackend) noexcept
{
    uint64_t endVirt = 0ULL;
    if (!computeKernelRoEndVirt(bootInfo, endVirt)) {
        return;
    }
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);
    bool allClean  = true;
    size_t roCount = 0U;
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        bss.edacKernelRoScrubber.clear();
        for (uint64_t virt = bootInfo->kernelVirtualBase; virt < endVirt; virt += victorios::mm::kPageSize4K) {
            uint64_t phys   = 0ULL;
            uint64_t flags  = 0ULL;
            const bool isRo = mapper.peekLeaf4K(st.kernelPml4Phys, virt, phys, flags)
                && ((flags & victorios::mm::kFlagPresent) != 0ULL) && ((flags & victorios::mm::kFlagWritable) == 0ULL);
            if (isRo && !bss.edacKernelRoScrubber.registerPage(virt, addrToConstPtr<void>(virt))) {
                break;
            }
        }
        roCount  = bss.edacKernelRoScrubber.pageCount();
        allClean = verifyInitialKernelRoLocked();
    }
    if (!allClean) {
        failBoot("[VICTORIOS] PANIC: kernel .text/.rodata EDAC initial verify failed\n");
    }
    if (roCount > 0U) {
        g_console.writeString("[VICTORIOS] Kernel RO EDAC scrub: OK\n");
    }
}

/// @brief Verify one immutable kernel `.text` or `.rodata` page per scrub tick (caller holds `edacLock`).
/// @satisfies VICTORIOS-EDAC-005-02
bool edacScrubKernelRoTickLocked(bool flushCache) noexcept
{
    KernelBssStorage& bss = kernelBss();
    const size_t idx      = bss.edacKernelRoScrubber.nextCursor();
    if (idx >= bss.edacKernelRoScrubber.pageCount()) {
        return true;
    }
    const uint64_t virt = bss.edacKernelRoScrubber.virtAt(idx);
    return bss.edacKernelRoScrubber.verifySlot(idx, addrToConstPtr<void>(virt), flushCache);
}

/// @brief Inject a single-bit `SECDED CE` fault into a live Ring-3 server read-only page when armed.
/// @satisfies VICTORIOS-EDAC-005-02
void maybeInjectLiveCeMigrateFault() noexcept
{
    KernelState& st = kernelState();
    if ((st.drvLiveFaultInjectMode != victorios::sys::LiveFaultInjectMode::CeMigrate) || !st.edacInitialized
        || (st.activePageBackend == nullptr)) {
        return;
    }
    bool planted = false;
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        for (size_t i = 0U; i < kEdacMaxTrackedPages; ++i) {
            const victorios::mm::EdacPageSlot* const sl = kernelBss().edacTracker.slotAt(i);
            if (!isCeMigrateTargetSlot(sl)) {
                continue;
            }
            uint64_t* const words = static_cast<uint64_t*>(st.activePageBackend->physToVirt(sl->physAddr));
            if (words != nullptr) {
                words[0] ^= (1ULL << 11U);
                st.drvLiveFaultInjectMode = victorios::sys::LiveFaultInjectMode::None;
                planted                   = true;
                break;
            }
        }
    }
    if (planted) {
        writeKernelConsole("[VICTORIOS] Live server SECDED CE fault planted (scrub): OK\n");
    }
}

/// @brief Snapshot of one `ColdSeal` slot prepared for a lock-free global `TLB` shootdown.
/// @satisfies VICTORIOS-EDAC-003-08
struct ColdResealPrep {
    /// @brief Owning address-space `PML4` physical address.
    uint64_t pml4 { 0ULL };
    /// @brief 4 kB-aligned virtual page address.
    uint64_t virt { 0ULL };
    /// @brief Backing physical frame address.
    uint64_t phys { 0ULL };
    /// @brief True when the page was write-protected and requires re-encoding after shootdown.
    bool doEncode { false };
};

/// @brief Return true when `slot` is an unsealed writable `ColdSeal` or `StrictTrap` entry eligible to advance.
/// @param slot Candidate tracker slot pointer.
/// @return True when eligible for two-phase idle re-sealing.
/// @satisfies VICTORIOS-EDAC-003-08
static bool isColdResealEligible(const victorios::mm::EdacPageSlot* slot) noexcept
{
    return (slot != nullptr) && slot->active && !slot->sealed && !slot->readOnly && !slot->resealing
        && ((slot->enforce == victorios::mm::EdacEnforce::ColdSeal)
            || (slot->enforce == victorios::mm::EdacEnforce::StrictTrap));
}

/// @brief Return true when any live thread holds `slotIdx` inside an active `strict_trap` step window.
/// @param slotIdx Tracker slot index.
/// @param virtAddr Expected 4 kB-aligned virtual address.
/// @return True when resealing waits until `#DB` finishes the instruction.
/// @satisfies VICTORIOS-EDAC-003-09
static bool isSlotInAnyStepWindow(size_t slotIdx, uint64_t virtAddr) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    const size_t n = st.scheduler.threadCount();
    for (size_t i = 0U; i < n; ++i) {
        const victorios::sched::ThreadControlBlock* const t = st.scheduler.threadAt(i);
        if ((t == nullptr) || (t->edacStepCount == 0U)) {
            continue;
        }
        for (uint8_t j = 0U; (j < t->edacStepCount) && (j < victorios::mm::EdacStepWindow::kMaxStepPages); ++j) {
            if ((static_cast<size_t>(t->edacStepSlots[j]) == slotIdx) && (t->edacStepVirts[j] == virtAddr)) {
                return true;
            }
        }
    }
    return false;
}

/// @brief Advance the leaf `PTE` state for one eligible unsealed `ColdSeal` slot (caller holds `L2 -> L3`).
/// @param sl Mutable tracker slot pointer verified active and unsealed.
/// @param out Shootdown descriptor updated with `doEncode` when write-protected.
/// @return True when a `TLB` shootdown is required for `out`.
/// @satisfies VICTORIOS-EDAC-003-08
static bool advanceColdResealLeafLocked(victorios::mm::EdacPageSlot* sl, ColdResealPrep& out) noexcept
{
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*kernelState().activePageBackend);
    constexpr uint64_t kForbiddenResealFlags
        = victorios::mm::kFlagEdacSealed | victorios::mm::kFlagCow | victorios::mm::kFlagShared;
    uint64_t curPhys     = 0ULL;
    uint64_t curFlags    = 0ULL;
    const bool validLeaf = mapper.peekLeaf4K(out.pml4, out.virt, curPhys, curFlags) && (curPhys == out.phys)
        && ((curFlags & victorios::mm::kFlagPresent) != 0ULL) && ((curFlags & victorios::mm::kFlagWritable) != 0ULL)
        && ((curFlags & kForbiddenResealFlags) == 0ULL);
    if (!validLeaf) {
        sl->coldIdleStrikes = 0U;
        return false;
    }
    const bool dirty                        = (curFlags & victorios::mm::kFlagDirty) != 0ULL;
    const victorios::mm::ColdSealAction act = victorios::mm::stepColdSealIdle(dirty, sl->coldIdleStrikes);
    if (act == victorios::mm::ColdSealAction::ClearDirtyAndFlush) {
        if (dirty) {
            // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - leaf already verified present
            [[maybe_unused]] const bool ok
                = mapper.updateLeaf4KFlags(out.pml4, out.virt, out.phys, curFlags & ~victorios::mm::kFlagDirty);
        }
        out.doEncode = false;
        return dirty;
    }
    if (act == victorios::mm::ColdSealAction::ProtectFlushAndEncode) {
        const uint64_t sealedFlags = victorios::mm::computeSealedPteFlags(sl->origFlags, sl->enforce);
        if (!mapper.updateLeaf4KFlags(out.pml4, out.virt, out.phys, sealedFlags)) {
            return false;
        }
        sl->resealing = true;
        out.doEncode  = true;
        return true;
    }
    return false;
}

/// @brief Prepare one queued `ColdSeal` slot for dirty clearing or write protection under `L2 -> L3` locks.
/// @param slotIdx Tracker slot index.
/// @param out Populated shootdown descriptor when a `TLB` shootdown is required.
/// @return True when the caller must broadcast a `TLB` shootdown for `out`.
/// @satisfies VICTORIOS-EDAC-003-08
static bool prepareColdResealSlot(size_t slotIdx, ColdResealPrep& out) noexcept
{
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        const victorios::mm::EdacPageSlot* const sl = kernelBss().edacTracker.slotAt(slotIdx);
        if (!isColdResealEligible(sl) || !sl->coldResealPending) {
            return false;
        }
        out.pml4 = sl->pml4Phys;
        out.virt = sl->virtAddr;
        out.phys = sl->physAddr;
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - slot verified active under lock
        [[maybe_unused]] const bool cleared = kernelBss().edacTracker.clearColdResealPending(slotIdx);
    }
    if (isSlotInAnyStepWindow(slotIdx, out.virt)) {
        return false;
    }
    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(out.pml4));
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    victorios::mm::EdacPageSlot* const sl = kernelBss().edacTracker.slotMutAt(slotIdx);
    if (!isColdResealEligible(sl) || (sl->pml4Phys != out.pml4) || (sl->virtAddr != out.virt)
        || (sl->physAddr != out.phys)) {
        return false;
    }
    return advanceColdResealLeafLocked(sl, out);
}

/// @brief Re-encode a write-protected `ColdSeal` slot after global `TLB` shootdown completes.
/// @param slotIdx Tracker slot index.
/// @param prep Shootdown descriptor recorded during preparation.
/// @satisfies VICTORIOS-EDAC-003-08
static void finishColdResealSlot(size_t slotIdx, const ColdResealPrep& prep) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(prep.pml4));
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    victorios::mm::EdacPageSlot* const sl = kernelBss().edacTracker.slotMutAt(slotIdx);
    const bool stillSameSlot              = (sl != nullptr) && sl->active && sl->resealing && !sl->sealed
        && (sl->pml4Phys == prep.pml4) && (sl->virtAddr == prep.virt);
    if (!stillSameSlot) {
        return;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    constexpr uint64_t kFlagMask
        = victorios::mm::kFlagPresent | victorios::mm::kFlagEdacSealed | victorios::mm::kFlagWritable;
    const uint64_t reqFlags = victorios::mm::computeSealedPteFlags(sl->origFlags, sl->enforce) & kFlagMask;
    uint64_t curPhys        = 0ULL;
    uint64_t curFlags       = 0ULL;
    const bool pteOk        = mapper.peekLeaf4K(prep.pml4, prep.virt, curPhys, curFlags) && (curPhys == prep.phys)
        && ((curFlags & kFlagMask) == reqFlags);
    if ((sl->physAddr != prep.phys) || !pteOk) {
        sl->resealing       = false;
        sl->coldIdleStrikes = 0U;
        return;
    }
    if (kernelBss().edacTracker.reencodeSlot(slotIdx, *st.activePageBackend)) {
        sl->resealing       = false;
        sl->sealed          = true;
        sl->coldIdleStrikes = 0U;
        return;
    }
    const uint64_t openFlags = victorios::mm::computeUnsealedPteFlags(sl->origFlags);
    // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback unseal on encode failure
    [[maybe_unused]] const bool restored = mapper.updateLeaf4KFlags(prep.pml4, prep.virt, prep.phys, openFlags);
    sl->resealing                        = false;
    sl->coldIdleStrikes                  = 0U;
}

/// @brief Advance queued idle `ColdSeal` slots through dirty-bit clearing, `TLB` shootdown, and re-encoding.
/// @satisfies VICTORIOS-EDAC-003-08
void edacDrainColdSealReseals() noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr)) {
        return;
    }
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        if (!kernelBss().edacTracker.hasPendingColdReseals()) {
            return;
        }
    }
    constexpr size_t kMaxColdResealsPerDrain = 16U;
    size_t processed                         = 0U;
    for (size_t i = 0U; (i < kEdacMaxTrackedPages) && (processed < kMaxColdResealsPerDrain); ++i) {
        ColdResealPrep prep {};
        if (!prepareColdResealSlot(i, prep)) {
            continue;
        }
        ++processed;
        broadcastTlbShootdownRange(prep.pml4, prep.virt, 1ULL);
        if (prep.doEncode) {
            finishColdResealSlot(i, prep);
        }
    }
}

/// @brief Verify, heal if not resealing, and unseal one writable tracker slot (caller holds `L2 -> L3`).
/// @satisfies VICTORIOS-EDAC-003-08
bool edacUnsealWritableSlotLocked(
    size_t slotIdx, uint64_t pml4Phys, uint64_t pageVirt, uint64_t phys, victorios::mm::EdacPageSlot* slot) noexcept
{
    if ((slot == nullptr) || slot->readOnly || (slot->physAddr != phys)) {
        return false;
    }
    KernelState& st = kernelState();
    if (!slot->resealing
        && (kernelBss().edacTracker.verifyAndHealSlot(slotIdx, *st.activePageBackend, st.edacConfig.scrubClflush)
            == victorios::mm::EdacStatus::Uncorrectable)) {
        return false;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    const uint64_t openFlags = victorios::mm::computeUnsealedPteFlags(slot->origFlags);
    if (!mapper.updateLeaf4KFlags(pml4Phys, pageVirt, phys, openFlags)) {
        return false;
    }
    slot->sealed = false;
    kernelBss().edacTracker.resetColdSealIdle(slotIdx);
    asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
    return true;
}

/// @brief Return true when `sl` is an active sealed or resealing writable slot belonging to `pml4Phys`.
/// @param sl Candidate tracker slot pointer.
/// @param pml4Phys Parent `PML4` physical address.
/// @return True when the slot requires unsealing before `CoW` cloning.
/// @satisfies VICTORIOS-EDAC-003-08
static bool isForkUnsealCandidate(const victorios::mm::EdacPageSlot* sl, uint64_t pml4Phys) noexcept
{
    return (sl != nullptr) && sl->active && (sl->pml4Phys == pml4Phys) && !sl->readOnly
        && (sl->sealed || sl->resealing);
}

/// @brief Verify, heal, and unseal a writable `EDAC`-sealed user page for a kernel syscall writer.
/// @satisfies VICTORIOS-EDAC-003-08
bool edacUnsealWritablePageForKernelLocked(uint64_t pml4Phys, uint64_t pageVirt, uint64_t phys) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr)) {
        return false;
    }
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    const int32_t slotIdx = kernelBss().edacTracker.findSlot(pml4Phys, pageVirt);
    if (slotIdx < 0) {
        return false;
    }
    victorios::mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotMutAt(static_cast<size_t>(slotIdx));
    if ((slot == nullptr) || slot->readOnly || (slot->physAddr != phys)) {
        return false;
    }
    return edacUnsealWritableSlotLocked(static_cast<size_t>(slotIdx), pml4Phys, pageVirt, phys, slot);
}

/// @brief Unseal active writable `EDAC`-sealed pages in `pml4Phys` before `CoW` fork cloning.
/// @satisfies VICTORIOS-EDAC-003-08
bool edacPrepareAddressSpaceForForkLocked(uint64_t pml4Phys) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr)) {
        return true;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    for (size_t i = 0U; i < kEdacMaxTrackedPages; ++i) {
        victorios::mm::EdacPageSlot* const sl = kernelBss().edacTracker.slotMutAt(i);
        if (!isForkUnsealCandidate(sl, pml4Phys)) {
            continue;
        }
        uint64_t curPhys  = 0ULL;
        uint64_t curFlags = 0ULL;
        if (!mapper.peekLeaf4K(pml4Phys, sl->virtAddr, curPhys, curFlags) || (curPhys != sl->physAddr)
            || ((curFlags & victorios::mm::kFlagEdacSealed) == 0ULL)) {
            sl->sealed = false;
            kernelBss().edacTracker.resetColdSealIdle(i);
            continue;
        }
        if (!edacUnsealWritableSlotLocked(i, pml4Phys, sl->virtAddr, curPhys, sl)) {
            return false;
        }
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - detach CoW parent frame from EDAC scrub
        [[maybe_unused]] const bool unreg
            = kernelBss().edacTracker.unregisterPage(pml4Phys, sl->virtAddr, *st.activePageBackend);
    }
    return true;
}

} // namespace victorios::kernel
