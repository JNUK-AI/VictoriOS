#include "vtop/AlertFormatter.hpp"

#include <cmath>

namespace vtop {

namespace {

/// @brief Report whether any reliability domain carries a critical uncorrectable fault.
/// @param snap Host snapshot.
/// @return True when uncorrectable errors, quorum failures, or severe IIO faults appear.
/// @satisfies VTOP-007-03
bool hasCriticalReliabilityFault(const HostSnapshot& snap) noexcept
{
    if ((snap.edacStatus == DomainStatus::Available) && (snap.edac.uncorrectableErrors > 0ULL))
        return true;
    if ((snap.redundancyStatus == DomainStatus::Available) && (snap.redundancy.quorumFailures > 0ULL))
        return true;
    return (snap.rasStatus == DomainStatus::Available) && (snap.ras.iioSeverity >= 2ULL);
}

/// @brief Report whether any reliability domain carries a recoverable warning event.
/// @param snap Host snapshot.
/// @return True when corrected errors, quarantine, failovers, or elevated DIMM temperatures appear.
/// @satisfies VTOP-007-03
bool hasWarningReliabilityEvent(const HostSnapshot& snap) noexcept
{
    if ((snap.edacStatus == DomainStatus::Available)
        && ((snap.edac.correctedErrors > 0ULL) || (snap.edac.quarantinedFrames > 0ULL))) {
        return true;
    }
    if ((snap.redundancyStatus == DomainStatus::Available)
        && ((snap.redundancy.failovers > 0ULL) || (snap.redundancy.simplexFallbacks > 0ULL))) {
        return true;
    }
    return (snap.rasStatus == DomainStatus::Available)
        && ((snap.ras.iioSeverity == 1ULL) || (snap.ras.platformFailovers > 0ULL) || (snap.ras.imcMaxTempC >= 85ULL));
}

} // namespace

/// @brief Classify utilisation percentage into alert severity.
AlertLevel classifyUtilisation(double percent) noexcept
{
    if (!std::isfinite(percent) || (percent < 75.0))
        return AlertLevel::Normal;
    if (percent >= 90.0)
        return AlertLevel::Crit;
    return AlertLevel::Warn;
}

/// @brief Classify reliability counters into alert severity.
AlertLevel classifyReliability(const HostSnapshot& snap) noexcept
{
    if (hasCriticalReliabilityFault(snap))
        return AlertLevel::Crit;
    if (hasWarningReliabilityEvent(snap))
        return AlertLevel::Warn;
    return AlertLevel::Normal;
}

/// @brief Format severity style and text marker.
AlertBadge formatAlertBadge(AlertLevel level) noexcept
{
    AlertBadge badge {};
    badge.level = level;
    switch (level) {
    case AlertLevel::Normal:
        badge.marker           = "";
        badge.style.foreground = tui::Colour::Green;
        break;
    case AlertLevel::Warn:
        badge.marker           = "[WARN]";
        badge.style.foreground = tui::Colour::Yellow;
        badge.style.bold       = true;
        break;
    case AlertLevel::Crit:
        badge.marker           = "[CRIT]";
        badge.style.foreground = tui::Colour::Red;
        badge.style.bold       = true;
        break;
    default:
        badge.marker           = "";
        badge.style.foreground = tui::Colour::Default;
        break;
    }
    return badge;
}

} // namespace vtop
