#include "tui/KeyDecoder.hpp"

namespace tui {

namespace {

/// @brief Decode one non-escape single-byte control or printable character.
/// @param byte Raw input byte.
/// @return Decoded event or empty when byte is unsupported control traffic.
/// @satisfies TUI-003-02
std::optional<KeyEvent> decodeSingleByte(std::uint8_t byte) noexcept
{
    if (byte == 0x03U)
        return KeyEvent { KeyKind::CtrlC, '\0' };
    if ((byte == 0x0AU) || (byte == 0x0DU))
        return KeyEvent { KeyKind::Enter, '\0' };
    if ((byte == 0x08U) || (byte == 0x7FU))
        return KeyEvent { KeyKind::Backspace, '\0' };
    if ((byte >= 0x20U) && (byte <= 0x7EU))
        return KeyEvent { KeyKind::Char, static_cast<char>(byte) };
    return std::nullopt;
}

/// @brief Decode a tilde-terminated numeric CSI parameter (`ESC [ <n> ~`).
/// @param digit ASCII digit parameter before `~`.
/// @return Matching navigation key or empty.
/// @satisfies TUI-003-02
std::optional<KeyEvent> decodeTildeKey(std::uint8_t digit) noexcept
{
    switch (digit) {
    case '1':
    case '7':
        return KeyEvent { KeyKind::Home, '\0' };
    case '4':
    case '8':
        return KeyEvent { KeyKind::End, '\0' };
    case '5':
        return KeyEvent { KeyKind::PageUp, '\0' };
    case '6':
        return KeyEvent { KeyKind::PageDown, '\0' };
    default:
        return std::nullopt;
    }
}

} // namespace

/// @brief Decode one terminal navigation sequence.
std::optional<KeyEvent> KeyDecoder::decodeSs3(std::uint8_t finalByte) noexcept
{
    switch (finalByte) {
    case 'A':
        return KeyEvent { KeyKind::Up, '\0' };
    case 'B':
        return KeyEvent { KeyKind::Down, '\0' };
    case 'C':
        return KeyEvent { KeyKind::Right, '\0' };
    case 'D':
        return KeyEvent { KeyKind::Left, '\0' };
    case 'H':
        return KeyEvent { KeyKind::Home, '\0' };
    case 'F':
        return KeyEvent { KeyKind::End, '\0' };
    default:
        return std::nullopt;
    }
}

/// @brief Decode one completed control sequence.
std::optional<KeyEvent> KeyDecoder::decodeCsi() noexcept
{
    if (m_length < 3U)
        return std::nullopt;

    const std::uint8_t finalByte = m_buffer[m_length - 1U];
    if (m_length == 3U)
        return decodeSs3(finalByte);
    if ((m_length == 4U) && (finalByte == '~'))
        return decodeTildeKey(m_buffer[2]);
    return std::nullopt;
}

/// @brief Process one incoming terminal input byte.
std::optional<KeyEvent> KeyDecoder::feedByte(std::uint8_t byte, std::uint64_t nowMs) noexcept
{
    if (m_length == 0U) {
        if (byte == 0x1BU) {
            m_buffer[0]     = byte;
            m_length        = 1U;
            m_escapeStartMs = nowMs;
            return std::nullopt;
        }
        return decodeSingleByte(byte);
    }

    if ((m_length + 1U) >= kMaxEscapeBytes) {
        reset();
        return std::nullopt;
    }

    m_buffer[m_length++] = byte;

    if (m_length == 2U) {
        if ((byte == '[') || (byte == 'O'))
            return std::nullopt;
        reset();
        return KeyEvent { KeyKind::Escape, '\0' };
    }

    if (m_buffer[1] == 'O') {
        const std::optional<KeyEvent> ev = decodeSs3(byte);
        reset();
        return ev;
    }

    if ((byte >= 0x40U) && (byte <= 0x7EU)) {
        const std::optional<KeyEvent> ev = decodeCsi();
        reset();
        return ev;
    }
    return std::nullopt;
}

/// @brief Flush an expired standalone escape byte.
std::optional<KeyEvent> KeyDecoder::flushTimeout(std::uint64_t nowMs) noexcept
{
    if (m_length == 0U)
        return std::nullopt;
    if ((nowMs >= m_escapeStartMs) && ((nowMs - m_escapeStartMs) >= kEscapeTimeoutMs)) {
        const bool wasBareEsc = (m_length == 1U);
        reset();
        if (wasBareEsc)
            return KeyEvent { KeyKind::Escape, '\0' };
    }
    return std::nullopt;
}

/// @brief Report pending escape sequence buffering.
bool KeyDecoder::hasPendingEscape() const noexcept
{
    return m_length > 0U;
}

/// @brief Reset internal state cleanly.
void KeyDecoder::reset() noexcept
{
    m_length        = 0U;
    m_escapeStartMs = 0ULL;
}

} // namespace tui
