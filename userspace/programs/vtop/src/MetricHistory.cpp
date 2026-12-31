#include "vtop/MetricsEngine.hpp"

#include <cmath>

namespace vtop {

/// @brief Append one sample into the ring buffer.
void RingSeries::push(double value) noexcept
{
    const double clean = std::isfinite(value) ? value : 0.0;
    m_samples[m_head]  = clean;
    m_head             = (m_head + 1U) % kHistoryCapacity;
    if (m_count < kHistoryCapacity)
        ++m_count;
}

/// @brief Fill every cell with default blank spaces.
void RingSeries::clear() noexcept
{
    m_head  = 0U;
    m_count = 0U;
}

/// @brief Return active sample count.
std::size_t RingSeries::size() const noexcept
{
    return m_count;
}

/// @brief Copy stored samples in chronological order.
std::size_t RingSeries::copyOrdered(std::array<double, kHistoryCapacity>& out) const noexcept
{
    if (m_count == 0U)
        return 0U;
    const std::size_t start = (m_count == kHistoryCapacity) ? m_head : 0U;
    for (std::size_t i = 0U; i < m_count; ++i)
        out[i] = m_samples[(start + i) % kHistoryCapacity];
    return m_count;
}

/// @brief Return peak sample stored in the ring.
double RingSeries::maxValue() const noexcept
{
    double peak = 0.0;
    for (std::size_t i = 0U; i < m_count; ++i) {
        if (m_samples[i] > peak)
            peak = m_samples[i];
    }
    return peak;
}

/// @brief Record one metrics frame into history buffers.
void MetricHistory::record(const HostMetricsFrame& frame) noexcept
{
    m_cpu.push(frame.compute.aggregateCpuPct);
    m_memory.push(frame.compute.memUsedPct);
    m_disk.push(frame.totalDiskBytesPerSec);
    m_net.push(frame.totalNetBytesPerSec);
    m_gpu.push(frame.peakGpuUtilPct);
}

/// @brief Reset internal state cleanly.
void MetricHistory::reset() noexcept
{
    m_cpu.clear();
    m_memory.clear();
    m_disk.clear();
    m_net.clear();
    m_gpu.clear();
}

/// @brief Return processor history ring series.
const RingSeries& MetricHistory::cpuSeries() const noexcept
{
    return m_cpu;
}

/// @brief Return memory history ring series.
const RingSeries& MetricHistory::memorySeries() const noexcept
{
    return m_memory;
}

/// @brief Return storage throughput history ring series.
const RingSeries& MetricHistory::diskSeries() const noexcept
{
    return m_disk;
}

/// @brief Return network throughput history ring series.
const RingSeries& MetricHistory::netSeries() const noexcept
{
    return m_net;
}

/// @brief Return graphics utilisation history ring series.
const RingSeries& MetricHistory::gpuSeries() const noexcept
{
    return m_gpu;
}

} // namespace vtop
