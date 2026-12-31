#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Userspace allocator pointer masking, guard checks, and delayed-free quarantine rings.
namespace victorios::libc {

/// @brief Bounded capacity of the userspace delayed-free quarantine ring.
/// @satisfies VICTORIOS-MM-004-02
inline constexpr size_t kUserQuarantineCapacity = 32U;

/// @brief Bounded `FIFO` quarantine ring delaying reuse of freed userspace chunks.
/// @satisfies VICTORIOS-MM-004-02
struct UserQuarantineRing {
    /// @brief Queued freed chunk pointers awaiting delayed reclamation.
    uintptr_t entries[kUserQuarantineCapacity] {};
    /// @brief Oldest occupied slot index.
    size_t head { 0U };
    /// @brief Next write slot index.
    size_t tail { 0U };
    /// @brief Current count of quarantined entries in `[0, kUserQuarantineCapacity]`.
    size_t count { 0U };

    /// @brief Reset all quarantine entries to zero.
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < kUserQuarantineCapacity; ++i) {
            entries[i] = 0U;
        }
        head  = 0U;
        tail  = 0U;
        count = 0U;
    }

    /// @brief Push a newly freed address into the quarantine ring, returning any evicted address.
    /// @param addr Freed chunk address (must be non-zero).
    /// @param evictedOut Output address evicted when the ring is full, or `0`.
    /// @return True when pushed cleanly, or false on zero address.
    constexpr bool push(uintptr_t addr, uintptr_t& evictedOut) noexcept
    {
        evictedOut = 0U;
        if (addr == 0U) {
            return false;
        }
        if (count == kUserQuarantineCapacity) {
            evictedOut    = entries[head];
            entries[head] = 0U;
            head          = (head + 1U) % kUserQuarantineCapacity;
            --count;
        }
        entries[tail] = addr;
        tail          = (tail + 1U) % kUserQuarantineCapacity;
        ++count;
        return true;
    }

    /// @brief Pop the oldest quarantined chunk address for final reclamation.
    /// @param addrOut Output oldest address, or `0` when empty.
    /// @return True when an entry was drained.
    constexpr bool drain(uintptr_t& addrOut) noexcept
    {
        addrOut = 0U;
        if (count == 0U) {
            return false;
        }
        addrOut       = entries[head];
        entries[head] = 0U;
        head          = (head + 1U) % kUserQuarantineCapacity;
        --count;
        return true;
    }
};

/// @brief Mask or unmask a userspace freelist pointer using `SipHash-2-4` over `slotAddr`.
/// @param nextPtr Raw or masked next-chunk pointer value.
/// @param key 16-byte secret `SipHash-2-4` key (nullable returns `nextPtr` unchanged).
/// @param slotAddr Address of the freelist slot holding the pointer.
/// @return Involution-masked pointer value.
/// @satisfies VICTORIOS-MM-004-02
inline uintptr_t maskUserNextPtr(uintptr_t nextPtr, const uint8_t key[16], uintptr_t slotAddr) noexcept
{
    if (key == nullptr) {
        return nextPtr;
    }
    uint8_t msg[8] {};
    const uint64_t s = static_cast<uint64_t>(slotAddr);
    for (size_t b = 0U; b < 8U; ++b) {
        msg[b] = static_cast<uint8_t>((s >> (b * 8U)) & 0xFFU);
    }
    const uint64_t pad = victorios::crypto::sipHash24(key, victorios::types::Span<const uint8_t>(msg, sizeof(msg)));
    return nextPtr ^ static_cast<uintptr_t>(pad);
}

/// @brief Verify a userspace chunk guard canary against its expected secret value.
/// @param canary Observed chunk guard canary.
/// @param expected Expected secret canary value.
/// @return True when both values match exactly.
/// @satisfies VICTORIOS-MM-004-02
constexpr bool verifyUserChunkGuard(uint64_t canary, uint64_t expected) noexcept
{
    return (expected != 0ULL) && (canary == expected);
}

/// @brief Choose a bounded pseudo-randomised slot index in `[0, slotCount)`.
/// @param entropy Per-request entropy word.
/// @param slotCount Total available slot count.
/// @return Selected index in `[0, slotCount)`, or `0` when `slotCount == 0`.
/// @satisfies VICTORIOS-MM-004-02
constexpr size_t allocRandomSlot(uint64_t entropy, size_t slotCount) noexcept
{
    if (slotCount == 0U) {
        return 0U;
    }
    return static_cast<size_t>(entropy % static_cast<uint64_t>(slotCount));
}

} // namespace victorios::libc
