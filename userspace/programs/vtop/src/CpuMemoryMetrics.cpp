#include "vtop/MetricsEngine.hpp"

#include <algorithm>
#include <cmath>

namespace vtop {

namespace {

/// @brief Compute clamped CPU busy percentage between two `CpuCounterRow` samples.
/// @param prev Prior CPU row (nullptr on first tick).
/// @param curr Latest CPU row.
/// @return Utilisation percentage strictly inside `[0.0, 100.0]`.
/// @satisfies VTOP-004-01
double computeRowCpuPercent(const CpuCounterRow* prev, const CpuCounterRow& curr) noexcept
{
    if (prev == nullptr) {
        const std::uint64_t total = curr.totalTicks();
        if (total == 0ULL)
            return 0.0;
        return clampPercent((static_cast<double>(curr.busyTicks()) * 100.0) / static_cast<double>(total));
    }

    const std::uint64_t deltaTotal = safeCounterDelta(prev->totalTicks(), curr.totalTicks());
    const std::uint64_t deltaBusy  = safeCounterDelta(prev->busyTicks(), curr.busyTicks());
    if (deltaTotal == 0ULL)
        return 0.0;
    return clampPercent((static_cast<double>(deltaBusy) * 100.0) / static_cast<double>(deltaTotal));
}

} // namespace

/// @brief Clamp one percentage within zero to hundred.
double clampPercent(double value) noexcept
{
    if (!std::isfinite(value))
        return 0.0;
    return std::clamp(value, 0.0, 100.0);
}

/// @brief Compute processor and memory utilisation summaries.
ComputeSummary computeCpuMemoryMetrics(const HostSnapshot* previous, const HostSnapshot& current)
{
    ComputeSummary out {};
    const CpuCounterRow* prevAgg = previous != nullptr ? &previous->aggregateCpu : nullptr;
    out.aggregateCpuPct          = computeRowCpuPercent(prevAgg, current.aggregateCpu);

    out.perCoreCpuPct.reserve(current.perCoreCpu.size());
    for (std::size_t i = 0U; i < current.perCoreCpu.size(); ++i) {
        const CpuCounterRow* prevCore = nullptr;
        if ((previous != nullptr) && (i < previous->perCoreCpu.size())
            && (previous->perCoreCpu[i].label == current.perCoreCpu[i].label)) {
            prevCore = &previous->perCoreCpu[i];
        }
        out.perCoreCpuPct.push_back(computeRowCpuPercent(prevCore, current.perCoreCpu[i]));
    }

    const MemoryCounters& mem = current.memory;
    out.memTotalKb            = mem.memTotalKb;
    const std::uint64_t avail = mem.memAvailableKb > 0ULL ? mem.memAvailableKb : mem.memFreeKb;
    out.memUsedKb             = mem.memTotalKb >= avail ? (mem.memTotalKb - avail) : 0ULL;
    if (out.memTotalKb > 0ULL)
        out.memUsedPct
            = clampPercent((static_cast<double>(out.memUsedKb) * 100.0) / static_cast<double>(out.memTotalKb));

    out.swapTotalKb = mem.swapTotalKb;
    out.swapUsedKb  = mem.swapTotalKb >= mem.swapFreeKb ? (mem.swapTotalKb - mem.swapFreeKb) : 0ULL;
    if (out.swapTotalKb > 0ULL)
        out.swapUsedPct
            = clampPercent((static_cast<double>(out.swapUsedKb) * 100.0) / static_cast<double>(out.swapTotalKb));

    return out;
}

} // namespace vtop
