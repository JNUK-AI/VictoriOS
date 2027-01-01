#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lineedit {

/// @brief Decoded interactive keyboard event categories for line editing.
/// @satisfies VICTORIOS-LINEEDIT-003
enum class KeyKind : std::uint8_t {
    Char, ///< Printable character byte.
    Enter, ///< Return or newline key.
    Backspace, ///< Erase character before cursor.
    Delete, ///< Erase character at cursor.
    Tab, ///< Accept or cycle completion menu forward.
    ShiftTab, ///< Cycle completion menu backward.
    Left, ///< Move cursor left by one character.
    Right, ///< Move cursor right or accept suggestion.
    WordLeft, ///< Move cursor to start of previous word.
    WordRight, ///< Move cursor to end of next word.
    Up, ///< Move to previous history entry or menu row.
    Down, ///< Move to next history entry or menu row.
    Home, ///< Move cursor to start of buffer.
    End, ///< Move cursor to end or accept suggestion.
    CtrlC, ///< Cancel current input line.
    CtrlD, ///< Signal end of input on empty buffer.
    CtrlL, ///< Clear screen and redraw prompt.
    CtrlR, ///< Toggle incremental fuzzy history search.
    CtrlU, ///< Kill text before cursor.
    CtrlW, ///< Kill previous word before cursor.
    CtrlK, ///< Kill text after cursor.
    CtrlA, ///< Jump to start of line.
    CtrlE, ///< Jump to end of line.
    Escape, ///< Standalone escape key.
    Unknown ///< Unrecognised control sequence.
};

/// @brief Single decoded key press pairing its kind with an optional byte value.
/// @satisfies VICTORIOS-LINEEDIT-003
struct KeyEvent final {
    /// @brief Logical key category.
    KeyKind kind { KeyKind::Unknown };
    /// @brief Printable byte when `kind == KeyKind::Char`.
    char ch { '\0' };
};

/// @brief Semantic highlight style tokens mapped to 16-colour `VT100` `SGR` codes.
/// @satisfies VICTORIOS-LINEEDIT-003
enum class TokenStyle : std::uint8_t {
    Default, ///< Unstyled terminal foreground.
    CommandValid, ///< Resolved executable or builtin command.
    CommandInvalid, ///< Unresolved command identifier.
    Keyword, ///< Shell language keyword token.
    String, ///< Single-quoted or double-quoted literal.
    Variable, ///< Variable reference or interpolation.
    Flag, ///< Command option flag token.
    Operator, ///< Pipe, separator, or redirection operator.
    Comment, ///< Trailing comment text.
    Suggestion, ///< Inline ghost autosuggestion text.
    Error ///< Syntax or diagnostic highlight span.
};

/// @brief Non-overlapping syntax highlight span within a line buffer.
/// @satisfies VICTORIOS-LINEEDIT-003
struct HighlightSpan final {
    /// @brief Zero-based byte offset in the source buffer.
    std::size_t start { 0U };
    /// @brief Span length in bytes.
    std::size_t length { 0U };
    /// @brief Semantic colour style assigned to this span.
    TokenStyle style { TokenStyle::Default };
};

/// @brief Terminal window dimensions reported by `TIOCGWINSZ`.
/// @satisfies VICTORIOS-LINEEDIT-003
struct TerminalSize final {
    /// @brief Visible text rows.
    std::size_t rows { 24U };
    /// @brief Visible text columns.
    std::size_t cols { 80U };
};

/// @brief Snapshot passed to `Vt100Renderer::renderFrame` for one redraw.
/// @satisfies VICTORIOS-LINEEDIT-003
struct RenderFrame final {
    /// @brief Prompt prefix string rendered before the buffer.
    std::string_view prompt;
    /// @brief Current editable line text.
    std::string_view buffer;
    /// @brief Cursor byte offset within `buffer`.
    std::size_t cursor { 0U };
    /// @brief Ghost suffix suggestion displayed after `buffer`.
    std::string_view suggestion;
    /// @brief Ordered highlight spans for `buffer`.
    const std::vector<HighlightSpan>* spans { nullptr };
    /// @brief Optional menu or search rows displayed below the prompt.
    const std::vector<std::string>* menuRows { nullptr };
    /// @brief Active row index inside `menuRows`.
    std::size_t selectedMenuRow { 0U };
    /// @brief Terminal row offset of the cursor from the previous frame.
    std::size_t prevCursorRow { 0U };
};

/// @brief Return the standard 16-colour `VT100` `SGR` escape sequence for a token style.
/// @param[in] style Semantic token style to map.
/// @return Static `SGR` escape sequence view.
/// @satisfies VICTORIOS-LINEEDIT-003
[[nodiscard]] std::string_view sgrForStyle(TokenStyle style) noexcept;

/// @brief Bounded finite-state decoder translating raw terminal bytes into key events.
/// @satisfies VICTORIOS-LINEEDIT-004
class Vt100Decoder final {
public:
    /// @brief Feed one raw input byte into the decoder state machine.
    /// @param[in] byte Raw byte received from the terminal.
    /// @return Completed key event when available, or `std::nullopt` while awaiting more bytes.
    [[nodiscard]] std::optional<KeyEvent> feed(std::uint8_t byte) noexcept;

    /// @brief Reset partial escape sequence state back to ground mode.
    void reset() noexcept;

    /// @brief Return whether a standalone escape byte awaits disambiguation.
    /// @return True when waiting in escape state.
    [[nodiscard]] bool hasPendingEscape() const noexcept;

    /// @brief Emit a standalone escape key event when no follow-up byte arrived.
    /// @return `KeyKind::Escape` when pending, or `std::nullopt`.
    [[nodiscard]] std::optional<KeyEvent> flushPendingEscape() noexcept;

private:
    /// @brief Internal decoder parser states.
    enum class State : std::uint8_t {
        Ground, ///< Waiting for ordinary or escape byte.
        Esc, ///< Saw leading `0x1B`.
        Csi, ///< Inside `CSI` parameter sequence.
        Ss3 ///< Inside `SS3` application-cursor sequence.
    };

    /// @brief Decode one control byte (`< 0x20` or `0x7F`) in ground state.
    /// @param[in] byte Control byte value.
    /// @return Corresponding key event.
    [[nodiscard]] static KeyEvent decodeControl(std::uint8_t byte) noexcept;

    /// @brief Decode one finalised `CSI` sequence.
    /// @param[in] finalByte Final command byte of the `CSI` sequence.
    /// @return Decoded key event.
    [[nodiscard]] KeyEvent decodeCsi(std::uint8_t finalByte) noexcept;

    /// @brief Active finite-state machine state.
    State m_state { State::Ground };
    /// @brief Bounded `CSI` parameter buffer length.
    std::size_t m_paramLen { 0U };
    /// @brief Bounded `CSI` parameter byte storage.
    char m_params[16] {};
};

/// @brief Stateless 16-colour `VT100` frame builder emitting bounded `CSI` redraw sequences.
/// @satisfies VICTORIOS-LINEEDIT-004
class Vt100Renderer final {
public:
    /// @brief Format a complete prompt, highlighted buffer, suggestion, and optional menu frame.
    /// @param[in] frame Visual state snapshot to draw.
    /// @param[in] termCols Active terminal width in columns.
    /// @return Escape sequence string suitable for writing to a `VT100` terminal.
    [[nodiscard]] static std::string renderFrame(const RenderFrame& frame, std::size_t termCols);

    /// @brief Return the escape sequence that clears the screen and homes the cursor.
    /// @return Static `CSI` clear-screen sequence.
    [[nodiscard]] static std::string_view clearScreenSequence() noexcept;

    /// @brief Count visible terminal columns ignoring escape sequences and continuation bytes.
    /// @param[in] text Input text string view.
    /// @return Visible column count.
    [[nodiscard]] static std::size_t visibleColumnWidth(std::string_view text) noexcept;
};

/// @brief Abstract byte-stream terminal interface enabling deterministic unit testing.
/// @satisfies VICTORIOS-LINEEDIT-004
class TerminalIo {
public:
    /// @brief Destroy the terminal interface polymorphically.
    virtual ~TerminalIo() noexcept = default;
    /// @brief Construct a default terminal interface.
    TerminalIo() noexcept = default;
    /// @brief Copy-construct a terminal interface.
    TerminalIo(const TerminalIo&) noexcept = default;
    /// @brief Copy-assign a terminal interface.
    /// @return Reference to `*this`.
    TerminalIo& operator=(const TerminalIo&) noexcept = default;
    /// @brief Move-construct a terminal interface.
    TerminalIo(TerminalIo&&) noexcept = default;
    /// @brief Move-assign a terminal interface.
    /// @return Reference to `*this`.
    TerminalIo& operator=(TerminalIo&&) noexcept = default;

    /// @brief Read up to one raw input byte from the terminal.
    /// @param[out] outByte Receives the read byte on success.
    /// @return True when one byte was read, or false on end of input or error.
    [[nodiscard]] virtual bool readByte(std::uint8_t& outByte) = 0;

    /// @brief Write an output byte slice to the terminal.
    /// @param[in] data Byte view to emit.
    /// @return True when all bytes were written.
    [[nodiscard]] virtual bool writeAll(std::string_view data) = 0;

    /// @brief Query the current terminal row and column dimensions.
    /// @return Active `TerminalSize` snapshot.
    [[nodiscard]] virtual TerminalSize querySize() const = 0;

    /// @brief Wait up to `timeoutMs` milliseconds for another input byte.
    /// @param[in] timeoutMs Timeout in milliseconds (`ms`).
    /// @return True when input is ready to read.
    [[nodiscard]] virtual bool waitForByte(int timeoutMs) const;
};

/// @brief POSIX raw-mode terminal adapter using RAII `termios` save and restore.
/// @satisfies VICTORIOS-LINEEDIT-004
class PosixTerminalIo final : public TerminalIo {
public:
    /// @brief Construct an adapter bound to input and output file descriptors.
    /// @param[in] inFd Input terminal descriptor.
    /// @param[in] outFd Output terminal descriptor.
    explicit PosixTerminalIo(int inFd, int outFd) noexcept;

    /// @brief Restore saved terminal attributes on destruction.
    ~PosixTerminalIo() noexcept override;

    /// @brief Disallow copy construction to keep terminal restoration unique.
    PosixTerminalIo(const PosixTerminalIo&) = delete;
    /// @brief Disallow copy assignment to keep terminal restoration unique.
    PosixTerminalIo& operator=(const PosixTerminalIo&) = delete;
    /// @brief Disallow move construction to preserve descriptor ownership.
    PosixTerminalIo(PosixTerminalIo&&) = delete;
    /// @brief Disallow move assignment to preserve descriptor ownership.
    PosixTerminalIo& operator=(PosixTerminalIo&&) = delete;

    /// @brief Enter non-canonical raw input mode without echo or software flow control.
    /// @return True on success, or false when the descriptor is not a terminal.
    [[nodiscard]] bool enterRawMode() noexcept;

    /// @brief Restore saved terminal attributes and leave raw mode.
    void leaveRawMode() noexcept;

    /// @brief Read one raw input byte from `m_inFd`.
    /// @param[out] outByte Receives the read byte.
    /// @return True when one byte was read.
    [[nodiscard]] bool readByte(std::uint8_t& outByte) override;

    /// @brief Write all bytes to `m_outFd`.
    /// @param[in] data Output byte view.
    /// @return True when all bytes were written.
    [[nodiscard]] bool writeAll(std::string_view data) override;

    /// @brief Query terminal dimensions with `TIOCGWINSZ`, falling back to `80x24`.
    /// @return Active `TerminalSize`.
    [[nodiscard]] TerminalSize querySize() const override;

    /// @brief Wait up to `timeoutMs` milliseconds for readable input with `poll`.
    /// @param[in] timeoutMs Timeout in milliseconds (`ms`).
    /// @return True when input is ready to read.
    [[nodiscard]] bool waitForByte(int timeoutMs) const override;

private:
    /// @brief Input file descriptor.
    int m_inFd { 0 };
    /// @brief Output file descriptor.
    int m_outFd { 1 };
    /// @brief True while raw mode remains active and requires restoration.
    bool m_rawActive { false };
    /// @brief Opaque buffer holding saved POSIX `termios` state.
    alignas(8) unsigned char m_savedTermios[128] {};
};

} // namespace lineedit
