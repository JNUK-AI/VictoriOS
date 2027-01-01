#pragma once

#include "vtop/TelemetryTypes.hpp"

#include <cstddef>
#include <string>
#include <string_view>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Result status of reading one bounded `/proc` file.
/// @satisfies VTOP-003-04
enum class FileReadStatus : std::uint8_t {
    Ok      = 0U, ///< File opened and read within byte bound.
    Missing = 1U, ///< File absent or unreadable (`ENOENT`/`EACCES`).
    IoError = 2U ///< File failed during read.
};

/// @brief Fault-isolated procfs telemetry reader supporting injectable root paths.
/// @satisfies VTOP-001-03
class TelemetryReader final {
public:
    /// @brief Construct a reader anchored at `procRoot` (default `/proc`).
    /// @param procRoot Directory containing procfs virtual files.
    explicit TelemetryReader(std::string procRoot = "/proc");

    /// @brief Capture one complete bounded host snapshot stamped with `CLOCK_MONOTONIC`.
    /// @return Populated `HostSnapshot` with independent per-domain status flags.
    [[nodiscard]] HostSnapshot captureSnapshot() const;

    /// @brief Read up to `maxBytes` from `path` with guaranteed descriptor closure.
    /// @param path Filesystem path to read.
    /// @param maxBytes Hard byte ceiling (`<= 64 kB`).
    /// @param out Destination text buffer.
    /// @return File read status classification.
    /// @satisfies VTOP-003-04
    [[nodiscard]] static FileReadStatus readBoundedFile(
        const std::string& path, std::size_t maxBytes, std::string& out);

    /// @brief Read current monotonic clock time in milliseconds.
    /// @return Monotonic timestamp in milliseconds.
    /// @satisfies VTOP-001-03
    [[nodiscard]] static std::uint64_t monotonicNowMs() noexcept;

    /// @brief Return configured procfs root path.
    /// @return Constant reference to root path string.
    [[nodiscard]] const std::string& procRoot() const noexcept;

private:
    /// @brief Capture core `/proc/{stat,meminfo,loadavg,uptime}` and process samples.
    /// @param snap Destination host snapshot updated in place.
    void captureCore(HostSnapshot& snap) const;

    /// @brief Capture VictoriOS `/proc/{edac,edac_badram,redundancy,ras}` snapshots.
    /// @param snap Destination host snapshot updated in place.
    void captureReliability(HostSnapshot& snap) const;

    /// @brief Capture optional `/proc/{diskstats,net/dev,gpu}` snapshots with isolation.
    /// @param snap Destination host snapshot updated in place.
    void captureDevices(HostSnapshot& snap) const;

    /// @brief Base procfs directory path.
    std::string m_procRoot { "/proc" };
};

} // namespace vtop
