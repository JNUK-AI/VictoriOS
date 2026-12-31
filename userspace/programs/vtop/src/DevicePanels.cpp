#include "vtop/DashboardView.hpp"

#include "tui/GraphWidgets.hpp"
#include "vtop/AlertFormatter.hpp"

#include <cstdio>

namespace vtop {

namespace {

/// @brief Format byte-per-second throughput in metric SI (`B/s`, `kB/s`, `MB/s`).
/// @param bps Throughput in bytes per second.
/// @return Human-readable throughput string.
/// @satisfies VTOP-006-02
std::string formatRateSi(double bps)
{
    char buf[32] {};
    if (bps >= 1000000.0)
        std::snprintf(buf, sizeof(buf), "%.1f MB/s", bps / 1000000.0);
    else if (bps >= 1000.0)
        std::snprintf(buf, sizeof(buf), "%.1f kB/s", bps / 1000.0);
    else
        std::snprintf(buf, sizeof(buf), "%.0f B/s", bps);
    return std::string(buf);
}

/// @brief Render an explicit unavailable or parse-error placeholder message inside `inner`.
/// @param canvas Destination canvas.
/// @param inner Panel content area.
/// @param status Domain availability state.
/// @param endpoint Virtual procfs endpoint label.
/// @satisfies VTOP-006-02
void renderDomainPlaceholder(
    tui::Canvas& canvas, const tui::Rect& inner, DomainStatus status, std::string_view endpoint)
{
    if (inner.empty())
        return;
    tui::CellStyle muted {};
    muted.foreground      = tui::Colour::BrightBlack;
    const std::string msg = status == DomainStatus::ParseError ? ("Malformed telemetry at " + std::string(endpoint))
                                                               : ("Unavailable (" + std::string(endpoint) + " absent)");
    tui::drawLabel(canvas, tui::Rect { inner.x, inner.y, inner.width, 1 }, msg, muted);
}

} // namespace

/// @brief Render vendor-neutral graphics metrics.
void renderGpuPanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const MetricHistory& history, const tui::StyleEncoder& encoder)
{
    const tui::Rect inner = tui::drawBox(canvas, bounds, "GPU (Vendor-Neutral)", encoder);
    if (inner.empty())
        return;
    if (frame.raw.gpuStatus != DomainStatus::Available) {
        renderDomainPlaceholder(canvas, inner, frame.raw.gpuStatus, "/proc/gpu");
        return;
    }

    int y = inner.y;
    std::array<double, kHistoryCapacity> samples {};
    const std::size_t count = history.gpuSeries().copyOrdered(samples);
    if ((count > 0U) && (y < (inner.y + inner.height))) {
        tui::drawSparkline(canvas, tui::Rect { inner.x, y++, inner.width, 1 },
            std::span<const double>(samples.data(), count), 100.0, encoder);
    }

    for (const GpuSummary& gpu : frame.gpus) {
        if (y >= (inner.y + inner.height))
            break;
        const AlertBadge badge = formatAlertBadge(classifyUtilisation(gpu.utilPct));
        char line[128] {};
        if (badge.marker.empty()) {
            std::snprintf(line, sizeof(line), "gpu%u %s %.0f%% VRAM %.0f%% %.0fC %.1fW %lluMHz", gpu.id,
                gpu.name.c_str(), gpu.utilPct, gpu.memUsedPct, gpu.tempC, gpu.powerW,
                static_cast<unsigned long long>(gpu.clockMhz));
        } else {
            std::snprintf(line, sizeof(line), "%s gpu%u %s %.0f%% VRAM %.0f%% %.0fC %.1fW", badge.marker.data(), gpu.id,
                gpu.name.c_str(), gpu.utilPct, gpu.memUsedPct, gpu.tempC, gpu.powerW);
        }
        tui::drawLabel(canvas, tui::Rect { inner.x, y++, inner.width, 1 }, line, badge.style);
    }
}

/// @brief Render block storage throughput metrics.
void renderStoragePanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const MetricHistory& history, const tui::StyleEncoder& encoder)
{
    const tui::Rect inner = tui::drawBox(canvas, bounds, "Storage I/O", encoder);
    if (inner.empty())
        return;
    if (frame.raw.storageStatus != DomainStatus::Available) {
        renderDomainPlaceholder(canvas, inner, frame.raw.storageStatus, "/proc/diskstats");
        return;
    }

    int y = inner.y;
    std::array<double, kHistoryCapacity> samples {};
    const std::size_t count = history.diskSeries().copyOrdered(samples);
    if ((count > 0U) && (y < (inner.y + inner.height))) {
        const double peak = history.diskSeries().maxValue() > 0.0 ? history.diskSeries().maxValue() : 1.0;
        tui::drawSparkline(canvas, tui::Rect { inner.x, y++, inner.width, 1 },
            std::span<const double>(samples.data(), count), peak, encoder);
    }

    for (const DiskRateSample& d : frame.diskRates) {
        if (y >= (inner.y + inner.height))
            break;
        char line[128] {};
        std::snprintf(line, sizeof(line), "%-8s R:%s W:%s %.0f IOPS %.1f ms", d.deviceName.c_str(),
            formatRateSi(d.readBytesPerSec).c_str(), formatRateSi(d.writeBytesPerSec).c_str(), d.iops, d.avgWaitMs);
        tui::drawLabel(canvas, tui::Rect { inner.x, y++, inner.width, 1 }, line);
    }
}

/// @brief Render network interface traffic metrics.
void renderNetworkPanel(tui::Canvas& canvas, const tui::Rect& bounds, const HostMetricsFrame& frame,
    const MetricHistory& history, const tui::StyleEncoder& encoder)
{
    const tui::Rect inner = tui::drawBox(canvas, bounds, "Network", encoder);
    if (inner.empty())
        return;
    if (frame.raw.networkStatus != DomainStatus::Available) {
        renderDomainPlaceholder(canvas, inner, frame.raw.networkStatus, "/proc/net/dev");
        return;
    }

    int y = inner.y;
    std::array<double, kHistoryCapacity> samples {};
    const std::size_t count = history.netSeries().copyOrdered(samples);
    if ((count > 0U) && (y < (inner.y + inner.height))) {
        const double peak = history.netSeries().maxValue() > 0.0 ? history.netSeries().maxValue() : 1.0;
        tui::drawSparkline(canvas, tui::Rect { inner.x, y++, inner.width, 1 },
            std::span<const double>(samples.data(), count), peak, encoder);
    }

    for (const NetRateSample& n : frame.netRates) {
        if (y >= (inner.y + inner.height))
            break;
        char line[128] {};
        std::snprintf(line, sizeof(line), "%-8s Rx:%s Tx:%s err:+%llu", n.interfaceName.c_str(),
            formatRateSi(n.rxBytesPerSec).c_str(), formatRateSi(n.txBytesPerSec).c_str(),
            static_cast<unsigned long long>(n.errorDelta));
        tui::drawLabel(canvas, tui::Rect { inner.x, y++, inner.width, 1 }, line);
    }
}

} // namespace vtop
