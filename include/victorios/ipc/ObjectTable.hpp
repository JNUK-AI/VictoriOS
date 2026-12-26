#pragma once

#include "victorios/ipc/Endpoint.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::ipc {

/// @brief Maximum concurrent kernel Endpoint objects tracked by ObjectTable.
inline constexpr size_t kMaxEndpoints = 48U;

/// @brief Maximum concurrent shared MemoryFrame objects tracked by ObjectTable.
inline constexpr size_t kMaxSharedFrames = 192U;

/// @brief Descriptor binding a kernel object identifier to a physical shared memory range.
/// @satisfies VICTORIOS-IPC-001-04
struct SharedFrame {
    /// @brief Unique non-zero kernel object identifier referenced by Capability::objectId.
    uint64_t objectId { 0ULL };
    /// @brief 4 kB-aligned starting physical byte address of the shared frame.
    uint64_t physicalAddress { 0ULL };
    /// @brief Mapped byte length of this shared frame region.
    uint64_t sizeBytes { 0ULL };
    /// @brief True when this slot holds an active shared MemoryFrame descriptor.
    bool active { false };
    /// @brief True when Ring-3 mappings require uncacheable `MMIO` attributes.
    bool cacheDisable { false };
};

/// @brief Fixed-capacity registry of kernel Endpoint and shared MemoryFrame objects.
/// @satisfies VICTORIOS-IPC-001-04
class ObjectTable {
public:
    /// @brief Construct an empty ObjectTable with sequential object ID allocation starting at 1.
    constexpr ObjectTable() noexcept = default;

    /// @brief Allocate and initialise a new synchronous Endpoint inside the table.
    /// @param outObjectId Output variable receiving the assigned non-zero kernel object ID.
    /// @return Pointer to the initialised Endpoint, or nullptr when kMaxEndpoints is reached.
    Endpoint* createEndpoint(uint64_t& outObjectId) noexcept
    {
        if (m_endpointCount >= kMaxEndpoints)
            return nullptr;
        const size_t slot = m_endpointCount;
        const uint64_t id = (m_nextObjectId++ << 8U) | static_cast<uint64_t>(slot & 0xFFU);
        m_endpoints[slot] = Endpoint(id);
        outObjectId       = id;
        return &m_endpoints[m_endpointCount++];
    }

    /// @brief Look up an existing Endpoint by its kernel object identifier.
    /// @param objectId Non-zero object identifier matching Capability::objectId.
    /// @return Pointer to the matching Endpoint, or nullptr when absent.
    Endpoint* findEndpoint(uint64_t objectId) noexcept
    {
        const size_t idx = findEndpointIndex(objectId);
        return idx < kMaxEndpoints ? &m_endpoints[idx] : nullptr;
    }

    /// @brief Look up the slot index of an existing Endpoint by object identifier in `O(1)`.
    /// @param objectId Non-zero object identifier matching Capability::objectId.
    /// @return Slot index below `kMaxEndpoints`, or `kMaxEndpoints` when absent.
    size_t findEndpointIndex(uint64_t objectId) const noexcept
    {
        if (objectId == 0ULL)
            return kMaxEndpoints;
        const size_t idx = static_cast<size_t>(objectId & 0xFFULL);
        if ((idx < m_endpointCount) && (m_endpoints[idx].id() == objectId))
            return idx;
        return kMaxEndpoints;
    }

    /// @brief Register an aligned physical page range as a shareable MemoryFrame object.
    /// @param physicalAddress 4 kB-aligned non-zero physical start address.
    /// @param sizeBytes Positive byte length of the shared region.
    /// @param outObjectId Output variable receiving the assigned non-zero kernel object ID.
    /// @param cacheDisable True to mark the frame as uncacheable `MMIO`.
    /// @return True when registered cleanly, or false on invalid input or full capacity.
    bool registerFrame(
        uint64_t physicalAddress, uint64_t sizeBytes, uint64_t& outObjectId, bool cacheDisable = false) noexcept
    {
        if ((m_frameCount >= kMaxSharedFrames) || (physicalAddress == 0ULL) || (sizeBytes == 0ULL))
            return false;
        if ((physicalAddress & 0xFFFULL) != 0ULL)
            return false;

        const uint64_t id      = m_nextObjectId++;
        m_frames[m_frameCount] = SharedFrame {
            .objectId        = id,
            .physicalAddress = physicalAddress,
            .sizeBytes       = sizeBytes,
            .active          = true,
            .cacheDisable    = cacheDisable,
        };
        ++m_frameCount;
        outObjectId = id;
        return true;
    }

    /// @brief Look up a registered shared MemoryFrame descriptor by object identifier.
    /// @param objectId Non-zero object identifier matching Capability::objectId.
    /// @return Pointer to the matching SharedFrame, or nullptr when absent.
    const SharedFrame* findFrame(uint64_t objectId) const noexcept
    {
        if (objectId == 0ULL)
            return nullptr;
        for (size_t i = 0U; i < m_frameCount; ++i) {
            if (m_frames[i].active && (m_frames[i].objectId == objectId))
                return &m_frames[i];
        }
        return nullptr;
    }

    /// @brief Return the count of created Endpoint objects.
    /// @return Active Endpoint count.
    constexpr size_t endpointCount() const noexcept
    {
        return m_endpointCount;
    }

    /// @brief Return a mutable Endpoint pointer by active table index.
    /// @param index Zero-based index below `endpointCount()`.
    /// @return Endpoint pointer, or nullptr when `index` is out of range.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    constexpr Endpoint* endpointAt(size_t index) noexcept
    {
        return index < m_endpointCount ? &m_endpoints[index] : nullptr;
    }

    /// @brief Remove `thread` from every Endpoint wait queue and clear its IPC state.
    /// @param thread Thread control block being terminated or reaped.
    /// @return Number of endpoints modified by unlinking `thread`.
    constexpr size_t unlinkThreadFromAllEndpoints(victorios::sched::ThreadControlBlock* thread) noexcept
    {
        if (thread == nullptr)
            return 0U;
        size_t unlinked = 0U;
        for (size_t i = 0U; i < m_endpointCount; ++i) {
            if (m_endpoints[i].unlinkThread(thread))
                ++unlinked;
        }
        thread->pendingSend     = nullptr;
        thread->pendingIpc      = nullptr;
        thread->waitingForReply = false;
        thread->replyTargetTid  = victorios::sched::kInvalidTid;
        thread->replyTargetPtr  = nullptr;
        return unlinked;
    }

    /// @brief Return the count of registered shared MemoryFrame objects.
    /// @return Registered SharedFrame count.
    constexpr size_t frameCount() const noexcept
    {
        return m_frameCount;
    }

private:
    /// @brief Fixed pool of synchronous Endpoint objects.
    Endpoint m_endpoints[kMaxEndpoints] {};
    /// @brief Fixed pool of shared physical MemoryFrame descriptors.
    SharedFrame m_frames[kMaxSharedFrames] {};
    /// @brief Number of populated slots in m_endpoints.
    size_t m_endpointCount { 0U };
    /// @brief Number of populated slots in m_frames.
    size_t m_frameCount { 0U };
    /// @brief Monotonically increasing kernel object identifier counter.
    uint64_t m_nextObjectId { 1ULL };
};

} // namespace victorios::ipc
