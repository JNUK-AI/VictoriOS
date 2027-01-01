#pragma once

#include "tui/KeyDecoder.hpp"
#include "vtop/DashboardView.hpp"

#include <cstdint>
#include <functional>
#include <string>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Allowed process termination signals dispatched under interactive confirmation.
/// @satisfies VTOP-009-03
enum class SignalKind : std::uint8_t {
    Term = 0U, ///< Graceful termination (`SIGTERM`).
    Kill = 1U ///< Immediate termination (`SIGKILL`).
};

/// @brief Validated signal request awaiting explicit user confirmation.
/// @satisfies VTOP-009-03
struct SignalRequest final {
    /// @brief Target process identifier.
    std::int32_t targetPid { 0 };
    /// @brief Target process display name.
    std::string targetName {};
    /// @brief Requested signal kind.
    SignalKind signal { SignalKind::Term };
    /// @brief Expected `/proc/<pid>/stat` start time ticks (`0` skips check in synthetic tests).
    std::uint64_t expectedStartTicks { 0ULL };
};

/// @brief Result of attempting a guarded process signal dispatch.
/// @satisfies VTOP-009-03
struct SignalOutcome final {
    /// @brief True when the OS signal call succeeded.
    bool dispatched { false };
    /// @brief Human-readable diagnostic message for the status bar.
    std::string message {};
};

/// @brief Injectable OS signal dispatch callback (`(pid, signo) -> errno_or_zero`).
/// @satisfies VTOP-009-03
using SignalDispatchFn = std::function<int(std::int32_t, int)>;

/// @brief Guarded POSIX process signaller enforcing interactive mode, confirmation, and PID protection.
/// @satisfies VTOP-009-03
class ProcessSignaller final {
public:
    /// @brief Construct a signaller with explicit self PID and optional test dispatch seam.
    /// @param selfPid Current `vtop` process identifier (`getpid()` when `<= 0`).
    /// @param dispatcher Optional mock signal dispatcher (defaults to POSIX `kill`).
    explicit ProcessSignaller(std::int32_t selfPid = 0, SignalDispatchFn dispatcher = {});

    /// @brief Check whether `targetPid` is eligible to receive a signal.
    /// @param targetPid Candidate process identifier.
    /// @param reason Output rejection reason when false.
    /// @return True when `targetPid > 1` and `targetPid != selfPid`.
    [[nodiscard]] bool canSignalTarget(std::int32_t targetPid, std::string& reason) const;

    /// @brief Dispatch `request` only when `mode == Interactive` and `confirmed == true`.
    /// @param mode Current operating mode.
    /// @param confirmed True only after explicit `y` user confirmation.
    /// @param request Target PID and signal kind.
    /// @return Outcome with status message and dispatch flag.
    [[nodiscard]] SignalOutcome dispatch(UiMode mode, bool confirmed, const SignalRequest& request) const;

    /// @brief Return protected self PID.
    /// @return Protected process identifier.
    [[nodiscard]] std::int32_t selfPid() const noexcept;

private:
    /// @brief Protected `vtop` process identifier.
    std::int32_t m_selfPid { 0 };
    /// @brief Underlying signal delivery function.
    SignalDispatchFn m_dispatcher {};
};

/// @brief State machine handling read-only default mode, interactive controls, and confirmation flow.
/// @satisfies VTOP-009-01
class InteractionController final {
public:
    /// @brief Construct a controller defaulting to safe read-only mode unless `startInteractive` is true.
    /// @param initialView Initial active view.
    /// @param intervalMs Configured refresh interval in milliseconds.
    /// @param startInteractive True when `--interactive` was passed explicitly.
    explicit InteractionController(DashboardViewKind initialView = DashboardViewKind::Overview,
        std::uint32_t intervalMs = 1000U, bool startInteractive = false);

    /// @brief Process one decoded keyboard event and return true when the user requested exit.
    /// @param ev Decoded key event.
    /// @param frame Latest host metrics frame (for process selection bounds).
    /// @param signaller Guarded signal dispatcher.
    /// @return True when exit was requested.
    /// @satisfies VTOP-009-02
    [[nodiscard]] bool handleKey(
        const tui::KeyEvent& ev, const HostMetricsFrame& frame, const ProcessSignaller& signaller);

    /// @brief Access current dashboard state.
    /// @return Constant reference to dashboard state.
    [[nodiscard]] const DashboardState& state() const noexcept;

    /// @brief Report whether read-only mode is currently active.
    /// @return True while in safe read-only mode.
    /// @satisfies VTOP-009-01
    [[nodiscard]] bool isReadOnly() const noexcept;

private:
    /// @brief Handle keys while in strict read-only mode (`q`, `Ctrl-C`, `i` only).
    /// @param ev Decoded key event.
    /// @return True when exit was requested.
    bool handleReadOnlyKey(const tui::KeyEvent& ev);

    /// @brief Handle keys while typing a process filter substring.
    /// @param ev Decoded key event.
    void handleFilterKey(const tui::KeyEvent& ev);

    /// @brief Handle `y`/`n`/`Esc` while a signal confirmation prompt is active.
    /// @param ev Decoded key event.
    /// @param signaller Guarded signal dispatcher.
    void handleConfirmKey(const tui::KeyEvent& ev, const ProcessSignaller& signaller);

    /// @brief Handle arrow and page navigation keys in interactive mode.
    /// @param ev Decoded key event.
    /// @param rowCount Current process row count.
    /// @return True when `ev` was consumed as a navigation key.
    bool handleNavigationKey(const tui::KeyEvent& ev, std::size_t rowCount) noexcept;

    /// @brief Arm a two-step signal confirmation prompt for the selected process.
    /// @param kind Requested termination signal (`Term` or `Kill`).
    /// @param frame Latest metrics frame.
    /// @param signaller Guarded signal dispatcher.
    void requestProcessSignal(SignalKind kind, const HostMetricsFrame& frame, const ProcessSignaller& signaller);

    /// @brief Handle view-toggle, pause, sort, filter, and help keys in interactive mode.
    /// @param ch Printable command character.
    void handleDisplayCommand(char ch);

    /// @brief Handle navigation, view switching, sorting, and signal request keys in interactive mode.
    /// @param ev Decoded key event.
    /// @param frame Latest host metrics frame.
    /// @param signaller Guarded signal dispatcher.
    /// @return True when exit was requested.
    bool handleInteractiveKey(
        const tui::KeyEvent& ev, const HostMetricsFrame& frame, const ProcessSignaller& signaller);

    /// @brief Clamp process selection and scroll offset against current row count.
    /// @param rowCount Visible process row count.
    void clampSelection(std::size_t rowCount) noexcept;

    /// @brief Active dashboard view state.
    DashboardState m_state {};
    /// @brief True when a two-step signal confirmation prompt is active.
    bool m_confirmActive { false };
    /// @brief Pending signal request awaiting `y` confirmation.
    SignalRequest m_pendingSignal {};
};

} // namespace vtop
