#include "KernelDeclarations.hpp"

/// @brief Ring-0 software `EDAC` scrubbing, frame migration, and live `SIGBUS` fault injection.
namespace victorios::kernel {

/// @brief Local alias for compact memory-management references.
namespace mm = victorios::mm;
/// @brief Local alias for compact SMP locking references.
namespace smp = victorios::smp;

namespace {

/// @brief `POSIX` `si_code` for hardware/memory-error action-required `SIGBUS` (`BUS_MCEERR_AR`).
inline constexpr int32_t kSigBusMceErrAr = 4;

/// @brief Verify `slot` matches the pre-lock migration snapshot and write-protect its leaf PTE.
/// @param slotIdx Tracker slot index.
/// @param outPml4 Expected owning `PML4` address.
/// @param outVirt Expected virtual page address.
/// @param outOldPhys Expected backing physical frame address.
/// @param outOrigFlags Receives original leaf PTE flags before write protection.
/// @return True when write-protected and marked `resealing`.
/// @satisfies VICTORIOS-REDUND-005-07
static bool writeProtectMigrationSlotLocked(
    size_t slotIdx, uint64_t outPml4, uint64_t outVirt, uint64_t outOldPhys, uint64_t& outOrigFlags) noexcept
{
    KernelState& st = kernelState();
    smp::ScopedLockGuard vmGuard(vmLockForPml4(outPml4));
    smp::ScopedLockGuard edacGuard(st.edacLock);
    mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotMutAt(slotIdx);
    const bool match             = (slot != nullptr) && slot->active && slot->migrationPending && !slot->resealing
        && (slot->pml4Phys == outPml4) && (slot->virtAddr == outVirt) && (slot->physAddr == outOldPhys);
    if (!match) {
        return false;
    }
    mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t curPhys = 0ULL;
    if (!mapper.peekLeaf4K(outPml4, outVirt, curPhys, outOrigFlags) || (curPhys != outOldPhys)) {
        return false;
    }
    if (((outOrigFlags & mm::kFlagWritable) != 0ULL)
        && !mapper.updateLeaf4KFlags(outPml4, outVirt, outOldPhys, outOrigFlags & ~mm::kFlagWritable)) {
        return false;
    }
    slot->resealing = true;
    return true;
}

/// @brief Snapshot a pending primary migration slot and write-protect its leaf PTE.
/// @param slotIdx Tracker slot index.
/// @param outPml4 Output owning `PML4` address.
/// @param outVirt Output virtual address.
/// @param outOldPhys Output original physical frame address.
/// @param outOrigFlags Output original leaf PTE flags before write protection.
/// @return True when write-protected and reserved for migration.
/// @satisfies VICTORIOS-EDAC-003-04
static bool beginPrimaryMigrationLocked(
    size_t slotIdx, uint64_t& outPml4, uint64_t& outVirt, uint64_t& outOldPhys, uint64_t& outOrigFlags) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    {
        smp::ScopedLockGuard edacGuard(st.edacLock);
        const mm::EdacPageSlot* const slot = bss.edacTracker.slotAt(slotIdx);
        if ((slot == nullptr) || !slot->migrationPending || slot->resealing) {
            return false;
        }
        outPml4    = slot->pml4Phys;
        outVirt    = slot->virtAddr;
        outOldPhys = slot->physAddr;
    }
    return writeProtectMigrationSlotLocked(slotIdx, outPml4, outVirt, outOldPhys, outOrigFlags);
}

/// @brief Roll back a frozen primary migration slot after copy or swap failure.
/// @param slotIdx Tracker slot index.
/// @param pml4 Owning `PML4` physical address.
/// @param virtAddr 4 kB-aligned virtual page address.
/// @param oldPhys Original physical frame address.
/// @param origFlags Original leaf PTE flags to restore.
/// @satisfies VICTORIOS-EDAC-003-04
static void abortPrimaryMigrationLocked(
    size_t slotIdx, uint64_t pml4, uint64_t virtAddr, uint64_t oldPhys, uint64_t origFlags) noexcept
{
    KernelState& st = kernelState();
    smp::ScopedLockGuard vmGuard(vmLockForPml4(pml4));
    smp::ScopedLockGuard edacGuard(st.edacLock);
    mm::EdacPageSlot* const slot = kernelBss().edacTracker.slotMutAt(slotIdx);
    if ((slot == nullptr) || !slot->active || !slot->resealing || (slot->pml4Phys != pml4)
        || (slot->virtAddr != virtAddr) || (slot->physAddr != oldPhys)) {
        return;
    }
    mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t curPhys  = 0ULL;
    uint64_t curFlags = 0ULL;
    if (mapper.peekLeaf4K(pml4, virtAddr, curPhys, curFlags) && (curPhys == oldPhys)) {
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - restore flags on migration abort
        [[maybe_unused]] const bool ok = mapper.updateLeaf4KFlags(pml4, virtAddr, oldPhys, origFlags);
    }
    slot->resealing = false;
}

/// @brief Snapshot and replacement descriptors for `commitPrimaryMigrationLocked`.
/// @satisfies VICTORIOS-EDAC-003-04
struct PrimaryMigrationCommitSpec {
    /// @brief Owning `PML4` physical address.
    uint64_t pml4 { 0ULL };
    /// @brief 4 kB-aligned virtual page address.
    uint64_t virtAddr { 0ULL };
    /// @brief Original backing physical frame address.
    uint64_t oldPhys { 0ULL };
    /// @brief Replacement physical frame address.
    uint64_t newPhys { 0ULL };
    /// @brief Original leaf PTE flags restored onto `newPhys`.
    uint64_t origFlags { 0ULL };
};

/// @brief Copy frozen `oldPhys -> newPhys`, swap leaf, and commit identity-checked migration.
/// @param slotIdx Tracker slot index.
/// @param spec Snapshot and replacement descriptors.
/// @param outWasRo Receives true when the migrated slot was read-only.
/// @return True when swapped and committed cleanly.
/// @satisfies VICTORIOS-EDAC-003-04
static bool commitPrimaryMigrationLocked(
    size_t slotIdx, const PrimaryMigrationCommitSpec& spec, bool& outWasRo) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    outWasRo              = false;
    smp::ScopedLockGuard vmGuard(vmLockForPml4(spec.pml4));
    smp::ScopedLockGuard edacGuard(st.edacLock);
    mm::EdacPageSlot* const slot = bss.edacTracker.slotMutAt(slotIdx);
    if ((slot == nullptr) || !slot->active || !slot->resealing || (slot->pml4Phys != spec.pml4)
        || (slot->virtAddr != spec.virtAddr) || (slot->physAddr != spec.oldPhys)) {
        return false;
    }
    mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t curPhys  = 0ULL;
    uint64_t curFlags = 0ULL;
    if (!mapper.peekLeaf4K(spec.pml4, spec.virtAddr, curPhys, curFlags) || (curPhys != spec.oldPhys)) {
        slot->resealing = false;
        return false;
    }
    __builtin_memcpy(st.activePageBackend->physToVirt(spec.newPhys), st.activePageBackend->physToVirt(spec.oldPhys),
        mm::kPageSize4K);
    if (!mapper.updateLeaf4KFlags(spec.pml4, spec.virtAddr, spec.newPhys, spec.origFlags)) {
        slot->resealing = false;
        return false;
    }
    slot->resealing = false;
    outWasRo        = slot->readOnly;
    if (!bss.edacTracker.completeMigrationChecked(slotIdx, spec.pml4, spec.virtAddr, spec.oldPhys, spec.newPhys)) {
        return false;
    }
    edacRecordBadFrameLocked(spec.oldPhys);
    return true;
}

/// @brief Migrate one slot's primary physical frame to a healthy frame and quarantine the old one.
/// @param slotIdx Tracker slot index with `migrationPending == true`.
/// @satisfies VICTORIOS-EDAC-003-04
void migratePrimarySlotFrame(size_t slotIdx) noexcept
{
    KernelState& st    = kernelState();
    uint64_t pml4      = 0ULL;
    uint64_t virtAddr  = 0ULL;
    uint64_t oldPhys   = 0ULL;
    uint64_t origFlags = 0ULL;
    if (!beginPrimaryMigrationLocked(slotIdx, pml4, virtAddr, oldPhys, origFlags)) {
        return;
    }
    if ((origFlags & mm::kFlagWritable) != 0ULL) {
        broadcastTlbShootdownRange(pml4, virtAddr, 1ULL);
    }
    const uint64_t newPhys = st.activePageBackend->allocateRawFrame();
    if (newPhys == 0ULL) {
        abortPrimaryMigrationLocked(slotIdx, pml4, virtAddr, oldPhys, origFlags);
        return;
    }
    bool wasReadOnly = false;
    const PrimaryMigrationCommitSpec commitSpec { pml4, virtAddr, oldPhys, newPhys, origFlags };
    if (!commitPrimaryMigrationLocked(slotIdx, commitSpec, wasReadOnly)) {
        abortPrimaryMigrationLocked(slotIdx, pml4, virtAddr, oldPhys, origFlags);
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback frame release
        [[maybe_unused]] const bool freed = st.activePageBackend->freeFrame(newPhys);
        return;
    }
    broadcastTlbShootdownRange(pml4, virtAddr, 1ULL);
    {
        smp::ScopedLockGuard pmmGuard(st.pmmLock);
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent quarantine
        [[maybe_unused]] const bool qOk = st.activePageBackend->allocator->quarantineFrame(oldPhys);
    }
    if (wasReadOnly) {
        writeKernelConsole("[VICTORIOS] Live EDAC CE->migrate->quarantine: OK\n");
    }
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
        if ((slot == nullptr) || !slot->replicaMigrationPending)
            return;
        oldReplica = slot->replicaPhys;
    }
    const uint64_t newReplica = st.activePageBackend->allocateZeroedFrame();
    if (newReplica == 0ULL)
        return;
    bool migrated = false;
    {
        victorios::smp::ScopedLockGuard edacGuard(st.edacLock);
        migrated = bss.edacTracker.completeReplicaMigration(slotIdx, newReplica, *st.activePageBackend);
    }
    if (!migrated) {
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - rollback frame release
        [[maybe_unused]] const bool freed = st.activePageBackend->freeFrame(newReplica);
        return;
    }
    if (oldReplica != 0ULL) {
        {
            smp::ScopedLockGuard edacGuard(st.edacLock);
            edacRecordBadFrameLocked(oldReplica);
        }
        smp::ScopedLockGuard pmmGuard(st.pmmLock);
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent quarantine
        [[maybe_unused]] const bool qOk = st.activePageBackend->allocator->quarantineFrame(oldReplica);
    }
}

/// @brief Enqueue `SIGBUS` and wake a blocked target thread while holding `signalLock` and `schedLock`.
/// @param t Eligible non-protected user thread owning the faulting address space.
/// @param ueVirt 4 kB-aligned faulting virtual address.
/// @return True when a fresh `SIGBUS` entry was queued.
/// @satisfies VICTORIOS-REDUND-005-07
bool tryEnqueueScrubSigBusUnlocked(victorios::sched::ThreadControlBlock* t, uint64_t ueVirt) noexcept
{
    KernelState& st       = kernelState();
    const uint64_t busBit = victorios::sys::signalBit(victorios::abi::kAbiSigBus);
    if ((st.signalTables[t->signalTableIdx].processPendingMask() & busBit) != 0ULL)
        return false;
    const victorios::sys::PendingSigInfo info { victorios::abi::kAbiSigBus, kSigBusMceErrAr, 0, 0U, ueVirt, 0ULL };
    const bool queued = st.signalTables[t->signalTableIdx].enqueueSignal(info);
    if (queued && (t->state == victorios::sched::ThreadState::Blocked)) {
        t->sleepDeadlineTick = 0ULL;
        t->futexKey          = 0ULL;
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - thread may already be runnable
        [[maybe_unused]] const bool woke = st.scheduler.wakeThread(t->tid);
    }
    return queued;
}

/// @brief Enqueue `SIGBUS` for a non-protected user process hit by a background scrub `UE`.
/// @param uePml4 Faulting user address-space `PML4` physical address.
/// @param ueVirt 4 kB-aligned faulting virtual address.
/// @satisfies VICTORIOS-REDUND-005-07
void deliverUserEdacSigBusFromScrub(uint64_t uePml4, uint64_t ueVirt) noexcept
{
    KernelState& st = kernelState();
    bool queued     = false;
    if (!st.signalLock.tryLock())
        return;
    if (st.schedLock.tryLock()) {
        const size_t n = st.scheduler.threadCount();
        for (size_t i = 0U; i < n; ++i) {
            victorios::sched::ThreadControlBlock* const t = st.scheduler.threadAt(i);
            const bool match = (t != nullptr) && t->isUser && !t->isProtectedServer && (t->pml4Physical == uePml4)
                && (t->state != victorios::sched::ThreadState::Exited) && (t->signalTableIdx < kMaxSignalTables);
            if (match) {
                queued = tryEnqueueScrubSigBusUnlocked(t, ueVirt);
                break;
            }
        }
        st.schedLock.unlock();
    }
    st.signalLock.unlock();
    if (queued) {
        kickAllAps();
        writeKernelConsole("[VICTORIOS] EDAC scrub UE->SIGBUS: OK\n");
    }
}

/// @brief Scrub one tracker slot using non-blocking locks inside the timer interrupt.
/// @param slotIdx Active slot index to verify or re-seal.
/// @param outUePml4 Output `PML4` address when an uncorrectable fault is detected.
/// @param outUeVirt Output virtual address when an uncorrectable fault is detected.
/// @param outUePolicy Output `UE` policy when an uncorrectable fault is detected.
/// @satisfies VICTORIOS-EDAC-003-04
void scrubSingleSlotNonBlocking(
    size_t slotIdx, uint64_t& outUePml4, uint64_t& outUeVirt, mm::EdacUePolicy& outUePolicy) noexcept
{
    KernelState& st            = kernelState();
    KernelBssStorage& bss      = kernelBss();
    mm::EdacPageSlot* const sl = bss.edacTracker.slotMutAt(slotIdx);
    if ((sl == nullptr) || (sl->pml4Phys == 0ULL))
        return;
    if (sl->sealed || sl->readOnly) {
        if (bss.edacTracker.verifyAndHealSlot(slotIdx, *st.activePageBackend, st.edacConfig.scrubClflush)
            == mm::EdacStatus::Uncorrectable) {
            outUePml4   = sl->pml4Phys;
            outUeVirt   = sl->virtAddr;
            outUePolicy = sl->onUe;
        }
        return;
    }
    if (((sl->enforce == mm::EdacEnforce::ColdSeal) || (sl->enforce == mm::EdacEnforce::StrictTrap))
        && !sl->resealing) {
        // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - idempotent pending mark
        [[maybe_unused]] const bool queued = bss.edacTracker.markColdResealPending(slotIdx);
    }
}

/// @brief Notify redundancy cutover or deliver `SIGBUS` for each scrub `UE` entry.
/// @param uePml4s Array of faulting user `PML4` physical addresses.
/// @param ueVirts Array of faulting 4 kB-aligned virtual addresses.
/// @param uePolicies Matching `EDAC` uncorrectable-error action policies.
/// @param ueCount Number of valid entries in the arrays.
/// @satisfies VICTORIOS-EDAC-003-04
void notifyScrubUeBatch(
    const uint64_t* uePml4s, const uint64_t* ueVirts, const mm::EdacUePolicy* uePolicies, size_t ueCount) noexcept
{
    for (size_t i = 0U; i < ueCount; ++i) {
        const bool cutover = redundancyNotifyEdacUeNonBlocking(uePml4s[i]);
        if (cutover)
            writeKernelConsole("[VICTORIOS] EDAC scrub UE->redundancy cutover: OK\n");
        if (victorios::sys::shouldPanicOnEdacUe(uePolicies[i], cutover))
            failBoot("[VICTORIOS] PANIC: uncorrectable software EDAC scrub error\n");
        if (!cutover && (uePolicies[i] == mm::EdacUePolicy::SigBus))
            deliverUserEdacSigBusFromScrub(uePml4s[i], ueVirts[i]);
    }
}

/// @brief Check whether a slot belongs to a non-shell child user process using `CRC32C` `SigBus`.
/// @param slot Candidate tracker slot pointer.
/// @param shellPml4 Initial `M6` client (`sh`) `PML4` address excluded from fault injection.
/// @return True when eligible for live `user_sigbus` fault injection.
/// @satisfies VICTORIOS-REDUND-005-07
static bool isUserSigBusFaultSlot(const mm::EdacPageSlot* slot, uint64_t shellPml4) noexcept
{
    return (slot != nullptr) && (slot->pml4Phys != 0ULL) && (slot->pml4Phys != shellPml4)
        && (slot->domain == mm::EdacDomain::Userspace) && (slot->codec == mm::EdacCodec::Crc32c)
        && (slot->onUe == mm::EdacUePolicy::SigBus) && slot->readOnly && (slot->physAddr != 0ULL);
}

} // namespace

/// @brief Execute one bounded background `EDAC` scrub pass inside the timer interrupt.
/// @satisfies VICTORIOS-EDAC-003-04
void edacScrubTick() noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr) || (st.edacConfig.scrubPagesPerTick == 0U)
        || !st.edacLock.tryLock()) {
        return;
    }
    uint64_t canaryVal = 0ULL;
    if (st.edacKernelCanary.read(canaryVal) == mm::EdacStatus::Uncorrectable) {
        st.edacLock.unlock();
        failBoot("[VICTORIOS] PANIC: uncorrectable kernel EDAC canary error\n");
    }
    if (!edacScrubKernelRoTickLocked(st.edacConfig.scrubClflush)) {
        st.edacLock.unlock();
        failBoot("[VICTORIOS] PANIC: kernel .text/.rodata EDAC mismatch\n");
    }
    constexpr size_t kMaxUeBatch = 8U;
    uint64_t uePml4s[kMaxUeBatch] {};
    uint64_t ueVirts[kMaxUeBatch] {};
    mm::EdacUePolicy uePolicies[kMaxUeBatch] {};
    size_t ueCount        = 0U;
    const uint32_t budget = st.edacConfig.scrubPagesPerTick;
    for (uint32_t i = 0U; i < budget; ++i) {
        const int32_t slotIdx = kernelBss().edacTracker.nextScrubSlot(st.edacScrubCursor);
        if (slotIdx < 0) {
            break;
        }
        uint64_t uePml4        = 0ULL;
        uint64_t ueVirt        = 0ULL;
        mm::EdacUePolicy uePol = mm::EdacUePolicy::Log;
        scrubSingleSlotNonBlocking(static_cast<size_t>(slotIdx), uePml4, ueVirt, uePol);
        if ((uePml4 != 0ULL) && (ueCount < kMaxUeBatch)) {
            uePml4s[ueCount]    = uePml4;
            ueVirts[ueCount]    = ueVirt;
            uePolicies[ueCount] = uePol;
            ++ueCount;
        }
    }
    st.edacLock.unlock();
    notifyScrubUeBatch(uePml4s, ueVirts, uePolicies, ueCount);
}

/// @brief Inject a live scrub `CRC32C UE` fault into a child user process when armed.
/// @satisfies VICTORIOS-REDUND-005-07
void maybeInjectLiveUserSigBusFault() noexcept
{
    KernelState& st = kernelState();
    if ((st.drvLiveFaultInjectMode != victorios::sys::LiveFaultInjectMode::UserSigBus) || !st.edacInitialized
        || (st.activePageBackend == nullptr)) {
        return;
    }
    const uint64_t shellPml4 = st.m6Threads[5].pml4Physical;
    bool planted             = false;
    {
        smp::ScopedLockGuard edacGuard(st.edacLock);
        const mm::EdacPageSlot* target = nullptr;
        for (size_t i = 0U; i < kEdacMaxTrackedPages; ++i) {
            const mm::EdacPageSlot* const sl = kernelBss().edacTracker.slotAt(i);
            if (!isUserSigBusFaultSlot(sl, shellPml4)) {
                continue;
            }
            if ((sl->origFlags & mm::kFlagNoExecute) != 0ULL) {
                target = sl;
                break;
            }
            if (target == nullptr) {
                target = sl;
            }
        }
        if (target != nullptr) {
            uint64_t* const words = static_cast<uint64_t*>(st.activePageBackend->physToVirt(target->physAddr));
            if (words != nullptr) {
                words[0] ^= 1ULL;
                st.drvLiveFaultInjectMode = victorios::sys::LiveFaultInjectMode::None;
                planted                   = true;
            }
        }
    }
    if (planted) {
        writeKernelConsole("[VICTORIOS] Live user CRC32C EDAC fault planted (scrub): OK\n");
    }
}

/// @brief Migrate frames flagged by `EDAC` error thresholds and permanently quarantine degraded frames.
/// @satisfies VICTORIOS-EDAC-003-04
void edacDrainPendingMigrations() noexcept
{
    KernelState& st = kernelState();
    if (!st.edacInitialized || (st.activePageBackend == nullptr)) {
        return;
    }
    {
        smp::ScopedLockGuard edacGuard(st.edacLock);
        if (!kernelBss().edacTracker.hasPendingMigrations()) {
            return;
        }
    }
    for (size_t i = 0U; i < kEdacMaxTrackedPages; ++i) {
        migratePrimarySlotFrame(i);
        migrateReplicaSlotFrame(i);
    }
}

} // namespace victorios::kernel
