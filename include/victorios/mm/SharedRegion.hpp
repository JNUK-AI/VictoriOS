#pragma once

#include "victorios/mm/PageTable.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Maximum concurrent kernel-tracked shared memory regions.
inline constexpr size_t kMaxSharedRegions = 64U;

/// @brief Maximum 4 kB physical frames stored inside one shared memory region (`4 MB`).
inline constexpr size_t kMaxSharedRegionPages = 1024U;

/// @brief Base identifier assigned to kernel-managed shared memory region objects.
inline constexpr uint64_t kSharedRegionIdBase = 0x10000000ULL;

/// @brief Kernel descriptor holding retained 4 kB physical frames for a shared mapping.
/// @tparam MaxPages Maximum 4 kB frame count stored inside this descriptor.
template <size_t MaxPages = kMaxSharedRegionPages> struct SharedRegion {
    /// @brief Monotonic non-reused kernel object identifier bound to a `MemoryFrame` capability.
    uint64_t objectId { 0ULL };
    /// @brief Number of valid retained 4 kB physical frame entries in `pages`.
    size_t pageCount { 0U };
    /// @brief Retained 4 kB-aligned physical frame addresses backing this region.
    uint64_t pages[MaxPages] { };
    /// @brief True when this slot holds an active shared memory region.
    bool active { false };
};

/// @brief Fixed-capacity registry of capability-backed shared physical frame arrays.
/// @tparam MaxRegions Maximum concurrent active shared memory regions.
/// @tparam MaxPages Maximum 4 kB physical frames stored per region.
template <size_t MaxRegions = kMaxSharedRegions, size_t MaxPages = kMaxSharedRegionPages> class SharedRegionTable {
public:
    /// @brief Construct an empty shared region registry with monotonic object identifiers.
    constexpr SharedRegionTable() noexcept = default;

    /// @brief Register a validated array of retained 4 kB physical frames as a shared region.
    /// @param pageFrames Array of non-zero 4 kB-aligned physical frame addresses.
    /// @param count Number of frame entries in `pageFrames`.
    /// @param outObjectId Output variable receiving the monotonic object identifier on success.
    /// @return True when registered cleanly, or false on invalid input or full capacity.
    bool createFromPages(const uint64_t* pageFrames, size_t count, uint64_t& outObjectId) noexcept
    {
        outObjectId = 0ULL;
        if ((pageFrames == nullptr) || (count == 0U) || (count > MaxPages))
            return false;
        for (size_t i = 0U; i < count; ++i) {
            if ((pageFrames[i] == 0ULL) || ((pageFrames[i] & (kPageSize4K - 1ULL)) != 0ULL))
                return false;
        }
        size_t freeIdx = MaxRegions;
        for (size_t i = 0U; i < MaxRegions; ++i) {
            if (!m_regions[i].active) {
                freeIdx = i;
                break;
            }
        }
        if (freeIdx == MaxRegions)
            return false;

        SharedRegion<MaxPages>& slot = m_regions[freeIdx];
        slot.objectId                = kSharedRegionIdBase + m_nextSeq++;
        slot.pageCount               = count;
        for (size_t i = 0U; i < count; ++i)
            slot.pages[i] = pageFrames[i];
        for (size_t i = count; i < MaxPages; ++i)
            slot.pages[i] = 0ULL;
        slot.active = true;
        ++m_activeCount;
        outObjectId = slot.objectId;
        return true;
    }

    /// @brief Look up an active shared memory region by its object identifier.
    /// @param objectId Non-zero object identifier matching a `MemoryFrame` capability.
    /// @return Pointer to the matching active region, or nullptr when absent.
    const SharedRegion<MaxPages>* find(uint64_t objectId) const noexcept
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
            SharedRegion<MaxPages>& slot = m_regions[i];
            if (!slot.active || (slot.objectId != objectId))
                continue;
            for (size_t p = 0U; p < slot.pageCount; ++p) {
                (void)backend.freeFrame(slot.pages[p]);
                slot.pages[p] = 0ULL;
            }
            slot.objectId  = 0ULL;
            slot.pageCount = 0U;
            slot.active    = false;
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
            SharedRegion<MaxPages>& slot = m_regions[i];
            if (!slot.active)
                continue;
            for (size_t p = 0U; p < slot.pageCount; ++p) {
                (void)backend.freeFrame(slot.pages[p]);
                slot.pages[p] = 0ULL;
            }
            slot.objectId  = 0ULL;
            slot.pageCount = 0U;
            slot.active    = false;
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
    /// @brief Fixed pool of shared memory region descriptors.
    SharedRegion<MaxPages> m_regions[MaxRegions] { };
    /// @brief Count of currently active entries in `m_regions`.
    size_t m_activeCount { 0U };
    /// @brief Monotonic sequence counter preventing object identifier reuse.
    uint64_t m_nextSeq { 1ULL };
};

} // namespace victorios::mm
