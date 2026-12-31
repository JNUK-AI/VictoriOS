#pragma once

#include "tui/Canvas.hpp"
#include "tui/KeyDecoder.hpp"
#include "tui/TerminalSession.hpp"
#include "tui/Vt100Emitter.hpp"
#include "vtop/CliOptions.hpp"
#include "vtop/DashboardView.hpp"
#include "vtop/InteractionController.hpp"
#include "vtop/MetricsEngine.hpp"
#include "vtop/TelemetryReader.hpp"

#include <ostream>
#include <string>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Orchestrates telemetry acquisition, metric history, frame diffing, and input polling.
/// @satisfies VTOP-010-01
class VtopApp final {
public:
    /// @brief Construct a `vtop` runtime instance from validated CLI configuration.
    /// @param config Validated CLI configuration.
    /// @param signaller Optional guarded process signaller.
    explicit VtopApp(CliConfig config, ProcessSignaller signaller = ProcessSignaller {});

    /// @brief Execute one telemetry sample and metrics aggregation cycle.
    /// @return Constant reference to the updated metrics frame.
    const HostMetricsFrame& tickOnce();

    /// @brief Emit one `--once` text or JSON snapshot into `out` without raw terminal mode.
    /// @param out Destination output stream.
    /// @return Process exit code (`0`).
    int runOnce(std::ostream& out);

    /// @brief Render the latest metrics frame into a diffed VT100 byte sequence.
    /// @param cols Terminal width in columns.
    /// @param rows Terminal height in rows.
    /// @return Differential VT100 frame payload ready for a single write.
    [[nodiscard]] std::string renderFrame(std::uint16_t cols, std::uint16_t rows);

    /// @brief Run the live interactive/read-only terminal loop until quit or signal.
    /// @param inputFd Input terminal file descriptor.
    /// @param outputFd Output terminal file descriptor.
    /// @return Process exit code (`0`).
    int runLoop(int inputFd, int outputFd);

    /// @brief Feed one decoded key event into the interaction controller.
    /// @param ev Decoded key event.
    /// @return True when exit was requested.
    [[nodiscard]] bool processKeyEvent(const tui::KeyEvent& ev);

    /// @brief Access the active dashboard state.
    /// @return Constant reference to `DashboardState`.
    [[nodiscard]] const DashboardState& state() const noexcept;

private:
    /// @brief Poll `inputFd` for up to `timeoutMs` and process any arrived input bytes.
    /// @param inputFd Input file descriptor.
    /// @param timeoutMs Maximum poll duration in milliseconds.
    /// @return True when exit was requested.
    bool pollInput(int inputFd, int timeoutMs);

    /// @brief Validated CLI configuration.
    CliConfig m_config {};
    /// @brief Fault-isolated procfs reader.
    TelemetryReader m_reader {};
    /// @brief Stateful process CPU delta and sort/filter engine.
    ProcessModel m_processModel {};
    /// @brief Fixed 240-sample history store.
    MetricHistory m_history {};
    /// @brief Responsive multi-panel dashboard renderer.
    DashboardView m_view {};
    /// @brief Differential VT100 frame emitter.
    tui::Vt100Emitter m_emitter {};
    /// @brief Read-only default and guarded interactive controller.
    InteractionController m_controller {};
    /// @brief Guarded POSIX process signaller.
    ProcessSignaller m_signaller {};
    /// @brief Bounded VT100 input key decoder.
    tui::KeyDecoder m_keyDecoder {};
    /// @brief Previous raw snapshot for monotonic deltas.
    HostSnapshot m_prevSnapshot {};
    /// @brief True after capturing the initial snapshot.
    bool m_hasPrevSnapshot { false };
    /// @brief Unfiltered process rows from the most recent tick for lossless re-sorting and filtering.
    std::vector<ProcessViewRow> m_allProcesses {};
    /// @brief Latest aggregated host metrics frame.
    HostMetricsFrame m_frame {};
    /// @brief Previously flushed cell buffer for frame diffing.
    tui::Canvas m_prevCanvas {};
    /// @brief Current cell buffer being painted.
    tui::Canvas m_currCanvas {};
    /// @brief True before emitting the first full frame.
    bool m_firstFrame { true };
};

} // namespace vtop
