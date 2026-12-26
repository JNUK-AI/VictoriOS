#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::hal {

/// @brief Fixed capacity of the raw input-event ring buffer (`256 * 16 B = 4 kB`).
/// @satisfies VICTORIOS-CORE-003-01
inline constexpr size_t kInputQueueCapacity = 256U;

/// @brief Event category tags stored inside `InputEvent::type`.
/// @satisfies VICTORIOS-CORE-003-01
enum class InputEventType : uint16_t {
    /// @brief Synchronisation marker separating event frames.
    Syn = 0U,
    /// @brief Keyboard key or pointer button state transition.
    Key = 1U,
    /// @brief Relative pointer axis or scroll-wheel delta.
    Rel = 2U
};

/// @brief Key or button release value.
/// @satisfies VICTORIOS-CORE-003-01
inline constexpr int32_t kKeyRelease = 0;

/// @brief Key or button press value.
/// @satisfies VICTORIOS-CORE-003-01
inline constexpr int32_t kKeyPress = 1;

/// @brief High bit distinguishing `0xE0`-prefixed Set 1 extended scancodes.
/// @satisfies VICTORIOS-CORE-003-01
inline constexpr uint16_t kKeyExtendedBit = 0x80U;

/// @brief Primary pointer button code.
/// @satisfies VICTORIOS-CORE-003-01
inline constexpr uint16_t kBtnLeft = 0x110U;

/// @brief Secondary pointer button code.
/// @satisfies VICTORIOS-CORE-003-01
inline constexpr uint16_t kBtnRight = 0x111U;

/// @brief Middle pointer button code.
/// @satisfies VICTORIOS-CORE-003-01
inline constexpr uint16_t kBtnMiddle = 0x112U;

/// @brief Relative horizontal pointer axis code.
/// @satisfies VICTORIOS-CORE-003-01
inline constexpr uint16_t kRelX = 0x00U;

/// @brief Relative vertical pointer axis code.
/// @satisfies VICTORIOS-CORE-003-10
inline constexpr uint16_t kRelY = 0x01U;

/// @brief Relative scroll-wheel axis code.
/// @satisfies VICTORIOS-CORE-003-10
inline constexpr uint16_t kRelWheel = 0x08U;

/// @brief Fixed `16 B` raw input record shared with `/dev/input0`.
/// @satisfies VICTORIOS-CORE-003-10
struct InputEvent {
    /// @brief Monotonic tick timestamp recorded at event capture.
    uint64_t timestampTicks { 0ULL };
    /// @brief Event category matching `InputEventType`.
    uint16_t type { 0U };
    /// @brief Set 1 key code, button code, or relative axis identifier.
    uint16_t code { 0U };
    /// @brief Key state (`0`/`1`) or signed relative delta value.
    int32_t value { 0 };
};

static_assert(sizeof(InputEvent) == 16U, "InputEvent must be exactly 16 bytes");

/// @brief Bounded `256`-entry first-in, first-out ring buffer for raw input events.
/// @satisfies VICTORIOS-CORE-003-10
class InputEventQueue {
public:
    /// @brief Construct an empty input-event ring buffer.
    constexpr InputEventQueue() noexcept = default;

    /// @brief Clear all queued events and reset drop counters.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates queue storage
    constexpr void reset() noexcept
    {
        m_head         = 0U;
        m_tail         = 0U;
        m_count        = 0U;
        m_droppedCount = 0ULL;
    }

    /// @brief Append one event, dropping the oldest record when the ring is full.
    /// @param ev Input event record to enqueue.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates queue storage
    constexpr void push(const InputEvent& ev) noexcept
    {
        if (m_count == kInputQueueCapacity) {
            m_head = (m_head + 1U) % kInputQueueCapacity;
            --m_count;
            ++m_droppedCount;
        }
        m_events[m_tail] = ev;
        m_tail           = (m_tail + 1U) % kInputQueueCapacity;
        ++m_count;
    }

    /// @brief Remove the oldest queued event into `outEvent`.
    /// @param outEvent Destination record populated when non-empty.
    /// @return True when an event was dequeued, or false when empty.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates queue storage
    constexpr bool tryPop(InputEvent& outEvent) noexcept
    {
        if (m_count == 0U)
            return false;
        outEvent = m_events[m_head];
        m_head   = (m_head + 1U) % kInputQueueCapacity;
        --m_count;
        return true;
    }

    /// @brief Return the number of events currently stored in the ring.
    /// @return Event count in `[0, kInputQueueCapacity]`.
    constexpr size_t count() const noexcept
    {
        return m_count;
    }

    /// @brief Return true when no events wait in the ring.
    /// @return Empty state flag.
    constexpr bool isEmpty() const noexcept
    {
        return m_count == 0U;
    }

    /// @brief Return true when the ring holds `kInputQueueCapacity` events.
    /// @return Full state flag.
    constexpr bool isFull() const noexcept
    {
        return m_count == kInputQueueCapacity;
    }

    /// @brief Return the count of oldest events evicted on overflow.
    /// @return Monotonic drop counter.
    constexpr uint64_t droppedCount() const noexcept
    {
        return m_droppedCount;
    }

private:
    /// @brief Static `4 kB` backing array of `16 B` input event records.
    InputEvent m_events[kInputQueueCapacity] {};
    /// @brief Index of the oldest unread event.
    size_t m_head { 0U };
    /// @brief Index where the next event writes.
    size_t m_tail { 0U };
    /// @brief Active number of unread events in the ring.
    size_t m_count { 0U };
    /// @brief Number of oldest events overwritten while full.
    uint64_t m_droppedCount { 0ULL };
};

} // namespace victorios::hal
