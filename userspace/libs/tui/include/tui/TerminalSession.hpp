#pragma once

#include <cstdint>

/// @brief Reusable zero-dependency C++23 VT100 terminal user interface library.
namespace tui {

/// @brief Terminal viewport dimensions in character cells.
/// @satisfies TUI-003-01
struct TerminalSize final {
    /// @brief Viewport width in columns.
    std::uint16_t cols { 80U };
    /// @brief Viewport height in rows.
    std::uint16_t rows { 24U };
};

/// @brief RAII terminal session guard managing raw termios mode, resize tracking, and safe restoration.
/// @satisfies TUI-003-01
class TerminalSession final {
public:
    /// @brief Construct a session bound to `inputFd` and `outputFd` without mutating termios yet.
    /// @param inputFd File descriptor used for terminal input and termios queries.
    /// @param outputFd File descriptor used for VT100 control writes.
    explicit TerminalSession(int inputFd = 0, int outputFd = 1) noexcept;

    /// @brief Restore terminal mode and cursor visibility unconditionally on destruction.
    ~TerminalSession() noexcept;

    TerminalSession(const TerminalSession&) = delete;
    /// @brief Disallow assignment for this resource guard.
    TerminalSession& operator=(const TerminalSession&) = delete;
    TerminalSession(TerminalSession&&)                 = delete;
    /// @brief Disallow assignment for this resource guard.
    TerminalSession& operator=(TerminalSession&&) = delete;

    /// @brief Enter raw non-canonical mode, hide cursor, and arm signal tracking.
    /// @return True when raw mode succeeded or input is a non-terminal stream.
    bool enter() noexcept;

    /// @brief Restore original termios settings and show the terminal cursor.
    void restore() noexcept;

    /// @brief Query terminal dimensions via `TIOCGWINSZ`, defaulting to 80 by 24 on error.
    /// @return Clamped viewport dimensions in columns and rows.
    [[nodiscard]] TerminalSize querySize() const noexcept;

    /// @brief Report whether the session currently holds active raw terminal state.
    /// @return True when raw termios mode is active.
    [[nodiscard]] bool isActive() const noexcept;

    /// @brief Consume and clear any pending `SIGWINCH` resize notification.
    /// @return True if a resize signal arrived since the previous check.
    [[nodiscard]] static bool consumeResize() noexcept;

    /// @brief Report whether `SIGINT` or `SIGTERM` requested graceful termination.
    /// @return True when a termination signal arrived.
    [[nodiscard]] static bool terminationRequested() noexcept;

    /// @brief Reset static signal flags for deterministic unit testing.
    static void resetSignalsForTest() noexcept;

private:
    /// @brief Install async-signal-safe handlers for terminal resize, stop, termination, and `SIGPIPE`.
    void installSignalHandlers() noexcept;

    /// @brief Restore previously saved POSIX signal dispositions.
    void restoreSignalHandlers() noexcept;

    /// @brief Input file descriptor.
    int m_inputFd { 0 };
    /// @brief Output file descriptor.
    int m_outputFd { 1 };
    /// @brief True while raw terminal mode is currently active.
    bool m_active { false };
    /// @brief True when original termios state came from an interactive terminal.
    bool m_hasSavedTermios { false };
    /// @brief True when original signal dispositions were saved for restoration.
    bool m_hasSavedSignals { false };
    /// @brief Opaque buffer holding saved POSIX `termios` state without leaking `<termios.h>` into headers.
    alignas(8) std::uint8_t m_savedTermios[128] {};
    /// @brief Opaque buffer holding saved POSIX `sigaction` records without leaking `<csignal>` into headers.
    alignas(8) std::uint8_t m_savedSigActions[6U * 160U] {};
};

} // namespace tui
