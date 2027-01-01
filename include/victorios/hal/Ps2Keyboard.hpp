#pragma once

#include "victorios/hal/PortIo.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stdint.h>

namespace victorios::hal {

/// @brief `i8042` `PS/2` controller data `I/O` port (`0x60`).
/// @satisfies VICTORIOS-VTY-003-04
inline constexpr uint16_t kPs2DataPort = 0x0060U;

/// @brief `i8042` `PS/2` controller status and command `I/O` port (`0x64`).
/// @satisfies VICTORIOS-VTY-003-04
inline constexpr uint16_t kPs2StatusPort = 0x0064U;

/// @brief Status bit indicating an unread byte sits in the `i8042` output buffer.
inline constexpr uint8_t kPs2StatusOutputFull = 0x01U;

/// @brief Status bit indicating the queued byte originated from the auxiliary mouse port.
inline constexpr uint8_t kPs2StatusAuxData = 0x20U;

/// @brief Maximum hardware bytes drained per single `pollHardware()` call.
inline constexpr uint32_t kPs2MaxPollBurst = 32U;

/// @brief Capacity of the decoded `ASCII`/`VT100` keyboard ring buffer in bytes.
inline constexpr uint32_t kPs2QueueCapacity = 128U;

/// @brief Non-extended Set 1 make scancode emitted by `QEMU` `keycodemapdb` for `F23`.
/// @satisfies VICTORIOS-VTY-003-04
inline constexpr uint8_t kPs2ScancodeF23Qemu = 0x6DU;

/// @brief Non-extended Set 1 make scancode for `F23` emitted by the Copilot key (`atkbd`).
/// @satisfies VICTORIOS-VTY-003-04
inline constexpr uint8_t kPs2ScancodeF23 = 0x6EU;

// clang-format off
/// @brief Unshifted UK `ISO` `QWERTY` Set 1 scancode lookup table (`0x00..0x7F`).
inline constexpr char kUkSet1Unshifted[128] = {
    0, '\x1b', '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b', '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0, 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '#', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ', 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, '7', '8', '9', '-', '4', '5', '6', '+', '1',
    '2', '3', '0', '.', 0, 0, '\\', 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

/// @brief Shifted UK `ISO` `QWERTY` Set 1 scancode lookup table (`0x00..0x7F`).
inline constexpr char kUkSet1Shifted[128] = {
    0, '\x1b', '!', '"', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b', '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '@', '~', 0, '~', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ', 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, '7', '8', '9', '-', '4', '5', '6', '+', '1',
    '2', '3', '0', '.', 0, 0, '|', 0, 0, 0, 0, 0, 0, 0, 0, 0,
};
// clang-format on

/// @brief Entry mapping one `0xE0`-prefixed scancode to its `VT100` escape sequence.
/// @satisfies VICTORIOS-VTY-003-04
struct NavKeyMapEntry {
    /// @brief Masked 7-bit extended Set 1 make code.
    uint8_t code;
    /// @brief Null-terminated ASCII or `VT100` byte sequence.
    const char* seq;
};

/// @brief Pure UK `ISO` `QWERTY` Set 1 scancode decoder with bounded queue and Copilot detection.
/// @satisfies VICTORIOS-VTY-003-04
class Ps2ScancodeDecoder {
public:
    /// @brief Reset modifier state, queue contents, and telemetry counters.
    void reset() noexcept
    {
        m_extended       = false;
        m_e1SkipCount    = 0U;
        m_leftShift      = false;
        m_rightShift     = false;
        m_leftCtrl       = false;
        m_rightCtrl      = false;
        m_leftAlt        = false;
        m_leftSuper      = false;
        m_hyperLatched   = false;
        m_capsLock       = false;
        m_copilotPending = false;
        m_head           = 0U;
        m_tail           = 0U;
        m_count          = 0U;
        m_scancodeCount  = 0ULL;
        m_keyCount       = 0ULL;
        m_copilotCount   = 0ULL;
    }

    /// @brief Decode one raw Set 1 scancode byte into the bounded output queue.
    /// @param scancode Raw byte read from `PS/2` data port `0x60`.
    void feedScancode(uint8_t scancode) noexcept
    {
        ++m_scancodeCount;
        if (m_e1SkipCount > 0U) {
            --m_e1SkipCount;
            return;
        }
        if (scancode == 0xE0U) {
            m_extended = true;
            return;
        }
        if (scancode == 0xE1U) {
            m_extended    = false;
            m_e1SkipCount = 2U;
            return;
        }
        const bool isBreak = (static_cast<uint32_t>(scancode) & 0x80U) != 0U;
        const uint8_t code = static_cast<uint8_t>(static_cast<uint32_t>(scancode) & 0x7FU);
        if (m_extended) {
            m_extended = false;
            handleExtended(code, isBreak);
            return;
        }
        if (handleModifier(code, isBreak)) {
            updateHyperChord();
            return;
        }
        if (isBreak)
            return;
        if (((code == kPs2ScancodeF23Qemu) || (code == kPs2ScancodeF23)) && !m_hyperLatched) {
            m_copilotPending = true;
            ++m_copilotCount;
            return;
        }
        const char ch = translateUkSet1(code, shiftActive(), m_capsLock);
        if (ch == '\0')
            return;
        enqueueByte(applyCtrl(ch));
        ++m_keyCount;
    }

    /// @brief Pop one decoded character from the front of the ring buffer.
    /// @param outChar Receives the popped byte when available.
    /// @return True when a byte was dequeued, false when empty.
    bool tryPop(char& outChar) noexcept
    {
        if (m_count == 0U)
            return false;
        outChar = m_queue[m_head];
        m_head  = (m_head + 1U) % kPs2QueueCapacity;
        --m_count;
        return true;
    }

    /// @brief Return true when at least one decoded byte waits in the queue.
    /// @return Queue non-empty state.
    bool hasData() const noexcept
    {
        return m_count > 0U;
    }

    /// @brief Return count of unread decoded bytes in the queue.
    /// @return Byte count in `[0, kPs2QueueCapacity]`.
    uint32_t pendingCount() const noexcept
    {
        return m_count;
    }

    /// @brief Return and clear a pending Copilot key press event.
    /// @return True once per detected `F23` or four-modifier Copilot chord event.
    bool consumeCopilotEvent() noexcept
    {
        const bool pending = m_copilotPending;
        m_copilotPending   = false;
        return pending;
    }

    /// @brief Return total raw scancodes processed since reset.
    /// @return Raw scancode count.
    uint64_t scancodeCount() const noexcept
    {
        return m_scancodeCount;
    }

    /// @brief Return total translated key press events since reset.
    /// @return Key count.
    uint64_t keyCount() const noexcept
    {
        return m_keyCount;
    }

    /// @brief Return total Copilot key activations since reset.
    /// @return Copilot activation count.
    uint64_t copilotCount() const noexcept
    {
        return m_copilotCount;
    }

private:
    /// @brief Return true when either left or right Shift is held.
    /// @return Shift modifier state.
    bool shiftActive() const noexcept
    {
        return m_leftShift || m_rightShift;
    }

    /// @brief Return true when either left or right Control is held.
    /// @return Control modifier state.
    bool ctrlActive() const noexcept
    {
        return m_leftCtrl || m_rightCtrl;
    }

    /// @brief Push one byte into the ring buffer, dropping silently when full.
    /// @param ch Byte to append.
    void enqueueByte(char ch) noexcept
    {
        if (m_count >= kPs2QueueCapacity)
            return;
        m_queue[m_tail] = ch;
        m_tail          = (m_tail + 1U) % kPs2QueueCapacity;
        ++m_count;
    }

    /// @brief Push a short `VT100` escape sequence atomically when space permits.
    /// @param seq String slice containing the escape sequence.
    void enqueueSequence(victorios::types::StringView seq) noexcept
    {
        if ((m_count + seq.size()) > kPs2QueueCapacity)
            return;
        for (char ch : seq)
            enqueueByte(ch);
        ++m_keyCount;
    }

    /// @brief Update modifier flags for non-extended modifier scancodes.
    /// @param code Masked 7-bit Set 1 scancode.
    /// @param isBreak True on key release.
    /// @return True when `code` was consumed as a modifier key.
    bool handleModifier(uint8_t code, bool isBreak) noexcept
    {
        if (code == 0x2AU) {
            m_leftShift = !isBreak;
            return true;
        }
        if (code == 0x36U) {
            m_rightShift = !isBreak;
            return true;
        }
        if (code == 0x1DU) {
            m_leftCtrl = !isBreak;
            return true;
        }
        if (code == 0x38U) {
            m_leftAlt = !isBreak;
            return true;
        }
        if (code == 0x3AU) {
            if (!isBreak)
                m_capsLock = !m_capsLock;
            return true;
        }
        return false;
    }

    /// @brief Trigger one Copilot event when all four Copilot chord modifiers become active.
    void updateHyperChord() noexcept
    {
        const bool allHeld = m_leftCtrl && m_leftShift && m_leftAlt && m_leftSuper;
        if (!allHeld) {
            m_hyperLatched = false;
            return;
        }
        if (!m_hyperLatched) {
            m_hyperLatched   = true;
            m_copilotPending = true;
            ++m_copilotCount;
        }
    }

    /// @brief Handle `0xE0`-prefixed extended navigation, Super, and keypad scancodes.
    /// @param code Masked 7-bit extended scancode.
    /// @param isBreak True on key release.
    void handleExtended(uint8_t code, bool isBreak) noexcept
    {
        if (code == 0x1DU) {
            m_rightCtrl = !isBreak;
            return;
        }
        if (code == 0x5BU) {
            m_leftSuper = !isBreak;
            updateHyperChord();
            return;
        }
        if (isBreak)
            return;
        static constexpr NavKeyMapEntry kNavMap[] = {
            { 0x48U, "\x1b[A" },
            { 0x50U, "\x1b[B" },
            { 0x4DU, "\x1b[C" },
            { 0x4BU, "\x1b[D" },
            { 0x47U, "\x1b[H" },
            { 0x4FU, "\x1b[F" },
            { 0x53U, "\x1b[3~" },
            { 0x49U, "\x1b[5~" },
            { 0x51U, "\x1b[6~" },
            { 0x1CU, "\n" },
            { 0x35U, "/" },
        };
        for (const NavKeyMapEntry& entry : kNavMap) {
            if (entry.code == code) {
                enqueueSequence(entry.seq);
                return;
            }
        }
    }

    /// @brief Apply Control modifier translation when Ctrl is held.
    /// @param ch Base translated character.
    /// @return Control character (`0x01..0x1A`) when applicable, or `ch`.
    char applyCtrl(char ch) const noexcept
    {
        if (!ctrlActive())
            return ch;
        if ((ch >= 'a') && (ch <= 'z'))
            return static_cast<char>((ch - 'a') + 1);
        if ((ch >= 'A') && (ch <= 'Z'))
            return static_cast<char>((ch - 'A') + 1);
        if (ch == '[')
            return '\x1b';
        if (ch == '\\')
            return '\x1c';
        return ch;
    }

    /// @brief Translate one non-extended UK `ISO` `QWERTY` Set 1 make code.
    /// @param code Masked 7-bit Set 1 make code (`0x00..0x7F`).
    /// @param shift True when Shift is held.
    /// @param caps True when Caps Lock is active.
    /// @return Translated ASCII character, or `'\0'` when unmapped.
    static constexpr char translateUkSet1(uint8_t code, bool shift, bool caps) noexcept
    {
        if (code >= 128U)
            return '\0';
        const char base = kUkSet1Unshifted[code];
        if ((base >= 'a') && (base <= 'z')) {
            const bool upper = (shift != caps);
            return upper ? kUkSet1Shifted[code] : base;
        }
        return shift ? kUkSet1Shifted[code] : base;
    }

    /// @brief Flag tracking an active `0xE0` extended scancode prefix.
    bool m_extended { false };
    /// @brief Left Shift modifier state.
    bool m_leftShift { false };
    /// @brief Right Shift modifier state.
    bool m_rightShift { false };
    /// @brief Left Control modifier state.
    bool m_leftCtrl { false };
    /// @brief Remaining bytes to discard after an `0xE1` Pause/Break prefix.
    uint8_t m_e1SkipCount { 0U };
    /// @brief Right Control modifier state.
    bool m_rightCtrl { false };
    /// @brief Left Alt modifier state.
    bool m_leftAlt { false };
    /// @brief Left Super/GUI modifier state (`0xE0 0x5B`).
    bool m_leftSuper { false };
    /// @brief Latch preventing duplicate triggers while the Copilot chord stays held.
    bool m_hyperLatched { false };
    /// @brief Caps Lock toggle state.
    bool m_capsLock { false };
    /// @brief Pending Copilot (`F23` or four-modifier chord) activation flag.
    bool m_copilotPending { false };
    /// @brief Ring buffer carrying decoded ASCII and `VT100` bytes.
    char m_queue[kPs2QueueCapacity] {};
    /// @brief Next unread ring buffer index.
    uint32_t m_head { 0U };
    /// @brief Next write ring buffer index.
    uint32_t m_tail { 0U };
    /// @brief Valid byte count inside `m_queue`.
    uint32_t m_count { 0U };
    /// @brief Total raw scancodes consumed.
    uint64_t m_scancodeCount { 0ULL };
    /// @brief Total translated key presses emitted.
    uint64_t m_keyCount { 0ULL };
    /// @brief Total Copilot key events detected.
    uint64_t m_copilotCount { 0ULL };
};

/// @brief Polling `i8042` `PS/2` keyboard driver parameterised over `PortIoDevice`.
/// @tparam Io Port `I/O` backend satisfying `PortIoDevice`.
/// @satisfies VICTORIOS-VTY-003-04
template <PortIoDevice Io> class Ps2Keyboard {
public:
    /// @brief Drain up to `kPs2MaxPollBurst` stale bytes and reset decoder state.
    void initialize() noexcept
    {
        for (uint32_t i = 0U; i < kPs2MaxPollBurst; ++i) {
            const uint32_t status = static_cast<uint32_t>(Io::readByte(kPs2StatusPort));
            if ((status & static_cast<uint32_t>(kPs2StatusOutputFull)) == 0U)
                break;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - hardware register read-to-clear side effect
            (void)Io::readByte(kPs2DataPort);
        }
        m_decoder.reset();
    }

    /// @brief Poll `PS/2` status port `0x64`, discard auxiliary mouse bytes, and decode keyboard bytes.
    void pollHardware() noexcept
    {
        for (uint32_t i = 0U; i < kPs2MaxPollBurst; ++i) {
            const uint32_t status = static_cast<uint32_t>(Io::readByte(kPs2StatusPort));
            if ((status & static_cast<uint32_t>(kPs2StatusOutputFull)) == 0U)
                break;
            const uint8_t data = Io::readByte(kPs2DataPort);
            if ((status & static_cast<uint32_t>(kPs2StatusAuxData)) != 0U)
                continue;
            m_decoder.feedScancode(data);
        }
    }

    /// @brief Feed one raw Set 1 keyboard scancode byte from a multiplexed `i8042` poller.
    /// @param code Raw scancode byte from `PS/2` data port `0x60`.
    void feedScancode(uint8_t code) noexcept
    {
        m_decoder.feedScancode(code);
    }

    /// @brief Pop one decoded character from the keyboard queue.
    /// @param outChar Output byte when available.
    /// @return True when a character was returned.
    bool tryPop(char& outChar) noexcept
    {
        return m_decoder.tryPop(outChar);
    }

    /// @brief Return true when decoded keyboard input is ready.
    /// @return Non-empty queue state.
    bool hasData() const noexcept
    {
        return m_decoder.hasData();
    }

    /// @brief Return and clear a pending Copilot key press event.
    /// @return True once per Copilot activation.
    bool consumeCopilotEvent() noexcept
    {
        return m_decoder.consumeCopilotEvent();
    }

    /// @brief Return total raw scancodes consumed.
    /// @return Scancode counter.
    uint64_t scancodeCount() const noexcept
    {
        return m_decoder.scancodeCount();
    }

    /// @brief Return total decoded key presses.
    /// @return Key counter.
    uint64_t keyCount() const noexcept
    {
        return m_decoder.keyCount();
    }

    /// @brief Return total Copilot activations detected.
    /// @return Copilot activation counter.
    uint64_t copilotCount() const noexcept
    {
        return m_decoder.copilotCount();
    }

private:
    /// @brief Underlying pure UK Set 1 scancode decoder.
    Ps2ScancodeDecoder m_decoder {};
};

} // namespace victorios::hal
