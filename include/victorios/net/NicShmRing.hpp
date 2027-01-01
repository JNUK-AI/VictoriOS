#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Bounded shared-memory ring isolating `e1000` `DMA` frames from protocol parsers.
namespace victorios::net {

/// @brief Number of frame slots in one lock-free `SPSC` `NIC` shared-memory ring.
/// @satisfies VICTORIOS-FW-001-01
inline constexpr uint32_t kNicShmRingSlots = 64U;

/// @brief Maximum Ethernet frame byte capacity stored per ring slot.
/// @satisfies VICTORIOS-FW-001-01
inline constexpr uint32_t kNicShmMaxFrameBytes = 1536U;

/// @brief Single fixed-size frame descriptor inside `NicShmRingBuffer`.
/// @tparam kMaxFrameBytes Maximum frame capacity in bytes.
/// @satisfies VICTORIOS-FW-001-01
template <uint32_t kMaxFrameBytes> struct NicShmSlot {
    /// @brief Valid frame length in bytes (`<= kMaxFrameBytes`).
    uint32_t length { 0U };
    /// @brief Status flags (`0` empty, `1` occupied).
    uint32_t flags { 0U };
    /// @brief Raw Ethernet frame bytes.
    uint8_t data[kMaxFrameBytes] {};
};

/// @brief Lock-free single-producer single-consumer frame ring shared by `nicdrv.elf` and `net.elf`.
/// @tparam kSlots Power-of-two number of frame slots (`>= 2`).
/// @tparam kMaxFrameBytes Maximum frame capacity in bytes (`>= 1`).
/// @satisfies VICTORIOS-FW-001-01
template <uint32_t kSlots, uint32_t kMaxFrameBytes> struct NicShmRingBuffer {
    static_assert((kSlots >= 2U) && ((kSlots & (kSlots - 1U)) == 0U));
    static_assert(kMaxFrameBytes >= 1U);

    /// @brief Producer cursor incremented with release ordering.
    uint32_t head { 0U };
    /// @brief Consumer cursor incremented with release ordering.
    uint32_t tail { 0U };
    /// @brief Count of dropped frames due to full ring or invalid length.
    uint32_t dropCount { 0U };
    /// @brief Fixed ring slots.
    NicShmSlot<kMaxFrameBytes> slots[kSlots] {};

    /// @brief Return true when `head`, `tail`, and `length` lie within bounded ring limits.
    /// @param headIdx Candidate producer index.
    /// @param tailIdx Candidate consumer index.
    /// @param frameLen Candidate frame byte length.
    /// @return True when all indices and length are valid.
    static constexpr bool isBounded(uint32_t headIdx, uint32_t tailIdx, uint32_t frameLen) noexcept
    {
        return (headIdx < kSlots) && (tailIdx < kSlots) && (frameLen <= kMaxFrameBytes);
    }
};

/// @brief Production `64`-slot Ethernet shared-memory ring shared by `nicdrv.elf` and `net.elf`.
/// @satisfies VICTORIOS-FW-001-01
using NicShmRingHeader = NicShmRingBuffer<kNicShmRingSlots, kNicShmMaxFrameBytes>;

/// @brief Validate descriptor cursor indices and frame byte length against ring ceilings.
/// @tparam kSlots Power-of-two slot count of `ring`.
/// @tparam kMaxFrameBytes Maximum frame capacity per slot of `ring`.
/// @param ring Target shared-memory ring header.
/// @param frameLen Candidate frame length in bytes.
/// @return True when ring cursors and `frameLen` satisfy static bounds.
/// @satisfies VICTORIOS-FW-001-01
template <uint32_t kSlots, uint32_t kMaxFrameBytes>
inline bool validateSlotBounds(const NicShmRingBuffer<kSlots, kMaxFrameBytes>& ring, uint32_t frameLen) noexcept
{
    const uint32_t head = __atomic_load_n(&ring.head, __ATOMIC_ACQUIRE);
    const uint32_t tail = __atomic_load_n(&ring.tail, __ATOMIC_ACQUIRE);
    return NicShmRingBuffer<kSlots, kMaxFrameBytes>::isBounded(head, tail, frameLen);
}

/// @brief Push one bounded Ethernet frame into `ring` with release publication.
/// @tparam kSlots Power-of-two slot count of `ring`.
/// @tparam kMaxFrameBytes Maximum frame capacity per slot of `ring`.
/// @param ring Mutable shared-memory ring header.
/// @param frame Raw Ethernet frame pointer.
/// @param frameLen Byte length (`1..kMaxFrameBytes`).
/// @return True when enqueued cleanly, or false on full ring or invalid frame.
/// @satisfies VICTORIOS-FW-001-01
template <uint32_t kSlots, uint32_t kMaxFrameBytes>
inline bool ringPushFrame(
    NicShmRingBuffer<kSlots, kMaxFrameBytes>& ring, const uint8_t* frame, uint32_t frameLen) noexcept
{
    const uint32_t head = __atomic_load_n(&ring.head, __ATOMIC_ACQUIRE);
    const uint32_t tail = __atomic_load_n(&ring.tail, __ATOMIC_ACQUIRE);
    if ((frame == nullptr) || (frameLen == 0U)
        || !NicShmRingBuffer<kSlots, kMaxFrameBytes>::isBounded(head, tail, frameLen)) {
        ring.dropCount += 1U;
        return false;
    }
    const uint32_t next = (head + 1U) & (kSlots - 1U);
    if (next == tail) {
        ring.dropCount += 1U;
        return false;
    }
    NicShmSlot<kMaxFrameBytes>& slot = ring.slots[head];
    for (uint32_t i = 0U; i < frameLen; ++i) {
        slot.data[i] = frame[i];
    }
    __atomic_store_n(&slot.length, frameLen, __ATOMIC_RELAXED);
    __atomic_store_n(&slot.flags, 1U, __ATOMIC_RELEASE);
    __atomic_store_n(&ring.head, next, __ATOMIC_RELEASE);
    return true;
}

/// @brief Pop one bounded Ethernet frame from `ring` with acquire observation.
/// @tparam kSlots Power-of-two slot count of `ring`.
/// @tparam kMaxFrameBytes Maximum frame capacity per slot of `ring`.
/// @param ring Mutable shared-memory ring header.
/// @param outBuf Destination frame buffer (capacity `>= outCap`).
/// @param outCap Destination buffer capacity in bytes.
/// @param outLen Output valid frame byte length.
/// @return True when a frame was copied out, or false when empty or corrupt.
/// @satisfies VICTORIOS-FW-001-01
template <uint32_t kSlots, uint32_t kMaxFrameBytes>
inline bool ringPopFrame(
    NicShmRingBuffer<kSlots, kMaxFrameBytes>& ring, uint8_t* outBuf, uint32_t outCap, uint32_t& outLen) noexcept
{
    outLen              = 0U;
    const uint32_t tail = __atomic_load_n(&ring.tail, __ATOMIC_ACQUIRE);
    const uint32_t head = __atomic_load_n(&ring.head, __ATOMIC_ACQUIRE);
    if ((outBuf == nullptr) || (outCap == 0U) || !NicShmRingBuffer<kSlots, kMaxFrameBytes>::isBounded(head, tail, 0U)) {
        return false;
    }
    if (tail == head) {
        return false;
    }
    NicShmSlot<kMaxFrameBytes>& slot = ring.slots[tail];
    const uint32_t n                 = __atomic_load_n(&slot.length, __ATOMIC_ACQUIRE);
    if ((n == 0U) || (n > kMaxFrameBytes) || (n > outCap)) {
        ring.dropCount += 1U;
        __atomic_store_n(&slot.length, 0U, __ATOMIC_RELAXED);
        __atomic_store_n(&slot.flags, 0U, __ATOMIC_RELEASE);
        __atomic_store_n(&ring.tail, (tail + 1U) & (kSlots - 1U), __ATOMIC_RELEASE);
        return false;
    }
    for (uint32_t i = 0U; i < n; ++i) {
        outBuf[i] = slot.data[i];
    }
    __atomic_store_n(&slot.length, 0U, __ATOMIC_RELAXED);
    __atomic_store_n(&slot.flags, 0U, __ATOMIC_RELEASE);
    outLen = n;
    __atomic_store_n(&ring.tail, (tail + 1U) & (kSlots - 1U), __ATOMIC_RELEASE);
    return true;
}

} // namespace victorios::net
