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

/// @brief Managed terminal signals saved on entry and restored on exit.
constexpr int kManagedSignals[6] { SIGWINCH, SIGINT, SIGTERM, SIGQUIT, SIGTSTP, SIGPIPE };

/// @brief Handle `SIGINT`, `SIGTERM`, `SIGQUIT`, and `SIGTSTP` asynchronously.
/// @param sig Signal number.
/// @satisfies TUI-003-01
void handleTermSignal(int sig) noexcept
{
    if ((sig == SIGINT) || (sig == SIGTERM) || (sig == SIGQUIT) || (sig == SIGTSTP))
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

/// @brief Install terminal resize, stop, termination, and `SIGPIPE` handlers while saving prior state.
void TerminalSession::installSignalHandlers() noexcept
{
    static_assert(sizeof(struct sigaction) <= 160U, "sigaction must fit in opaque storage");
    if (m_hasSavedSignals)
        return;

    struct sigaction prev {};
    std::size_t savedCount = 0U;
    for (std::size_t i = 0U; i < 6U; ++i) {
        struct sigaction next {};
        sigemptyset(&next.sa_mask);
        if (kManagedSignals[i] == SIGWINCH)
            next.sa_handler = &handleResizeSignal;
        else if (kManagedSignals[i] == SIGPIPE)
            next.sa_handler = SIG_IGN;
        else
            next.sa_handler = &handleTermSignal;
        if (::sigaction(kManagedSignals[i], &next, &prev) != 0)
            break;
        std::memcpy(m_savedSigActions + (i * 160U), &prev, sizeof(prev));
        ++savedCount;
    }
    m_hasSavedSignals = (savedCount == 6U);
    if (!m_hasSavedSignals) {
        for (std::size_t i = savedCount; i > 0U; --i) {
            std::memcpy(&prev, m_savedSigActions + ((i - 1U) * 160U), sizeof(prev));
            (void)::sigaction(kManagedSignals[i - 1U], &prev, nullptr);
        }
    }
}

/// @brief Restore previously saved POSIX signal dispositions cleanly.
void TerminalSession::restoreSignalHandlers() noexcept
{
    if (!m_hasSavedSignals)
        return;

    struct sigaction prev {};
    for (std::size_t i = 0U; i < 6U; ++i) {
        std::memcpy(&prev, m_savedSigActions + (i * 160U), sizeof(prev));
        (void)::sigaction(kManagedSignals[i], &prev, nullptr);
    }
    m_hasSavedSignals = false;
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
    raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO | ISIG);
    raw.c_iflag &= ~static_cast<tcflag_t>(IXON | ICRNL);
    raw.c_cc[VMIN]  = 0U;
    raw.c_cc[VTIME] = 0U;

    if (::tcsetattr(m_inputFd, TCSANOW, &raw) != 0) {
        m_hasSavedTermios = false;
        restoreSignalHandlers();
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
    restoreSignalHandlers();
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
