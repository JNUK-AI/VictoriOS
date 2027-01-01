#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/Capability.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::ipc {

/// @brief Fixed slot count per root capability table (CNode).
inline constexpr size_t kCNodeSlots = 216U;

/// @brief Re-exported sentinel capability slot index representing no capability transfer.
using victorios::abi::kInvalidCapSlot;

/// @brief Maximum bounded retry iterations for a lock-free `CNode` seqlock slot read.
inline constexpr uint32_t kCNodeMaxReadRetries = 8U;

/// @brief Fixed-capacity capability node storing per-process kernel object handles.
/// @satisfies VICTORIOS-IPC-001-02
class CNode final : public victorios::abi::CNodeTag {
public:
    /// @brief Callback invoked when a capability is duplicated (`+1`) or revoked (`-1`).
    using CapLifecycleHook = void (*)(const Capability& cap, int32_t delta) noexcept;

    /// @brief Construct an empty CNode with all capability slots initialised to Null.
    constexpr CNode() noexcept = default;

    /// @brief Return the global capability lifecycle hook pointer slot.
    /// @return Mutable reference to the registered lifecycle callback, or `nullptr`.
    static CapLifecycleHook& lifecycleHook() noexcept
    {
        static CapLifecycleHook hook = nullptr;
        return hook;
    }

    /// @brief Insert a valid capability into an unoccupied slot.
    /// @param slot Zero-based slot index smaller than kCNodeSlots.
    /// @param cap Valid Capability descriptor to store.
    /// @return True on success, or false when slot is out of range, occupied, or cap is invalid.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates CNode seqlock via atomic builtin
    bool insert(uint32_t slot, const Capability& cap) noexcept
    {
        if ((slot >= kCNodeSlots) || !cap.isValid() || m_slots[slot].isValid())
            return false;
        writeBegin();
        m_slots[slot] = cap;
        writeEnd();
        return true;
    }

    /// @brief Return the current seqlock generation counter for lock-free snapshot readers.
    /// @return Monotonic sequence counter (odd while a writer modifies a slot).
    uint32_t writeSequence() const noexcept
    {
        return __atomic_load_n(&m_writeSeq, __ATOMIC_ACQUIRE);
    }

    /// @brief Read a consistent copy of `slot` without acquiring `cnodeLock`.
    /// @param slot Zero-based capability slot index.
    /// @param outCap Destination capability copy populated on success.
    /// @return True when a tear-free snapshot was read, or false after concurrent writer retries.
    bool tryReadSlotSnapshot(uint32_t slot, Capability& outCap) const noexcept
    {
        if (slot >= kCNodeSlots) {
            outCap.reset();
            return true;
        }
        for (uint32_t attempt = 0U; attempt < kCNodeMaxReadRetries; ++attempt) {
            const uint32_t seq0 = __atomic_load_n(&m_writeSeq, __ATOMIC_ACQUIRE);
            if ((seq0 & 1U) != 0U)
                continue;
            Capability snap {};
            snap.copyFrom(m_slots[slot]);
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            const uint32_t seq1 = __atomic_load_n(&m_writeSeq, __ATOMIC_RELAXED);
            if (seq0 == seq1) {
                outCap.copyFrom(snap);
                return true;
            }
        }
        return false;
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
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates CNode seqlock via atomic builtin
    bool mint(uint32_t dstSlot, const CNode& srcNode, uint32_t srcSlot, uint32_t rightsMask, uint64_t badge) noexcept
    {
        const Capability* src = srcNode.lookup(srcSlot);
        if (src == nullptr)
            return false;
        const Capability derived = src->mint(rightsMask, badge);
        if (!insert(dstSlot, derived))
            return false;
        if (lifecycleHook() != nullptr)
            lifecycleHook()(derived, 1);
        return true;
    }

    /// @brief Copy a valid capability from srcNode[srcSlot] into dstSlot without changing rights or badge.
    /// @param dstSlot Destination slot index in this CNode.
    /// @param srcNode Source capability node containing srcSlot.
    /// @param srcSlot Source capability slot index.
    /// @return True when dstSlot was empty and copy succeeded.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates CNode seqlock via atomic builtin
    bool copy(uint32_t dstSlot, const CNode& srcNode, uint32_t srcSlot) noexcept
    {
        const Capability* src = srcNode.lookup(srcSlot);
        if (src == nullptr)
            return false;
        if (!insert(dstSlot, *src))
            return false;
        if (lifecycleHook() != nullptr)
            lifecycleHook()(*src, 1);
        return true;
    }

    /// @brief Clear a populated capability slot back to the Null state.
    /// @param slot Zero-based capability slot index.
    /// @return True when a valid capability was cleared, or false when empty or out of bounds.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates CNode seqlock via atomic builtin
    bool revoke(uint32_t slot) noexcept
    {
        if ((slot >= kCNodeSlots) || !m_slots[slot].isValid())
            return false;
        const Capability oldCap = m_slots[slot];
        const Capability empty {};
        writeBegin();
        m_slots[slot] = empty;
        writeEnd();
        if (lifecycleHook() != nullptr)
            lifecycleHook()(oldCap, -1);
        return true;
    }

    /// @brief Revoke every occupied capability slot in this table.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates CNode seqlock via atomic builtin
    void revokeAll() noexcept
    {
        for (uint32_t slot = 0U; slot < static_cast<uint32_t>(kCNodeSlots); ++slot) {
            if (m_slots[slot].isValid()) {
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - slot validated immediately above
                (void)revoke(slot);
            }
        }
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
    /// @brief Open a seqlock write window by advancing `m_writeSeq` to an odd value.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates CNode seqlock via atomic builtin
    void writeBegin() noexcept
    {
        const uint32_t cur = __atomic_load_n(&m_writeSeq, __ATOMIC_RELAXED);
        __atomic_store_n(&m_writeSeq, cur + 1U, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_RELEASE);
    }

    /// @brief Close a seqlock write window by advancing `m_writeSeq` to an even value.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates CNode seqlock via atomic builtin
    void writeEnd() noexcept
    {
        __atomic_thread_fence(__ATOMIC_RELEASE);
        const uint32_t cur = __atomic_load_n(&m_writeSeq, __ATOMIC_RELAXED);
        __atomic_store_n(&m_writeSeq, cur + 1U, __ATOMIC_RELEASE);
    }

    /// @brief Fixed array of capability slots indexed by Ring-3 handle number.
    Capability m_slots[kCNodeSlots] {};
    /// @brief Seqlock generation counter incremented before and after slot mutations.
    uint32_t m_writeSeq { 0U };
};

/// @brief Re-exported inline register count carried inside one `IpcMessage`.
using victorios::abi::kIpcRegisterCount;

/// @brief Re-exported synchronous Inter-Process Communication (IPC) payload struct.
using victorios::abi::IpcMessage;

/// @brief Recover a mutable `CNode*` from the ABI tag pointer stored in a thread control block.
/// @param tag Tag pointer originating from a `CNode` instance, or `nullptr`.
/// @return Typed `CNode*`, or `nullptr`.
/// @satisfies VICTORIOS-IPC-001-02
constexpr CNode* asCNode(victorios::abi::CNodeTag* tag) noexcept
{
    return static_cast<CNode*>(tag);
}

/// @brief Recover an immutable `const CNode*` from the ABI tag pointer stored in a thread control block.
/// @param tag Tag pointer originating from a `CNode` instance, or `nullptr`.
/// @return Typed `const CNode*`, or `nullptr`.
/// @satisfies VICTORIOS-IPC-001-02
constexpr const CNode* asCNode(const victorios::abi::CNodeTag* tag) noexcept
{
    return static_cast<const CNode*>(tag);
}

} // namespace victorios::ipc
