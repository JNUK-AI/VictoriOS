#pragma once

#include "tui/StyleEncoder.hpp"
#include "vtop/TelemetryTypes.hpp"

#include <cstdint>
#include <string_view>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Severity classification for utilisation and reliability alerts.
/// @satisfies VTOP-007-03
enum class AlertLevel : std::uint8_t {
    Normal = 0U, ///< Within healthy operating limits.
    Warn   = 1U, ///< Elevated utilisation or recoverable reliability events.
    Crit   = 2U ///< Critical saturation or uncorrectable fault detected.
};

/// @brief Combined colour style and explicit non-colour textual alert badge.
/// @satisfies VTOP-007-03
struct AlertBadge final {
    /// @brief Alert severity level.
    AlertLevel level { AlertLevel::Normal };
    /// @brief Semantic text marker (`""`, `"[WARN]"`, or `"[CRIT]"`).
    std::string_view marker {};
    /// @brief Matching terminal cell style.
    tui::CellStyle style {};
};

/// @brief Classify a utilisation percentage into Normal, Warn (`>= 75%`), or Crit (`>= 90%`).
/// @param percent Clamped utilisation percentage.
/// @return Severity level.
/// @satisfies VTOP-007-03
[[nodiscard]] AlertLevel classifyUtilisation(double percent) noexcept;

/// @brief Classify VictoriOS EDAC, redundancy, and platform RAS snapshots into severity level.
/// @param snap Host snapshot containing reliability fields.
/// @return Severity level (`Crit` on UE or quorum failure, `Warn` on CE or failover).
/// @satisfies VTOP-007-03
[[nodiscard]] AlertLevel classifyReliability(const HostSnapshot& snap) noexcept;

/// @brief Pair an `AlertLevel` with both `ANSI` style and accessible `[WARN]`/`[CRIT]` text marker.
/// @param level Severity level.
/// @return Combined style and non-colour text badge.
/// @satisfies VTOP-007-03
[[nodiscard]] AlertBadge formatAlertBadge(AlertLevel level) noexcept;

} // namespace vtop
