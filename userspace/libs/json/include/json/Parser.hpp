#pragma once

#include "json/Value.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

namespace json {

/// @brief Default maximum container nesting depth enforced by parser, serializer, and validator.
/// @details Bounds recursion to prevent stack exhaustion on adversarial inputs (`JSON-001`,
///          `RFC 8259 §9`, `JsonCodec.tla` `DepthBoundedInv`).
inline constexpr std::size_t maxNestingDepth { 64 };

/// @brief Recoverable RFC 8259 JSON parsing error codes (`REQ-001`, `REQ-004`, `JSON-001`).
/// @details Returned via `std::expected<Value, ParseError>` without throwing exceptions
///          (`ISO/IEC 14882:2024`).
/// @satisfies JSON-001-01
enum class ParseErrorCode : std::uint8_t {
    UnexpectedEndOfInput, ///< Input ended before completing a value, string, array, or object.
    UnexpectedCharacter, ///< Unexpected token or delimiter encountered.
    InvalidLiteral, ///< Malformed `null`, `true`, or `false` literal.
    InvalidNumber, ///< Malformed number token violating `RFC 8259 §6`.
    InvalidStringEscape, ///< Unknown or truncated escape sequence in string (`RFC 8259 §7`).
    UnescapedControlCharacter, ///< Unescaped U+0000..U+001F byte inside string (`RFC 8259 §7`).
    InvalidUtf16Surrogate, ///< Unpaired or malformed UTF-16 surrogate pair (`RFC 8259 §7`).
    TrailingContent, ///< Non-whitespace bytes follow the root JSON value (`JSON-001`).
    MaxDepthExceeded ///< Container nesting depth exceeded `maxDepth` (`DepthBoundedInv`).
};

/// @brief Parse failure diagnostic pairing an error code with its byte offset (`JSON-001`).
/// @details Enables callers to report actionable `400 Bad Request` diagnostics (`REQ-004`).
/// @satisfies JSON-001-01
struct ParseError {
    ParseErrorCode code { ParseErrorCode::UnexpectedEndOfInput }; ///< Category of syntax failure.
    std::size_t offset { 0 }; ///< Zero-based byte offset in input.
};

/// @brief Parses a complete RFC 8259 JSON document into a `Value` (`REQ-001`, `JSON-001`).
/// @details Enforces full RFC 8259 syntax including strict numbers (`std::from_chars`), string
///          escapes, UTF-16 surrogate pairs encoded to UTF-8, last-wins duplicate object keys,
///          nesting depth bounds, and rejection of trailing non-whitespace content.
/// @param[in] input UTF-8 JSON source text.
/// @param[in] maxDepth Maximum permitted array/object nesting depth.
/// @return Parsed `Value` on success, or `ParseError` on any syntax or limit violation.
/// @throws std::bad_alloc when constructing strings or containers fails.
[[nodiscard]] std::expected<Value, ParseError> parse(std::string_view input, std::size_t maxDepth = maxNestingDepth);

/// @brief Converts a `ParseErrorCode` enumerator to a human-readable diagnostic string.
/// @details Maps every enumerator in a switch statement with a defensive default branch.
/// @param[in] code Error code to describe.
/// @return Static string view describing the syntax error.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeParseError(ParseErrorCode code) noexcept;

} // namespace json
