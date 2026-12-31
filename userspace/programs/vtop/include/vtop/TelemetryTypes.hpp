#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Maximum byte count read from any single `/proc` file (`64 kB`).
/// @satisfies VTOP-001-03
inline constexpr std::size_t kMaxProcFileBytes = 65536U;

/// @brief Maximum number of logical CPU cores parsed from `/proc/stat`.
/// @satisfies VTOP-001-03
inline constexpr std::size_t kMaxCpuCores = 64U;

/// @brief Maximum number of active processes scanned per tick.
/// @satisfies VTOP-001-02
inline constexpr std::size_t kMaxProcesses = 4096U;

/// @brief Maximum number of block storage devices parsed from `/proc/diskstats`.
/// @satisfies VTOP-003-01
inline constexpr std::size_t kMaxBlockDevices = 64U;

/// @brief Maximum number of network interfaces parsed from `/proc/net/dev`.
/// @satisfies VTOP-003-02
inline constexpr std::size_t kMaxNetInterfaces = 64U;

/// @brief Maximum number of vendor-neutral GPUs parsed from `/proc/gpu`.
/// @satisfies VTOP-003-03
inline constexpr std::size_t kMaxGpus = 16U;

/// @brief Availability classification for an individual telemetry domain.
/// @satisfies VTOP-003-04
enum class DomainStatus : std::uint8_t {
    Available   = 0U, ///< Endpoint read and parsed cleanly.
    Unavailable = 1U, ///< Endpoint absent or inaccessible (`ENOENT`/`EACCES`).
    ParseError  = 2U ///< Endpoint present but contained malformed syntax.
};

/// @brief Raw CPU tick counters parsed from one `/proc/stat` line.
/// @satisfies VTOP-001-01
struct CpuCounterRow final {
    /// @brief Label such as `cpu` or `cpu0`.
    std::string label {};
    /// @brief User-space ticks.
    std::uint64_t user { 0ULL };
    /// @brief Low-priority user ticks.
    std::uint64_t nice { 0ULL };
    /// @brief Kernel system ticks.
    std::uint64_t system { 0ULL };
    /// @brief Idle ticks.
    std::uint64_t idle { 0ULL };
    /// @brief I/O wait ticks.
    std::uint64_t iowait { 0ULL };
    /// @brief Hardware IRQ ticks.
    std::uint64_t irq { 0ULL };
    /// @brief Soft-IRQ ticks.
    std::uint64_t softirq { 0ULL };
    /// @brief Hypervisor steal ticks.
    std::uint64_t steal { 0ULL };

    /// @brief Return total ticks across all counter buckets.
    /// @return Sum of busy and idle tick counters.
    [[nodiscard]] std::uint64_t totalTicks() const noexcept
    {
        return user + nice + system + idle + iowait + irq + softirq + steal;
    }

    /// @brief Return non-idle active ticks.
    /// @return Sum of active CPU execution ticks.
    [[nodiscard]] std::uint64_t busyTicks() const noexcept
    {
        return user + nice + system + irq + softirq + steal;
    }
};

/// @brief Memory counters in kilobytes parsed from `/proc/meminfo`.
/// @satisfies VTOP-001-01
struct MemoryCounters final {
    /// @brief Total physical memory in `kB`.
    std::uint64_t memTotalKb { 0ULL };
    /// @brief Unallocated free memory in `kB`.
    std::uint64_t memFreeKb { 0ULL };
    /// @brief Estimated available memory in `kB`.
    std::uint64_t memAvailableKb { 0ULL };
    /// @brief Block buffer memory in `kB`.
    std::uint64_t buffersKb { 0ULL };
    /// @brief Page cache memory in `kB`.
    std::uint64_t cachedKb { 0ULL };
    /// @brief Total swap space in `kB`.
    std::uint64_t swapTotalKb { 0ULL };
    /// @brief Free swap space in `kB`.
    std::uint64_t swapFreeKb { 0ULL };
};

/// @brief Run-queue load averages parsed from `/proc/loadavg`.
/// @satisfies VTOP-001-03
struct LoadAverage final {
    /// @brief One-minute load average.
    double load1m { 0.0 };
    /// @brief Five-minute load average.
    double load5m { 0.0 };
    /// @brief Fifteen-minute load average.
    double load15m { 0.0 };
    /// @brief Currently runnable task count.
    std::uint64_t runningTasks { 0ULL };
    /// @brief Total task count.
    std::uint64_t totalTasks { 0ULL };
    /// @brief Most recently allocated process identifier.
    std::int32_t lastPid { 0 };
};

/// @brief Per-process raw accounting sample parsed from `/proc/<pid>/*`.
/// @satisfies VTOP-001-02
struct ProcessSample final {
    /// @brief Process identifier.
    std::int32_t pid { 0 };
    /// @brief Parent process identifier.
    std::int32_t ppid { 0 };
    /// @brief Single-character process state (`R`, `S`, `Z`, `T`).
    char state { '?' };
    /// @brief Cumulative user-mode ticks.
    std::uint64_t userTicks { 0ULL };
    /// @brief Cumulative kernel-mode ticks.
    std::uint64_t sysTicks { 0ULL };
    /// @brief Resident memory in `kB`.
    std::uint64_t rssKb { 0ULL };
    /// @brief Short executable name.
    std::string name {};
    /// @brief Sanitised invocation command line.
    std::string cmdline {};
};

/// @brief VictoriOS software EDAC telemetry parsed from `/proc/edac` and `/proc/edac_badram`.
/// @satisfies VTOP-002-01
struct EdacSnapshot final {
    /// @brief Active EDAC feature bitmask.
    std::uint64_t activeFlags { 0ULL };
    /// @brief Total corrected errors.
    std::uint64_t correctedErrors { 0ULL };
    /// @brief Total uncorrectable errors.
    std::uint64_t uncorrectableErrors { 0ULL };
    /// @brief Migrated physical frames.
    std::uint64_t migratedFrames { 0ULL };
    /// @brief Permanently quarantined bad-RAM frames.
    std::uint64_t quarantinedFrames { 0ULL };
    /// @brief Scrubbed memory pages.
    std::uint64_t scrubbedPages { 0ULL };
    /// @brief Tracked protected memory pages.
    std::uint64_t trackedPages { 0ULL };
    /// @brief Frames screened during boot.
    std::uint64_t bootScreenedFrames { 0ULL };
    /// @brief Bad frames found during boot.
    std::uint64_t bootBadFrames { 0ULL };
    /// @brief Strict trap verification steps.
    std::uint64_t strictTrapSteps { 0ULL };
    /// @brief Persisted quarantined frame physical addresses.
    std::vector<std::uint64_t> badFrameAddresses {};
};

/// @brief VictoriOS `(V, K, S)` redundancy group counters parsed from `/proc/redundancy`.
/// @satisfies VTOP-002-01
struct RedundancySnapshot final {
    /// @brief Active redundancy feature bitmask.
    std::uint64_t activeFlags { 0ULL };
    /// @brief Active redundancy group count.
    std::uint64_t groupCount { 0ULL };
    /// @brief Active voter replicas.
    std::uint64_t activeReplicas { 0ULL };
    /// @brief Hot standby replicas.
    std::uint64_t standbyReplicas { 0ULL };
    /// @brief Successful majority-voted commits.
    std::uint64_t votedCommits { 0ULL };
    /// @brief Quorum failure count.
    std::uint64_t quorumFailures { 0ULL };
    /// @brief Detected replica divergences.
    std::uint64_t divergences { 0ULL };
    /// @brief Completed replica failovers.
    std::uint64_t failovers { 0ULL };
    /// @brief EDAC uncorrectable-error cutovers.
    std::uint64_t edacUeCutovers { 0ULL };
    /// @brief Degraded Simplex fallbacks.
    std::uint64_t simplexFallbacks { 0ULL };
};

/// @brief VictoriOS platform RAS counters parsed from `/proc/ras`.
/// @satisfies VTOP-002-02
struct RasSnapshot final {
    /// @brief ECAM bus 0 probe flag.
    std::uint64_t ecamBus0 { 0ULL };
    /// @brief ECAM uncore probe flag.
    std::uint64_t ecamUncore { 0ULL };
    /// @brief IIO RAS driver bound flag.
    std::uint64_t iioRasBound { 0ULL };
    /// @brief PCU RAS driver bound flag.
    std::uint64_t pcuRasBound { 0ULL };
    /// @brief Active IMC memory channel count.
    std::uint64_t imcChannels { 0ULL };
    /// @brief Highest reported IIO error severity.
    std::uint64_t iioSeverity { 0ULL };
    /// @brief Hardware IMC corrected error count.
    std::uint64_t imcCorrErrors { 0ULL };
    /// @brief Maximum IMC DIMM temperature in degrees Celsius.
    std::uint64_t imcMaxTempC { 0ULL };
    /// @brief Bound EHCI USB controller count.
    std::uint64_t ehciCount { 0ULL };
    /// @brief Discovered GPU device count.
    std::uint64_t gpuCount { 0ULL };
    /// @brief Platform MSI routing bitmask.
    std::uint64_t platformMsiMask { 0ULL };
    /// @brief Bound IRQ slot bitmask.
    std::uint64_t irqSlotMask { 0ULL };
    /// @brief Total platform IRQ events.
    std::uint64_t platformIrqCount { 0ULL };
    /// @brief Delivered USB HID input events.
    std::uint64_t usbHidEvents { 0ULL };
    /// @brief Platform-level failover events.
    std::uint64_t platformFailovers { 0ULL };
};

/// @brief Block storage cumulative counters parsed from `/proc/diskstats`.
/// @satisfies VTOP-003-01
struct DiskRawSample final {
    /// @brief Block device name (for example `sda`).
    std::string deviceName {};
    /// @brief Completed read operations.
    std::uint64_t readsCompleted { 0ULL };
    /// @brief Total 512-byte sectors read.
    std::uint64_t sectorsRead { 0ULL };
    /// @brief Cumulative read time in `ms`.
    std::uint64_t readTimeMs { 0ULL };
    /// @brief Completed write operations.
    std::uint64_t writesCompleted { 0ULL };
    /// @brief Total 512-byte sectors written.
    std::uint64_t sectorsWritten { 0ULL };
    /// @brief Cumulative write time in `ms`.
    std::uint64_t writeTimeMs { 0ULL };
    /// @brief Current in-flight I/O operations.
    std::uint64_t inFlightOps { 0ULL };
    /// @brief Active I/O time in `ms`.
    std::uint64_t ioTimeMs { 0ULL };
    /// @brief Weighted queue I/O time in `ms`.
    std::uint64_t weightedIoTimeMs { 0ULL };
};

/// @brief Network interface cumulative counters parsed from `/proc/net/dev`.
/// @satisfies VTOP-003-02
struct NetRawSample final {
    /// @brief Interface name (for example `eth0` or `lo`).
    std::string interfaceName {};
    /// @brief Cumulative received bytes.
    std::uint64_t rxBytes { 0ULL };
    /// @brief Cumulative received packets.
    std::uint64_t rxPackets { 0ULL };
    /// @brief Cumulative receive errors.
    std::uint64_t rxErrors { 0ULL };
    /// @brief Cumulative receive drops.
    std::uint64_t rxDrops { 0ULL };
    /// @brief Cumulative transmitted bytes.
    std::uint64_t txBytes { 0ULL };
    /// @brief Cumulative transmitted packets.
    std::uint64_t txPackets { 0ULL };
    /// @brief Cumulative transmit errors.
    std::uint64_t txErrors { 0ULL };
    /// @brief Cumulative transmit drops.
    std::uint64_t txDrops { 0ULL };
};

/// @brief Vendor-neutral GPU telemetry record parsed from `/proc/gpu`.
/// @satisfies VTOP-003-03
struct GpuRawSample final {
    /// @brief Zero-based GPU index.
    std::uint32_t id { 0U };
    /// @brief Human-readable vendor-neutral GPU label.
    std::string name {};
    /// @brief Instantaneous GPU compute utilisation percentage (`0`..`100`).
    double utilPercent { 0.0 };
    /// @brief Allocated GPU memory in `kB`.
    std::uint64_t memUsedKb { 0ULL };
    /// @brief Total GPU memory in `kB`.
    std::uint64_t memTotalKb { 0ULL };
    /// @brief Core temperature in degrees Celsius.
    double tempC { 0.0 };
    /// @brief Instantaneous power draw in milliwatts (`mW`).
    std::uint64_t powerMw { 0ULL };
    /// @brief Active core clock in megahertz (`MHz`).
    std::uint64_t clockMhz { 0ULL };
};

/// @brief Complete atomic host telemetry snapshot captured during one poll cycle.
/// @satisfies VTOP-001-03
struct HostSnapshot final {
    /// @brief Monotonic acquisition timestamp in milliseconds.
    std::uint64_t timestampMs { 0ULL };
    /// @brief Measured acquisition wall duration in milliseconds.
    std::uint64_t acquireDurationMs { 0ULL };
    /// @brief Core `/proc/stat`, `/proc/meminfo`, `/proc/loadavg`, `/proc/uptime` status.
    DomainStatus coreStatus { DomainStatus::Unavailable };
    /// @brief VictoriOS EDAC status (`/proc/edac`).
    DomainStatus edacStatus { DomainStatus::Unavailable };
    /// @brief VictoriOS redundancy status (`/proc/redundancy`).
    DomainStatus redundancyStatus { DomainStatus::Unavailable };
    /// @brief VictoriOS platform RAS status (`/proc/ras`).
    DomainStatus rasStatus { DomainStatus::Unavailable };
    /// @brief Block storage telemetry status (`/proc/diskstats`).
    DomainStatus storageStatus { DomainStatus::Unavailable };
    /// @brief Network interface telemetry status (`/proc/net/dev`).
    DomainStatus networkStatus { DomainStatus::Unavailable };
    /// @brief Vendor-neutral GPU telemetry status (`/proc/gpu`).
    DomainStatus gpuStatus { DomainStatus::Unavailable };

    /// @brief Aggregate CPU counters (`cpu`).
    CpuCounterRow aggregateCpu {};
    /// @brief Per-core CPU counters (`cpu0`..`cpuN`).
    std::vector<CpuCounterRow> perCoreCpu {};
    /// @brief Memory counters in `kB`.
    MemoryCounters memory {};
    /// @brief Load average counters.
    LoadAverage load {};
    /// @brief System uptime in seconds.
    double uptimeSeconds { 0.0 };
    /// @brief Active process samples.
    std::vector<ProcessSample> processes {};
    /// @brief VictoriOS EDAC telemetry.
    EdacSnapshot edac {};
    /// @brief VictoriOS redundancy telemetry.
    RedundancySnapshot redundancy {};
    /// @brief VictoriOS platform RAS telemetry.
    RasSnapshot ras {};
    /// @brief Block storage device samples.
    std::vector<DiskRawSample> disks {};
    /// @brief Network interface samples.
    std::vector<NetRawSample> netInterfaces {};
    /// @brief Vendor-neutral GPU samples.
    std::vector<GpuRawSample> gpus {};
};

} // namespace vtop
