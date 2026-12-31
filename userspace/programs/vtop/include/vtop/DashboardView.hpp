#pragma once

#include "tui/Canvas.hpp"
#include "tui/Layout.hpp"
#include "tui/StyleEncoder.hpp"
#include "vtop/MetricsEngine.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Active dashboard view selection (overview plus six zoomed domain views).
/// @satisfies VTOP-007-01
enum class DashboardViewKind : std::uint8_t {
    Overview    = 0U, ///< Unified multi-domain host dashboard.
    Cpu         = 1U, ///< Zoomed CPU and memory view.
    Gpu         = 2U, ///< Zoomed vendor-neutral GPU view.
    Storage     = 3U, ///< Zoomed block storage I/O view.
    Network     = 4U, ///< Zoomed network interface view.
    Processes   = 5U, ///< Zoomed process table view.
    Reliability = 6U ///< Zoomed VictoriOS EDAC, redundancy, and RAS view.
};

/// @brief Operating mode controlling whether interactive navigation and signalling stay enabled.
/// @satisfies VTOP-009-01
enum class UiMode : std::uint8_t {
    ReadOnly    = 0U, ///< Safe read-only monitoring mode (default).
    Interactive = 1U ///< Explicit interactive navigation and guarded control mode.
};

/// @brief View state passed to the dashboard renderer each frame.
/// @satisfies VTOP-007-01
struct DashboardState final {
    /// @brief Current operating mode (`ReadOnly` by default).
    UiMode mode { UiMode::ReadOnly };
    /// @brief Active view selection.
    DashboardViewKind view { DashboardViewKind::Overview };
    /// @brief Configured refresh interval in milliseconds.
    std::uint32_t intervalMs { 1000U };
    /// @brief True when live metric sampling is paused.
    bool paused { false };
    /// @brief True when the inline help overlay is open.
    bool showHelp { false };
    /// @brief True while typing a process filter string.
    bool editingFilter { false };
    /// @brief Active process table sort and filter query.
    ProcessQuery processQuery {};
    /// @brief Process table scroll offset.
    std::size_t processScroll { 0U };
    /// @brief Selected process row index.
    std::size_t selectedProcess { 0U };
    /// @brief Pending signal confirmation prompt text (empty when none).
    std::string confirmPrompt {};
    /// @brief Transient status bar diagnostic message.
    std::string statusMessage {};
};

/// @brief Render top status header, mode badge, uptime, load averages, and key hints.
/// @param canvas Destination cell buffer.
/// @param bounds Panel rectangle.
/// @param frame Latest aggregated metrics frame.
/// @param state Active dashboard state.
/// @satisfies VTOP-006-01
void renderHeaderBar(
    tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame, const DashboardState& state);

/// @brief Render CPU and memory utilisation panel with sparkline and `MB` totals.
/// @param canvas Destination cell buffer.
/// @param bounds Panel rectangle.
/// @param frame Latest aggregated metrics frame.
/// @param history Fixed ring-buffer history store.
/// @param encoder Active style and glyph encoder.
/// @satisfies VTOP-006-01
void renderComputePanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const MetricHistory& history, const tui::StyleEncoder& encoder);

/// @brief Render vendor-neutral GPU panel or explicit unavailable placeholder.
/// @param canvas Destination cell buffer.
/// @param bounds Panel rectangle.
/// @param frame Latest aggregated metrics frame.
/// @param history Fixed ring-buffer history store.
/// @param encoder Active style and glyph encoder.
/// @satisfies VTOP-006-02
void renderGpuPanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const MetricHistory& history, const tui::StyleEncoder& encoder);

/// @brief Render block storage I/O panel or explicit unavailable placeholder.
/// @param canvas Destination cell buffer.
/// @param bounds Panel rectangle.
/// @param frame Latest aggregated metrics frame.
/// @param history Fixed ring-buffer history store.
/// @param encoder Active style and glyph encoder.
/// @satisfies VTOP-006-02
void renderStoragePanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const MetricHistory& history, const tui::StyleEncoder& encoder);

/// @brief Render network interface traffic panel or explicit unavailable placeholder.
/// @param canvas Destination cell buffer.
/// @param bounds Panel rectangle.
/// @param frame Latest aggregated metrics frame.
/// @param history Fixed ring-buffer history store.
/// @param encoder Active style and glyph encoder.
/// @satisfies VTOP-006-02
void renderNetworkPanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const MetricHistory& history, const tui::StyleEncoder& encoder);

/// @brief Render sortable process table panel.
/// @param canvas Destination cell buffer.
/// @param bounds Panel rectangle.
/// @param frame Latest aggregated metrics frame.
/// @param state Active selection and query state.
/// @param encoder Active style and glyph encoder.
/// @satisfies VTOP-006-03
void renderProcessPanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const DashboardState& state, const tui::StyleEncoder& encoder);

/// @brief Render VictoriOS EDAC, bad-RAM quarantine, redundancy, and RAS panel.
/// @param canvas Destination cell buffer.
/// @param bounds Panel rectangle.
/// @param frame Latest aggregated metrics frame.
/// @param encoder Active style and glyph encoder.
/// @satisfies VTOP-006-03
void renderReliabilityPanel(
    tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame, const tui::StyleEncoder& encoder);

/// @brief Top-level responsive dashboard router composing overview, zoomed views, and compact fallback.
/// @satisfies VTOP-007-01
class DashboardView final {
public:
    /// @brief Construct a dashboard view with explicit colour and ASCII options.
    /// @param options Render options passed to `tui::StyleEncoder`.
    explicit DashboardView(tui::RenderOptions options = {}) noexcept;

    /// @brief Paint the complete active view onto `canvas`.
    /// @param canvas Destination cell buffer.
    /// @param frame Latest aggregated metrics frame.
    /// @param history Fixed ring-buffer history store.
    /// @param state Active dashboard state.
    void render(tui::Canvas& canvas, const HostMetricsFrame& frame, const MetricHistory& history,
        const DashboardState& state) const;

private:
    /// @brief Paint the multi-panel overview adapted to current viewport size.
    /// @param canvas Destination cell buffer.
    /// @param body Content area below the header bar.
    /// @param frame Latest metrics frame.
    /// @param history Fixed history store.
    /// @param state Active dashboard state.
    void renderOverview(tui::Canvas& canvas, const tui::Rect& body, const HostMetricsFrame& frame,
        const MetricHistory& history, const DashboardState& state) const;

    /// @brief Paint one zoomed domain view filling `body`.
    /// @param canvas Destination cell buffer.
    /// @param body Content area below the header bar.
    /// @param frame Latest metrics frame.
    /// @param history Fixed history store.
    /// @param state Active dashboard state.
    void renderZoomed(tui::Canvas& canvas, const tui::Rect& body, const HostMetricsFrame& frame,
        const MetricHistory& history, const DashboardState& state) const;

    /// @brief Paint the centred resize notice when viewport falls below 40 by 12 cells.
    /// @param canvas Destination cell buffer.
    /// @satisfies VTOP-007-02
    void renderResizeNotice(tui::Canvas& canvas) const;

    /// @brief Paint the bottom footer prompt, filter input, or status message line.
    /// @param canvas Destination cell buffer.
    /// @param y Footer row index.
    /// @param state Active dashboard state.
    void renderFooterBar(tui::Canvas& canvas, int y, const DashboardState& state) const;

    /// @brief Style encoder controlling colour and glyph output.
    tui::StyleEncoder m_encoder {};
};

} // namespace vtop
