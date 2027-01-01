#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/mm/EdacCodecs.hpp"
#include "victorios/mm/EdacConfig.hpp"
#include "victorios/mm/EdacStepState.hpp"
#include "victorios/mm/PageTable.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Registration parameters describing one user page tracked by `EdacPageTracker`.
/// @satisfies VICTORIOS-EDAC-001-02
struct EdacPageRegSpec {
    /// @brief Owning address-space root `PML4` physical address.
    uint64_t pml4Phys { 0ULL };
    /// @brief 4 kB-aligned canonical virtual page address.
    uint64_t virtAddr { 0ULL };
    /// @brief 4 kB-aligned physical backing frame address.
    uint64_t physAddr { 0ULL };
    /// @brief Original unsealed leaf page-table flags.
    uint64_t origFlags { 0ULL };
    /// @brief Resolved domain policy assigned to this page.
    EdacDomainPolicy policy {};
    /// @brief Owning logical domain classification.
    EdacDomain domain { EdacDomain::Userspace };
    /// @brief True when the page is immutable read-only code or data.
    bool readOnly { false };
};

/// @brief Metadata and check storage for one `EDAC`-protected 4 kB page.
/// @satisfies VICTORIOS-EDAC-001-02
struct EdacPageSlot {
    /// @brief Owning address-space root `PML4` physical address.
    uint64_t pml4Phys { 0ULL };
    /// @brief 4 kB-aligned virtual page address.
    uint64_t virtAddr { 0ULL };
    /// @brief Primary 4 kB-aligned physical frame address.
    uint64_t physAddr { 0ULL };
    /// @brief Replica 4 kB-aligned physical frame address for `ReplicaCrc` mode.
    uint64_t replicaPhys { 0ULL };
    /// @brief Original unsealed leaf page flags.
    uint64_t origFlags { 0ULL };
    /// @brief Active codec tier protecting this slot.
    EdacCodec codec { EdacCodec::Off };
    /// @brief Active enforcement mode applied to this slot.
    EdacEnforce enforce { EdacEnforce::ScrubRo };
    /// @brief Uncorrectable error action policy for this slot.
    EdacUePolicy onUe { EdacUePolicy::Log };
    /// @brief Owning domain classification.
    EdacDomain domain { EdacDomain::Kernel };
    /// @brief Cumulative correctable errors observed on the current primary frame.
    uint32_t ceCount { 0U };
    /// @brief Threshold of correctable errors triggering frame migration and quarantine.
    uint32_t ceThreshold { 0U };
    /// @brief Cached Castagnoli `CRC32C` checksum for `Crc32c` and `ReplicaCrc` modes.
    uint32_t crc32c { 0U };
    /// @brief True when this slot tracks an active mapping.
    bool active { false };
    /// @brief True when the leaf page entry is currently sealed by `EDAC`.
    bool sealed { false };
    /// @brief True when the underlying mapping is immutable read-only.
    bool readOnly { false };
    /// @brief True when the kernel queues the primary frame for migration and quarantine.
    bool migrationPending { false };
    /// @brief True when the kernel queues the replica frame for migration and quarantine.
    bool replicaMigrationPending { false };
    /// @brief Consecutive clean scrub passes observed while this `ColdSeal` slot is unsealed.
    uint8_t coldIdleStrikes { 0U };
    /// @brief True when timer scrub queued this unsealed `ColdSeal` slot for non-IRQ re-seal processing.
    bool coldResealPending { false };
    /// @brief True while write-protected awaiting global `TLB` shootdown before `reencodeSlot`.
    bool resealing { false };
    /// @brief Hamming `(72,64)` check bytes (one per 64-bit word) for `SecDed64` mode.
    uint8_t secded[kEdacWordsPerPage4K] {};
};

/// @brief Fixed-capacity tracker managing `EDAC` verification, healing, and migration state.
/// @tparam MaxSlots Maximum concurrently tracked 4 kB pages.
/// @tparam Flush Cache-flush backend satisfying `CacheFlushPolicy`.
/// @tparam PageWords Number of 64-bit words verified per tracked page.
/// @satisfies VICTORIOS-EDAC-001-02
template <size_t MaxSlots = 256U, CacheFlushPolicy Flush = NullCacheFlushPolicy, size_t PageWords = kEdacWordsPerPage4K>
class EdacPageTracker {
    static_assert((PageWords > 0U) && (PageWords <= kEdacWordsPerPage4K), "PageWords must be in [1, 512]");

public:
    /// @brief Number of bytes protected per tracked page.
    static constexpr size_t kTrackedPageBytes = PageWords * sizeof(uint64_t);
    /// @brief Construct an empty page tracker with zeroed counters.
    constexpr EdacPageTracker() noexcept = default;

    /// @brief Register one mapped 4 kB page and compute its initial `EDAC` metadata.
    /// @tparam Backend Frame allocator backend satisfying `PageFrameBackend`.
    /// @param spec Registration parameters including resolved policy.
    /// @param backend Active frame backend for reading pages and allocating replicas.
    /// @return Slot index in `[0, MaxSlots)`, or `-1` on invalid input, capacity, or OOM.
    template <PageFrameBackend Backend> int32_t registerPage(const EdacPageRegSpec& spec, Backend& backend) noexcept
    {
        if (!isValidRegSpec(spec))
            return -1;
        const int32_t existing = findSlot(spec.pml4Phys, spec.virtAddr);
        const int32_t slotIdx  = existing >= 0 ? existing : findFreeSlot();
        if (slotIdx < 0)
            return -1;
        void* const primaryPtr = backend.physToVirt(spec.physAddr);
        if (primaryPtr == nullptr)
            return -1;

        EdacPageSlot& slot = m_slots[static_cast<size_t>(slotIdx)];
        if (existing >= 0)
            releaseReplica(slot, backend);
        uint64_t newReplica = 0ULL;
        if (spec.policy.codec == EdacCodec::ReplicaCrc) {
            newReplica = allocateReplicaFrame(primaryPtr, backend);
            if (newReplica == 0ULL)
                return -1;
        }
        populateSlot(slot, spec, newReplica);
        encodePrimaryIntoSlot(slot, primaryPtr);
        if (existing < 0)
            ++m_activeCount;
        return slotIdx;
    }

    /// @brief Locate an active slot matching `(pml4Phys, virtAddr)`.
    /// @param pml4Phys Owning `PML4` physical address.
    /// @param virtAddr 4 kB-aligned virtual page address.
    /// @return Slot index in `[0, MaxSlots)`, or `-1` when absent.
    int32_t findSlot(uint64_t pml4Phys, uint64_t virtAddr) const noexcept
    {
        if (pml4Phys == 0ULL)
            return -1;
        for (size_t i = 0U; i < MaxSlots; ++i) {
            if (m_slots[i].active && (m_slots[i].pml4Phys == pml4Phys) && (m_slots[i].virtAddr == virtAddr))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Return a read-only pointer to slot `slotIdx`.
    /// @param slotIdx Index strictly less than `MaxSlots`.
    /// @return Slot pointer when active and in range, else `nullptr`.
    const EdacPageSlot* slotAt(size_t slotIdx) const noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active)
            return nullptr;
        return &m_slots[slotIdx];
    }

    /// @brief Return a mutable pointer to slot `slotIdx`.
    /// @param slotIdx Index strictly less than `MaxSlots`.
    /// @return Mutable slot pointer when active and in range, else `nullptr`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable slot pointer for in-place EDAC updates
    EdacPageSlot* slotMutAt(size_t slotIdx) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active)
            return nullptr;
        return &m_slots[slotIdx];
    }

    /// @brief Verify and repair the page tracked at `slotIdx`, updating health telemetry.
    /// @tparam Backend Frame backend providing `physToVirt`.
    /// @param slotIdx Active tracker slot index.
    /// @param backend Active frame backend.
    /// @param flushCache True to flush CPU caches before verifying `DRAM`.
    /// @return `Clean`, `Corrected`, or `Uncorrectable`.
    template <PageFrameBackend Backend>
    EdacStatus verifyAndHealSlot(size_t slotIdx, Backend& backend, bool flushCache) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active)
            return EdacStatus::Uncorrectable;
        EdacPageSlot& slot     = m_slots[slotIdx];
        void* const primaryPtr = backend.physToVirt(slot.physAddr);
        if (primaryPtr == nullptr)
            return EdacStatus::Uncorrectable;
        if (flushCache)
            Flush::flushPage4K(primaryPtr);

        ++m_scrubbedPages;
        EdacStatus status = EdacStatus::Clean;
        if (slot.codec == EdacCodec::Crc32c)
            status = verifyCrc32c(slot, primaryPtr);
        else if (slot.codec == EdacCodec::SecDed64)
            status = verifySecDed64(slot, primaryPtr);
        else if (slot.codec == EdacCodec::ReplicaCrc)
            status = verifyReplicaCrc(slot, primaryPtr, backend, flushCache);
        else
            status = EdacStatus::Clean;

        updateTelemetryForStatus(slot, status);
        return status;
    }

    /// @brief Recompute `EDAC` metadata from the live primary frame after authorised writes.
    /// @tparam Backend Frame backend providing `physToVirt`.
    /// @param slotIdx Active tracker slot index.
    /// @param backend Active frame backend.
    /// @return True when re-encoded cleanly, or false on invalid slot or missing pointer.
    template <PageFrameBackend Backend> bool reencodeSlot(size_t slotIdx, Backend& backend) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active)
            return false;
        EdacPageSlot& slot     = m_slots[slotIdx];
        void* const primaryPtr = backend.physToVirt(slot.physAddr);
        if (primaryPtr == nullptr)
            return false;
        encodePrimaryIntoSlot(slot, primaryPtr);
        if ((slot.codec == EdacCodec::ReplicaCrc) && (slot.replicaPhys != 0ULL)) {
            void* const replicaPtr = backend.physToVirt(slot.replicaPhys);
            if (replicaPtr == nullptr)
                return false;
            copyPageWords(static_cast<uint64_t*>(replicaPtr), static_cast<const uint64_t*>(primaryPtr));
        }
        return true;
    }

    /// @brief Finalise primary frame migration only when slot identity matches the pre-copy snapshot.
    /// @param slotIdx Active tracker slot index.
    /// @param pml4Phys Expected owning `PML4` physical address.
    /// @param virtAddr Expected 4 kB-aligned virtual page address.
    /// @param expectedOldPhys Expected original backing physical frame address.
    /// @param newPhys Replacement 4 kB-aligned physical frame address.
    /// @return True when slot identity matched and state updated cleanly, else false.
    bool completeMigrationChecked(
        size_t slotIdx, uint64_t pml4Phys, uint64_t virtAddr, uint64_t expectedOldPhys, uint64_t newPhys) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active || (newPhys == 0ULL)
            || ((newPhys & (kPageSize4K - 1ULL)) != 0ULL)) {
            return false;
        }
        EdacPageSlot& slot = m_slots[slotIdx];
        if ((slot.pml4Phys != pml4Phys) || (slot.virtAddr != virtAddr) || (slot.physAddr != expectedOldPhys)) {
            return false;
        }
        slot.physAddr = newPhys;
        slot.ceCount  = 0U;
        setPrimaryPending(slot, false);
        ++m_migratedFrames;
        return true;
    }

    /// @brief Finalise primary physical frame migration after copying data to `newPhys`.
    /// @param slotIdx Active tracker slot index.
    /// @param newPhys Replacement 4 kB-aligned physical frame address.
    /// @return True when updated cleanly, else false.
    bool completeMigration(size_t slotIdx, uint64_t newPhys) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active) {
            return false;
        }
        const EdacPageSlot& slot = m_slots[slotIdx];
        return completeMigrationChecked(slotIdx, slot.pml4Phys, slot.virtAddr, slot.physAddr, newPhys);
    }

    /// @brief Finalise replica frame migration by copying primary contents into `newReplicaPhys`.
    /// @tparam Backend Frame backend providing `physToVirt`.
    /// @param slotIdx Active tracker slot index.
    /// @param newReplicaPhys Replacement 4 kB-aligned replica physical frame address.
    /// @param backend Active frame backend.
    /// @return True when updated cleanly, else false.
    template <PageFrameBackend Backend>
    bool completeReplicaMigration(size_t slotIdx, uint64_t newReplicaPhys, Backend& backend) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active || (newReplicaPhys == 0ULL)
            || ((newReplicaPhys & (kPageSize4K - 1ULL)) != 0ULL)) {
            return false;
        }
        EdacPageSlot& slot     = m_slots[slotIdx];
        void* const primaryPtr = backend.physToVirt(slot.physAddr);
        void* const replicaPtr = backend.physToVirt(newReplicaPhys);
        if ((primaryPtr == nullptr) || (replicaPtr == nullptr))
            return false;
        copyPageWords(static_cast<uint64_t*>(replicaPtr), static_cast<const uint64_t*>(primaryPtr));
        slot.replicaPhys = newReplicaPhys;
        setReplicaPending(slot, false);
        ++m_migratedFrames;
        return true;
    }

    /// @brief Advance round-robin cursor to the next active tracker slot.
    /// @param cursor In/out scan index wrapped modulo `MaxSlots`.
    /// @return Next active slot index, or `-1` when no slot is active.
    int32_t nextScrubSlot(size_t& cursor) const noexcept
    {
        if (m_activeCount == 0U)
            return -1;
        for (size_t step = 0U; step < MaxSlots; ++step) {
            const size_t idx = (cursor + step) % MaxSlots;
            if (m_slots[idx].active) {
                cursor = (idx + 1U) % MaxSlots;
                return static_cast<int32_t>(idx);
            }
        }
        return -1;
    }

    /// @brief Remove tracking metadata for `(pml4Phys, virtAddr)` and release any replica frame.
    /// @tparam Backend Frame backend providing `freeFrame`.
    /// @param pml4Phys Owning `PML4` physical address.
    /// @param virtAddr 4 kB-aligned virtual page address.
    /// @param backend Active frame backend.
    /// @return True when an active slot matched and was cleared.
    template <PageFrameBackend Backend>
    bool unregisterPage(uint64_t pml4Phys, uint64_t virtAddr, Backend& backend) noexcept
    {
        const int32_t idx = findSlot(pml4Phys, virtAddr);
        if (idx < 0)
            return false;
        clearSlot(m_slots[static_cast<size_t>(idx)], backend);
        return true;
    }

    /// @brief Remove every tracked slot belonging to `pml4Phys` and release all replica frames.
    /// @tparam Backend Frame backend providing `freeFrame`.
    /// @param pml4Phys Exiting address-space `PML4` physical address.
    /// @param backend Active frame backend.
    /// @return Number of cleared slots.
    template <PageFrameBackend Backend> size_t unregisterAddressSpace(uint64_t pml4Phys, Backend& backend) noexcept
    {
        size_t removed = 0U;
        for (size_t i = 0U; i < MaxSlots; ++i) {
            if (m_slots[i].active && (m_slots[i].pml4Phys == pml4Phys)) {
                clearSlot(m_slots[i], backend);
                ++removed;
            }
        }
        return removed;
    }

    /// @brief Record the result of screening one free physical frame during boot.
    /// @param passed True when the frame passed all pattern checks.
    void recordBootScreenResult(bool passed) noexcept
    {
        ++m_bootScreenedFrames;
        if (!passed)
            ++m_bootBadFrames;
    }

    /// @brief Add pre-boot `UEFI` screening totals into the tracker counters.
    /// @param screened Count of 4 kB frames screened before kernel allocation.
    /// @param bad Count of frames failing pre-boot `UEFI` screening.
    void recordPreBootScreenCounts(uint64_t screened, uint64_t bad) noexcept
    {
        m_bootScreenedFrames += screened;
        m_bootBadFrames += bad;
    }

    /// @brief Increment the counter of completed `strict_trap` single-step cycles.
    void recordStrictTrapStep() noexcept
    {
        ++m_strictTrapSteps;
    }

    /// @brief Return true when at least one tracked slot awaits primary or replica migration.
    /// @return True when pending migrations exist.
    constexpr bool hasPendingMigrations() const noexcept
    {
        return m_pendingMigrations != 0U;
    }

    /// @brief Return true when at least one unsealed `ColdSeal` slot awaits non-IRQ re-seal processing.
    /// @return True when pending `ColdSeal` re-seals exist.
    constexpr bool hasPendingColdReseals() const noexcept
    {
        return m_pendingColdReseals != 0U;
    }

    /// @brief Queue an unsealed writable `ColdSeal` slot for non-IRQ re-seal processing.
    /// @param slotIdx Active tracker slot index.
    /// @return True when eligible and queued (or already queued), else false.
    bool markColdResealPending(size_t slotIdx) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active) {
            return false;
        }
        EdacPageSlot& slot = m_slots[slotIdx];
        if (slot.sealed || slot.readOnly || slot.resealing || (slot.enforce != EdacEnforce::ColdSeal)) {
            return false;
        }
        setColdResealPending(slot, true);
        return true;
    }

    /// @brief Clear the pending `ColdSeal` re-seal flag for `slotIdx`.
    /// @param slotIdx Active tracker slot index.
    /// @return True when in range and active, else false.
    bool clearColdResealPending(size_t slotIdx) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active) {
            return false;
        }
        setColdResealPending(m_slots[slotIdx], false);
        return true;
    }

    /// @brief Reset `ColdSeal` idle strikes, in-flight reseal state, and pending queue flag.
    /// @param slotIdx Active tracker slot index.
    void resetColdSealIdle(size_t slotIdx) noexcept
    {
        if ((slotIdx >= MaxSlots) || !m_slots[slotIdx].active) {
            return;
        }
        EdacPageSlot& slot   = m_slots[slotIdx];
        slot.coldIdleStrikes = 0U;
        slot.resealing       = false;
        setColdResealPending(slot, false);
    }

    /// @brief Build an `EdacTelemetry` snapshot combining tracker and allocator counters.
    /// @param quarantinedFrames Current permanent quarantine count from `PhysicalAllocator`.
    /// @param activeFlags Encoded build/runtime configuration flags.
    /// @return Populated 80-byte `EdacTelemetry` structure.
    victorios::abi::EdacTelemetry telemetry(uint64_t quarantinedFrames, uint64_t activeFlags) const noexcept
    {
        return victorios::abi::EdacTelemetry {
            .totalCe            = m_totalCe,
            .totalUe            = m_totalUe,
            .migratedFrames     = m_migratedFrames,
            .quarantinedFrames  = quarantinedFrames,
            .scrubbedPages      = m_scrubbedPages,
            .trackedPages       = m_activeCount,
            .bootScreenedFrames = m_bootScreenedFrames,
            .bootBadFrames      = m_bootBadFrames,
            .strictTrapSteps    = m_strictTrapSteps,
            .activeFlags        = activeFlags,
        };
    }

private:
    /// @brief Copy `PageWords` 64-bit words between aligned page buffers without byte-aliasing.
    /// @param dst Destination writable page buffer.
    /// @param src Source readable page buffer.
    static void copyPageWords(uint64_t* dst, const uint64_t* src) noexcept
    {
        for (size_t i = 0U; i < PageWords; ++i)
            dst[i] = src[i];
    }

    /// @brief Validate alignment, non-zero addresses, and enabled codec for registration.
    /// @param spec Registration request descriptor.
    /// @return True when valid.
    static bool isValidRegSpec(const EdacPageRegSpec& spec) noexcept
    {
        return (spec.pml4Phys != 0ULL) && (spec.physAddr != 0ULL) && ((spec.virtAddr & (kPageSize4K - 1ULL)) == 0ULL)
            && ((spec.physAddr & (kPageSize4K - 1ULL)) == 0ULL) && (spec.policy.codec != EdacCodec::Off);
    }

    /// @brief Find the first inactive slot index in `m_slots`.
    /// @return Index in `[0, MaxSlots)`, or `-1` when full.
    int32_t findFreeSlot() const noexcept
    {
        for (size_t i = 0U; i < MaxSlots; ++i) {
            if (!m_slots[i].active)
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Allocate a replica 4 kB frame and copy the primary page into it.
    /// @tparam Backend Frame backend satisfying `PageFrameBackend`.
    /// @param primaryPtr Readable virtual pointer to the primary page.
    /// @param backend Active frame backend.
    /// @return Physical frame address of the replica, or `0` on failure.
    template <PageFrameBackend Backend>
    static uint64_t allocateReplicaFrame(const void* primaryPtr, Backend& backend) noexcept
    {
        const uint64_t replicaPhys = backend.allocateZeroedFrame();
        if (replicaPhys == 0ULL)
            return 0ULL;
        void* const replicaPtr = backend.physToVirt(replicaPhys);
        if (replicaPtr == nullptr) {
            if (backend.freeFrame(replicaPhys)) {
                return 0ULL;
            }
            return 0ULL;
        }
        copyPageWords(static_cast<uint64_t*>(replicaPtr), static_cast<const uint64_t*>(primaryPtr));
        return replicaPhys;
    }

    /// @brief Release a slot's backing replica frame when present.
    /// @tparam Backend Frame backend satisfying `PageFrameBackend`.
    /// @param slot Slot whose replica frame the caller releases.
    /// @param backend Active frame backend.
    template <PageFrameBackend Backend> static void releaseReplica(EdacPageSlot& slot, Backend& backend) noexcept
    {
        if (slot.replicaPhys != 0ULL) {
            // misra-cpp23-exempt: MISRA-M23-044 (best-effort-cleanup) - best-effort replica release
            [[maybe_unused]] const bool freed = backend.freeFrame(slot.replicaPhys);
            slot.replicaPhys                  = 0ULL;
        }
    }

    /// @brief Populate non-check metadata fields inside `slot`.
    /// @param slot Destination slot.
    /// @param spec Registration parameters.
    /// @param replicaPhys Allocated replica physical frame address or zero.
    void populateSlot(EdacPageSlot& slot, const EdacPageRegSpec& spec, uint64_t replicaPhys) noexcept
    {
        slot.pml4Phys        = spec.pml4Phys;
        slot.virtAddr        = spec.virtAddr;
        slot.physAddr        = spec.physAddr;
        slot.replicaPhys     = replicaPhys;
        slot.origFlags       = spec.origFlags;
        slot.codec           = spec.policy.codec;
        slot.enforce         = spec.policy.enforce;
        slot.onUe            = spec.policy.onUe;
        slot.domain          = spec.domain;
        slot.ceCount         = 0U;
        slot.ceThreshold     = spec.policy.ceThreshold == 0U ? 1U : spec.policy.ceThreshold;
        slot.active          = true;
        slot.sealed          = false;
        slot.readOnly        = spec.readOnly;
        slot.coldIdleStrikes = 0U;
        slot.resealing       = false;
        setPrimaryPending(slot, false);
        setReplicaPending(slot, false);
        setColdResealPending(slot, false);
    }

    /// @brief Update a slot's primary migration-pending flag and aggregate pending counter.
    /// @param slot Target tracker slot.
    /// @param pending New pending state.
    constexpr void setPrimaryPending(EdacPageSlot& slot, bool pending) noexcept
    {
        if (slot.migrationPending == pending)
            return;
        slot.migrationPending = pending;
        if (pending) {
            ++m_pendingMigrations;
        } else if (m_pendingMigrations > 0U) {
            --m_pendingMigrations;
        } else {
            // Already zero.
        }
    }

    /// @brief Update a slot's replica migration-pending flag and aggregate pending counter.
    /// @param slot Target tracker slot.
    /// @param pending New pending state.
    constexpr void setReplicaPending(EdacPageSlot& slot, bool pending) noexcept
    {
        if (slot.replicaMigrationPending == pending)
            return;
        slot.replicaMigrationPending = pending;
        if (pending) {
            ++m_pendingMigrations;
        } else if (m_pendingMigrations > 0U) {
            --m_pendingMigrations;
        } else {
            // Already zero.
        }
    }

    /// @brief Update a slot's `ColdSeal` re-seal pending flag and aggregate pending counter.
    /// @param slot Target tracker slot.
    /// @param pending New pending state.
    constexpr void setColdResealPending(EdacPageSlot& slot, bool pending) noexcept
    {
        if (slot.coldResealPending == pending) {
            return;
        }
        slot.coldResealPending = pending;
        if (pending) {
            ++m_pendingColdReseals;
        } else if (m_pendingColdReseals > 0U) {
            --m_pendingColdReseals;
        } else {
            // Already zero.
        }
    }

    /// @brief Compute `CRC32C` or `SECDED` metadata from `primaryPtr` into `slot`.
    /// @param slot Destination slot.
    /// @param primaryPtr Readable virtual pointer to the tracked primary page.
    static void encodePrimaryIntoSlot(EdacPageSlot& slot, const void* primaryPtr) noexcept
    {
        if ((slot.codec == EdacCodec::Crc32c) || (slot.codec == EdacCodec::ReplicaCrc))
            slot.crc32c = Crc32c::computeWords(static_cast<const uint64_t*>(primaryPtr), PageWords);
        else if (slot.codec == EdacCodec::SecDed64)
            SecDed64::encodeWords(static_cast<const uint64_t*>(primaryPtr), slot.secded, PageWords);
        else
            slot.crc32c = 0U;
    }

    /// @brief Verify a `Crc32c` slot.
    /// @param slot Active slot.
    /// @param primaryPtr Virtual pointer to the primary page.
    /// @return `Clean` on checksum match, else `Uncorrectable`.
    static EdacStatus verifyCrc32c(const EdacPageSlot& slot, const void* primaryPtr) noexcept
    {
        const uint32_t digest = Crc32c::computeWords(static_cast<const uint64_t*>(primaryPtr), PageWords);
        return digest == slot.crc32c ? EdacStatus::Clean : EdacStatus::Uncorrectable;
    }

    /// @brief Verify and repair a `SecDed64` slot word by word.
    /// @param slot Active slot carrying `secded[512]`.
    /// @param primaryPtr Mutable virtual pointer to the primary page.
    /// @return Worst `EdacStatus` observed across all tracked words.
    static EdacStatus verifySecDed64(EdacPageSlot& slot, void* primaryPtr) noexcept
    {
        uint32_t corrected     = 0U;
        uint32_t uncorrectable = 0U;
        return SecDed64::decodeWords(
            static_cast<uint64_t*>(primaryPtr), slot.secded, PageWords, corrected, uncorrectable);
    }

    /// @brief Verify both primary and replica frames for a `ReplicaCrc` slot and cross-heal defects.
    /// @tparam Backend Frame backend providing `physToVirt`.
    /// @param slot Active slot.
    /// @param primaryPtr Mutable virtual pointer to the primary frame.
    /// @param backend Active frame backend.
    /// @param flushCache True to flush replica cache lines before checking.
    /// @return `Clean`, `Corrected`, or `Uncorrectable`.
    template <PageFrameBackend Backend>
    EdacStatus verifyReplicaCrc(EdacPageSlot& slot, void* primaryPtr, Backend& backend, bool flushCache) noexcept
    {
        void* const replicaPtr = backend.physToVirt(slot.replicaPhys);
        if ((slot.replicaPhys == 0ULL) || (replicaPtr == nullptr))
            return EdacStatus::Uncorrectable;
        if (flushCache)
            Flush::flushPage4K(replicaPtr);
        const bool primaryOk
            = (Crc32c::computeWords(static_cast<const uint64_t*>(primaryPtr), PageWords) == slot.crc32c);
        const bool replicaOk
            = (Crc32c::computeWords(static_cast<const uint64_t*>(replicaPtr), PageWords) == slot.crc32c);
        if (primaryOk && replicaOk)
            return EdacStatus::Clean;
        if (!primaryOk && replicaOk) {
            copyPageWords(static_cast<uint64_t*>(primaryPtr), static_cast<const uint64_t*>(replicaPtr));
            setPrimaryPending(slot, true);
            return EdacStatus::Corrected;
        }
        if (primaryOk && !replicaOk) {
            copyPageWords(static_cast<uint64_t*>(replicaPtr), static_cast<const uint64_t*>(primaryPtr));
            setReplicaPending(slot, true);
            return EdacStatus::Corrected;
        }
        return EdacStatus::Uncorrectable;
    }

    /// @brief Update aggregate telemetry counters and trigger migration flags on threshold crossing.
    /// @param slot Verified slot.
    /// @param status Verification result.
    void updateTelemetryForStatus(EdacPageSlot& slot, EdacStatus status) noexcept
    {
        if (status == EdacStatus::Corrected) {
            ++m_totalCe;
            ++slot.ceCount;
            if ((slot.codec != EdacCodec::ReplicaCrc) && (slot.ceCount >= slot.ceThreshold))
                setPrimaryPending(slot, true);
        } else if (status == EdacStatus::Uncorrectable) {
            ++m_totalUe;
        } else {
            // Clean check.
        }
    }

    /// @brief Release replica frame, clear fields, and decrement `m_activeCount`.
    /// @tparam Backend Frame backend satisfying `PageFrameBackend`.
    /// @param slot Active slot to clear.
    /// @param backend Active frame backend.
    template <PageFrameBackend Backend> void clearSlot(EdacPageSlot& slot, Backend& backend) noexcept
    {
        releaseReplica(slot, backend);
        slot.pml4Phys        = 0ULL;
        slot.virtAddr        = 0ULL;
        slot.physAddr        = 0ULL;
        slot.replicaPhys     = 0ULL;
        slot.origFlags       = 0ULL;
        slot.codec           = EdacCodec::Off;
        slot.enforce         = EdacEnforce::ScrubRo;
        slot.onUe            = EdacUePolicy::Log;
        slot.domain          = EdacDomain::Kernel;
        slot.ceCount         = 0U;
        slot.ceThreshold     = 0U;
        slot.crc32c          = 0U;
        slot.active          = false;
        slot.sealed          = false;
        slot.readOnly        = false;
        slot.coldIdleStrikes = 0U;
        slot.resealing       = false;
        setPrimaryPending(slot, false);
        setReplicaPending(slot, false);
        setColdResealPending(slot, false);
        for (size_t i = 0U; i < PageWords; ++i)
            slot.secded[i] = 0U;
        if (m_activeCount > 0U)
            --m_activeCount;
    }

    /// @brief Fixed array of tracked page descriptors.
    EdacPageSlot m_slots[MaxSlots] {};
    /// @brief Number of currently active slots in `m_slots`.
    size_t m_activeCount { 0U };
    /// @brief Number of pending primary or replica frame migrations across all active slots.
    size_t m_pendingMigrations { 0U };
    /// @brief Number of unsealed `ColdSeal` slots queued for non-IRQ re-seal processing.
    size_t m_pendingColdReseals { 0U };
    /// @brief Cumulative correctable error count.
    uint64_t m_totalCe { 0ULL };
    /// @brief Cumulative uncorrectable error count.
    uint64_t m_totalUe { 0ULL };
    /// @brief Cumulative live frame migrations completed.
    uint64_t m_migratedFrames { 0ULL };
    /// @brief Cumulative page verifications performed.
    uint64_t m_scrubbedPages { 0ULL };
    /// @brief Cumulative free frames screened during boot.
    uint64_t m_bootScreenedFrames { 0ULL };
    /// @brief Cumulative bad frames detected during boot screening.
    uint64_t m_bootBadFrames { 0ULL };
    /// @brief Cumulative `strict_trap` single-step cycles completed.
    uint64_t m_strictTrapSteps { 0ULL };
};

} // namespace victorios::mm
