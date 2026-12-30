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

/// @brief Export quarantined bad 4 kB frame addresses to Ring-3 via `SyscallNumber::EdacInfo` (`arg1 == 1`).
/// @satisfies VICTORIOS-EDAC-004-04
int64_t handleEdacBadFramesQuery(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if ((cur == nullptr) || !cur->isUser || (frame->arg0 == 0ULL)) {
        return victorios::abi::kErrInvalidArg;
    }
    const uint64_t maxOut
        = frame->arg2 < victorios::boot::kMaxBootBadFrames ? frame->arg2 : victorios::boot::kMaxBootBadFrames;
    if (maxOut == 0ULL) {
        return 0LL;
    }
    const uint64_t outBytes = maxOut * sizeof(uint64_t);
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, outBytes)) {
        return victorios::abi::kErrFault;
    }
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
    if ((count > 0U) && !copyToUser(frame->arg0, snapshot, static_cast<size_t>(count) * sizeof(uint64_t))) {
        return victorios::abi::kErrFault;
    }
    return static_cast<int64_t>(count);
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
        g_console.writeString("[VICTORIOS] Live server SECDED CE fault planted (scrub): OK\n");
    }
}

} // namespace victorios::kernel
