#include "vtop/SnapshotWriter.hpp"

#include <cmath>
#include <cstdio>
#include <sstream>

namespace vtop {

namespace {

/// @brief Convert `DomainStatus` into a stable lowercase string token.
/// @param status Availability classification.
/// @return `"available"`, `"unavailable"`, or `"parse_error"`.
/// @satisfies VTOP-008-02
const char* statusName(DomainStatus status) noexcept
{
    switch (status) {
    case DomainStatus::Available:
        return "available";
    case DomainStatus::Unavailable:
        return "unavailable";
    case DomainStatus::ParseError:
        return "parse_error";
    default:
        return "unavailable";
    }
}

/// @brief Format a finite double with two decimals.
/// @param val Double value.
/// @return Formatted decimal string.
/// @satisfies VTOP-008-02
std::string fmt2(double val)
{
    const double clean = std::isfinite(val) ? val : 0.0;
    char buf[32] {};
    std::snprintf(buf, sizeof(buf), "%.2f", clean);
    return std::string(buf);
}

} // namespace

/// @brief Escape special characters for JSON text.
std::string SnapshotWriter::escapeJsonString(std::string_view input)
{
    std::string out {};
    out.reserve(input.size() + 8U);
    for (const char ch : input) {
        const auto byte = static_cast<unsigned char>(ch);
        if (ch == '"')
            out += "\\\"";
        else if (ch == '\\')
            out += "\\\\";
        else if (ch == '\n')
            out += "\\n";
        else if (ch == '\r')
            out += "\\r";
        else if (ch == '\t')
            out += "\\t";
        else if (byte < 0x20U) {
            char hex[8] {};
            std::snprintf(hex, sizeof(hex), "\\u%04x", static_cast<unsigned>(byte));
            out += hex;
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

/// @brief Format one plain-text host snapshot.
std::string SnapshotWriter::writeText(const HostMetricsFrame& frame)
{
    std::ostringstream oss {};
    oss << "VictoriOS vtop snapshot\n";
    oss << "Uptime: " << fmt2(frame.raw.uptimeSeconds) << " s | Load: " << fmt2(frame.raw.load.load1m) << " "
        << fmt2(frame.raw.load.load5m) << " " << fmt2(frame.raw.load.load15m) << "\n";
    oss << "CPU: " << fmt2(frame.compute.aggregateCpuPct) << "% | Memory: " << frame.compute.memUsedKb << " kB / "
        << frame.compute.memTotalKb << " kB (" << fmt2(frame.compute.memUsedPct) << "%)\n";
    oss << "Domains: core=" << statusName(frame.raw.coreStatus) << " edac=" << statusName(frame.raw.edacStatus)
        << " redundancy=" << statusName(frame.raw.redundancyStatus) << " ras=" << statusName(frame.raw.rasStatus)
        << " storage=" << statusName(frame.raw.storageStatus) << " network=" << statusName(frame.raw.networkStatus)
        << " gpu=" << statusName(frame.raw.gpuStatus) << "\n";
    oss << "Processes: " << frame.processes.size() << " | GPUs: " << frame.gpus.size()
        << " | Disks: " << frame.diskRates.size() << " | Interfaces: " << frame.netRates.size() << "\n";
    return oss.str();
}

/// @brief Format one deterministic JSON host snapshot.
std::string SnapshotWriter::writeJson(const HostMetricsFrame& frame)
{
    std::ostringstream oss {};
    oss << "{";
    oss << "\"timestamp_ms\":" << frame.raw.timestampMs << ",";
    oss << "\"acquire_ms\":" << frame.raw.acquireDurationMs << ",";
    oss << "\"uptime_s\":" << fmt2(frame.raw.uptimeSeconds) << ",";
    oss << "\"cpu_pct\":" << fmt2(frame.compute.aggregateCpuPct) << ",";
    oss << "\"mem_used_kb\":" << frame.compute.memUsedKb << ",";
    oss << "\"mem_total_kb\":" << frame.compute.memTotalKb << ",";
    oss << "\"mem_pct\":" << fmt2(frame.compute.memUsedPct) << ",";
    oss << "\"domains\":{"
        << "\"core\":\"" << statusName(frame.raw.coreStatus) << "\","
        << "\"edac\":\"" << statusName(frame.raw.edacStatus) << "\","
        << "\"redundancy\":\"" << statusName(frame.raw.redundancyStatus) << "\","
        << "\"ras\":\"" << statusName(frame.raw.rasStatus) << "\","
        << "\"storage\":\"" << statusName(frame.raw.storageStatus) << "\","
        << "\"network\":\"" << statusName(frame.raw.networkStatus) << "\","
        << "\"gpu\":\"" << statusName(frame.raw.gpuStatus) << "\""
        << "},";
    oss << "\"process_count\":" << frame.processes.size() << ",";
    oss << "\"top_processes\":[";
    const std::size_t limit = frame.processes.size() < 5U ? frame.processes.size() : 5U;
    for (std::size_t i = 0U; i < limit; ++i) {
        if (i > 0U)
            oss << ",";
        oss << "{\"pid\":" << frame.processes[i].pid << ",\"cpu_pct\":" << fmt2(frame.processes[i].cpuPct)
            << ",\"rss_kb\":" << frame.processes[i].rssKb << ",\"cmd\":\""
            << escapeJsonString(frame.processes[i].cmdline) << "\"}";
    }
    oss << "]}\n";
    return oss.str();
}

} // namespace vtop
