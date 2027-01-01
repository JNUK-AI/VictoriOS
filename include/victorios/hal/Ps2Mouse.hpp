#pragma once

#include "victorios/hal/InputEvent.hpp"
#include "victorios/hal/Ps2Keyboard.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::hal {

/// @brief Required framing sync bit (`bit 3`) in byte `0` of every `PS/2` mouse packet.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint8_t kPs2MouseSyncBit = 0x08U;

/// @brief `i8042` command enabling the auxiliary `PS/2` mouse port.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint8_t kPs2CmdEnableAux = 0xA8U;

/// @brief `i8042` command prefix routing the next data byte to the auxiliary port.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint8_t kPs2CmdWriteAux = 0xD4U;

/// @brief `PS/2` mouse command resetting defaults.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint8_t kPs2MouseCmdDefaults = 0xF6U;

/// @brief `PS/2` mouse command enabling packet reporting.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint8_t kPs2MouseCmdEnable = 0xF4U;

/// @brief `PS/2` mouse command setting the report sample rate.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint8_t kPs2MouseCmdSetRate = 0xF3U;

/// @brief `PS/2` mouse command querying the device identifier byte.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint8_t kPs2MouseCmdGetId = 0xF2U;

/// @brief Controller status bit indicating input buffer full.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint8_t kPs2StatusInputFull = 0x02U;

/// @brief Maximum bounded port-polling iterations during auxiliary initialisation.
/// @satisfies VICTORIOS-CORE-003-02
inline constexpr uint32_t kPs2MouseMaxWaitPolls = 64U;

/// @brief Capacity of the internal decoded event staging ring per mouse packet burst.
/// @satisfies VICTORIOS-CORE-003-11
inline constexpr size_t kPs2MouseEventRingCap = 16U;

/// @brief Pure `PS/2` standard (`3`-byte) and `IntelliMouse` (`4`-byte) packet decoder.
/// @satisfies VICTORIOS-CORE-003-11
class Ps2MouseDecoder {
public:
    /// @brief Construct a reset `PS/2` mouse decoder.
    constexpr Ps2MouseDecoder() noexcept = default;

    /// @brief Clear framing, button state, counters, and staged events.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr void reset() noexcept
    {
        m_pktIndex    = 0U;
        m_buttons     = 0U;
        m_hasWheel    = false;
        m_packetCount = 0ULL;
        m_resyncCount = 0ULL;
        m_head        = 0U;
        m_tail        = 0U;
        m_count       = 0U;
        for (size_t i = 0U; i < 4U; ++i)
            m_packet[i] = 0U;
    }

    /// @brief Enable or disable `4`-byte `IntelliMouse` scroll-wheel packet decoding.
    /// @param enabled True when device ID `0x03` or `0x04` was negotiated.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr void setHasWheel(bool enabled) noexcept
    {
        m_hasWheel = enabled;
        m_pktIndex = 0U;
    }

    /// @brief Return true when `4`-byte scroll-wheel packets are active.
    /// @return Wheel negotiation state.
    constexpr bool hasWheel() const noexcept
    {
        return m_hasWheel;
    }

    /// @brief Return the current latched button bitmask (`bit 0` left, `bit 1` right, `bit 2` middle).
    /// @return Three-bit button state mask.
    constexpr uint8_t buttons() const noexcept
    {
        return m_buttons;
    }

    /// @brief Return total complete mouse packets decoded.
    /// @return Monotonic packet counter.
    constexpr uint64_t packetCount() const noexcept
    {
        return m_packetCount;
    }

    /// @brief Return total unaligned leading bytes discarded during resynchronisation.
    /// @return Monotonic resynchronisation counter.
    constexpr uint64_t resyncCount() const noexcept
    {
        return m_resyncCount;
    }

    /// @brief Return true when decoded mouse events wait in the staging ring.
    /// @return Non-empty event flag.
    constexpr bool hasEvents() const noexcept
    {
        return m_count > 0U;
    }

    /// @brief Feed one raw byte read from the auxiliary `PS/2` data port.
    /// @param byte Raw byte from `i8042` data port `0x60`.
    /// @param timestampTicks Optional monotonic tick timestamp attached to emitted events.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr void feedByte(uint8_t byte, uint64_t timestampTicks = 0ULL) noexcept
    {
        const uint32_t b = static_cast<uint32_t>(byte);
        if ((m_pktIndex == 0U) && ((b & static_cast<uint32_t>(kPs2MouseSyncBit)) == 0U)) {
            ++m_resyncCount;
            return;
        }
        m_packet[m_pktIndex++] = byte;
        const size_t pktSize   = m_hasWheel ? 4U : 3U;
        if (m_pktIndex < pktSize)
            return;
        m_pktIndex = 0U;
        decodePacket(timestampTicks);
    }

    /// @brief Pop one decoded `InputEvent` from the internal staging ring.
    /// @param outEvent Destination record populated on success.
    /// @return True when an event was returned, or false when empty.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr bool tryPopEvent(InputEvent& outEvent) noexcept
    {
        if (m_count == 0U)
            return false;
        outEvent = m_events[m_head];
        m_head   = (m_head + 1U) % kPs2MouseEventRingCap;
        --m_count;
        return true;
    }

private:
    /// @brief Push one event into the bounded staging ring, overwriting the oldest entry when full.
    /// @param ev Decoded input event.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr void pushEvent(const InputEvent& ev) noexcept
    {
        if (m_count == kPs2MouseEventRingCap) {
            m_head = (m_head + 1U) % kPs2MouseEventRingCap;
            --m_count;
        }
        m_events[m_tail] = ev;
        m_tail           = (m_tail + 1U) % kPs2MouseEventRingCap;
        ++m_count;
    }

    /// @brief Decode a signed 9-bit `PS/2` axis delta with overflow clamping to `[-255, 255]`.
    /// @param raw Unsigned axis magnitude byte.
    /// @param negative True when the packet sign bit is set.
    /// @param overflow True when the packet overflow bit is set.
    /// @return Clamped signed relative motion delta.
    static constexpr int32_t decodeAxisDelta(uint8_t raw, bool negative, bool overflow) noexcept
    {
        if (overflow)
            return negative ? -255 : 255;
        const int32_t value = static_cast<int32_t>(raw) - (negative ? 256 : 0);
        if (value < -255)
            return -255;
        return value > 255 ? 255 : value;
    }

    /// @brief Emit key press/release events for any button state transitions.
    /// @param newButtons Masked three-bit button state from packet byte `0`.
    /// @param ticks Timestamp attached to emitted events.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr void emitButtonTransitions(uint8_t newButtons, uint64_t ticks) noexcept
    {
        static constexpr uint16_t kCodes[3] = { kBtnLeft, kBtnRight, kBtnMiddle };
        const uint32_t prev                 = static_cast<uint32_t>(m_buttons);
        const uint32_t cur                  = static_cast<uint32_t>(newButtons);
        const uint32_t diff                 = prev ^ cur;
        for (uint32_t i = 0U; i < 3U; ++i) {
            const uint32_t bit = 1U << i;
            if ((diff & bit) != 0U) {
                const int32_t val = (cur & bit) != 0U ? kKeyPress : kKeyRelease;
                pushEvent(InputEvent { ticks, static_cast<uint16_t>(InputEventType::Key), kCodes[i], val });
            }
        }
        m_buttons = newButtons;
    }

    /// @brief Decode one complete `3`-byte or `4`-byte packet into button and motion events.
    /// @param ticks Timestamp attached to emitted events.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates decoder state
    constexpr void decodePacket(uint64_t ticks) noexcept
    {
        ++m_packetCount;
        const uint32_t b0      = static_cast<uint32_t>(m_packet[0]);
        const uint8_t nextBtns = static_cast<uint8_t>(b0 & 0x07U);
        emitButtonTransitions(nextBtns, ticks);

        const int32_t dx = decodeAxisDelta(m_packet[1], (b0 & 0x10U) != 0U, (b0 & 0x40U) != 0U);
        const int32_t dy = -decodeAxisDelta(m_packet[2], (b0 & 0x20U) != 0U, (b0 & 0x80U) != 0U);
        if (dx != 0)
            pushEvent(InputEvent { ticks, static_cast<uint16_t>(InputEventType::Rel), kRelX, dx });
        if (dy != 0)
            pushEvent(InputEvent { ticks, static_cast<uint16_t>(InputEventType::Rel), kRelY, dy });
        if (m_hasWheel) {
            const uint32_t rawZ = static_cast<uint32_t>(m_packet[3]) & 0x0FU;
            const int32_t wheel = (rawZ >= 8U) ? (static_cast<int32_t>(rawZ) - 16) : static_cast<int32_t>(rawZ);
            if (wheel != 0)
                pushEvent(InputEvent { ticks, static_cast<uint16_t>(InputEventType::Rel), kRelWheel, wheel });
        }
    }

    /// @brief Accumulated packet bytes.
    uint8_t m_packet[4] {};
    /// @brief Current write index inside `m_packet`.
    size_t m_pktIndex { 0U };
    /// @brief Previous latched three-bit button state.
    uint8_t m_buttons { 0U };
    /// @brief True when `4`-byte `IntelliMouse` scroll-wheel packets are enabled.
    bool m_hasWheel { false };
    /// @brief Total decoded mouse packets.
    uint64_t m_packetCount { 0ULL };
    /// @brief Total unaligned bytes dropped during framing recovery.
    uint64_t m_resyncCount { 0ULL };
    /// @brief Staging ring buffer for emitted input events.
    InputEvent m_events[kPs2MouseEventRingCap] {};
    /// @brief Staging ring read cursor.
    size_t m_head { 0U };
    /// @brief Staging ring write cursor.
    size_t m_tail { 0U };
    /// @brief Valid event count in the staging ring.
    size_t m_count { 0U };
};

/// @brief Auxiliary `i8042` `PS/2` mouse driver parameterised over `PortIoDevice`.
/// @tparam Io Port `I/O` backend satisfying `PortIoDevice`.
/// @satisfies VICTORIOS-CORE-003-11
template <PortIoDevice Io> class Ps2Mouse {
public:
    /// @brief Enable auxiliary port, negotiate `IntelliMouse` wheel ID, and start reporting.
    /// @return True when the auxiliary device responded cleanly.
    bool initialize() noexcept
    {
        m_decoder.reset();
        const uint8_t initialStatus = Io::readByte(kPs2StatusPort);
        if (initialStatus == 0xFFU)
            return false;
        if (!waitInputReady())
            return false;
        Io::writeByte(kPs2StatusPort, kPs2CmdEnableAux);
        if (!writeAuxCommand(kPs2MouseCmdDefaults))
            return false;
        negotiateIntelliMouse();
        return writeAuxCommand(kPs2MouseCmdEnable);
    }

    /// @brief Feed one auxiliary mouse byte read by a multiplexed `i8042` poller.
    /// @param byte Raw byte from `PS/2` data port `0x60` when `kPs2StatusAuxData` is set.
    /// @param timestampTicks Monotonic tick timestamp attached to emitted events.
    void feedAuxByte(uint8_t byte, uint64_t timestampTicks = 0ULL) noexcept
    {
        m_decoder.feedByte(byte, timestampTicks);
    }

    /// @brief Pop one decoded mouse `InputEvent` when available.
    /// @param outEvent Destination record populated when available.
    /// @return True when an event was returned.
    bool tryPopEvent(InputEvent& outEvent) noexcept
    {
        return m_decoder.tryPopEvent(outEvent);
    }

    /// @brief Return true when scroll-wheel (`4`-byte) mode was negotiated.
    /// @return Wheel negotiation state.
    bool hasWheel() const noexcept
    {
        return m_decoder.hasWheel();
    }

    /// @brief Return total decoded mouse packets.
    /// @return Packet counter.
    uint64_t packetCount() const noexcept
    {
        return m_decoder.packetCount();
    }

    /// @brief Return total dropped framing bytes.
    /// @return Resynchronisation counter.
    uint64_t resyncCount() const noexcept
    {
        return m_decoder.resyncCount();
    }

private:
    /// @brief Spin within bounded iterations until the `i8042` input buffer is clear.
    /// @return True when ready to accept a command or data byte.
    static bool waitInputReady() noexcept
    {
        for (uint32_t i = 0U; i < kPs2MouseMaxWaitPolls; ++i) {
            const uint32_t status = static_cast<uint32_t>(Io::readByte(kPs2StatusPort));
            if ((status & static_cast<uint32_t>(kPs2StatusInputFull)) == 0U)
                return true;
        }
        return false;
    }

    /// @brief Read one auxiliary byte from `0x60` requiring `STATUS.AUXB` (`0x20`).
    /// @param outByte Destination byte populated on success.
    /// @return True when an auxiliary byte was read before timeout.
    static bool waitReadData(uint8_t& outByte) noexcept
    {
        for (uint32_t i = 0U; i < kPs2MouseMaxWaitPolls; ++i) {
            const uint32_t status = static_cast<uint32_t>(Io::readByte(kPs2StatusPort));
            if (((status & static_cast<uint32_t>(kPs2StatusOutputFull)) != 0U)
                && ((status & static_cast<uint32_t>(kPs2StatusAuxData)) != 0U)) {
                outByte = Io::readByte(kPs2DataPort);
                return true;
            }
        }
        return false;
    }

    /// @brief Write one auxiliary command byte and require `0xFA` `ACK` response.
    /// @param cmd Command byte sent via `0xD4` prefix.
    /// @return True when `0xFA` arrived before timeout.
    static bool writeAuxCommand(uint8_t cmd) noexcept
    {
        if (!waitInputReady())
            return false;
        Io::writeByte(kPs2StatusPort, kPs2CmdWriteAux);
        if (!waitInputReady())
            return false;
        Io::writeByte(kPs2DataPort, cmd);
        uint8_t ack = 0U;
        return waitReadData(ack) && (ack == 0xFAU);
    }

    /// @brief Set the auxiliary mouse report rate via `0xF3`.
    /// @param rate Sample rate in samples per second (`Hz`).
    /// @return True when acknowledged.
    static bool setSampleRate(uint8_t rate) noexcept
    {
        return writeAuxCommand(kPs2MouseCmdSetRate) && writeAuxCommand(rate);
    }

    /// @brief Run the `IntelliMouse` magic sample-rate sequence (`200`, `100`, `80`) and read device ID.
    void negotiateIntelliMouse() noexcept
    {
        if (!setSampleRate(200U) || !setSampleRate(100U) || !setSampleRate(80U))
            return;
        if (!writeAuxCommand(kPs2MouseCmdGetId))
            return;
        uint8_t devId = 0U;
        if (waitReadData(devId) && ((devId == 0x03U) || (devId == 0x04U)))
            m_decoder.setHasWheel(true);
    }

    /// @brief Pure framing, button, motion, and wheel decoder instance.
    Ps2MouseDecoder m_decoder {};
};

} // namespace victorios::hal
