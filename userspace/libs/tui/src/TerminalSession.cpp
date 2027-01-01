#include "tui/TerminalSession.hpp"

#include "tui/Canvas.hpp"

#include <csignal>
#include <cstring>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

namespace tui {

namespace {

/// @brief Return reference to the async-signal-safe resize flag set by `SIGWINCH`.
/// @return Volatile `sig_atomic_t` reference.
/// @satisfies TUI-003-01
volatile std::sig_atomic_t& resizeFlagSlot() noexcept
{
    static volatile std::sig_atomic_t flag = 0;
    return flag;
}

/// @brief Return reference to the async-signal-safe termination flag set by `SIGINT`/`SIGTERM`.
/// @return Volatile `sig_atomic_t` reference.
/// @satisfies TUI-003-01
volatile std::sig_atomic_t& termFlagSlot() noexcept
{
    static volatile std::sig_atomic_t flag = 0;
    return flag;
}

/// @brief Handle `SIGWINCH` asynchronously.
/// @param sig Signal number.
/// @satisfies TUI-003-01
void handleResizeSignal(int sig) noexcept
{
    if (sig == SIGWINCH)
        resizeFlagSlot() = 1;
}

/// @brief Handle `SIGINT` and `SIGTERM` asynchronously.
/// @param sig Signal number.
/// @satisfies TUI-003-01
void handleTermSignal(int sig) noexcept
{
    if ((sig == SIGINT) || (sig == SIGTERM))
        termFlagSlot() = 1;
}

/// @brief Write a short VT100 control sequence to `fd` ignoring partial short-write failures.
/// @param fd Output file descriptor.
/// @param seq Null-terminated escape string.
/// @satisfies TUI-003-01
void writeControlBestEffort(int fd, const char* seq) noexcept
{
    if ((fd < 0) || (seq == nullptr))
        return;
    const std::size_t len = std::strlen(seq);
    const ssize_t wrote   = ::write(fd, seq, len);
    if (wrote < 0)
        return;
}

} // namespace

TerminalSession::TerminalSession(int inputFd, int outputFd) noexcept
    : m_inputFd(inputFd)
    , m_outputFd(outputFd)
{
}

TerminalSession::~TerminalSession() noexcept
{
    restore();
}

/// @brief Install terminal resize and exit handlers.
void TerminalSession::installSignalHandlers() noexcept
{
    struct sigaction resizeAct {};
    resizeAct.sa_handler = &handleResizeSignal;
    sigemptyset(&resizeAct.sa_mask);
    if (::sigaction(SIGWINCH, &resizeAct, nullptr) != 0)
        return;

    struct sigaction termAct {};
    termAct.sa_handler = &handleTermSignal;
    sigemptyset(&termAct.sa_mask);
    if (::sigaction(SIGINT, &termAct, nullptr) != 0)
        return;
    if (::sigaction(SIGTERM, &termAct, nullptr) != 0)
        return;
}

/// @brief Enter raw terminal mode safely.
bool TerminalSession::enter() noexcept
{
    static_assert(sizeof(termios) <= sizeof(m_savedTermios), "termios must fit in opaque storage");
    if (m_active)
        return true;

    installSignalHandlers();

    if (::isatty(m_inputFd) != 1) {
        m_active = true;
        return true;
    }

    termios saved {};
    if (::tcgetattr(m_inputFd, &saved) != 0)
        return false;

    std::memcpy(m_savedTermios, &saved, sizeof(saved));
    m_hasSavedTermios = true;

    termios raw = saved;
    raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO);
    raw.c_iflag &= ~static_cast<tcflag_t>(IXON | ICRNL);
    raw.c_cc[VMIN]  = 0U;
    raw.c_cc[VTIME] = 0U;

    if (::tcsetattr(m_inputFd, TCSANOW, &raw) != 0) {
        m_hasSavedTermios = false;
        return false;
    }

    writeControlBestEffort(m_outputFd, "\x1b[?25l");
    m_active = true;
    return true;
}

/// @brief Restore saved terminal state cleanly.
void TerminalSession::restore() noexcept
{
    if (!m_active)
        return;

    if (m_hasSavedTermios) {
        termios saved {};
        std::memcpy(&saved, m_savedTermios, sizeof(saved));
        if (::tcsetattr(m_inputFd, TCSANOW, &saved) == 0)
            m_hasSavedTermios = false;
        writeControlBestEffort(m_outputFd, "\x1b[0m\x1b[?25h\n");
    }
    m_active = false;
}

/// @brief Query active terminal viewport dimensions.
TerminalSize TerminalSession::querySize() const noexcept
{
    winsize ws {};
    if ((::ioctl(m_outputFd, TIOCGWINSZ, &ws) == 0) && (ws.ws_col > 0U) && (ws.ws_row > 0U)) {
        const std::uint16_t cols = ws.ws_col > kMaxCanvasCols ? kMaxCanvasCols : ws.ws_col;
        const std::uint16_t rows = ws.ws_row > kMaxCanvasRows ? kMaxCanvasRows : ws.ws_row;
        return TerminalSize { cols, rows };
    }
    return TerminalSize { kDefaultCanvasCols, kDefaultCanvasRows };
}

/// @brief Report whether raw mode stays active.
bool TerminalSession::isActive() const noexcept
{
    return m_active;
}

/// @brief Consume pending terminal resize notification.
bool TerminalSession::consumeResize() noexcept
{
    if (resizeFlagSlot() == 0)
        return false;
    resizeFlagSlot() = 0;
    return true;
}

/// @brief Report pending terminal exit signal.
bool TerminalSession::terminationRequested() noexcept
{
    return termFlagSlot() != 0;
}

/// @brief Reset static signal flags for tests.
void TerminalSession::resetSignalsForTest() noexcept
{
    resizeFlagSlot() = 0;
    termFlagSlot()   = 0;
}

} // namespace tui
