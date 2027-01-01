#pragma once

#include "vtop/MetricsTypes.hpp"

#include <array>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Clamp a percentage into `[0.0, 100.0]`, mapping non-finite values to `0.0`.
/// @param value Raw percentage value.
/// @return Clamped percentage in `[0.0, 100.0]`.
/// @satisfies VTOP-004-01
[[nodiscard]] double clampPercent(double value) noexcept;

/// @brief Compute an overflow-safe non-negative delta between two monotonic counters.
/// @param previous Prior counter value.
/// @param current Latest counter value.
/// @return `current - previous` when monotonic, else `0`.
/// @satisfies VTOP-004-02
[[nodiscard]] std::uint64_t safeCounterDelta(std::uint64_t previous, std::uint64_t current) noexcept;

/// @brief Compute per-second rate safely, returning `0.0` when `elapsedMs == 0`.
/// @param deltaUnits Non-negative delta units.
/// @param elapsedMs Elapsed monotonic milliseconds.
/// @return Rate in units per second (`>= 0.0`).
/// @satisfies VTOP-004-02
[[nodiscard]] double safeRatePerSecond(double deltaUnits, std::uint64_t elapsedMs) noexcept;

/// @brief Compute clamped CPU, memory, and swap summaries from consecutive snapshots.
/// @param previous Prior host snapshot (nullptr on first tick).
/// @param current Latest host snapshot.
/// @return Computed summary with every percentage in `[0.0, 100.0]`.
/// @satisfies VTOP-004-01
[[nodiscard]] ComputeSummary computeCpuMemoryMetrics(const HostSnapshot* previous, const HostSnapshot& current);

/// @brief Compute block storage throughput, `IOPS`, and wait latency rates across consecutive snapshots.
/// @param previous Prior host snapshot (nullptr on first tick).
/// @param current Latest host snapshot.
/// @return Vector of per-device storage rates.
/// @satisfies VTOP-004-02
[[nodiscard]] std::vector<DiskRateSample> computeDiskRateMetrics(
    const HostSnapshot* previous, const HostSnapshot& current);

/// @brief Compute network interface Rx/Tx byte and packet rates across consecutive snapshots.
/// @param previous Prior host snapshot (nullptr on first tick).
/// @param current Latest host snapshot.
/// @return Vector of per-interface network rates.
/// @satisfies VTOP-004-02
[[nodiscard]] std::vector<NetRateSample> computeNetRateMetrics(
    const HostSnapshot* previous, const HostSnapshot& current);

/// @brief Normalise vendor-neutral GPU utilisation, memory ratio, temperature, and watts.
/// @param rawGpus Raw GPU records from `/proc/gpu`.
/// @return Normalised GPU summaries.
/// @satisfies VTOP-004-03
[[nodiscard]] std::vector<GpuSummary> computeGpuMetrics(const std::vector<GpuRawSample>& rawGpus);

/// @brief Stateful process table calculator performing CPU deltas, filtering, and deterministic sorting.
/// @satisfies VTOP-005-01
class ProcessModel final {
public:
    /// @brief Update per-process CPU deltas and return unfiltered rows for this tick.
    /// @param current Latest host snapshot.
    /// @param totalCpuDeltaTicks Elapsed aggregate CPU ticks since the previous snapshot.
    /// @return Unfiltered process rows with up-to-date CPU percentages.
    [[nodiscard]] std::vector<ProcessViewRow> sampleTick(const HostSnapshot& current, std::uint64_t totalCpuDeltaTicks);

    /// @brief Filter and sort an already-sampled tick without mutating tick history.
    /// @param allRows Unfiltered rows from the current tick.
    /// @param query Active sort key, sort direction, and substring filter.
    /// @return Ordered visible process rows.
    [[nodiscard]] static std::vector<ProcessViewRow> applyQuery(
        const std::vector<ProcessViewRow>& allRows, const ProcessQuery& query);

    /// @brief Update per-process CPU deltas and return filtered, sorted rows matching `query`.
    /// @param current Latest host snapshot.
    /// @param totalCpuDeltaTicks Elapsed aggregate CPU ticks since the previous snapshot.
    /// @param query Active sort key, sort direction, and substring filter.
    /// @return Ordered visible process rows.
    [[nodiscard]] std::vector<ProcessViewRow> buildRows(
        const HostSnapshot& current, std::uint64_t totalCpuDeltaTicks, const ProcessQuery& query);

    /// @brief Check case-insensitive ASCII substring membership.
    /// @param haystack Candidate string.
    /// @param needle Case-insensitive search needle.
    /// @return True when `needle` is empty or occurs inside `haystack`.
    [[nodiscard]] static bool matchesFilter(std::string_view haystack, std::string_view needle) noexcept;

    /// @brief Clear cached previous PID tick history.
    void reset();

private:
    /// @brief Previous cumulative CPU ticks indexed by PID for delta computation.
    std::unordered_map<std::int32_t, std::uint64_t> m_prevPidTicks {};
};

/// @brief Pre-allocated fixed-capacity history store for dashboard sparklines.
/// @satisfies VTOP-005-02
class MetricHistory final {
public:
    /// @brief Push one aggregated metrics frame into every fixed ring buffer without heap allocation.
    /// @param frame Latest aggregated host metrics frame.
    void record(const HostMetricsFrame& frame) noexcept;

    /// @brief Clear all stored time series.
    void reset() noexcept;

    /// @brief Access aggregate CPU percentage history.
    /// @return Constant reference to CPU ring series.
    [[nodiscard]] const RingSeries& cpuSeries() const noexcept;

    /// @brief Access memory percentage history.
    /// @return Constant reference to memory ring series.
    [[nodiscard]] const RingSeries& memorySeries() const noexcept;

    /// @brief Access total storage throughput history (`B/s`).
    /// @return Constant reference to storage ring series.
    [[nodiscard]] const RingSeries& diskSeries() const noexcept;

    /// @brief Access total network throughput history (`B/s`).
    /// @return Constant reference to network ring series.
    [[nodiscard]] const RingSeries& netSeries() const noexcept;

    /// @brief Access peak GPU utilisation percentage history.
    /// @return Constant reference to GPU ring series.
    [[nodiscard]] const RingSeries& gpuSeries() const noexcept;

private:
    /// @brief Aggregate CPU percentage history (`240` samples).
    RingSeries m_cpu {};
    /// @brief Memory utilisation percentage history (`240` samples).
    RingSeries m_memory {};
    /// @brief Aggregate storage throughput history (`240` samples).
    RingSeries m_disk {};
    /// @brief Aggregate network throughput history (`240` samples).
    RingSeries m_net {};
    /// @brief Peak GPU utilisation percentage history (`240` samples).
    RingSeries m_gpu {};
};

} // namespace vtop
