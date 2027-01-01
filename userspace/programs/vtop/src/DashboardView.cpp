#include "vtop/DashboardView.hpp"

#include "tui/GraphWidgets.hpp"

#include <array>

namespace vtop {

DashboardView::DashboardView(tui::RenderOptions options) noexcept
    : m_encoder(options)
{
}

/// @brief Render the compact terminal resize notice.
void DashboardView::renderResizeNotice(tui::Canvas& canvas) const
{
    const tui::Rect area { 0, 0, static_cast<int>(canvas.cols()), static_cast<int>(canvas.rows()) };
    const tui::Rect inner = tui::drawBox(canvas, area, "vtop", m_encoder);
    if (!inner.empty())
        tui::drawLabel(canvas, inner, "Resize terminal >= 80x24");
}

/// @brief Render the bottom status footer bar.
void DashboardView::renderFooterBar(tui::Canvas& canvas, int y, const DashboardState& state) const
{
    tui::CellStyle style {};
    style.reverse = true;
    const int w   = static_cast<int>(canvas.cols());
    canvas.putClippedText(0, y, w, std::string(static_cast<std::size_t>(w), ' '), style);

    std::string text {};
    if (!state.confirmPrompt.empty())
        text = " " + state.confirmPrompt;
    else if (state.editingFilter)
        text = " Filter: /" + state.processQuery.filter + "_ (Enter confirm, Esc cancel)";
    else if (state.showHelp)
        text = " Help: 1:All 2:CPU 3:GPU 4:Disk 5:Net 6:Proc 7:Rel p:Pause s/R:Sort /:Filter k/K:Signal r:RO q:Quit";
    else if (!state.statusMessage.empty())
        text = " " + state.statusMessage;
    else
        text = state.mode == UiMode::ReadOnly
            ? " Mode: READ-ONLY (press 'i' for interactive controls, 'q' to quit)"
            : " Mode: INTERACTIVE (press '?' for help, 'r' for read-only, 'q' to quit)";

    canvas.putClippedText(0, y, w, text, style);
}

/// @brief Render the multi-panel overview dashboard.
void DashboardView::renderOverview(tui::Canvas& canvas, const tui::Rect& body, const HostMetricsFrame& frame,
    const MetricHistory& history, const DashboardState& state) const
{
    if (body.height < 16) {
        const std::array<std::uint32_t, 2U> compactW = { 1U, 1U };
        const std::vector<tui::Rect> rows            = tui::Layout::splitVertical(body, compactW);
        renderComputePanel(canvas, rows[0], frame, history, m_encoder);
        renderProcessPanel(canvas, rows[1], frame, state, m_encoder);
        return;
    }

    const std::array<std::uint32_t, 3U> rowWeights = { 3U, 3U, 4U };
    const std::vector<tui::Rect> bands             = tui::Layout::splitVertical(body, rowWeights);

    const std::array<std::uint32_t, 2U> topWeights = { 3U, 2U };
    const std::vector<tui::Rect> topCols           = tui::Layout::splitHorizontal(bands[0], topWeights);
    renderComputePanel(canvas, topCols[0], frame, history, m_encoder);
    renderGpuPanel(canvas, topCols[1], frame, history, m_encoder);

    const std::array<std::uint32_t, 2U> midWeights = { 1U, 1U };
    const std::vector<tui::Rect> midCols           = tui::Layout::splitHorizontal(bands[1], midWeights);
    renderStoragePanel(canvas, midCols[0], frame, history, m_encoder);
    renderNetworkPanel(canvas, midCols[1], frame, history, m_encoder);

    const std::array<std::uint32_t, 2U> botWeights = { 3U, 2U };
    const std::vector<tui::Rect> botCols           = tui::Layout::splitHorizontal(bands[2], botWeights);
    renderProcessPanel(canvas, botCols[0], frame, state, m_encoder);
    renderReliabilityPanel(canvas, botCols[1], frame, m_encoder);
}

/// @brief Render the active zoomed domain view.
void DashboardView::renderZoomed(tui::Canvas& canvas, const tui::Rect& body, const HostMetricsFrame& frame,
    const MetricHistory& history, const DashboardState& state) const
{
    switch (state.view) {
    case DashboardViewKind::Overview:
        renderOverview(canvas, body, frame, history, state);
        break;
    case DashboardViewKind::Cpu:
        renderComputePanel(canvas, body, frame, history, m_encoder);
        break;
    case DashboardViewKind::Gpu:
        renderGpuPanel(canvas, body, frame, history, m_encoder);
        break;
    case DashboardViewKind::Storage:
        renderStoragePanel(canvas, body, frame, history, m_encoder);
        break;
    case DashboardViewKind::Network:
        renderNetworkPanel(canvas, body, frame, history, m_encoder);
        break;
    case DashboardViewKind::Processes:
        renderProcessPanel(canvas, body, frame, state, m_encoder);
        break;
    case DashboardViewKind::Reliability:
        renderReliabilityPanel(canvas, body, frame, m_encoder);
        break;
    default:
        renderOverview(canvas, body, frame, history, state);
        break;
    }
}

/// @brief Render the widget onto the canvas.
void DashboardView::render(
    tui::Canvas& canvas, const HostMetricsFrame& frame, const MetricHistory& history, const DashboardState& state) const
{
    canvas.clear();
    const int cols = static_cast<int>(canvas.cols());
    const int rows = static_cast<int>(canvas.rows());

    if ((cols < 40) || (rows < 12)) {
        renderResizeNotice(canvas);
        return;
    }

    renderHeaderBar(canvas, tui::Rect { 0, 0, cols, 1 }, frame, state);
    const tui::Rect body { 0, 1, cols, rows - 2 };
    renderZoomed(canvas, body, frame, history, state);
    renderFooterBar(canvas, rows - 1, state);
}

} // namespace vtop
