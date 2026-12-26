#pragma once

#include "json/Parser.hpp"
#include "json/Value.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace json {

/// @brief Recoverable RFC 8259 JSON serialisation error codes (`REQ-002`, `REQ-003`, `JSON-002`).
/// @details Returned via `std::expected<std::string, SerializeErrorCode>` without throwing.
/// @satisfies JSON-002-01
enum class SerializeErrorCode : std::uint8_t {
    NonFiniteNumber, ///< `NaN` or `Infinity` cannot be represented in RFC 8259 JSON (`RFC 8259 §6`).
    MaxDepthExceeded ///< Container nesting depth exceeded `maxDepth` (`DepthBoundedInv`).
};

/// @brief Serialises a `Value` into compact, single-line RFC 8259 JSON (`REQ-002`, `JSON-002`).
/// @details Escapes quotes, backslashes, and all control bytes `< 0x20` (including CR/LF) so the
///          output is always safe for single-line SSE `data: <json>\n\n` framing (`REQ-003`).
/// @param[in] value Root JSON value to serialise.
/// @param[in] maxDepth Maximum permitted array/object nesting depth.
/// @return Compact JSON string on success, or `SerializeErrorCode` on invalid number or depth.
/// @throws std::bad_alloc when growing the output buffer fails.
[[nodiscard]] std::expected<std::string, SerializeErrorCode> serialize(
    const Value& value, std::size_t maxDepth = maxNestingDepth);

/// @brief Converts a `SerializeErrorCode` enumerator to a human-readable diagnostic string.
/// @details Maps every enumerator in a switch statement with a defensive default branch.
/// @param[in] code Error code to describe.
/// @return Static string view describing the serialisation error.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeSerializeError(SerializeErrorCode code) noexcept;

} // namespace json
