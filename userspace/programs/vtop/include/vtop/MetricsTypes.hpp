#pragma once

#include "vtop/TelemetryTypes.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Fixed time-series sample capacity retained per metric ring buffer.
/// @satisfies VTOP-005-02
inline constexpr std::size_t kHistoryCapacity = 240U;

/// @brief Computed CPU, memory, and swap percentages clamped strictly inside `[0.0, 100.0]`.
/// @satisfies VTOP-004-01
struct ComputeSummary final {
    /// @brief Aggregate CPU busy percentage.
    double aggregateCpuPct { 0.0 };
    /// @brief Per-core CPU busy percentages.
    std::vector<double> perCoreCpuPct {};
    /// @brief Used memory in `kB`.
    std::uint64_t memUsedKb { 0ULL };
    /// @brief Total memory in `kB`.
    std::uint64_t memTotalKb { 0ULL };
    /// @brief Memory utilisation percentage (`0`..`100`).
    double memUsedPct { 0.0 };
    /// @brief Used swap in `kB`.
    std::uint64_t swapUsedKb { 0ULL };
    /// @brief Total swap in `kB`.
    std::uint64_t swapTotalKb { 0ULL };
    /// @brief Swap utilisation percentage (`0`..`100`).
    double swapUsedPct { 0.0 };
};

/// @brief Computed per-device block storage rates over one monotonic interval.
/// @satisfies VTOP-004-02
struct DiskRateSample final {
    /// @brief Block device name.
    std::string deviceName {};
    /// @brief Read throughput in bytes per second (`B/s`).
    double readBytesPerSec { 0.0 };
    /// @brief Write throughput in bytes per second (`B/s`).
    double writeBytesPerSec { 0.0 };
    /// @brief Combined read and write operations per second (`IOPS`).
    double iops { 0.0 };
    /// @brief Average I/O wait latency in milliseconds (`ms`).
    double avgWaitMs { 0.0 };
    /// @brief Current in-flight operations.
    std::uint64_t inFlightOps { 0ULL };
};

/// @brief Computed per-interface network traffic rates over one monotonic interval.
/// @satisfies VTOP-004-02
struct NetRateSample final {
    /// @brief Network interface name.
    std::string interfaceName {};
    /// @brief Receive rate in bytes per second (`B/s`).
    double rxBytesPerSec { 0.0 };
    /// @brief Transmit rate in bytes per second (`B/s`).
    double txBytesPerSec { 0.0 };
    /// @brief Receive packet rate (`packets/s`).
    double rxPacketsPerSec { 0.0 };
    /// @brief Transmit packet rate (`packets/s`).
    double txPacketsPerSec { 0.0 };
    /// @brief Receive plus transmit error delta over this tick.
    std::uint64_t errorDelta { 0ULL };
};

/// @brief Normalised vendor-neutral GPU metrics.
/// @satisfies VTOP-004-03
struct GpuSummary final {
    /// @brief Zero-based GPU identifier.
    std::uint32_t id { 0U };
    /// @brief Vendor-neutral GPU display name.
    std::string name {};
    /// @brief Clamped GPU utilisation (`0`..`100`).
    double utilPct { 0.0 };
    /// @brief Clamped GPU memory utilisation (`0`..`100`).
    double memUsedPct { 0.0 };
    /// @brief Used GPU memory in `kB`.
    std::uint64_t memUsedKb { 0ULL };
    /// @brief Total GPU memory in `kB`.
    std::uint64_t memTotalKb { 0ULL };
    /// @brief Temperature in degrees Celsius.
    double tempC { 0.0 };
    /// @brief Power draw in watts (`W`).
    double powerW { 0.0 };
    /// @brief Core clock in `MHz`.
    std::uint64_t clockMhz { 0ULL };
};

/// @brief Process row enriched with computed per-tick CPU percentage.
/// @satisfies VTOP-005-01
struct ProcessViewRow final {
    /// @brief Process identifier.
    std::int32_t pid { 0 };
    /// @brief Process state character.
    char state { '?' };
    /// @brief Per-tick CPU utilisation percentage (`0`..`100`).
    double cpuPct { 0.0 };
    /// @brief Resident memory in `kB`.
    std::uint64_t rssKb { 0ULL };
    /// @brief Process name.
    std::string name {};
    /// @brief Display command line.
    std::string cmdline {};
};

/// @brief Sort criteria for the interactive process table.
/// @satisfies VTOP-005-01
enum class ProcessSortKey : std::uint8_t {
    Cpu    = 0U, ///< Sort by CPU percentage.
    Memory = 1U, ///< Sort by resident memory (`kB`).
    Pid    = 2U, ///< Sort by process identifier.
    Name   = 3U ///< Sort lexicographically by process name.
};

/// @brief Active sort and substring filter settings for the process model.
/// @satisfies VTOP-005-01
struct ProcessQuery final {
    /// @brief Active column sort key.
    ProcessSortKey sortKey { ProcessSortKey::Cpu };
    /// @brief True for descending order, false for ascending order.
    bool descending { true };
    /// @brief Case-insensitive ASCII substring filter.
    std::string filter {};
};

/// @brief Fixed-capacity 240-sample ring buffer with zero heap allocations per push.
/// @satisfies VTOP-005-02
class RingSeries final {
public:
    /// @brief Append one sample overwriting the oldest slot when full.
    /// @param value Metric sample value.
    void push(double value) noexcept;

    /// @brief Reset sample count and write cursor to zero.
    void clear() noexcept;

    /// @brief Return number of stored samples in `[0, 240]`.
    /// @return Active sample count.
    [[nodiscard]] std::size_t size() const noexcept;

    /// @brief Copy ordered samples (oldest to newest) into caller-owned buffer.
    /// @param out Destination array of size `kHistoryCapacity`.
    /// @return Number of samples written.
    [[nodiscard]] std::size_t copyOrdered(std::array<double, kHistoryCapacity>& out) const noexcept;

    /// @brief Return peak value currently stored in the ring buffer (or `0.0` when empty).
    /// @return Maximum stored value.
    [[nodiscard]] double maxValue() const noexcept;

private:
    /// @brief Fixed inline storage for 240 samples.
    std::array<double, kHistoryCapacity> m_samples {};
    /// @brief Next write index in `[0, 239]`.
    std::size_t m_head { 0U };
    /// @brief Active stored sample count in `[0, 240]`.
    std::size_t m_count { 0U };
};

/// @brief Aggregated host metrics frame consumed by dashboard views and snapshot writers.
/// @satisfies VTOP-004-01
struct HostMetricsFrame final {
    /// @brief Raw telemetry snapshot backing this frame.
    HostSnapshot raw {};
    /// @brief Clamped CPU, memory, and swap percentages.
    ComputeSummary compute {};
    /// @brief Per-device block storage rates.
    std::vector<DiskRateSample> diskRates {};
    /// @brief Per-interface network rates.
    std::vector<NetRateSample> netRates {};
    /// @brief Normalised GPU summaries.
    std::vector<GpuSummary> gpus {};
    /// @brief Filtered and sorted process rows.
    std::vector<ProcessViewRow> processes {};
    /// @brief Total storage throughput across devices (`B/s`).
    double totalDiskBytesPerSec { 0.0 };
    /// @brief Total network throughput across interfaces (`B/s`).
    double totalNetBytesPerSec { 0.0 };
    /// @brief Peak GPU utilisation across devices (`0`..`100`).
    double peakGpuUtilPct { 0.0 };
};

} // namespace vtop
