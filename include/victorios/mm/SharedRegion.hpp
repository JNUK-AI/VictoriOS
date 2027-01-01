#pragma once

#include "victorios/mm/PageTable.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Maximum concurrent kernel-tracked shared memory regions.
inline constexpr size_t kMaxSharedRegions = 64U;

/// @brief Inline 4 kB physical frame fallback stored per shared region (`4 MB`).
/// @satisfies VICTORIOS-CORE-002-01
inline constexpr size_t kFallbackSharedRegionPages = 1024U;

/// @brief Maximum 4 kB physical frames supported in one shared memory region (`256 MB`).
/// @satisfies VICTORIOS-CORE-002-01
inline constexpr size_t kMaxSharedRegionPages = 65536U;

/// @brief Default external frame-pointer pool capacity (`4 MB` metadata for `2 GB` total).
/// @satisfies VICTORIOS-CORE-002-01
inline constexpr size_t kDefaultSharedRegionPoolPages = 524288U;

/// @brief Base identifier assigned to kernel-managed shared memory region objects.
inline constexpr uint64_t kSharedRegionIdBase = 0x10000000ULL;

/// @brief Kernel descriptor holding retained 4 kB physical frames for a shared mapping.
/// @tparam InlinePages Inline fallback 4 kB frame count stored inside this descriptor.
/// @satisfies VICTORIOS-CORE-002-01
template <size_t InlinePages = kFallbackSharedRegionPages> struct SharedRegion {
    /// @brief Monotonic non-reused kernel object identifier bound to a `MemoryFrame` capability.
    uint64_t objectId { 0ULL };
    /// @brief Number of valid retained 4 kB physical frame entries in `pages`.
    size_t pageCount { 0U };
    /// @brief Inline fallback 4 kB-aligned physical frame addresses backing small regions.
    uint64_t pages[InlinePages] {};
    /// @brief Starting index inside the external frame pool when `usesPool` is true.
    size_t poolOffset { 0U };
    /// @brief True when `pages` aliases a slice inside the external frame pool.
    bool usesPool { false };
    /// @brief Active capability handles referencing this shared region.
    uint32_t capRefCount { 0U };
    /// @brief True when this slot holds an active shared memory region.
    bool active { false };
    /// @brief True when read-only mappings of this region permit execute access.
    bool allowExec { false };
};

/// @brief Fixed-capacity registry of capability-backed shared physical frame arrays.
/// @tparam MaxRegions Maximum concurrent active shared memory regions.
/// @tparam InlinePages Inline fallback 4 kB physical frames stored per region.
/// @satisfies VICTORIOS-CORE-002-01
template <size_t MaxRegions = kMaxSharedRegions, size_t InlinePages = kFallbackSharedRegionPages>
class SharedRegionTable {
public:
    /// @brief Construct an empty shared region registry with monotonic object identifiers.
    constexpr SharedRegionTable() noexcept = default;

    /// @brief Attach an external frame-pointer pool enabling regions up to `kMaxSharedRegionPages`.
    /// @satisfies VICTORIOS-CORE-002-01
    /// @param poolFrames Caller-owned array of `uint64_t` frame pointers.
    /// @param poolCapacity Total `uint64_t` entries available in `poolFrames`.
    /// @param maxRegionPages Maximum pages permitted for a single region (`<= kMaxSharedRegionPages`).
    /// @return True when attached cleanly, or false on invalid input or non-empty registry.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stored as mutable frame-pointer pool arena
    bool attachPool(uint64_t* poolFrames, size_t poolCapacity, size_t maxRegionPages = kMaxSharedRegionPages) noexcept
    {
        if ((poolFrames == nullptr) || (poolCapacity < InlinePages) || (maxRegionPages < InlinePages)
            || (maxRegionPages > kMaxSharedRegionPages) || (m_activeCount != 0U)) {
            return false;
        }
        m_pool           = poolFrames;
        m_poolCap        = poolCapacity;
        m_maxRegionPages = maxRegionPages <= poolCapacity ? maxRegionPages : poolCapacity;
        return true;
    }

    /// @brief Return the active maximum 4 kB page count allowed per shared region.
    /// @satisfies VICTORIOS-CORE-002-01
    /// @return Dynamic pool ceiling when attached, or `InlinePages` fallback ceiling.
    constexpr size_t maxRegionPages() const noexcept
    {
        return m_maxRegionPages;
    }

    /// @brief Return physical frame address at `index` inside `region` from inline or pool storage.
    /// @satisfies VICTORIOS-CORE-002-01
    /// @param region Active shared region descriptor owned by this table.
    /// @param index Zero-based page offset (`< region.pageCount`).
    /// @return Retained 4 kB physical frame address, or zero when out of bounds.
    uint64_t pageAt(const SharedRegion<InlinePages>& region, size_t index) const noexcept
    {
        if (index >= region.pageCount)
            return 0ULL;
        if (region.usesPool) {
            if ((m_pool == nullptr) || (index >= (m_poolCap - region.poolOffset)))
                return 0ULL;
            return m_pool[region.poolOffset + index];
        }
        return index < InlinePages ? region.pages[index] : 0ULL;
    }

    /// @brief Register a validated array of retained 4 kB physical frames as a shared region.
    /// @param pageFrames Array of non-zero 4 kB-aligned physical frame addresses.
    /// @param count Number of frame entries in `pageFrames`.
    /// @param outObjectId Output variable receiving the monotonic object identifier on success.
    /// @param allowExec True when read-only mappings of this region permit execute access.
    /// @return True when registered cleanly, or false on invalid input or full capacity.
    bool createFromPages(
        const uint64_t* pageFrames, size_t count, uint64_t& outObjectId, bool allowExec = false) noexcept
    {
        outObjectId = 0ULL;
        if (!validatePageFrames(pageFrames, count))
            return false;
        size_t freeIdx = MaxRegions;
        if (!findFreeSlot(freeIdx))
            return false;

        size_t poolOff = 0U;
        bool usePool   = false;
        if (count > InlinePages) {
            if ((m_pool == nullptr) || !findFreePoolSpan(count, poolOff))
                return false;
            usePool = true;
        }

        SharedRegion<InlinePages>& slot = m_regions[freeIdx];
        slot.objectId                   = kSharedRegionIdBase + m_nextSeq++;
        slot.pageCount                  = count;
        slot.poolOffset                 = poolOff;
        slot.usesPool                   = usePool;
        if (usePool) {
            for (size_t i = 0U; i < count; ++i)
                m_pool[poolOff + i] = pageFrames[i];
        } else {
            for (size_t i = 0U; i < count; ++i)
                slot.pages[i] = pageFrames[i];
            for (size_t i = count; i < InlinePages; ++i)
                slot.pages[i] = 0ULL;
        }
        slot.allowExec = allowExec;
        __atomic_store_n(&slot.capRefCount, 1U, __ATOMIC_RELEASE);
        slot.active = true;
        ++m_activeCount;
        outObjectId = slot.objectId;
        return true;
    }

    /// @brief Increment the capability reference count for an active shared region.
    /// @satisfies VICTORIOS-CORE-002-10
    /// @param objectId Non-zero object identifier matching a `MemoryFrame` capability.
    /// @return True when the reference count incremented cleanly without overflow.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates atomic capability refcount via builtin
    bool retain(uint64_t objectId) noexcept
    {
        if (objectId == 0ULL) {
            return false;
        }
        for (size_t i = 0U; i < MaxRegions; ++i) {
            SharedRegion<InlinePages>& slot = m_regions[i];
            if (!slot.active || (slot.objectId != objectId)) {
                continue;
            }
            uint32_t cur = __atomic_load_n(&slot.capRefCount, __ATOMIC_ACQUIRE);
            while ((cur > 0U) && (cur < UINT32_MAX)) {
                if (__atomic_compare_exchange_n(
                        &slot.capRefCount, &cur, cur + 1U, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                    return true;
                }
            }
            return false;
        }
        return false;
    }

    /// @brief Decrement the capability reference count without immediately freeing frames.
    /// @satisfies VICTORIOS-CORE-002-10
    /// @param objectId Non-zero object identifier matching a `MemoryFrame` capability.
    /// @return True when the reference count reached zero and awaits reclamation.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates atomic capability refcount via builtin
    bool releaseRefOnly(uint64_t objectId) noexcept
    {
        if (objectId == 0ULL) {
            return false;
        }
        for (size_t i = 0U; i < MaxRegions; ++i) {
            SharedRegion<InlinePages>& slot = m_regions[i];
            if (!slot.active || (slot.objectId != objectId)) {
                continue;
            }
            uint32_t cur = __atomic_load_n(&slot.capRefCount, __ATOMIC_ACQUIRE);
            while (cur > 0U) {
                if (__atomic_compare_exchange_n(
                        &slot.capRefCount, &cur, cur - 1U, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                    return (cur - 1U) == 0U;
                }
            }
            return false;
        }
        return false;
    }

    /// @brief Return the active capability reference count for `objectId`.
    /// @satisfies VICTORIOS-CORE-002-10
    /// @param objectId Non-zero shared region identifier.
    /// @return Active reference count, or zero when absent.
    uint32_t refCount(uint64_t objectId) const noexcept
    {
        const SharedRegion<InlinePages>* slot = find(objectId);
        return (slot != nullptr) ? __atomic_load_n(&slot->capRefCount, __ATOMIC_ACQUIRE) : 0U;
    }

    /// @brief Decrement the reference count and free backing frames when it reaches zero.
    /// @satisfies VICTORIOS-CORE-002-10
    /// @tparam Backend Frame backend providing `freeFrame(uint64_t)`.
    /// @param objectId Non-zero object identifier to release.
    /// @param backend Active frame backend receiving frame release calls.
    /// @return True when the final reference dropped and the slot was destroyed.
    template <PageFrameBackend Backend> bool release(uint64_t objectId, Backend& backend) noexcept
    {
        if (!releaseRefOnly(objectId)) {
            return false;
        }
        return destroy(objectId, backend);
    }

    /// @brief Free every active shared region whose capability reference count reached zero.
    /// @satisfies VICTORIOS-CORE-002-10
    /// @tparam Backend Frame backend providing `freeFrame(uint64_t)`.
    /// @param backend Active frame backend receiving frame release calls.
    /// @return Count of reclaimed shared region slots.
    template <PageFrameBackend Backend> size_t reapZeroRefRegions(Backend& backend) noexcept
    {
        size_t reaped = 0U;
        for (size_t i = 0U; i < MaxRegions; ++i) {
            SharedRegion<InlinePages>& slot = m_regions[i];
            if (slot.active && (__atomic_load_n(&slot.capRefCount, __ATOMIC_ACQUIRE) == 0U)) {
                releaseSlot(slot, backend);
                --m_activeCount;
                ++reaped;
            }
        }
        return reaped;
    }

    /// @brief Look up an active shared memory region by its object identifier.
    /// @param objectId Non-zero object identifier matching a `MemoryFrame` capability.
    /// @return Pointer to the matching active region, or nullptr when absent.
    const SharedRegion<InlinePages>* find(uint64_t objectId) const noexcept
    {
        if (objectId == 0ULL)
            return nullptr;
        for (size_t i = 0U; i < MaxRegions; ++i) {
            if (m_regions[i].active && (m_regions[i].objectId == objectId))
                return &m_regions[i];
        }
        return nullptr;
    }

    /// @brief Release all retained frames of a shared region and clear its slot.
    /// @tparam Backend Frame backend providing `freeFrame(uint64_t)`.
    /// @param objectId Non-zero object identifier to destroy.
    /// @param backend Active frame backend receiving frame release calls.
    /// @return True when an active region matched `objectId` and was released.
    template <PageFrameBackend Backend> bool destroy(uint64_t objectId, Backend& backend) noexcept
    {
        if (objectId == 0ULL)
            return false;
        for (size_t i = 0U; i < MaxRegions; ++i) {
            SharedRegion<InlinePages>& slot = m_regions[i];
            if (!slot.active || (slot.objectId != objectId))
                continue;
            releaseSlot(slot, backend);
            --m_activeCount;
            return true;
        }
        return false;
    }

    /// @brief Release every active shared region while keeping object identifiers monotonic.
    /// @tparam Backend Frame backend providing `freeFrame(uint64_t)`.
    /// @param backend Active frame backend receiving frame release calls.
    template <PageFrameBackend Backend> void reset(Backend& backend) noexcept
    {
        for (size_t i = 0U; i < MaxRegions; ++i) {
            if (m_regions[i].active)
                releaseSlot(m_regions[i], backend);
        }
        m_activeCount = 0U;
    }

    /// @brief Return the count of currently active shared memory regions.
    /// @return Active shared region count.
    constexpr size_t activeCount() const noexcept
    {
        return m_activeCount;
    }

private:
    /// @brief Validate frame array pointer, page count ceiling, and 4 kB alignment.
    /// @param pageFrames Candidate frame pointer array.
    /// @param count Number of frame entries in `pageFrames`.
    /// @return True when every entry is non-zero and 4 kB-aligned within `m_maxRegionPages`.
    bool validatePageFrames(const uint64_t* pageFrames, size_t count) const noexcept
    {
        if ((pageFrames == nullptr) || (count == 0U) || (count > m_maxRegionPages))
            return false;
        for (size_t i = 0U; i < count; ++i) {
            if ((pageFrames[i] == 0ULL) || ((pageFrames[i] & (kPageSize4K - 1ULL)) != 0ULL))
                return false;
        }
        return true;
    }

    /// @brief Locate the first inactive descriptor slot in `m_regions`.
    /// @param outIdx Output index of the available slot.
    /// @return True when a free slot exists.
    bool findFreeSlot(size_t& outIdx) const noexcept
    {
        for (size_t i = 0U; i < MaxRegions; ++i) {
            if (!m_regions[i].active) {
                outIdx = i;
                return true;
            }
        }
        return false;
    }

    /// @brief Check whether `[start, start + count)` overlaps any active external pool region.
    /// @param start Candidate starting index inside `m_pool`.
    /// @param count Requested contiguous frame-pointer count.
    /// @return True when the range exceeds `m_poolCap` or intersects an active slice.
    bool spanOverlapsActivePool(size_t start, size_t count) const noexcept
    {
        if ((start > m_poolCap) || (count > (m_poolCap - start)))
            return true;
        const size_t end = start + count;
        for (size_t i = 0U; i < MaxRegions; ++i) {
            const SharedRegion<InlinePages>& reg = m_regions[i];
            if (!reg.active || !reg.usesPool)
                continue;
            const size_t regEnd = reg.poolOffset + reg.pageCount;
            if ((regEnd > start) && (reg.poolOffset < end))
                return true;
        }
        return false;
    }

    /// @brief Find a non-overlapping slice of `count` entries in `m_pool`.
    /// @param count Requested contiguous frame-pointer count.
    /// @param outOffset Output starting index inside `m_pool`.
    /// @return True when a disjoint slice fits in `m_pool`.
    bool findFreePoolSpan(size_t count, size_t& outOffset) const noexcept
    {
        if (!spanOverlapsActivePool(0U, count)) {
            outOffset = 0U;
            return true;
        }
        for (size_t i = 0U; i < MaxRegions; ++i) {
            const SharedRegion<InlinePages>& reg = m_regions[i];
            if (!reg.active || !reg.usesPool)
                continue;
            const size_t candidate = reg.poolOffset + reg.pageCount;
            if (!spanOverlapsActivePool(candidate, count)) {
                outOffset = candidate;
                return true;
            }
        }
        return false;
    }

    /// @brief Release retained frames and zero metadata for one active descriptor slot.
    /// @tparam Backend Frame backend providing `freeFrame(uint64_t)`.
    /// @param slot Active descriptor slot to clear.
    /// @param backend Active frame backend receiving frame release calls.
    template <PageFrameBackend Backend> void releaseSlot(SharedRegion<InlinePages>& slot, Backend& backend) noexcept
    {
        if (slot.usesPool && (m_pool != nullptr)) {
            for (size_t p = 0U; p < slot.pageCount; ++p) {
                (void)backend.freeFrame(m_pool[slot.poolOffset + p]);
                m_pool[slot.poolOffset + p] = 0ULL;
            }
        } else {
            for (size_t p = 0U; p < slot.pageCount; ++p) {
                (void)backend.freeFrame(slot.pages[p]);
                slot.pages[p] = 0ULL;
            }
        }
        slot.poolOffset = 0U;
        slot.usesPool   = false;
        slot.objectId   = 0ULL;
        slot.pageCount  = 0U;
        __atomic_store_n(&slot.capRefCount, 0U, __ATOMIC_RELEASE);
        slot.allowExec = false;
        slot.active    = false;
    }

    /// @brief Fixed pool of shared memory region descriptors.
    SharedRegion<InlinePages> m_regions[MaxRegions] {};
    /// @brief Count of currently active entries in `m_regions`.
    size_t m_activeCount { 0U };
    /// @brief Monotonic sequence counter preventing object identifier reuse.
    uint64_t m_nextSeq { 1ULL };
    /// @brief Optional external frame-pointer arena backing regions larger than `InlinePages`.
    uint64_t* m_pool { nullptr };
    /// @brief Capacity of `m_pool` in `uint64_t` entries.
    size_t m_poolCap { 0U };
    /// @brief Active per-region page ceiling (`InlinePages` without pool, up to `kMaxSharedRegionPages`).
    size_t m_maxRegionPages { InlinePages };
};

} // namespace victorios::mm
