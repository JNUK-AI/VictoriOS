#include "vtop/MetricsEngine.hpp"

#include <cmath>

namespace vtop {

/// @brief Normalise vendor-neutral graphics metrics.
std::vector<GpuSummary> computeGpuMetrics(const std::vector<GpuRawSample>& rawGpus)
{
    std::vector<GpuSummary> out {};
    out.reserve(rawGpus.size());

    for (const GpuRawSample& raw : rawGpus) {
        GpuSummary item {};
        item.id         = raw.id;
        item.name       = raw.name.empty() ? ("gpu" + std::to_string(raw.id)) : raw.name;
        item.utilPct    = clampPercent(raw.utilPercent);
        item.memUsedKb  = raw.memUsedKb;
        item.memTotalKb = raw.memTotalKb;
        if (raw.memTotalKb > 0ULL)
            item.memUsedPct
                = clampPercent((static_cast<double>(raw.memUsedKb) * 100.0) / static_cast<double>(raw.memTotalKb));
        item.tempC    = std::isfinite(raw.tempC) ? raw.tempC : 0.0;
        item.powerW   = static_cast<double>(raw.powerMw) / 1000.0;
        item.clockMhz = raw.clockMhz;
        out.push_back(std::move(item));
    }
    return out;
}

} // namespace vtop
