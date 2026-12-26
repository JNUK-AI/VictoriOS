#pragma once

#include "json/Parser.hpp"
#include "json/Value.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace json {

/// @brief Recoverable JSON Schema Draft-07 validation error codes (`REQ-001`, `REQ-002`, `REQ-004`, `JSON-003`).
/// @details Covers strictly the 13 Draft-07 keywords required by Herald's `model/schemas/*.json`:
///          `type`, `properties`, `required`, `additionalProperties`, `items`, `minItems`,
///          `maxItems`, `minLength`, `minimum`, `maximum`, `const`, `enum`, and `anyOf`.
/// @satisfies JSON-003-01
enum class ValidationErrorCode : std::uint8_t {
    InvalidSchema, ///< Schema document contains an invalid keyword value type.
    TypeMismatch, ///< Instance value does not match schema `type`.
    MissingRequiredProperty, ///< Object omits a property listed in `required`.
    AdditionalPropertyNotAllowed, ///< Object contains an undeclared key with `additionalProperties: false`.
    ConstMismatch, ///< Instance value does not equal schema `const`.
    EnumMismatch, ///< Instance value does not match any element of schema `enum`.
    MinimumViolation, ///< Numeric instance is strictly less than schema `minimum`.
    MaximumViolation, ///< Numeric instance is strictly greater than schema `maximum`.
    MinLengthViolation, ///< String code-point length is less than schema `minLength`.
    MinItemsViolation, ///< Array size is less than schema `minItems`.
    MaxItemsViolation, ///< Array size is greater than schema `maxItems`.
    AnyOfMismatch, ///< Instance failed to validate against every branch of `anyOf`.
    MaxDepthExceeded ///< Schema recursion depth exceeded `maxDepth`.
};

/// @brief Validation failure diagnostic identifying code, JSON path, and explanation (`JSON-003`).
/// @details Suitable for constructing OpenAI-compatible `400 Bad Request` error envelopes (`REQ-004`).
/// @satisfies JSON-003-01
struct ValidationError {
    ValidationErrorCode code { ValidationErrorCode::TypeMismatch }; ///< Category of violation.
    std::string path; ///< JSON path (e.g., `$.messages[0].role`).
    std::string detail; ///< Human-readable explanation.
};

/// @brief Validates a JSON `Value` against a Herald-scoped Draft-07 schema (`REQ-001`, `REQ-002`, `JSON-003`).
/// @details Pure C++23 implementation (`REQ-007`, `REQ-010`) supporting strictly `type`, `properties`,
///          `required`, `additionalProperties`, `items`, `minItems`, `maxItems`, `minLength`
///          (UTF-8 code-point count), `minimum`, `maximum`, `const`, `enum`, and `anyOf`.
/// @param[in] instance Parsed JSON instance document to validate.
/// @param[in] schema Parsed JSON Schema Draft-07 document.
/// @param[in] maxDepth Maximum permitted validation recursion depth.
/// @return Empty expected on conformance, or `ValidationError` on first violation.
/// @throws std::bad_alloc when formatting diagnostic paths or details fails.
[[nodiscard]] std::expected<void, ValidationError> validate(
    const Value& instance, const Value& schema, std::size_t maxDepth = maxNestingDepth);

/// @brief Converts a `ValidationErrorCode` enumerator to a human-readable diagnostic string.
/// @details Resolves every enumerator through a constant lookup table with bounds checking.
/// @param[in] code Error code to describe.
/// @return Static string view describing the validation error.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeValidationError(ValidationErrorCode code) noexcept;

} // namespace json
