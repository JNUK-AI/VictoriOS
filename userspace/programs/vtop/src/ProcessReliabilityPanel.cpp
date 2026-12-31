#include "vtop/DashboardView.hpp"

#include "tui/GraphWidgets.hpp"
#include "tui/TableWidget.hpp"
#include "vtop/AlertFormatter.hpp"

#include <cstdio>

namespace vtop {

namespace {

/// @brief Return short sort label for the process panel title.
/// @param query Active process sort and filter query.
/// @return Title suffix such as `sort:CPU desc`.
/// @satisfies VTOP-006-03
std::string formatSortTitle(const ProcessQuery& query)
{
    const char* keyName = "CPU";
    switch (query.sortKey) {
    case ProcessSortKey::Cpu:
        keyName = "CPU";
        break;
    case ProcessSortKey::Memory:
        keyName = "MEM";
        break;
    case ProcessSortKey::Pid:
        keyName = "PID";
        break;
    case ProcessSortKey::Name:
        keyName = "NAME";
        break;
    default:
        keyName = "CPU";
        break;
    }
    std::string title = std::string("Processes (") + keyName + (query.descending ? " desc" : " asc") + ")";
    if (!query.filter.empty())
        title += " filter:" + query.filter;
    return title;
}

} // namespace

/// @brief Render the sortable process table panel.
void renderProcessPanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const DashboardState& state, const tui::StyleEncoder& encoder)
{
    const tui::Rect inner = tui::drawBox(canvas, bounds, formatSortTitle(state.processQuery), encoder);
    if (inner.empty())
        return;

    tui::TableView table {};
    table.columns           = { tui::TableColumn { "PID", 6, tui::ColumnAlign::Right },
        tui::TableColumn { "S", 2, tui::ColumnAlign::Left }, tui::TableColumn { "CPU%", 6, tui::ColumnAlign::Right },
        tui::TableColumn { "RSS(MB)", 8, tui::ColumnAlign::Right },
        tui::TableColumn { "COMMAND", 0, tui::ColumnAlign::Left } };
    table.scrollOffset      = state.processScroll;
    table.selectedRow       = state.selectedProcess;
    table.highlightSelected = (state.mode == UiMode::Interactive);

    table.rows.reserve(frame.processes.size());
    for (const ProcessViewRow& p : frame.processes) {
        char cpuBuf[16] {};
        char rssBuf[16] {};
        std::snprintf(cpuBuf, sizeof(cpuBuf), "%.1f", p.cpuPct);
        std::snprintf(rssBuf, sizeof(rssBuf), "%.1f", static_cast<double>(p.rssKb) / 1024.0);
        table.rows.push_back(
            { std::to_string(p.pid), std::string(1U, p.state), std::string(cpuBuf), std::string(rssBuf), p.cmdline });
    }

    tui::CellStyle headerStyle {};
    headerStyle.foreground = tui::Colour::Cyan;
    tui::TableWidget::render(canvas, inner, table, headerStyle);
}

/// @brief Format EDAC summary line for the reliability panel.
/// @param raw Host snapshot.
/// @return Human-readable EDAC summary line.
/// @satisfies VTOP-006-03
std::string formatEdacLine(const HostSnapshot& raw)
{
    if (raw.edacStatus != DomainStatus::Available)
        return "EDAC: Unavailable (/proc/edac absent)";
    char line[160] {};
    std::snprintf(line, sizeof(line), "EDAC: CE=%llu UE=%llu Quarantined=%llu Scrubbed=%llu Tracked=%llu",
        static_cast<unsigned long long>(raw.edac.correctedErrors),
        static_cast<unsigned long long>(raw.edac.uncorrectableErrors),
        static_cast<unsigned long long>(raw.edac.quarantinedFrames),
        static_cast<unsigned long long>(raw.edac.scrubbedPages),
        static_cast<unsigned long long>(raw.edac.trackedPages));
    return std::string(line);
}

/// @brief Format redundancy group summary line for the reliability panel.
/// @param raw Host snapshot.
/// @return Human-readable redundancy summary line.
/// @satisfies VTOP-006-03
std::string formatRedundancyLine(const HostSnapshot& raw)
{
    if (raw.redundancyStatus != DomainStatus::Available)
        return "Redundancy: Unavailable (/proc/redundancy absent)";
    char line[160] {};
    std::snprintf(line, sizeof(line), "Redundancy: Groups=%llu Active=%llu QuorumFail=%llu Failovers=%llu",
        static_cast<unsigned long long>(raw.redundancy.groupCount),
        static_cast<unsigned long long>(raw.redundancy.activeReplicas),
        static_cast<unsigned long long>(raw.redundancy.quorumFailures),
        static_cast<unsigned long long>(raw.redundancy.failovers));
    return std::string(line);
}

/// @brief Format platform RAS summary line for the reliability panel.
/// @param raw Host snapshot.
/// @return Human-readable RAS summary line.
/// @satisfies VTOP-006-03
std::string formatRasLine(const HostSnapshot& raw)
{
    if (raw.rasStatus != DomainStatus::Available)
        return "RAS: Unavailable (/proc/ras absent)";
    char line[160] {};
    std::snprintf(line, sizeof(line), "RAS: Sev=%llu ImcCE=%llu MaxTemp=%lluC GPUs=%llu Failovers=%llu",
        static_cast<unsigned long long>(raw.ras.iioSeverity), static_cast<unsigned long long>(raw.ras.imcCorrErrors),
        static_cast<unsigned long long>(raw.ras.imcMaxTempC), static_cast<unsigned long long>(raw.ras.gpuCount),
        static_cast<unsigned long long>(raw.ras.platformFailovers));
    return std::string(line);
}

/// @brief Render hardware and software reliability summaries.
void renderReliabilityPanel(
    tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame, const tui::StyleEncoder& encoder)
{
    const AlertBadge badge = formatAlertBadge(classifyReliability(frame.raw));
    std::string title
        = badge.marker.empty() ? "Reliability (EDAC/RAS)" : (std::string(badge.marker) + " Reliability (EDAC/RAS)");

    const tui::Rect inner = tui::drawBox(canvas, bounds, title, encoder, badge.style);
    if (inner.empty())
        return;

    int y = inner.y;
    if (y < (inner.y + inner.height))
        tui::drawLabel(canvas, tui::Rect { inner.x, y++, inner.width, 1 }, formatEdacLine(frame.raw), badge.style);
    if (y < (inner.y + inner.height))
        tui::drawLabel(canvas, tui::Rect { inner.x, y++, inner.width, 1 }, formatRedundancyLine(frame.raw));
    if (y < (inner.y + inner.height))
        tui::drawLabel(canvas, tui::Rect { inner.x, y++, inner.width, 1 }, formatRasLine(frame.raw));
}

} // namespace vtop
