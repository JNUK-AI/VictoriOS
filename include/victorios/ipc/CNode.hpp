#pragma once

#include "victorios/ipc/Capability.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::ipc {

/// @brief Fixed slot count per root capability table (CNode).
inline constexpr size_t kCNodeSlots = 208U;

/// @brief Sentinel capability slot index representing no capability transfer.
inline constexpr uint32_t kInvalidCapSlot = 0xFFFFFFFFU;

/// @brief Fixed-capacity capability node storing per-process kernel object handles.
class CNode {
public:
    /// @brief Construct an empty CNode with all capability slots initialised to Null.
    constexpr CNode() noexcept = default;

    /// @brief Insert a valid capability into an unoccupied slot.
    /// @param slot Zero-based slot index smaller than kCNodeSlots.
    /// @param cap Valid Capability descriptor to store.
    /// @return True on success, or false when slot is out of range, occupied, or cap is invalid.
    constexpr bool insert(uint32_t slot, const Capability& cap) noexcept
    {
        if ((slot >= kCNodeSlots) || !cap.isValid() || m_slots[slot].isValid())
            return false;
        m_slots[slot] = cap;
        return true;
    }

    /// @brief Look up a valid capability in the given slot.
    /// @param slot Zero-based capability slot index.
    /// @return Pointer to the stored Capability, or nullptr when empty or out of bounds.
    constexpr const Capability* lookup(uint32_t slot) const noexcept
    {
        if ((slot >= kCNodeSlots) || !m_slots[slot].isValid())
            return nullptr;
        return &m_slots[slot];
    }

    /// @brief Look up a mutable pointer to a valid capability in the given slot.
    /// @param slot Zero-based capability slot index.
    /// @return Mutable Capability pointer, or nullptr when empty or out of bounds.
    constexpr Capability* lookupMutable(uint32_t slot) noexcept
    {
        if ((slot >= kCNodeSlots) || !m_slots[slot].isValid())
            return nullptr;
        return &m_slots[slot];
    }

    /// @brief Derive a capability from srcNode[srcSlot] into this table with attenuated rights.
    /// @param dstSlot Destination slot index in this CNode.
    /// @param srcNode Source capability node containing srcSlot.
    /// @param srcSlot Source capability slot index.
    /// @param rightsMask Bitmask restricting permissions in the minted capability.
    /// @param badge Optional initial sender badge applied when the source capability has badge zero.
    /// @return True when dstSlot was empty and derivation succeeded.
    constexpr bool mint(
        uint32_t dstSlot, const CNode& srcNode, uint32_t srcSlot, uint32_t rightsMask, uint64_t badge) noexcept
    {
        const Capability* src = srcNode.lookup(srcSlot);
        if (src == nullptr)
            return false;
        const Capability derived = src->mint(rightsMask, badge);
        return insert(dstSlot, derived);
    }

    /// @brief Copy a valid capability from srcNode[srcSlot] into dstSlot without changing rights or badge.
    /// @param dstSlot Destination slot index in this CNode.
    /// @param srcNode Source capability node containing srcSlot.
    /// @param srcSlot Source capability slot index.
    /// @return True when dstSlot was empty and copy succeeded.
    constexpr bool copy(uint32_t dstSlot, const CNode& srcNode, uint32_t srcSlot) noexcept
    {
        const Capability* src = srcNode.lookup(srcSlot);
        if (src == nullptr)
            return false;
        return insert(dstSlot, *src);
    }

    /// @brief Clear a populated capability slot back to the Null state.
    /// @param slot Zero-based capability slot index.
    /// @return True when a valid capability was cleared, or false when empty or out of bounds.
    constexpr bool revoke(uint32_t slot) noexcept
    {
        if ((slot >= kCNodeSlots) || !m_slots[slot].isValid())
            return false;
        const Capability empty { };
        m_slots[slot] = empty;
        return true;
    }

    /// @brief Count the number of valid capabilities currently stored in this CNode.
    /// @return Count of occupied capability slots.
    constexpr size_t usedCount() const noexcept
    {
        size_t count = 0U;
        for (size_t i = 0U; i < kCNodeSlots; ++i) {
            if (m_slots[i].isValid())
                ++count;
        }
        return count;
    }

private:
    /// @brief Fixed array of capability slots indexed by Ring-3 handle number.
    Capability m_slots[kCNodeSlots] { };
};

/// @brief Number of inline 64-bit payload registers carried inside one IpcMessage.
inline constexpr size_t kIpcRegisterCount = 4U;

/// @brief Register-carried synchronous Inter-Process Communication (IPC) payload.
struct IpcMessage {
    /// @brief Operation tag or protocol opcode defined by user servers.
    uint64_t label { 0ULL };
    /// @brief Kernel-stamped capability badge identifying the sending client.
    uint64_t badge { 0ULL };
    /// @brief Inline 64-bit message argument or return registers.
    uint64_t regs[kIpcRegisterCount] { };
    /// @brief Kernel-stamped thread identifier of the sending thread.
    uint64_t senderTid { 0ULL };
    /// @brief Kernel-stamped thread-group identifier of the sending process.
    uint64_t senderTgid { 0ULL };
    /// @brief Optional source capability slot in the sender CNode to delegate.
    uint32_t transferCapSlot { kInvalidCapSlot };
    /// @brief Destination capability slot in the receiver CNode when delegating a handle.
    uint32_t recvCapSlot { kInvalidCapSlot };
};

} // namespace victorios::ipc
