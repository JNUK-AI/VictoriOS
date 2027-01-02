#include "vtop/InteractionController.hpp"

#include <algorithm>

namespace vtop {

namespace {

/// @brief Map digit keys `1` through `7` to `DashboardViewKind`.
/// @param ch Printable digit character.
/// @param out Updated view kind when matched.
/// @return True when `ch` selected a view.
/// @satisfies VTOP-009-02
bool selectViewByDigit(char ch, DashboardViewKind& out) noexcept
{
    switch (ch) {
    case '1':
        out = DashboardViewKind::Overview;
        return true;
    case '2':
        out = DashboardViewKind::Cpu;
        return true;
    case '3':
        out = DashboardViewKind::Gpu;
        return true;
    case '4':
        out = DashboardViewKind::Storage;
        return true;
    case '5':
        out = DashboardViewKind::Network;
        return true;
    case '6':
        out = DashboardViewKind::Processes;
        return true;
    case '7':
        out = DashboardViewKind::Reliability;
        return true;
    default:
        return false;
    }
}

/// @brief Advance `ProcessSortKey` cyclically.
/// @param current Current sort key.
/// @return Next sort key.
/// @satisfies VTOP-009-02
ProcessSortKey nextSortKey(ProcessSortKey current) noexcept
{
    switch (current) {
    case ProcessSortKey::Cpu:
        return ProcessSortKey::Memory;
    case ProcessSortKey::Memory:
        return ProcessSortKey::Pid;
    case ProcessSortKey::Pid:
        return ProcessSortKey::Name;
    case ProcessSortKey::Name:
        return ProcessSortKey::Cpu;
    default:
        return ProcessSortKey::Cpu;
    }
}

} // namespace

InteractionController::InteractionController(
    DashboardViewKind initialView, std::uint32_t intervalMs, bool startInteractive)
{
    m_state.view       = initialView;
    m_state.intervalMs = intervalMs;
    m_state.mode       = startInteractive ? UiMode::Interactive : UiMode::ReadOnly;
}

/// @brief Return current dashboard state.
const DashboardState& InteractionController::state() const noexcept
{
    return m_state;
}

/// @brief Report whether read-only mode stays active.
bool InteractionController::isReadOnly() const noexcept
{
    return m_state.mode == UiMode::ReadOnly;
}

/// @brief Clamp selected process index within bounds.
void InteractionController::clampSelection(std::size_t rowCount) noexcept
{
    if (rowCount == 0U) {
        m_state.selectedProcess = 0U;
        m_state.processScroll   = 0U;
        return;
    }
    if (m_state.selectedProcess >= rowCount)
        m_state.selectedProcess = rowCount - 1U;
    if (m_state.processScroll > m_state.selectedProcess)
        m_state.processScroll = m_state.selectedProcess;
}

/// @brief Process one key in read-only mode.
bool InteractionController::handleReadOnlyKey(const tui::KeyEvent& ev)
{
    if ((ev.kind == tui::KeyKind::CtrlC) || ((ev.kind == tui::KeyKind::Char) && (ev.ch == 'q')))
        return true;
    if ((ev.kind == tui::KeyKind::Char) && (ev.ch == 'i')) {
        m_state.mode          = UiMode::Interactive;
        m_state.statusMessage = "Switched to INTERACTIVE mode.";
    }
    return false;
}

/// @brief Process one key while editing filter text.
void InteractionController::handleFilterKey(const tui::KeyEvent& ev)
{
    if (ev.kind == tui::KeyKind::Enter) {
        m_state.editingFilter = false;
        m_state.statusMessage = "Filter applied.";
    } else if (ev.kind == tui::KeyKind::Escape) {
        m_state.editingFilter = false;
        m_state.processQuery.filter.clear();
        m_state.statusMessage = "Filter cleared.";
    } else if (ev.kind == tui::KeyKind::Backspace) {
        if (!m_state.processQuery.filter.empty())
            m_state.processQuery.filter.pop_back();
    } else if ((ev.kind == tui::KeyKind::Char) && (m_state.processQuery.filter.size() < 64U)) {
        m_state.processQuery.filter.push_back(ev.ch);
    } else {
        // Ignore non-filter navigation keys while editing filter text.
    }
}

/// @brief Process confirmation input for pending signal.
void InteractionController::handleConfirmKey(const tui::KeyEvent& ev, const ProcessSignaller& signaller)
{
    if ((ev.kind == tui::KeyKind::Char) && (ev.ch == 'y')) {
        const SignalOutcome out = signaller.dispatch(m_state.mode, true, m_pendingSignal);
        m_state.statusMessage   = out.message;
    } else {
        m_state.statusMessage = "Signal cancelled.";
    }
    m_confirmActive = false;
    m_state.confirmPrompt.clear();
}

/// @brief Process arrow and page navigation keys.
bool InteractionController::handleNavigationKey(const tui::KeyEvent& ev, std::size_t rowCount) noexcept
{
    if (ev.kind == tui::KeyKind::Up) {
        if (m_state.selectedProcess > 0U)
            --m_state.selectedProcess;
    } else if (ev.kind == tui::KeyKind::Down) {
        if ((m_state.selectedProcess + 1U) < rowCount)
            ++m_state.selectedProcess;
    } else if (ev.kind == tui::KeyKind::PageUp) {
        m_state.selectedProcess = m_state.selectedProcess > 10U ? (m_state.selectedProcess - 10U) : 0U;
    } else if (ev.kind == tui::KeyKind::PageDown) {
        if (rowCount > 0U)
            m_state.selectedProcess = std::min(m_state.selectedProcess + 10U, rowCount - 1U);
    } else {
        return false;
    }
    clampSelection(rowCount);
    return true;
}

/// @brief Arm two-step confirmation for one process signal.
void InteractionController::requestProcessSignal(
    SignalKind kind, const HostMetricsFrame& frame, const ProcessSignaller& signaller)
{
    if (m_state.selectedProcess >= frame.processes.size())
        return;
    const ProcessViewRow& target = frame.processes[m_state.selectedProcess];
    std::string reason {};
    if (!signaller.canSignalTarget(target.pid, reason)) {
        m_state.statusMessage = std::move(reason);
        return;
    }
    m_pendingSignal       = SignalRequest { target.pid, target.name, kind };
    m_confirmActive       = true;
    m_state.confirmPrompt = std::string("Confirm ") + (kind == SignalKind::Kill ? "SIGKILL" : "SIGTERM") + " PID "
        + std::to_string(target.pid) + " (" + target.name + ") [y/N]";
}

/// @brief Process display, sort, pause, and help keys.
void InteractionController::handleDisplayCommand(char ch)
{
    switch (ch) {
    case 'p':
    case ' ':
        m_state.paused = !m_state.paused;
        break;
    case 's':
        m_state.processQuery.sortKey = nextSortKey(m_state.processQuery.sortKey);
        break;
    case 'R':
        m_state.processQuery.descending = !m_state.processQuery.descending;
        break;
    case '/':
        m_state.editingFilter = true;
        break;
    case '?':
        m_state.showHelp = !m_state.showHelp;
        break;
    default:
        break;
    }
}

/// @brief Process one key in interactive mode.
bool InteractionController::handleInteractiveKey(
    const tui::KeyEvent& ev, const HostMetricsFrame& frame, const ProcessSignaller& signaller)
{
    if ((ev.kind == tui::KeyKind::CtrlC) || ((ev.kind == tui::KeyKind::Char) && (ev.ch == 'q')))
        return true;
    if (handleNavigationKey(ev, frame.processes.size()) || (ev.kind != tui::KeyKind::Char))
        return false;

    if (selectViewByDigit(ev.ch, m_state.view)) {
        m_state.statusMessage.clear();
        return false;
    }
    if (ev.ch == 'r') {
        m_state.mode          = UiMode::ReadOnly;
        m_state.showHelp      = false;
        m_state.editingFilter = false;
        m_confirmActive       = false;
        m_state.confirmPrompt.clear();
        m_state.statusMessage = "Returned to READ-ONLY mode.";
        return false;
    }
    if ((ev.ch == 'k') || (ev.ch == 'K')) {
        requestProcessSignal(ev.ch == 'K' ? SignalKind::Kill : SignalKind::Term, frame, signaller);
        return false;
    }
    handleDisplayCommand(ev.ch);
    return false;
}

/// @brief Dispatch one decoded keyboard event.
bool InteractionController::handleKey(
    const tui::KeyEvent& ev, const HostMetricsFrame& frame, const ProcessSignaller& signaller)
{
    clampSelection(frame.processes.size());
    if (m_state.mode == UiMode::ReadOnly)
        return handleReadOnlyKey(ev);
    if (m_confirmActive) {
        handleConfirmKey(ev, signaller);
        return false;
    }
    if (m_state.editingFilter) {
        handleFilterKey(ev);
        return false;
    }
    return handleInteractiveKey(ev, frame, signaller);
}

} // namespace vtop
