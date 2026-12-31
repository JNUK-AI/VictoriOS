#pragma once

#include "vtop/TelemetryTypes.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Parse an unsigned 64-bit decimal integer with overflow detection.
/// @param text Input ASCII digits.
/// @param out Parsed unsigned value.
/// @return True when every character is a decimal digit and no overflow occurs.
/// @satisfies VTOP-001-01
[[nodiscard]] bool parseBoundedUint64(std::string_view text, std::uint64_t& out) noexcept;

/// @brief Parse an unsigned 64-bit hexadecimal integer with optional `0x` prefix.
/// @param text Input hexadecimal digits.
/// @param out Parsed unsigned value.
/// @return True when valid and overflow-free.
/// @satisfies VTOP-002-01
[[nodiscard]] bool parseHexUint64(std::string_view text, std::uint64_t& out) noexcept;

/// @brief Parse `/proc/stat` into aggregate and per-core CPU counter rows (capped at 64 cores).
/// @param content Raw text from `/proc/stat`.
/// @param aggregate Destination aggregate CPU row.
/// @param perCore Destination vector of per-core CPU rows.
/// @return True when at least an aggregate `cpu` row parsed cleanly.
/// @satisfies VTOP-001-01
[[nodiscard]] bool parseProcStat(
    std::string_view content, CpuCounterRow& aggregate, std::vector<CpuCounterRow>& perCore);

/// @brief Parse `/proc/meminfo` key-value lines into `MemoryCounters`.
/// @param content Raw text from `/proc/meminfo`.
/// @param out Destination memory structure.
/// @return True when `MemTotal` parsed cleanly.
/// @satisfies VTOP-001-01
[[nodiscard]] bool parseProcMemInfo(std::string_view content, MemoryCounters& out) noexcept;

/// @brief Parse `/proc/loadavg` into `LoadAverage`.
/// @param content Raw text from `/proc/loadavg`.
/// @param out Destination load average structure.
/// @return True when all three load fields parsed cleanly.
/// @satisfies VTOP-001-01
[[nodiscard]] bool parseProcLoadAvg(std::string_view content, LoadAverage& out) noexcept;

/// @brief Parse `/proc/uptime` elapsed seconds into `uptimeSeconds`.
/// @param content Raw text from `/proc/uptime`.
/// @param uptimeSeconds Destination elapsed uptime in seconds.
/// @return True when a valid non-negative uptime parsed cleanly.
/// @satisfies VTOP-001-01
[[nodiscard]] bool parseProcUptime(std::string_view content, double& uptimeSeconds) noexcept;

/// @brief Parse `/proc/<pid>/stat` accounting fields into `ProcessSample`.
/// @param content Raw text from `/proc/<pid>/stat`.
/// @param out Process sample updated in place.
/// @return True when PID, comm, state, and CPU tick counters parsed cleanly.
/// @satisfies VTOP-001-02
[[nodiscard]] bool parsePidStat(std::string_view content, ProcessSample& out);

/// @brief Parse `/proc/<pid>/status` fields (`VmRSS`, `Name`, `PPid`) into `ProcessSample`.
/// @param content Raw text from `/proc/<pid>/status`.
/// @param out Process sample updated in place.
/// @return True when at least one recognised status key parsed cleanly.
/// @satisfies VTOP-001-02
[[nodiscard]] bool parsePidStatus(std::string_view content, ProcessSample& out);

/// @brief Sanitise raw `/proc/<pid>/cmdline` bytes by replacing NULs and control bytes with spaces.
/// @param raw Raw bytes read from `/proc/<pid>/cmdline`.
/// @return Clean single-line ASCII command string bounded to 256 characters.
/// @satisfies VTOP-001-02
[[nodiscard]] std::string sanitiseCmdline(std::string_view raw);

/// @brief Enumerate bounded process snapshots under `<procRoot>/<pid>/`.
/// @param procRoot Path to procfs root directory (default `/proc`).
/// @param out Destination vector populated with at most 4096 processes.
/// @return True when `procRoot` opened cleanly.
/// @satisfies VTOP-001-02
[[nodiscard]] bool scanProcesses(std::string_view procRoot, std::vector<ProcessSample>& out);

/// @brief Parse VictoriOS `/proc/edac` key-value counters into `EdacSnapshot`.
/// @param content Raw text from `/proc/edac`.
/// @param out Destination EDAC snapshot.
/// @return True when at least one recognised EDAC key parsed cleanly.
/// @satisfies VTOP-002-01
[[nodiscard]] bool parseProcEdac(std::string_view content, EdacSnapshot& out);

/// @brief Parse VictoriOS `/proc/edac_badram` quarantined frame addresses into `out`.
/// @param content Raw text from `/proc/edac_badram`.
/// @param out Destination vector of physical addresses (capped at 1024 entries).
/// @return True when every non-comment line parsed cleanly.
/// @satisfies VTOP-002-01
[[nodiscard]] bool parseProcEdacBadRam(std::string_view content, std::vector<std::uint64_t>& out);

/// @brief Parse VictoriOS `/proc/redundancy` counters into `RedundancySnapshot`.
/// @param content Raw text from `/proc/redundancy`.
/// @param out Destination redundancy snapshot.
/// @return True when at least one recognised redundancy key parsed cleanly.
/// @satisfies VTOP-002-01
[[nodiscard]] bool parseProcRedundancy(std::string_view content, RedundancySnapshot& out);

/// @brief Parse VictoriOS `/proc/ras` counters into `RasSnapshot`.
/// @param content Raw text from `/proc/ras`.
/// @param out Destination platform RAS snapshot.
/// @return True when at least one recognised RAS key parsed cleanly.
/// @satisfies VTOP-002-02
[[nodiscard]] bool parseProcRas(std::string_view content, RasSnapshot& out);

/// @brief Parse `/proc/diskstats` rows into at most 64 `DiskRawSample` entries.
/// @param content Raw text from `/proc/diskstats`.
/// @param out Destination block device vector.
/// @return True when at least one valid block device row parsed cleanly.
/// @satisfies VTOP-003-01
[[nodiscard]] bool parseProcDiskStats(std::string_view content, std::vector<DiskRawSample>& out);

/// @brief Parse `/proc/net/dev` rows into at most 64 `NetRawSample` entries.
/// @param content Raw text from `/proc/net/dev`.
/// @param out Destination network interface vector.
/// @return True when at least one valid network interface row parsed cleanly.
/// @satisfies VTOP-003-02
[[nodiscard]] bool parseProcNetDev(std::string_view content, std::vector<NetRawSample>& out);

/// @brief Parse vendor-neutral `/proc/gpu` records into at most 16 `GpuRawSample` entries.
/// @param content Raw text from `/proc/gpu`.
/// @param out Destination GPU vector.
/// @return True when at least one valid GPU record parsed cleanly.
/// @satisfies VTOP-003-03
[[nodiscard]] bool parseProcGpu(std::string_view content, std::vector<GpuRawSample>& out);

} // namespace vtop
