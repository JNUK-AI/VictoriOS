#include "vtop/DashboardView.hpp"

#include "tui/GraphWidgets.hpp"
#include "vtop/AlertFormatter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vtop {

namespace {

/// @brief Format a percentage with one decimal digit.
/// @param pct Percentage in `[0.0, 100.0]`.
/// @return Formatted text such as `42.5%`.
/// @satisfies VTOP-006-01
std::string formatPercent(double pct)
{
    char buf[24] {};
    std::snprintf(buf, sizeof(buf), "%.1f%%", pct);
    return std::string(buf);
}

/// @brief Format kilobytes as megabytes in metric SI (`MB`).
/// @param kb Kilobyte count.
/// @return Formatted text such as `128.0 MB`.
/// @satisfies VTOP-006-01
std::string formatMegabytes(std::uint64_t kb)
{
    char buf[32] {};
    std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(kb) / 1024.0);
    return std::string(buf);
}

/// @brief Format uptime seconds cleanly as `Hh Mm Ss`.
/// @param secs Elapsed seconds.
/// @return Compact uptime label.
/// @satisfies VTOP-006-01
std::string formatUptime(double secs)
{
    const double clamped      = (!std::isfinite(secs) || (secs <= 0.0)) ? 0.0 : std::min(secs, 1e15);
    const auto total          = static_cast<std::uint64_t>(clamped);
    const std::uint64_t hours = total / 3600ULL;
    const std::uint64_t mins  = (total % 3600ULL) / 60ULL;
    const std::uint64_t rem   = total % 60ULL;
    char buf[40] {};
    std::snprintf(buf, sizeof(buf), "%lluh %02llum %02llus", static_cast<unsigned long long>(hours),
        static_cast<unsigned long long>(mins), static_cast<unsigned long long>(rem));
    return std::string(buf);
}

/// @brief Render one labelled metric row with alert badge and bar.
/// @param canvas Destination canvas.
/// @param rowArea Target single-row rectangle.
/// @param label Row caption.
/// @param pct Percentage in `[0.0, 100.0]`.
/// @param encoder Style encoder.
/// @satisfies VTOP-006-01
void renderMetricBarRow(tui::Canvas& canvas, const tui::Rect& rowArea, const std::string& label, double pct,
    const tui::StyleEncoder& encoder)
{
    if (rowArea.empty())
        return;
    const AlertBadge badge = formatAlertBadge(classifyUtilisation(pct));
    std::string text       = label + " " + formatPercent(pct);
    if (!badge.marker.empty())
        text += " " + std::string(badge.marker);

    const int textW = std::min(rowArea.width, 28);
    tui::drawLabel(canvas, tui::Rect { rowArea.x, rowArea.y, textW, 1 }, text, badge.style);
    if (rowArea.width > (textW + 2)) {
        tui::drawBar(canvas, tui::Rect { rowArea.x + textW + 1, rowArea.y, rowArea.width - textW - 1, 1 }, pct, encoder,
            badge.style);
    }
}

} // namespace

/// @brief Render the top status header bar.
void renderHeaderBar(
    tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame, const DashboardState& state)
{
    if (bounds.empty())
        return;

    tui::CellStyle barStyle {};
    barStyle.reverse = true;
    barStyle.bold    = true;
    canvas.putClippedText(
        bounds.x, bounds.y, bounds.width, std::string(static_cast<std::size_t>(bounds.width), ' '), barStyle);

    const std::string modeStr  = state.mode == UiMode::ReadOnly ? "[READ-ONLY]" : "[INTERACTIVE]";
    const std::string pauseStr = state.paused ? " [PAUSED]" : "";
    char lineBuf[256] {};
    std::snprintf(lineBuf, sizeof(lineBuf), " VictoriOS vtop %s%s | Up %s | Load %.2f %.2f %.2f | %u ms | %s",
        modeStr.c_str(), pauseStr.c_str(), formatUptime(frame.raw.uptimeSeconds).c_str(), frame.raw.load.load1m,
        frame.raw.load.load5m, frame.raw.load.load15m, state.intervalMs,
        state.mode == UiMode::ReadOnly ? "i:interactive q:quit" : "1-7:view s:sort /:filter k:term r:ro q:quit");

    canvas.putClippedText(bounds.x, bounds.y, bounds.width, lineBuf, barStyle);
}

/// @brief Render processor and memory metrics.
void renderComputePanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const MetricHistory& history, const tui::StyleEncoder& encoder)
{
    const tui::Rect inner = tui::drawBox(canvas, bounds, "CPU & Memory", encoder);
    if (inner.empty())
        return;

    int y = inner.y;
    renderMetricBarRow(
        canvas, tui::Rect { inner.x, y++, inner.width, 1 }, "CPU", frame.compute.aggregateCpuPct, encoder);

    if (y < (inner.y + inner.height)) {
        std::array<double, kHistoryCapacity> samples {};
        const std::size_t count = history.cpuSeries().copyOrdered(samples);
        tui::drawSparkline(canvas, tui::Rect { inner.x, y++, inner.width, 1 },
            std::span<const double>(samples.data(), count), 100.0, encoder);
    }

    if (y < (inner.y + inner.height)) {
        const std::string memLabel
            = "MEM " + formatMegabytes(frame.compute.memUsedKb) + "/" + formatMegabytes(frame.compute.memTotalKb);
        renderMetricBarRow(
            canvas, tui::Rect { inner.x, y++, inner.width, 1 }, memLabel, frame.compute.memUsedPct, encoder);
    }

    if ((y < (inner.y + inner.height)) && (frame.compute.swapTotalKb > 0ULL)) {
        const std::string swapLabel
            = "SWP " + formatMegabytes(frame.compute.swapUsedKb) + "/" + formatMegabytes(frame.compute.swapTotalKb);
        renderMetricBarRow(
            canvas, tui::Rect { inner.x, y++, inner.width, 1 }, swapLabel, frame.compute.swapUsedPct, encoder);
    }

    for (std::size_t core = 0U; (core < frame.compute.perCoreCpuPct.size()) && (y < (inner.y + inner.height)); ++core) {
        renderMetricBarRow(canvas, tui::Rect { inner.x, y++, inner.width, 1 }, "cpu" + std::to_string(core),
            frame.compute.perCoreCpuPct[core], encoder);
    }
}

} // namespace vtop
