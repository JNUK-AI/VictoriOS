#pragma once

#include "vtop/MetricsTypes.hpp"

#include <string>
#include <string_view>

/// @brief VictoriOS unified visual host inspection program.
namespace vtop {

/// @brief Deterministic plain-text and JSON snapshot serialiser for `--once` mode.
/// @satisfies VTOP-008-02
class SnapshotWriter final {
public:
    /// @brief Format `frame` as an accessible plain-text summary with zero terminal escapes.
    /// @param frame Aggregated host metrics frame.
    /// @return Multi-line plain-text host report using metric SI units.
    [[nodiscard]] static std::string writeText(const HostMetricsFrame& frame);

    /// @brief Format `frame` as a deterministic RFC 8259 JSON object.
    /// @param frame Aggregated host metrics frame.
    /// @return Valid JSON string ending with a newline.
    [[nodiscard]] static std::string writeJson(const HostMetricsFrame& frame);

    /// @brief Escape a UTF-8/ASCII string safely for JSON string literal emission.
    /// @param input Raw string slice.
    /// @return Escaped string without surrounding quotes.
    [[nodiscard]] static std::string escapeJsonString(std::string_view input);
};

} // namespace vtop
