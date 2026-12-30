#include "KernelDeclarations.hpp"

/// @brief Ring-0 software `EDAC` boot screening, fault healing, scrubbing, and frame migration.
namespace victorios::kernel {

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
    uint64_t dynPhys = 0ULL;
    if ((needBytes > sizeof(bss.pmmQuarantineBitmap)) && (bootInfo != nullptr)) {
        dynPhys = findUsableMetadataRegion(bootInfo, needBytes, 0ULL, 0ULL);
        if (dynPhys != 0ULL) {
            span = victorios::types::Span<uint8_t>(addrToPtr<uint8_t>(bootInfo->hhdmOffset + dynPhys), needBytes);
        }
    }
    if (!pmm.attachQuarantineBitmap(span, dynPhys)) {
        g_console.writeString("[VICTORIOS] EDAC quarantine attach: FAIL\n");
    }
}

/// @brief Screen up to `bootScreenMaxFrames` free physical frames using `CLFLUSH` patterns.
/// @param pmm Active physical frame allocator.
/// @param pageBackend Active physical page backend.
/// @satisfies VICTORIOS-EDAC-003-01
void runBootDramScreen(victorios::mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    if (st.edacConfig.bootScreen == victorios::mm::EdacBootScreen::Off) {
        return;
    }
    const uint32_t limit = st.edacConfig.bootScreenMaxFrames;
    if (limit == 0U) {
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
            void* const virt  = pageBackend.physToVirt(phys);
            const bool passed = victorios::mm::DramFrameScreener<X86CacheFlushPolicy>::screenFrame(
                virt, st.edacConfig.bootScreen);
            bss.edacTracker.recordBootScreenResult(passed);
            ++screened;
            if (!passed) {
                victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
                [[maybe_unused]] const bool qOk = pmm.quarantineFrame(phys); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent quarantine
            } else {
                passedBatch[batchCount++] = phys;
            }
        }
        victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
        for (size_t i = 0U; i < batchCount; ++i) {
            [[maybe_unused]] const bool freed = pmm.freeFrame(passedBatch[i]); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - return screened frame
        }
    }
}

/// @brief Verify `EccProtected<uint64_t>` single-bit healing and double-bit detection.
/// @return True when inline `SECDED` checks pass.
/// @satisfies VICTORIOS-EDAC-003-01
bool testInlineSecDedSelfTest() noexcept
{
    victorios::mm::EccProtected<uint64_t> box {};
    constexpr uint64_t kSample = 0xDEADBEEFCAFEBABEULL;
    box.write(kSample);
    uint64_t* const raw = box.rawWordPtrForFaultTest(0U);
    if (raw == nullptr) {
        return false;
    }
    *raw ^= (1ULL << 19U);
    uint64_t out = 0ULL;
    if ((box.read(out) != victorios::mm::EdacStatus::Corrected) || (out != kSample)) {
        return false;
    }
    *raw ^= (1ULL << 3U) | (1ULL << 41U);
    return box.read(out) == victorios::mm::EdacStatus::Uncorrectable;
}

/// @brief Verify `SecDed64` page healing and live migration trigger.
/// @param tracker Local scratch page tracker.
/// @param pPhys Backing physical frame address.
/// @param words Writable higher-half direct map word pointer to `pPhys`.
/// @param pageBackend Active physical page backend.
/// @return True when single-bit corruption heals and flags migration.
/// @satisfies VICTORIOS-EDAC-003-01
bool testSecDedPageSelfTest(victorios::mm::EdacPageTracker<4U, X86CacheFlushPolicy>& tracker, uint64_t pPhys,
    uint64_t* words, KernelPageBackend& pageBackend) noexcept
{
    const victorios::mm::EdacDomainPolicy pol = { victorios::mm::EdacCodec::SecDed64,
        victorios::mm::EdacEnforce::ColdSeal, victorios::mm::EdacUePolicy::SigBus, 1U, true };
    const victorios::mm::EdacPageRegSpec spec = { 0x1000ULL, 0x2000ULL, pPhys,
        victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute, pol,
        victorios::mm::EdacDomain::Servers, false };
    const int32_t slot                        = tracker.registerPage(spec, pageBackend);
    if (slot < 0) {
        return false;
    }
    words[17] ^= (1ULL << 7U);
    const victorios::mm::EdacStatus st1 = tracker.verifyAndHealSlot(static_cast<size_t>(slot), pageBackend, true);
    const bool ok = (st1 == victorios::mm::EdacStatus::Corrected) && (words[17] == 0xFEDCBA9876543210ULL)
        && tracker.slotAt(static_cast<size_t>(slot))->migrationPending;
    return tracker.unregisterPage(0x1000ULL, 0x2000ULL, pageBackend) && ok;
}

/// @brief Verify `ReplicaCrc` burst-error recovery from the distant replica frame.
/// @param tracker Local scratch page tracker.
/// @param pPhys Backing physical frame address.
/// @param words Writable higher-half direct map word pointer to `pPhys`.
/// @param pageBackend Active physical page backend.
/// @return True when burst corruption heals cleanly.
/// @satisfies VICTORIOS-EDAC-003-01
bool testReplicaPageSelfTest(victorios::mm::EdacPageTracker<4U, X86CacheFlushPolicy>& tracker, uint64_t pPhys,
    uint64_t* words, KernelPageBackend& pageBackend) noexcept
{
    const victorios::mm::EdacDomainPolicy pol = { victorios::mm::EdacCodec::ReplicaCrc,
        victorios::mm::EdacEnforce::ColdSeal, victorios::mm::EdacUePolicy::SigBus, 1U, true };
    const victorios::mm::EdacPageRegSpec spec = { 0x1000ULL, 0x3000ULL, pPhys,
        victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute, pol,
        victorios::mm::EdacDomain::Servers, false };
    const int32_t slot                        = tracker.registerPage(spec, pageBackend);
    if (slot < 0) {
        return false;
    }
    for (size_t i = 0U; i < 8U; ++i) {
        words[i] ^= 0xFFFF0000FFFF0000ULL;
    }
    const victorios::mm::EdacStatus st2 = tracker.verifyAndHealSlot(static_cast<size_t>(slot), pageBackend, true);
    const bool ok                       = (st2 == victorios::mm::EdacStatus::Corrected) && (words[0] == 0x0123456789ABCDEFULL);
    return tracker.unregisterPage(0x1000ULL, 0x3000ULL, pageBackend) && ok;
}

/// @brief Verify `Crc32c` fast userspace tier detects single-bit corruption.
/// @param tracker Local scratch page tracker.
/// @param pPhys Backing physical frame address.
/// @param words Writable higher-half direct map word pointer to `pPhys`.
/// @param pageBackend Active physical page backend.
/// @return True when corruption returns `Uncorrectable`.
/// @satisfies VICTORIOS-EDAC-003-01
bool testCrcPageSelfTest(victorios::mm::EdacPageTracker<4U, X86CacheFlushPolicy>& tracker, uint64_t pPhys,
    uint64_t* words, KernelPageBackend& pageBackend) noexcept
{
    const victorios::mm::EdacDomainPolicy pol = { victorios::mm::EdacCodec::Crc32c,
        victorios::mm::EdacEnforce::ScrubRo, victorios::mm::EdacUePolicy::SigBus, 1U, true };
    const victorios::mm::EdacPageRegSpec spec = { 0x1000ULL, 0x4000ULL, pPhys,
        victorios::mm::kFlagUser | victorios::mm::kFlagNoExecute, pol, victorios::mm::EdacDomain::Userspace, true };
    const int32_t slot                        = tracker.registerPage(spec, pageBackend);
    if (slot < 0) {
        return false;
    }
    words[0] ^= 1ULL;
    const bool ok = tracker.verifyAndHealSlot(static_cast<size_t>(slot), pageBackend, false)
        == victorios::mm::EdacStatus::Uncorrectable;
    return tracker.unregisterPage(0x1000ULL, 0x4000ULL, pageBackend) && ok;
}

/// @brief Verify `SecDed64` page healing, live migration trigger, and `ReplicaCrc` burst recovery.
/// @param pageBackend Active physical page backend.
/// @return True when all page-level fault-injection checks pass.
/// @satisfies VICTORIOS-EDAC-003-01
bool testPageCodecsSelfTest(KernelPageBackend& pageBackend) noexcept
{
    const uint64_t pPhys = pageBackend.allocateZeroedFrame();
    if (pPhys == 0ULL) {
        return false;
    }
    uint64_t* const words = static_cast<uint64_t*>(pageBackend.physToVirt(pPhys));
    words[0]              = 0x0123456789ABCDEFULL;
    words[17]             = 0xFEDCBA9876543210ULL;

    static victorios::mm::EdacPageTracker<4U, X86CacheFlushPolicy> localTracker {};
    localTracker                        = victorios::mm::EdacPageTracker<4U, X86CacheFlushPolicy> {};
    const bool ok1                      = testSecDedPageSelfTest(localTracker, pPhys, words, pageBackend);
    const bool ok2                      = ok1 && testReplicaPageSelfTest(localTracker, pPhys, words, pageBackend);
    const bool ok3                      = ok2 && testCrcPageSelfTest(localTracker, pPhys, words, pageBackend);
    return pageBackend.freeFrame(pPhys) && ok3;
}

/// @brief Verify `EdacStepWindow` and `strict_trap` sealed Page Table Entry (PTE) flag helpers.
/// @return True when step-window deduplication, bounds, and flag transitions hold.
/// @satisfies VICTORIOS-EDAC-003-01
bool testStrictTrapWindowSelfTest() noexcept
{
    victorios::mm::EdacStepWindow win {};
    if (!win.beginOrExtend(0U, 0x400000ULL) || !win.beginOrExtend(0U, 0x400000ULL) || (win.count() != 1U)) {
        return false;
    }
    if (!win.beginOrExtend(1U, 0x401000ULL) || !win.beginOrExtend(2U, 0x402000ULL)
        || !win.beginOrExtend(3U, 0x403000ULL) || win.beginOrExtend(4U, 0x404000ULL)) {
        return false;
    }
    const uint64_t orig   = victorios::mm::kFlagPresent | victorios::mm::kFlagUser | victorios::mm::kFlagWritable
        | victorios::mm::kFlagNoExecute;
    const uint64_t sealed = victorios::mm::computeSealedPteFlags(orig, victorios::mm::EdacEnforce::StrictTrap);
    const uint64_t open   = victorios::mm::computeUnsealedPteFlags(orig);
    win.reset();
    return ((sealed & victorios::mm::kFlagPresent) == 0ULL) && ((sealed & victorios::mm::kFlagEdacSealed) != 0ULL)
        && ((open & victorios::mm::kFlagPresent) != 0ULL) && ((open & victorios::mm::kFlagEdacSealed) == 0ULL)
        && !win.isStepping();
}

/// @brief Enqueue and deliver `SIGBUS` for an uncorrectable `EDAC` fault on a normal user thread.
/// @param cur Active faulting thread.
/// @param frame Saved interrupt frame.
/// @param pageVirt 4 kB-aligned faulting virtual address.
/// @satisfies VICTORIOS-EDAC-003-01
void deliverUserEdacSigBus(victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame,
    uint64_t pageVirt) noexcept
{
    if ((cur == nullptr) || !cur->isUser || (cur->signalTableIdx >= kMaxSignalTables)) {
        return;
    }
    victorios::sys::PendingSigInfo info {};
    info.sig         = victorios::abi::kAbiSigBus;
    info.code        = kSigBusMceErrAr;
    info.valueOrAddr = pageVirt;
    {
        victorios::smp::ScopedLockGuard sigGuard(kernelState().signalLock);
        [[maybe_unused]] const bool qOk = kernelState().signalTables[cur->signalTableIdx].enqueueSignal(info); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - signal queue may be full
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
    if (victorios::sys::shouldPanicOnEdacUe(policy, cutover)) {
        failBoot("[VICTORIOS] PANIC: uncorrectable software EDAC error\n");
    }
    const bool fatalServer = isUser && cur->isProtectedServer && (policy == victorios::mm::EdacUePolicy::SigBus);
    if (cutover || fatalServer) {
        terminateForFatalSignal(cur, victorios::sys::kSigNumBus);
    }
    if (policy == victorios::mm::EdacUePolicy::SigBus) {
        deliverUserEdacSigBus(cur, frame, pageVirt);
        return;
    }
    g_console.writeString("[VICTORIOS] EDAC UE logged\n");
}

/// @brief Migrate one slot's primary physical frame to a healthy frame and quarantine the old one.
/// @param slotIdx Tracker slot index with `migrationPending == true`.
/// @satisfies VICTORIOS-EDAC-003-01
void migratePrimarySlotFrame(size_t slotIdx) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    uint64_t pml4         = 0ULL;
    uint64_t virtAddr     = 0ULL;
    uint64_t oldPhys      = 0ULL;
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        const victorios::mm::EdacPageSlot* slot = bss.edacTracker.slotAt(slotIdx);
        if ((slot == nullptr) || !slot->migrationPending) {
            return;
        }
        pml4     = slot->pml4Phys;
        virtAddr = slot->virtAddr;
        oldPhys  = slot->physAddr;
    }
    const uint64_t newPhys = st.activePageBackend->allocateRawFrame();
    if (newPhys == 0ULL) {
        return;
    }
    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(pml4));
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t curPhys  = 0ULL;
    uint64_t curFlags = 0ULL;
    if (!mapper.peekLeaf4K(pml4, virtAddr, curPhys, curFlags) || (curPhys != oldPhys)) {
        [[maybe_unused]] const bool freed = st.activePageBackend->freeFrame(newPhys); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback frame release
        return;
    }
    __builtin_memcpy(
        st.activePageBackend->physToVirt(newPhys), st.activePageBackend->physToVirt(oldPhys), victorios::mm::kPageSize4K);
    if (!mapper.updateLeaf4KFlags(pml4, virtAddr, newPhys, curFlags)) {
        [[maybe_unused]] const bool freed = st.activePageBackend->freeFrame(newPhys); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback frame release
        return;
    }
    broadcastTlbShootdownRange(pml4, virtAddr, 1ULL);
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        if (!bss.edacTracker.completeMigration(slotIdx, newPhys)) { return; }
    }
    victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
    [[maybe_unused]] const bool qOk = st.activePageBackend->allocator->quarantineFrame(oldPhys); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent quarantine
}

/// @brief Replace one slot's replica physical frame and quarantine the old replica.
/// @param slotIdx Tracker slot index with `replicaMigrationPending == true`.
/// @satisfies VICTORIOS-EDAC-003-04
void migrateReplicaSlotFrame(size_t slotIdx) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    uint64_t oldReplica   = 0ULL;
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        const victorios::mm::EdacPageSlot* slot = bss.edacTracker.slotAt(slotIdx);
        if ((slot == nullptr) || !slot->replicaMigrationPending) {
            return;
        }
        oldReplica = slot->replicaPhys;
    }
    const uint64_t newReplica = st.activePageBackend->allocateZeroedFrame();
    if (newReplica == 0ULL) {
        return;
    }
    bool migrated = false;
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        migrated = bss.edacTracker.completeReplicaMigration(slotIdx, newReplica, *st.activePageBackend);
    }
    if (!migrated) {
        [[maybe_unused]] const bool freed = st.activePageBackend->freeFrame(newReplica); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback frame release
        return;
    }
    if (oldReplica != 0ULL) {
        victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
        [[maybe_unused]] const bool qOk = st.activePageBackend->allocator->quarantineFrame(oldReplica); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent quarantine
    }
}

/// @brief Attempt to re-encode and seal one unsealed clean `ColdSeal` slot.
/// @param slotIdx Active tracker slot index.
/// @param slot Mutable slot descriptor.
/// @satisfies VICTORIOS-EDAC-003-04
void tryResealColdSlotNonBlocking(size_t slotIdx, victorios::mm::EdacPageSlot* slot) noexcept
{
    KernelState& st                                                              = kernelState();
    victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace>& vmLock = vmLockForPml4(slot->pml4Phys);
    if (!vmLock.tryLock()) {
        return;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t phys       = 0ULL;
    uint64_t flags      = 0ULL;
    const bool eligible = mapper.peekLeaf4K(slot->pml4Phys, slot->virtAddr, phys, flags)
        && ((flags & victorios::mm::kFlagPresent) != 0ULL) && ((flags & victorios::mm::kFlagDirty) == 0ULL);
    if (eligible && kernelBss().edacTracker.reencodeSlot(slotIdx, *st.activePageBackend)) {
        const uint64_t sealedFlags = victorios::mm::computeSealedPteFlags(slot->origFlags, slot->enforce);
        if (mapper.updateLeaf4KFlags(slot->pml4Phys, slot->virtAddr, phys, sealedFlags)) {
            slot->sealed = true;
        }
    }
    vmLock.unlock();
}

/// @brief Scrub one tracker slot using non-blocking locks inside the timer interrupt.
/// @param slotIdx Active slot index to verify or re-seal.
/// @param outUePml4 Output `PML4` address when an uncorrectable fault is detected.
/// @param outUePolicy Output `UE` policy when an uncorrectable fault is detected.
/// @satisfies VICTORIOS-EDAC-003-04
void scrubSingleSlotNonBlocking(
    size_t slotIdx, uint64_t& outUePml4, victorios::mm::EdacUePolicy& outUePolicy) noexcept
{
    KernelState& st                         = kernelState();
    KernelBssStorage& bss                   = kernelBss();
    victorios::mm::EdacPageSlot* const slot = bss.edacTracker.slotMutAt(slotIdx);
    if ((slot == nullptr) || (slot->pml4Phys == 0ULL)) {
        return;
    }
    if (slot->sealed || slot->readOnly) {
        const victorios::mm::EdacStatus status
            = bss.edacTracker.verifyAndHealSlot(slotIdx, *st.activePageBackend, st.edacConfig.scrubClflush);
        if (status == victorios::mm::EdacStatus::Uncorrectable) {
            outUePml4   = slot->pml4Phys;
            outUePolicy = slot->onUe;
        }
        return;
    }
    if (slot->enforce == victorios::mm::EdacEnforce::ColdSeal) {
        tryResealColdSlotNonBlocking(slotIdx, slot);
    }
}

/// @brief Check whether a user page address is excluded from automatic `EDAC` sealing.
/// @param virt 4 kB-aligned virtual page address.
/// @return True for `vDSO` or shared `IPC` buffer window addresses.
/// @satisfies VICTORIOS-EDAC-003-04
bool isEdacExcludedVirt(uint64_t virt) noexcept
{
    return (virt == victorios::mm::kUserVdsoPageAddr)
        || ((virt >= victorios::mm::kUserIpcBufferBase) && (virt < victorios::mm::kUserIpcBufferLimit));
}

} // namespace

/// @brief Initialise permanent quarantine storage, parse `/etc/edac.conf`, and screen free `DRAM` frames.
/// @satisfies VICTORIOS-EDAC-003-04
void initEdacSubsystem(const victorios::boot::BootInfo* bootInfo, victorios::types::Span<const uint8_t> tarSpan,
    victorios::mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept
{
    KernelState& st = kernelState();
    attachEdacQuarantine(bootInfo, pmm);
    const victorios::mm::EdacBuildCaps caps = victorios::mm::defaultBuildCaps();
    st.edacConfig                           = victorios::mm::EdacConfigParser::defaultConfig(caps);
    victorios::fs::TarEntryView confEntry {};
    if (!tarSpan.empty() && victorios::fs::TarArchive::findEntry(tarSpan, "etc/edac.conf", confEntry)) {
        victorios::mm::EdacRuntimeConfig parsed {};
        if (victorios::mm::EdacConfigParser::parse(confEntry.data, caps, parsed)) {
            st.edacConfig = parsed;
        }
    }
    for (size_t i = 0U; i < st.edacConfig.badRangeCount; ++i) {
        victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
        [[maybe_unused]] const size_t count = pmm.quarantineRange( // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent range quarantine
            st.edacConfig.badRanges[i].startPhys, st.edacConfig.badRanges[i].endPhys);
    }
    runBootDramScreen(pmm, pageBackend);
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        st.edacKernelCanary.write(kEdacCanaryMagic);
    }
    st.edacInitialized = true;
    g_console.writeString("[VICTORIOS] EDAC: OK\n");
}

/// @brief Run the bounded boot-time software `EDAC` fault-injection self-test.
/// @satisfies VICTORIOS-EDAC-003-04
void runEdacBootSelfTest(KernelPageBackend& pageBackend) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || !st.edacConfig.faultInjectSelfTest) {
        return;
    }
    const bool ok = testInlineSecDedSelfTest() && testPageCodecsSelfTest(pageBackend) && testStrictTrapWindowSelfTest();
    if (!ok) {
        failBoot("[VICTORIOS] EDAC self-test: FAIL\n");
    }
    g_console.writeString("[VICTORIOS] EDAC self-test: OK\n");
}

/// @brief Check whether a leaf page entry qualifies for automatic `EDAC` registration.
/// @param virt 4 kB-aligned virtual page address.
/// @param flags Leaf page-table flags.
/// @param enforce Active enforcement mode.
/// @return True when registration accepts the page.
/// @satisfies VICTORIOS-EDAC-003-04
bool isEligibleEdacLeaf(uint64_t virt, uint64_t flags, victorios::mm::EdacEnforce enforce) noexcept
{
    if (isEdacExcludedVirt(virt) || ((flags & victorios::mm::kFlagUser) == 0ULL)
        || ((flags & (victorios::mm::kFlagCow | victorios::mm::kFlagShared)) != 0ULL)) {
        return false;
    }
    const bool isRo = (flags & victorios::mm::kFlagWritable) == 0ULL;
    return (enforce != victorios::mm::EdacEnforce::ScrubRo) || isRo;
}

/// @brief Register and optionally seal one leaf page in the `EDAC` tracker (caller holds `vmLock`).
/// @param mapper Page table mapper bound to the active backend.
/// @param spec Registration parameters.
/// @return True when registered cleanly.
/// @satisfies VICTORIOS-EDAC-003-04
bool registerAndSealEdacLeaf(const victorios::mm::PageTableMapper<KernelPageBackend>& mapper,
    const victorios::mm::EdacPageRegSpec& spec) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    const int32_t slotIdx = kernelBss().edacTracker.registerPage(spec, *st.activePageBackend);
    if (slotIdx < 0) {
        return false;
    }
    const bool shouldSeal = (spec.policy.enforce == victorios::mm::EdacEnforce::StrictTrap)
        || ((spec.policy.enforce == victorios::mm::EdacEnforce::ColdSeal) && !spec.readOnly);
    if (shouldSeal) {
        const uint64_t sealedFlags = victorios::mm::computeSealedPteFlags(spec.origFlags, spec.policy.enforce);
        if (mapper.updateLeaf4KFlags(spec.pml4Phys, spec.virtAddr, spec.physAddr, sealedFlags)) {
            kernelBss().edacTracker.slotMutAt(static_cast<size_t>(slotIdx))->sealed = true;
            asm volatile("invlpg (%0)" : : "r"(spec.virtAddr) : "memory");
        }
    }
    return true;
}

/// @brief Register eligible user pages of `pml4Phys` under the resolved domain or program policy.
/// @satisfies VICTORIOS-EDAC-003-04
void edacRegisterUserPages(
    uint64_t pml4Phys, victorios::mm::EdacDomain domain, victorios::types::StringView programPath) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (pml4Phys == 0ULL) || (st.activePageBackend == nullptr)) {
        return;
    }
    const victorios::mm::EdacDomainPolicy policy
        = victorios::mm::EdacConfigParser::resolvePolicy(st.edacConfig, domain, programPath);
    if (policy.codec == victorios::mm::EdacCodec::Off) {
        return;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(pml4Phys));
    size_t registered = 0U;
    mapper.forEachLeaf4K(pml4Phys, victorios::mm::kKernelPml4StartIndex,
        [&](uint64_t virt, uint64_t phys, uint64_t flags) noexcept {
            if ((registered >= kEdacMaxPagesPerProcess) || !isEligibleEdacLeaf(virt, flags, policy.enforce)) {
                return;
            }
            const bool isRo = (flags & victorios::mm::kFlagWritable) == 0ULL;
            const victorios::mm::EdacPageRegSpec spec { pml4Phys, virt, phys, flags, policy, domain, isRo };
            if (registerAndSealEdacLeaf(mapper, spec)) {
                ++registered;
            }
        });
}

/// @brief Record `strict_trap` step state when a Ring-3 fault unseals a tracked page.
/// @param cur Active faulting thread.
/// @param frame Saved interrupt frame.
/// @param slot Active tracker slot.
/// @param slotIdx Index of `slot`.
/// @satisfies VICTORIOS-EDAC-003-04
void armStrictTrapStepIfNeeded(victorios::sched::ThreadControlBlock* cur,
    victorios::arch::x86_64::InterruptFrame* frame, const victorios::mm::EdacPageSlot* slot, int32_t slotIdx) noexcept
{
    if ((slot->enforce != victorios::mm::EdacEnforce::StrictTrap) || ((frame->cs & 3ULL) != 3ULL)
        || (cur->schedIndex >= victorios::sched::kMaxThreads)) {
        return;
    }
    if (!kernelState().edacStepWindows[cur->schedIndex].beginOrExtend(static_cast<uint32_t>(slotIdx), slot->virtAddr)) { return; }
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
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    const int32_t slotIdx = kernelBss().edacTracker.findSlot(cur->pml4Physical, pageVirt);
    if (slotIdx < 0) {
        return res;
    }
    victorios::mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotMutAt(static_cast<size_t>(slotIdx));
    if (slot->readOnly && ((frame->errorCode & 2ULL) != 0ULL)
        && (slot->enforce != victorios::mm::EdacEnforce::StrictTrap)) {
        return res;
    }
    res.handled = true;
    res.uePol   = slot->onUe;
    res.status  = kernelBss().edacTracker.verifyAndHealSlot(
         static_cast<size_t>(slotIdx), *st.activePageBackend, st.edacConfig.scrubClflush);
    if (res.status == victorios::mm::EdacStatus::Uncorrectable) {
        return res;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    const uint64_t openFlags       = victorios::mm::computeUnsealedPteFlags(slot->origFlags);
    if (!mapper.updateLeaf4KFlags(cur->pml4Physical, pageVirt, phys, openFlags)) { return res; }
    slot->sealed                   = false;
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
    KernelState& st = kernelState();
    if (!st.edacInitialized || (cur == nullptr) || !cur->isUser || (cur->pml4Physical == 0ULL)
        || (cr2 >= victorios::mm::kUserCanonicalLimit) || (st.activePageBackend == nullptr)) {
        return false;
    }
    const uint64_t pageVirt                                                      = cr2 & ~(victorios::mm::kPageSize4K - 1ULL);
    victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace>& vmLock = vmLockForPml4(cur->pml4Physical);
    vmLock.lock();
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t phys  = 0ULL;
    uint64_t flags = 0ULL;
    if (!mapper.peekLeaf4K(cur->pml4Physical, pageVirt, phys, flags)
        || ((flags & victorios::mm::kFlagEdacSealed) == 0ULL)) {
        vmLock.unlock();
        return false;
    }
    const EdacFaultResult res = resolveSealedLeafLocked(cur, frame, pageVirt, phys);
    vmLock.unlock();
    if (!res.handled) {
        return false;
    }
    if (res.status == victorios::mm::EdacStatus::Uncorrectable) {
        handleEdacUeAction(cur, frame, pageVirt, res.uePol);
    } else if (res.needsDrain) {
        edacDrainPendingMigrations();
    } else {
        // Healed without crossing migration threshold.
    }
    return true;
}

/// @brief Re-encode and re-seal `strict_trap` pages on single-step `#DB` (vector 1).
/// @satisfies VICTORIOS-EDAC-003-05
bool handleEdacDebugStep(victorios::arch::x86_64::InterruptFrame* frame) noexcept
{
    KernelState& st                           = kernelState();
    victorios::sched::ThreadControlBlock* cur = st.scheduler.currentThreadForCpu(currentCpuId());
    if (!st.edacInitialized || (cur == nullptr) || (cur->schedIndex >= victorios::sched::kMaxThreads)) {
        return false;
    }
    victorios::mm::EdacStepWindow& win = st.edacStepWindows[cur->schedIndex];
    if (!win.isStepping()) {
        return false;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        for (size_t i = 0U; i < win.count(); ++i) {
            const size_t slotIdx                    = static_cast<size_t>(win.slotAt(i));
            const uint64_t pageVirt                 = win.virtAt(i);
            victorios::mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotMutAt(slotIdx);
            if ((slot == nullptr) || (slot->pml4Phys != cur->pml4Physical)) {
                continue;
            }
            if (kernelBss().edacTracker.reencodeSlot(slotIdx, *st.activePageBackend)) {
                const uint64_t sealedFlags = victorios::mm::computeSealedPteFlags(slot->origFlags, slot->enforce);
                if (mapper.updateLeaf4KFlags(cur->pml4Physical, pageVirt, slot->physAddr, sealedFlags)) {
                    slot->sealed = true;
                    asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
                }
            }
            kernelBss().edacTracker.recordStrictTrapStep();
        }
    }
    win.reset();
    frame->rflags &= ~(1ULL << 8U);
    return true;
}

/// @brief Execute one bounded background `EDAC` scrub pass inside the timer interrupt.
/// @satisfies VICTORIOS-EDAC-003-05
void edacScrubTick() noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr) || (st.edacConfig.scrubPagesPerTick == 0U)) {
        return;
    }
    if (!st.edacLock.tryLock()) {
        return;
    }
    uint64_t canaryVal = 0ULL;
    if (st.edacKernelCanary.read(canaryVal) == victorios::mm::EdacStatus::Uncorrectable) {
        st.edacLock.unlock();
        failBoot("[VICTORIOS] PANIC: uncorrectable kernel EDAC canary error\n");
    }
    constexpr size_t kMaxUeBatch = 8U;
    uint64_t uePml4s[kMaxUeBatch] {};
    victorios::mm::EdacUePolicy uePolicies[kMaxUeBatch] {};
    size_t ueCount        = 0U;
    const uint32_t budget = st.edacConfig.scrubPagesPerTick;
    for (uint32_t i = 0U; i < budget; ++i) {
        const int32_t slotIdx = kernelBss().edacTracker.nextScrubSlot(st.edacScrubCursor);
        if (slotIdx < 0) {
            break;
        }
        uint64_t uePml4                   = 0ULL;
        victorios::mm::EdacUePolicy uePol = victorios::mm::EdacUePolicy::Log;
        scrubSingleSlotNonBlocking(static_cast<size_t>(slotIdx), uePml4, uePol);
        if ((uePml4 != 0ULL) && (ueCount < kMaxUeBatch)) {
            uePml4s[ueCount]    = uePml4;
            uePolicies[ueCount] = uePol;
            ++ueCount;
        }
    }
    st.edacLock.unlock();
    for (size_t i = 0U; i < ueCount; ++i) {
        const bool cutover = redundancyNotifyEdacUeNonBlocking(uePml4s[i]);
        if (victorios::sys::shouldPanicOnEdacUe(uePolicies[i], cutover)) {
            failBoot("[VICTORIOS] PANIC: uncorrectable software EDAC scrub error\n");
        }
    }
}

/// @brief Migrate frames flagged by `EDAC` error thresholds and permanently quarantine degraded frames.
/// @satisfies VICTORIOS-EDAC-003-05
void edacDrainPendingMigrations() noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr)) {
        return;
    }
    for (size_t i = 0U; i < kEdacMaxTrackedPages; ++i) {
        migratePrimarySlotFrame(i);
        migrateReplicaSlotFrame(i);
    }
}

/// @brief Unregister a single unmapped virtual page from the `EDAC` tracker.
/// @satisfies VICTORIOS-EDAC-003-05
void edacUnregisterPage(uint64_t pml4Phys, uint64_t pageVirt) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr)) {
        return;
    }
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    [[maybe_unused]] const bool removed = kernelBss().edacTracker.unregisterPage(pml4Phys, pageVirt, *st.activePageBackend); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - best-effort unregistration
}

/// @brief Unregister every tracked page belonging to an exiting `PML4` address space.
/// @satisfies VICTORIOS-EDAC-003-05
void edacUnregisterAddressSpace(uint64_t pml4Phys) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr) || (pml4Phys == 0ULL)) {
        return;
    }
    victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
    [[maybe_unused]] const size_t count = kernelBss().edacTracker.unregisterAddressSpace(pml4Phys, *st.activePageBackend); // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - best-effort teardown
}

/// @brief Copy live `EdacTelemetry` counters into the Ring-3 buffer requested by `SyscallNumber::EdacInfo`.
/// @satisfies VICTORIOS-EDAC-003-05
int64_t handleEdacInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (frame->arg0 == 0ULL) {
        return 0LL;
    }
    if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, sizeof(victorios::abi::EdacTelemetry))) {
        return victorios::abi::kErrFault;
    }
    uint64_t quarantined = 0ULL;
    {
        victorios::smp::ScopedLockGuard pmmGuard(st.pmmLock);
        quarantined = st.activePageBackend->allocator->quarantinedFrames();
    }
    victorios::abi::EdacTelemetry info {};
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        info = kernelBss().edacTracker.telemetry(
            quarantined, victorios::mm::EdacConfigParser::encodeActiveFlags(st.edacConfig));
    }
    return copyToUser(frame->arg0, &info, sizeof(info)) ? 0LL : victorios::abi::kErrFault;
}

} // namespace victorios::kernel
