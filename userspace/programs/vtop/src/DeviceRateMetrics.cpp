#include "vtop/MetricsEngine.hpp"

#include <cmath>
#include <unordered_map>

namespace vtop {

namespace {

/// @brief Standard 512-byte sector size for `/proc/diskstats` throughput calculations.
constexpr double kSectorBytes = 512.0;

} // namespace

/// @brief Compute one monotonic counter delta safely.
std::uint64_t safeCounterDelta(std::uint64_t previous, std::uint64_t current) noexcept
{
    return current >= previous ? (current - previous) : 0ULL;
}

/// @brief Compute one per-second rate safely.
double safeRatePerSecond(double deltaUnits, std::uint64_t elapsedMs) noexcept
{
    if ((elapsedMs == 0ULL) || !std::isfinite(deltaUnits) || (deltaUnits <= 0.0))
        return 0.0;
    return (deltaUnits * 1000.0) / static_cast<double>(elapsedMs);
}

/// @brief Compute block device throughput and latency rates.
std::vector<DiskRateSample> computeDiskRateMetrics(const HostSnapshot* previous, const HostSnapshot& current)
{
    std::vector<DiskRateSample> out {};
    out.reserve(current.disks.size());

    std::unordered_map<std::string_view, const DiskRawSample*> prevMap {};
    std::uint64_t elapsedMs = 0ULL;
    if (previous != nullptr) {
        elapsedMs = safeCounterDelta(previous->timestampMs, current.timestampMs);
        prevMap.reserve(previous->disks.size());
        for (const DiskRawSample& d : previous->disks)
            prevMap[d.deviceName] = &d;
    }

    for (const DiskRawSample& cur : current.disks) {
        DiskRateSample rate {};
        rate.deviceName  = cur.deviceName;
        rate.inFlightOps = cur.inFlightOps;

        const std::unordered_map<std::string_view, const DiskRawSample*>::const_iterator it
            = prevMap.find(cur.deviceName);
        if ((it != prevMap.end()) && (elapsedMs > 0ULL)) {
            const DiskRawSample& prev  = *it->second;
            const std::uint64_t dReads = safeCounterDelta(prev.readsCompleted, cur.readsCompleted);
            const std::uint64_t dWrts  = safeCounterDelta(prev.writesCompleted, cur.writesCompleted);
            const std::uint64_t dSecR  = safeCounterDelta(prev.sectorsRead, cur.sectorsRead);
            const std::uint64_t dSecW  = safeCounterDelta(prev.sectorsWritten, cur.sectorsWritten);
            const std::uint64_t dTimeR = safeCounterDelta(prev.readTimeMs, cur.readTimeMs);
            const std::uint64_t dTimeW = safeCounterDelta(prev.writeTimeMs, cur.writeTimeMs);

            rate.readBytesPerSec    = safeRatePerSecond(static_cast<double>(dSecR) * kSectorBytes, elapsedMs);
            rate.writeBytesPerSec   = safeRatePerSecond(static_cast<double>(dSecW) * kSectorBytes, elapsedMs);
            const std::uint64_t ops = dReads + dWrts;
            rate.iops               = safeRatePerSecond(static_cast<double>(ops), elapsedMs);
            if (ops > 0ULL)
                rate.avgWaitMs = static_cast<double>(dTimeR + dTimeW) / static_cast<double>(ops);
        }
        out.push_back(std::move(rate));
    }
    return out;
}

/// @brief Compute network interface byte and packet rates.
std::vector<NetRateSample> computeNetRateMetrics(const HostSnapshot* previous, const HostSnapshot& current)
{
    std::vector<NetRateSample> out {};
    out.reserve(current.netInterfaces.size());

    std::unordered_map<std::string_view, const NetRawSample*> prevMap {};
    std::uint64_t elapsedMs = 0ULL;
    if (previous != nullptr) {
        elapsedMs = safeCounterDelta(previous->timestampMs, current.timestampMs);
        prevMap.reserve(previous->netInterfaces.size());
        for (const NetRawSample& n : previous->netInterfaces)
            prevMap[n.interfaceName] = &n;
    }

    for (const NetRawSample& cur : current.netInterfaces) {
        NetRateSample rate {};
        rate.interfaceName = cur.interfaceName;

        const std::unordered_map<std::string_view, const NetRawSample*>::const_iterator it
            = prevMap.find(cur.interfaceName);
        if ((it != prevMap.end()) && (elapsedMs > 0ULL)) {
            const NetRawSample& prev    = *it->second;
            const std::uint64_t dRxB    = safeCounterDelta(prev.rxBytes, cur.rxBytes);
            const std::uint64_t dTxB    = safeCounterDelta(prev.txBytes, cur.txBytes);
            const std::uint64_t dRxPkts = safeCounterDelta(prev.rxPackets, cur.rxPackets);
            const std::uint64_t dTxPkts = safeCounterDelta(prev.txPackets, cur.txPackets);
            const std::uint64_t dErrs   = safeCounterDelta(prev.rxErrors, cur.rxErrors)
                + safeCounterDelta(prev.txErrors, cur.txErrors) + safeCounterDelta(prev.rxDrops, cur.rxDrops)
                + safeCounterDelta(prev.txDrops, cur.txDrops);

            rate.rxBytesPerSec   = safeRatePerSecond(static_cast<double>(dRxB), elapsedMs);
            rate.txBytesPerSec   = safeRatePerSecond(static_cast<double>(dTxB), elapsedMs);
            rate.rxPacketsPerSec = safeRatePerSecond(static_cast<double>(dRxPkts), elapsedMs);
            rate.txPacketsPerSec = safeRatePerSecond(static_cast<double>(dTxPkts), elapsedMs);
            rate.errorDelta      = dErrs;
        }
        out.push_back(std::move(rate));
    }
    return out;
}

} // namespace vtop
