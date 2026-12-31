#pragma once

#include "vtop/DashboardView.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Minimum supported refresh interval in milliseconds (`100 ms`).
/// @satisfies VTOP-008-01
inline constexpr std::uint32_t kMinIntervalMs = 100U;

/// @brief Default refresh interval in milliseconds (`1000 ms`, `1 Hz`).
/// @satisfies VTOP-008-01
inline constexpr std::uint32_t kDefaultIntervalMs = 1000U;

/// @brief Maximum supported refresh interval in milliseconds (`10000 ms`).
/// @satisfies VTOP-008-01
inline constexpr std::uint32_t kMaxIntervalMs = 10000U;

/// @brief Output serialisation format for `--once` snapshot mode.
/// @satisfies VTOP-008-02
enum class SnapshotFormat : std::uint8_t {
    Text = 0U, ///< Plain-text human-readable summary.
    Json = 1U ///< Deterministic compact JSON payload.
};

/// @brief Validated command-line configuration for `vtop`.
/// @satisfies VTOP-008-01
struct CliConfig final {
    /// @brief Refresh interval in milliseconds (`100`..`10000`).
    std::uint32_t intervalMs { kDefaultIntervalMs };
    /// @brief Initial dashboard view selection.
    DashboardViewKind view { DashboardViewKind::Overview };
    /// @brief Emit one snapshot and exit when true.
    bool once { false };
    /// @brief Snapshot format used when `once` is true.
    SnapshotFormat format { SnapshotFormat::Text };
    /// @brief Start directly in interactive mode instead of default read-only mode.
    bool interactive { false };
    /// @brief Disable all `ANSI` colour escapes when true.
    bool noColour { false };
    /// @brief Render pure ASCII glyphs instead of Unicode box/sparkline characters.
    bool asciiOnly { false };
    /// @brief Procfs root directory path (default `/proc`).
    std::string procRoot { "/proc" };
};

/// @brief Outcome classification from command-line parsing.
/// @satisfies VTOP-008-01
enum class CliParseStatus : std::uint8_t {
    Ok          = 0U, ///< Arguments valid; proceed to execution.
    ShowHelp    = 1U, ///< Caller passed `--help`; print usage and exit `0`.
    ShowVersion = 2U, ///< Caller passed `--version`; print version and exit `0`.
    Error       = 3U ///< Invalid argument; print diagnostic to stderr and exit `2`.
};

/// @brief Result returned by `parseCliArgs`.
/// @satisfies VTOP-008-01
struct CliParseResult final {
    /// @brief Parsing outcome classification.
    CliParseStatus status { CliParseStatus::Ok };
    /// @brief Validated configuration when `status == CliParseStatus::Ok`.
    CliConfig config {};
    /// @brief Diagnostic text when `status == CliParseStatus::Error`.
    std::string errorMessage {};
    /// @brief Recommended process exit code (`0` or `2`).
    int exitCode { 0 };
};

/// @brief Parse command-line arguments and `NO_COLOR` environment setting strictly.
/// @param args Argument slice including program name at index `0`.
/// @param envNoColour Value of `NO_COLOR` environment variable or nullptr.
/// @return Structured parse result with exit code `2` on invalid flags or bounds.
/// @satisfies VTOP-008-01
[[nodiscard]] CliParseResult parseCliArgs(std::span<const std::string_view> args, const char* envNoColour);

/// @brief Return concise British English usage help text for `--help`.
/// @return Usage message string.
/// @satisfies VTOP-008-01
[[nodiscard]] std::string formatHelpText();

/// @brief Return version identification string for `--version`.
/// @return Version string.
/// @satisfies VTOP-008-01
[[nodiscard]] std::string formatVersionText();

} // namespace vtop
