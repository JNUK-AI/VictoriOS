#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

/// @brief Reusable zero-dependency C++23 VT100 terminal user interface library.
namespace tui {

/// @brief Decoded keyboard event categories produced by `KeyDecoder`.
/// @satisfies TUI-003-02
enum class KeyKind : std::uint8_t {
    None      = 0U, ///< No complete key available yet.
    Char      = 1U, ///< Printable ASCII character.
    CtrlC     = 2U, ///< Control-C interrupt key (`0x03`).
    Enter     = 3U, ///< Carriage return or newline key.
    Escape    = 4U, ///< Standalone Escape key.
    Backspace = 5U, ///< Backspace or DEL key.
    Up        = 6U, ///< Up arrow navigation key.
    Down      = 7U, ///< Down arrow navigation key.
    Left      = 8U, ///< Left arrow navigation key.
    Right     = 9U, ///< Right arrow navigation key.
    Home      = 10U, ///< Home navigation key.
    End       = 11U, ///< End navigation key.
    PageUp    = 12U, ///< Page Up navigation key.
    PageDown  = 13U ///< Page Down navigation key.
};

/// @brief Single decoded terminal keyboard event.
/// @satisfies TUI-003-02
struct KeyEvent final {
    /// @brief Event category.
    KeyKind kind { KeyKind::None };
    /// @brief Printable character value when `kind == KeyKind::Char`.
    char ch { '\0' };

    /// @brief Compare two key events for exact equality.
    /// @param other Event to compare against.
    /// @return True when kind and character match.
    [[nodiscard]] bool operator==(const KeyEvent& other) const noexcept = default;
};

/// @brief Bounded finite-state VT100 key decoder with a 50 ms escape expiry window.
/// @satisfies TUI-003-02
class KeyDecoder final {
public:
    /// @brief Maximum escape buffer length in bytes.
    static constexpr std::size_t kMaxEscapeBytes = 16U;

    /// @brief Maximum escape completion timeout in milliseconds.
    static constexpr std::uint64_t kEscapeTimeoutMs = 50ULL;

    /// @brief Feed one raw input byte captured at monotonic time `nowMs`.
    /// @param byte Incoming byte from terminal input.
    /// @param nowMs Current monotonic timestamp in milliseconds.
    /// @return Decoded key event when a complete sequence finishes, else empty.
    [[nodiscard]] std::optional<KeyEvent> feedByte(std::uint8_t byte, std::uint64_t nowMs) noexcept;

    /// @brief Flush a pending standalone Escape key once `50 ms` have elapsed.
    /// @param nowMs Current monotonic timestamp in milliseconds.
    /// @return `KeyKind::Escape` when an incomplete escape expired, else empty.
    [[nodiscard]] std::optional<KeyEvent> flushTimeout(std::uint64_t nowMs) noexcept;

    /// @brief Report whether an escape sequence is currently buffered.
    /// @return True when awaiting subsequent escape bytes.
    [[nodiscard]] bool hasPendingEscape() const noexcept;

    /// @brief Clear internal decoder state cleanly.
    void reset() noexcept;

private:
    /// @brief Decode a completed `CSI` (`ESC [ ...`) sequence.
    /// @return Matched navigation key or empty when unknown.
    [[nodiscard]] std::optional<KeyEvent> decodeCsi() noexcept;

    /// @brief Decode a completed `SS3` (`ESC O ...`) sequence.
    /// @param finalByte Final byte following `ESC O`.
    /// @return Matched navigation key or empty when unknown.
    [[nodiscard]] static std::optional<KeyEvent> decodeSs3(std::uint8_t finalByte) noexcept;

    /// @brief Fixed escape byte staging buffer.
    std::array<std::uint8_t, kMaxEscapeBytes> m_buffer {};
    /// @brief Current buffered byte count in `[0, kMaxEscapeBytes - 1]`.
    std::size_t m_length { 0U };
    /// @brief Monotonic timestamp in milliseconds when the leading `0x1B` arrived.
    std::uint64_t m_escapeStartMs { 0ULL };
};

} // namespace tui
