#include "KernelDeclarations.hpp"

/// @brief Gated live fault-injection runner for `EDAC` migration, quarantine, and redundancy cutover.
namespace victorios::kernel {

namespace {

/// @brief Virtual address used for the live `SecDed64` single-bit fault scenario.
inline constexpr uint64_t kFaultCeVirt = 0x400000ULL;

/// @brief Virtual address used for the live `ReplicaCrc` burst fault scenario.
inline constexpr uint64_t kFaultBurstVirt = 0x401000ULL;

/// @brief Virtual address used for the live `SecDed64` double-bit `UE` cutover scenario.
inline constexpr uint64_t kFaultUeVirt = 0x402000ULL;

/// @brief Known pattern word stored at index 0 for data integrity verification.
inline constexpr uint64_t kPatternWord0 = 0x1122334455667788ULL;

/// @brief Known pattern word stored at index 17 for single-bit flip verification.
inline constexpr uint64_t kPatternWord17 = 0xFEDCBA9876543210ULL;

/// @brief Known burst pattern word stored across indices 0 through 7.
inline constexpr uint64_t kBurstPattern = 0x0123456789ABCDEFULL;

/// @brief Logical service ID for the supervised `drv` `(1, 1, 1)` group.
inline constexpr uint32_t kDrvServiceId = 1U;

/// @brief Verify `EccProtected<uint64_t>` single-bit healing and double-bit detection.
/// @return True when inline `SECDED` checks pass.
/// @satisfies VICTORIOS-EDAC-003-06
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
/// @satisfies VICTORIOS-EDAC-003-06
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
    const bool ok = (tracker.verifyAndHealSlot(static_cast<size_t>(slot), pageBackend, true)
                        == victorios::mm::EdacStatus::Corrected)
        && (words[17] == 0xFEDCBA9876543210ULL) && tracker.slotAt(static_cast<size_t>(slot))->migrationPending;
    return tracker.unregisterPage(0x1000ULL, 0x2000ULL, pageBackend) && ok;
}

/// @brief Verify `ReplicaCrc` burst-error recovery from the distant replica frame.
/// @param tracker Local scratch page tracker.
/// @param pPhys Backing physical frame address.
/// @param words Writable higher-half direct map word pointer to `pPhys`.
/// @param pageBackend Active physical page backend.
/// @return True when burst corruption heals cleanly.
/// @satisfies VICTORIOS-EDAC-003-06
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
    const bool ok = (st2 == victorios::mm::EdacStatus::Corrected) && (words[0] == 0x0123456789ABCDEFULL);
    return tracker.unregisterPage(0x1000ULL, 0x3000ULL, pageBackend) && ok;
}

/// @brief Verify `Crc32c` fast userspace tier detects single-bit corruption.
/// @param tracker Local scratch page tracker.
/// @param pPhys Backing physical frame address.
/// @param words Writable higher-half direct map word pointer to `pPhys`.
/// @param pageBackend Active physical page backend.
/// @return True when corruption returns `Uncorrectable`.
/// @satisfies VICTORIOS-EDAC-003-06
bool testCrcPageSelfTest(victorios::mm::EdacPageTracker<4U, X86CacheFlushPolicy>& tracker, uint64_t pPhys,
    uint64_t* words, KernelPageBackend& pageBackend) noexcept
{
    const victorios::mm::EdacDomainPolicy pol = { victorios::mm::EdacCodec::Crc32c, victorios::mm::EdacEnforce::ScrubRo,
        victorios::mm::EdacUePolicy::SigBus, 1U, true };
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
/// @satisfies VICTORIOS-EDAC-003-06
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
    localTracker   = victorios::mm::EdacPageTracker<4U, X86CacheFlushPolicy> {};
    const bool ok1 = testSecDedPageSelfTest(localTracker, pPhys, words, pageBackend);
    const bool ok2 = ok1 && testReplicaPageSelfTest(localTracker, pPhys, words, pageBackend);
    const bool ok3 = ok2 && testCrcPageSelfTest(localTracker, pPhys, words, pageBackend);
    return pageBackend.freeFrame(pPhys) && ok3;
}

/// @brief Verify `EdacStepWindow` and `strict_trap` sealed Page Table Entry (PTE) flag helpers.
/// @return True when step-window deduplication, bounds, and flag transitions hold.
/// @satisfies VICTORIOS-EDAC-003-06
bool testStrictTrapWindowSelfTest() noexcept
{
    victorios::mm::EdacStepWindow win {};
    if (!win.beginOrExtend(0U, 0x400000ULL) || !win.beginOrExtend(0U, 0x400000ULL) || (win.count() != 1U)) {
        return false;
    }
    for (uint32_t i = 1U; i < static_cast<uint32_t>(victorios::mm::EdacStepWindow::kMaxStepPages); ++i) {
        if (!win.beginOrExtend(i, 0x400000ULL + (static_cast<uint64_t>(i) * 0x1000ULL))) {
            return false;
        }
    }
    if (win.beginOrExtend(static_cast<uint32_t>(victorios::mm::EdacStepWindow::kMaxStepPages), 0x410000ULL)) {
        return false;
    }
    const uint64_t orig = victorios::mm::kFlagPresent | victorios::mm::kFlagUser | victorios::mm::kFlagWritable
        | victorios::mm::kFlagNoExecute;
    const uint64_t sealed = victorios::mm::computeSealedPteFlags(orig, victorios::mm::EdacEnforce::StrictTrap);
    const uint64_t open   = victorios::mm::computeUnsealedPteFlags(orig);
    win.reset();
    return ((sealed & victorios::mm::kFlagPresent) == 0ULL) && ((sealed & victorios::mm::kFlagEdacSealed) != 0ULL)
        && ((open & victorios::mm::kFlagPresent) != 0ULL) && ((open & victorios::mm::kFlagEdacSealed) == 0ULL)
        && !win.isStepping();
}

/// @brief Allocate, populate, map, and register one writable user page in live `edacTracker`.
/// @param pml4Phys Target user `PML4` physical address.
/// @param virtAddr 4 kB-aligned virtual address inside `pml4Phys`.
/// @param policy `EDAC` domain policy applied to the page.
/// @param pageBackend Active physical page backend.
/// @return Backing physical frame address on success, or zero on failure.
/// @satisfies VICTORIOS-REDUND-003-04
uint64_t mapAndRegisterFaultPage(uint64_t pml4Phys, uint64_t virtAddr, const victorios::mm::EdacDomainPolicy& policy,
    KernelPageBackend& pageBackend) noexcept
{
    const uint64_t phys = pageBackend.allocateZeroedFrame();
    if (phys == 0ULL) {
        return 0ULL;
    }
    uint64_t* const words = static_cast<uint64_t*>(pageBackend.physToVirt(phys));
    words[0]              = kPatternWord0;
    words[17]             = kPatternWord17;
    const uint64_t flags  = victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);
    if (!mapper.mapPage4K(pml4Phys, virtAddr, phys, flags)) {
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback frame release
        [[maybe_unused]] const bool freed = pageBackend.freeFrame(phys);
        return 0ULL;
    }
    const victorios::mm::EdacPageRegSpec spec { pml4Phys, virtAddr, phys, flags, policy,
        victorios::mm::EdacDomain::Servers, false };
    int32_t slotIdx = -1;
    {
        victorios::smp::ScopedLockGuard edacGuard(kernelState().edacLock);
        slotIdx = kernelBss().edacTracker.registerPage(spec, pageBackend);
    }
    return (slotIdx >= 0) ? phys : 0ULL;
}

/// @brief Verify live `edacTracker` migration moved `virtAddr` off `oldPhys` and quarantined `oldPhys`.
/// @param pml4Phys Owning user `PML4` physical address.
/// @param virtAddr 4 kB-aligned virtual address.
/// @param oldPhys Original corrupted physical frame address.
/// @param pageBackend Active physical page backend.
/// @return True when remapped to a new frame, preserved, and permanently quarantined.
/// @satisfies VICTORIOS-REDUND-003-04
bool verifyMigratedAndQuarantined(
    uint64_t pml4Phys, uint64_t virtAddr, uint64_t oldPhys, KernelPageBackend& pageBackend) noexcept
{
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);
    uint64_t newPhys  = 0ULL;
    uint64_t newFlags = 0ULL;
    if (!mapper.peekLeaf4K(pml4Phys, virtAddr, newPhys, newFlags) || (newPhys == 0ULL) || (newPhys == oldPhys)) {
        return false;
    }
    const uint64_t* const newWords = static_cast<const uint64_t*>(pageBackend.physToVirt(newPhys));
    if (newWords[17] != kPatternWord17) {
        return false;
    }
    victorios::smp::ScopedLockGuard pmmGuard(kernelState().pmmLock);
    return pageBackend.allocator->isFrameQuarantined(oldPhys);
}

/// @brief Verify live single-bit `CE` heals, migrates across `SMP`, and quarantines the old frame.
/// @param testPml4 Isolated user `PML4` address space.
/// @param pageBackend Active physical page backend.
/// @return True when every assertion holds.
/// @satisfies VICTORIOS-REDUND-003-04
bool runLiveCeMigrateQuarantine(uint64_t testPml4, KernelPageBackend& pageBackend) noexcept
{
    const victorios::mm::EdacDomainPolicy pol { victorios::mm::EdacCodec::SecDed64,
        victorios::mm::EdacEnforce::ColdSeal, victorios::mm::EdacUePolicy::SigBus, 1U, true };
    const uint64_t oldPhys = mapAndRegisterFaultPage(testPml4, kFaultCeVirt, pol, pageBackend);
    if (oldPhys == 0ULL) {
        return false;
    }
    uint64_t* const words = static_cast<uint64_t*>(pageBackend.physToVirt(oldPhys));
    words[17] ^= (1ULL << 13U);
    bool healed = false;
    {
        victorios::smp::ScopedLockGuard edacGuard(kernelState().edacLock);
        const int32_t slotIdx = kernelBss().edacTracker.findSlot(testPml4, kFaultCeVirt);
        if (slotIdx >= 0) {
            const victorios::mm::EdacStatus st
                = kernelBss().edacTracker.verifyAndHealSlot(static_cast<size_t>(slotIdx), pageBackend, true);
            const victorios::mm::EdacPageSlot* const slot
                = kernelBss().edacTracker.slotAt(static_cast<size_t>(slotIdx));
            healed = (st == victorios::mm::EdacStatus::Corrected) && (words[17] == kPatternWord17) && (slot != nullptr)
                && slot->migrationPending;
        }
    }
    edacDrainPendingMigrations();
    const bool ok = healed && verifyMigratedAndQuarantined(testPml4, kFaultCeVirt, oldPhys, pageBackend);
    edacUnregisterPage(testPml4, kFaultCeVirt);
    if (ok) {
        g_console.writeString("[VICTORIOS] Fault-inject CE->migrate->quarantine: OK\n");
    }
    return ok;
}

/// @brief Verify live `ReplicaCrc` heals a 512-bit burst, migrates, and quarantines the old frame.
/// @param testPml4 Isolated user `PML4` address space.
/// @param pageBackend Active physical page backend.
/// @return True when burst healing, migration, and quarantine hold.
/// @satisfies VICTORIOS-REDUND-003-04
bool runLiveReplicaBurstHeal(uint64_t testPml4, KernelPageBackend& pageBackend) noexcept
{
    const victorios::mm::EdacDomainPolicy pol { victorios::mm::EdacCodec::ReplicaCrc,
        victorios::mm::EdacEnforce::ColdSeal, victorios::mm::EdacUePolicy::SigBus, 1U, true };
    const uint64_t oldPhys = pageBackend.allocateZeroedFrame();
    if (oldPhys == 0ULL) {
        return false;
    }
    uint64_t* const words = static_cast<uint64_t*>(pageBackend.physToVirt(oldPhys));
    for (size_t i = 0U; i < 8U; ++i) {
        words[i] = kBurstPattern;
    }
    words[17]            = kPatternWord17;
    const uint64_t flags = victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);
    if (!mapper.mapPage4K(testPml4, kFaultBurstVirt, oldPhys, flags)) {
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback frame release
        [[maybe_unused]] const bool freed = pageBackend.freeFrame(oldPhys);
        return false;
    }
    const victorios::mm::EdacPageRegSpec spec { testPml4, kFaultBurstVirt, oldPhys, flags, pol,
        victorios::mm::EdacDomain::Servers, false };
    int32_t slotIdx = -1;
    {
        victorios::smp::ScopedLockGuard edacGuard(kernelState().edacLock);
        slotIdx = kernelBss().edacTracker.registerPage(spec, pageBackend);
    }
    if (slotIdx < 0) {
        return false;
    }
    for (size_t i = 0U; i < 8U; ++i) {
        words[i] ^= 0xFFFF0000FFFF0000ULL;
    }
    bool healed = false;
    {
        victorios::smp::ScopedLockGuard edacGuard(kernelState().edacLock);
        const victorios::mm::EdacStatus st
            = kernelBss().edacTracker.verifyAndHealSlot(static_cast<size_t>(slotIdx), pageBackend, true);
        healed = (st == victorios::mm::EdacStatus::Corrected) && (words[0] == kBurstPattern);
    }
    edacDrainPendingMigrations();
    const bool ok = healed && verifyMigratedAndQuarantined(testPml4, kFaultBurstVirt, oldPhys, pageBackend);
    edacUnregisterPage(testPml4, kFaultBurstVirt);
    if (ok) {
        g_console.writeString("[VICTORIOS] Fault-inject ReplicaCrc burst heal: OK\n");
    }
    return ok;
}

/// @brief Attach primary and standby test replicas to live group `1U` and confirm single open gate.
/// @param testPml4 Primary replica `PML4` physical address.
/// @param standbyPml4 Standby replica `PML4` physical address.
/// @return True when both replicas attach with exactly one open output gate.
/// @satisfies VICTORIOS-REDUND-003-04
bool attachDrvFaultReplicas(uint64_t testPml4, uint64_t standbyPml4) noexcept
{
    victorios::smp::ScopedLockGuard guard(kernelState().redundancyLock);
    victorios::sys::RedundancyGroupTable<victorios::sys::kMaxRedundancyGroups>& table = kernelBss().redundancyTable;
    const bool ok = table.attachReplica(kDrvServiceId, 0U, 9001ULL, testPml4, 1ULL)
        && table.attachReplica(kDrvServiceId, 1U, 9002ULL, standbyPml4, 1ULL);
    return ok && (table.countOpenOutputGates(kDrvServiceId) == 1U);
}

/// @brief Verify live `drv` group revoked failing primary before promoting standby with one open gate.
/// @return True when cutover invariants hold.
/// @satisfies VICTORIOS-REDUND-003-04
bool verifyDrvCutoverInvariants() noexcept
{
    victorios::smp::ScopedLockGuard guard(kernelState().redundancyLock);
    const victorios::sys::RedundancyGroup* const grp = kernelBss().redundancyTable.findGroup(kDrvServiceId);
    return (grp != nullptr) && (grp->replicas[0].role == victorios::sys::ReplicaRole::Quarantined)
        && !grp->replicas[0].outputGateOpen && (grp->replicas[1].role == victorios::sys::ReplicaRole::ActivePrimary)
        && grp->replicas[1].outputGateOpen && (kernelBss().redundancyTable.countOpenOutputGates(kDrvServiceId) == 1U);
}

/// @brief Verify live double-bit `UE` triggers `redundancyNotifyEdacUe()` cutover without split-brain.
/// @param testPml4 Primary replica `PML4` physical address.
/// @param standbyPml4 Standby replica `PML4` physical address.
/// @param pageBackend Active physical page backend.
/// @return True when `UE` is detected and cutover promotes standby cleanly.
/// @satisfies VICTORIOS-REDUND-003-04
bool runLiveUeRedundancyCutover(uint64_t testPml4, uint64_t standbyPml4, KernelPageBackend& pageBackend) noexcept
{
    if (!attachDrvFaultReplicas(testPml4, standbyPml4)) {
        return false;
    }
    const victorios::mm::EdacDomainPolicy pol { victorios::mm::EdacCodec::SecDed64,
        victorios::mm::EdacEnforce::ColdSeal, victorios::mm::EdacUePolicy::Log, 1U, true };
    const uint64_t uePhys = mapAndRegisterFaultPage(testPml4, kFaultUeVirt, pol, pageBackend);
    if (uePhys == 0ULL) {
        return false;
    }
    uint64_t* const words = static_cast<uint64_t*>(pageBackend.physToVirt(uePhys));
    words[3] ^= (1ULL << 5U) | (1ULL << 37U);
    bool detectedUe = false;
    {
        victorios::smp::ScopedLockGuard edacGuard(kernelState().edacLock);
        const int32_t slotIdx = kernelBss().edacTracker.findSlot(testPml4, kFaultUeVirt);
        if (slotIdx >= 0) {
            detectedUe = kernelBss().edacTracker.verifyAndHealSlot(static_cast<size_t>(slotIdx), pageBackend, true)
                == victorios::mm::EdacStatus::Uncorrectable;
        }
    }
    if (detectedUe) {
        detectedUe = redundancyNotifyEdacUe(testPml4);
    }
    const bool ok = detectedUe && verifyDrvCutoverInvariants();
    edacUnregisterPage(testPml4, kFaultUeVirt);
    if (ok) {
        g_console.writeString("[VICTORIOS] Fault-inject UE->redundancy cutover: OK\n");
    }
    return ok;
}

} // namespace

/// @brief Run the bounded boot-time software `EDAC` fault-injection self-test.
/// @satisfies VICTORIOS-EDAC-003-06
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

/// @brief Execute the gated live fault-injection suite verifying `EDAC` migration, quarantine, and cutover.
/// @satisfies VICTORIOS-REDUND-003-04
void runLiveReliabilityFaultInjection(
    KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || !st.redundancyInitialized || !st.edacConfig.faultInjectSelfTest) {
        return;
    }
    const uint64_t testPml4    = userSpace.create(st.kernelPml4Phys);
    const uint64_t standbyPml4 = userSpace.create(st.kernelPml4Phys);
    if ((testPml4 == 0ULL) || (standbyPml4 == 0ULL)) {
        if (testPml4 != 0ULL) {
            // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback space teardown
            [[maybe_unused]] const bool d1 = userSpace.destroyUserSpace(testPml4);
        }
        if (standbyPml4 != 0ULL) {
            // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback space teardown
            [[maybe_unused]] const bool d2 = userSpace.destroyUserSpace(standbyPml4);
        }
        failBoot("[VICTORIOS] Live fault-injection suite: FAIL (alloc)\n");
    }
    const bool ok = runLiveCeMigrateQuarantine(testPml4, pageBackend) && runLiveReplicaBurstHeal(testPml4, pageBackend)
        && runLiveUeRedundancyCutover(testPml4, standbyPml4, pageBackend);
    // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - test space teardown
    [[maybe_unused]] const bool d1 = userSpace.destroyUserSpace(testPml4);
    // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - test space teardown
    [[maybe_unused]] const bool d2 = userSpace.destroyUserSpace(standbyPml4);
    if (!ok) {
        failBoot("[VICTORIOS] Live fault-injection suite: FAIL\n");
    }
    g_console.writeString("[VICTORIOS] Live fault-injection suite: PASS\n");
}

} // namespace victorios::kernel
