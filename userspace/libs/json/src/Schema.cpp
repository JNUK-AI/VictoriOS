// REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-007, REQ-010, REQ-011 / JSON-003.
#include "json/Schema.hpp"

#include <array>
#include <optional>
#include <string>
#include <utility>

namespace json {

namespace {

/// @brief Counts Unicode code points in a UTF-8 string for Draft-07 `minLength` (`JSON-003`).
/// @details Continuation bytes (`0b10xxxxxx`) are skipped so multi-byte UTF-8 characters count
///          as one code point per JSON Schema Draft-07 §6.3.2.
/// @param[in] text UTF-8 string view.
/// @return Number of Unicode code points in `text`.
/// @throws None (noexcept).
/// @satisfies JSON-003-02
[[nodiscard]] std::size_t countUtf8CodePoints(std::string_view text) noexcept
{
    std::size_t count = 0;
    for (const char ch : text) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if ((byte & 0xC0U) != 0x80U)
            ++count;
    }
    return count;
}

/// @brief Constructs an unexpected `ValidationError` value.
/// @details Keeps error construction consistent across all 13 keyword checks.
/// @param[in] code Violation category.
/// @param[in] path JSON path of the failing node.
/// @param[in] detail Human-readable explanation.
/// @return Unexpected `ValidationError`.
/// @throws std::bad_alloc when string copying fails.
/// @satisfies JSON-003-02
[[nodiscard]] std::unexpected<ValidationError> makeError(
    ValidationErrorCode code, std::string_view path, std::string detail)
{
    return std::unexpected(ValidationError { .code = code, .path = std::string(path), .detail = std::move(detail) });
}

/// @brief Checks whether `instance` matches a single Draft-07 `type` keyword string.
/// @details Enforces strict separation between `boolean`, `integer`, and `number` (`JSON-003`).
/// @param[in] instance JSON instance value.
/// @param[in] typeName Schema type name (`null`, `boolean`, `integer`, `number`, `string`, `array`, `object`).
/// @param[in] path JSON path used for error reporting.
/// @return Expected boolean match, or `InvalidSchema` when `typeName` is unrecognized.
/// @throws std::bad_alloc when constructing the error detail fails.
/// @satisfies JSON-003-02
[[nodiscard]] std::expected<bool, ValidationError> matchesTypeName(
    const Value& instance, std::string_view typeName, std::string_view path)
{
    if (typeName == "null")
        return instance.isNull();
    if (typeName == "boolean")
        return instance.isBool();
    if (typeName == "integer")
        return instance.isInteger();
    if (typeName == "number")
        return instance.isNumber();
    if (typeName == "string")
        return instance.isString();
    if (typeName == "array")
        return instance.isArray();
    if (typeName == "object")
        return instance.isObject();
    return makeError(ValidationErrorCode::InvalidSchema, path, "Unknown schema type '" + std::string(typeName) + "'");
}

/// @brief Returns a human-readable JSON type name for diagnostic messages (`JSON-003`).
/// @param[in] value JSON value to classify.
/// @return Static type name string.
/// @throws None (noexcept).
/// @satisfies JSON-003-02
[[nodiscard]] std::string_view valueTypeName(const Value& value) noexcept
{
    if (value.isNull())
        return "null";
    if (value.isBool())
        return "boolean";
    if (value.isInteger())
        return "integer";
    if (value.isNumber())
        return "number";
    if (value.isString())
        return "string";
    if (value.isArray())
        return "array";
    return "object";
}

/// @brief Formats a compact diagnostic preview for scalar JSON values (`JSON-003`).
/// @param[in] value Scalar or container value.
/// @return Quoted string or scalar literal, or type name for containers.
/// @throws std::bad_alloc when string construction fails.
/// @satisfies JSON-003-02
[[nodiscard]] std::string describeValuePreview(const Value& value)
{
    if (value.isString())
        return "'" + value.asString() + "'";
    if (value.isNull())
        return "null";
    if (value.isBool())
        return value.asBool() ? "true" : "false";
    if (value.isNumber())
        return std::to_string(value.asNumber());
    return std::string(valueTypeName(value));
}

/// @brief Recursively validates `instance` against `schema` using Herald's 13 Draft-07 keywords.
/// @details Keywords checked: `type`, `properties`, `required`, `additionalProperties`, `items`,
///          `minItems`, `maxItems`, `minLength`, `minimum`, `maximum`, `const`, `enum`, `anyOf`.
/// @param[in] instance JSON value under test.
/// @param[in] schema Draft-07 schema object.
/// @param[in] path Current JSON path for diagnostics.
/// @param[in] depth Current recursion depth.
[[nodiscard]] std::expected<void, ValidationError> validateNode(
    const Value& instance, const Value& schema, std::string_view path, std::size_t depth, std::size_t maxDepth);

/// @brief Validates the schema `type`, `const`, and `enum` keywords.
/// @param[in] instance JSON instance value.
/// @param[in] schema JSON schema object.
/// @param[in] path Current JSONPath string.
/// @return Empty expected on success, or `ValidationError`.
/// @throws std::bad_alloc when formatting error details fails.
/// @satisfies JSON-003-02
[[nodiscard]] std::expected<void, ValidationError> validateCoreKeywords(
    const Value& instance, const Value& schema, std::string_view path)
{
    const Value* typeNode = schema.find("type");
    if (typeNode != nullptr) {
        if (!typeNode->isString())
            return makeError(ValidationErrorCode::InvalidSchema, path, "Schema 'type' must be a string");
        const std::expected<bool, ValidationError> matched = matchesTypeName(instance, typeNode->asString(), path);
        if (!matched)
            return std::unexpected(matched.error());
        if (!*matched) {
            return makeError(ValidationErrorCode::TypeMismatch, path,
                "Expected type '" + typeNode->asString() + "', got '" + std::string(valueTypeName(instance)) + "'");
        }
    }
    const Value* constNode = schema.find("const");
    if (constNode != nullptr) {
        if (!(instance == *constNode))
            return makeError(ValidationErrorCode::ConstMismatch, path, "Value does not match schema 'const'");
    }
    const Value* enumNode = schema.find("enum");
    if (enumNode != nullptr) {
        if (!enumNode->isArray())
            return makeError(ValidationErrorCode::InvalidSchema, path, "Schema 'enum' must be an array");
        for (const Value& candidate : enumNode->asArray()) {
            if (instance == candidate)
                return {};
        }
        return makeError(ValidationErrorCode::EnumMismatch, path,
            "Value " + describeValuePreview(instance) + " is not in schema 'enum'");
    }
    return {};
}

/// @brief Validates the schema `anyOf` keyword, keeping the closest branch diagnostic.
/// @param[in] instance JSON instance value.
/// @param[in] schema JSON schema object.
/// @param[in] path Current JSONPath string.
/// @param[in] depth Current recursion depth.
/// @param[in] maxDepth Maximum permitted recursion depth.
/// @return Empty expected on success, or `ValidationError`.
/// @throws std::bad_alloc when formatting error details fails.
/// @satisfies JSON-003-02
[[nodiscard]] std::expected<void, ValidationError> validateAnyOfKeyword(
    const Value& instance, const Value& schema, std::string_view path, std::size_t depth, std::size_t maxDepth)
{
    const Value* anyOfNode = schema.find("anyOf");
    if (!(anyOfNode != nullptr))
        return {};
    if (!anyOfNode->isArray() || anyOfNode->asArray().empty())
        return makeError(ValidationErrorCode::InvalidSchema, path, "Schema 'anyOf' must be a non-empty array");
    std::optional<ValidationError> bestErr;
    for (const Value& branch : anyOfNode->asArray()) {
        const std::expected<void, ValidationError> res = validateNode(instance, branch, path, depth + 1, maxDepth);
        if (res.has_value())
            return {};
        const ValidationError& err = res.error();
        const bool isNullBranch    = (err.detail.find("Expected type 'null'") == 0);
        if (!bestErr) {
            bestErr = err;
            continue;
        }
        const bool bestIsNull = (bestErr->detail.find("Expected type 'null'") == 0);
        if ((err.path.size() > bestErr->path.size())
            || ((err.path.size() == bestErr->path.size()) && bestIsNull && !isNullBranch)) {
            bestErr = err;
        }
    }
    if (bestErr) {
        return makeError(ValidationErrorCode::AnyOfMismatch, path,
            "Value did not match any 'anyOf' branch (closest failure at " + bestErr->path + ": " + bestErr->detail
                + ")");
    }
    return makeError(ValidationErrorCode::AnyOfMismatch, path, "Value did not match any 'anyOf' branch");
}

/// @brief Validates numeric (`minimum`, `maximum`) schema keywords.
/// @param[in] instance JSON numeric instance value.
/// @param[in] schema JSON schema object.
/// @param[in] path Current JSONPath string.
/// @return Empty expected on success, or `ValidationError`.
/// @throws std::bad_alloc when formatting error details fails.
/// @satisfies JSON-003-02
[[nodiscard]] std::expected<void, ValidationError> validateNumericKeywords(
    const Value& instance, const Value& schema, std::string_view path)
{
    const double value   = instance.asNumber();
    const Value* minNode = schema.find("minimum");
    if (minNode != nullptr) {
        if (!minNode->isNumber())
            return makeError(ValidationErrorCode::InvalidSchema, path, "Schema 'minimum' must be a number");
        if (value < minNode->asNumber()) {
            return makeError(ValidationErrorCode::MinimumViolation, path,
                "Value " + std::to_string(value) + " is less than schema 'minimum' "
                    + std::to_string(minNode->asNumber()));
        }
    }
    const Value* maxNode = schema.find("maximum");
    if (maxNode != nullptr) {
        if (!maxNode->isNumber())
            return makeError(ValidationErrorCode::InvalidSchema, path, "Schema 'maximum' must be a number");
        if (value > maxNode->asNumber()) {
            return makeError(ValidationErrorCode::MaximumViolation, path,
                "Value " + std::to_string(value) + " exceeds schema 'maximum' " + std::to_string(maxNode->asNumber()));
        }
    }
    return {};
}

/// @brief Validates numeric (`minimum`, `maximum`) and string (`minLength`) schema keywords.
/// @param[in] instance JSON instance value.
/// @param[in] schema JSON schema object.
/// @param[in] path Current JSONPath string.
/// @return Empty expected on success, or `ValidationError`.
/// @throws std::bad_alloc when formatting error details fails.
/// @satisfies JSON-003-02
[[nodiscard]] std::expected<void, ValidationError> validateScalarKeywords(
    const Value& instance, const Value& schema, std::string_view path)
{
    if (instance.isNumber())
        return validateNumericKeywords(instance, schema, path);
    if (instance.isString()) {
        const Value* minLenNode = schema.find("minLength");
        if (minLenNode != nullptr) {
            if (!minLenNode->isInteger() || (minLenNode->asNumber() < 0.0))
                return makeError(
                    ValidationErrorCode::InvalidSchema, path, "Schema 'minLength' must be a non-negative integer");
            if (countUtf8CodePoints(instance.asString()) < static_cast<std::size_t>(minLenNode->asNumber()))
                return makeError(
                    ValidationErrorCode::MinLengthViolation, path, "String is shorter than schema 'minLength'");
        }
    }
    return {};
}

/// @brief Validates array (`minItems`, `maxItems`, `items`) schema keywords.
/// @param[in] instance JSON array instance.
/// @param[in] schema JSON schema object.
/// @param[in] path Current JSONPath string.
/// @param[in] depth Current recursion depth.
/// @param[in] maxDepth Maximum permitted recursion depth.
/// @return Empty expected on success, or `ValidationError`.
/// @throws std::bad_alloc when constructing element paths fails.
/// @satisfies JSON-003-02
[[nodiscard]] std::expected<void, ValidationError> validateArrayKeywords(
    const Value& instance, const Value& schema, std::string_view path, std::size_t depth, std::size_t maxDepth)
{
    const Value::Array& arr   = instance.asArray();
    const Value* minItemsNode = schema.find("minItems");
    if (minItemsNode != nullptr) {
        if (!minItemsNode->isInteger() || (minItemsNode->asNumber() < 0.0))
            return makeError(
                ValidationErrorCode::InvalidSchema, path, "Schema 'minItems' must be a non-negative integer");
        if (arr.size() < static_cast<std::size_t>(minItemsNode->asNumber()))
            return makeError(
                ValidationErrorCode::MinItemsViolation, path, "Array has fewer items than schema 'minItems'");
    }
    const Value* maxItemsNode = schema.find("maxItems");
    if (maxItemsNode != nullptr) {
        if (!maxItemsNode->isInteger() || (maxItemsNode->asNumber() < 0.0))
            return makeError(
                ValidationErrorCode::InvalidSchema, path, "Schema 'maxItems' must be a non-negative integer");
        if (arr.size() > static_cast<std::size_t>(maxItemsNode->asNumber()))
            return makeError(
                ValidationErrorCode::MaxItemsViolation, path, "Array has more items than schema 'maxItems'");
    }
    const Value* itemsNode = schema.find("items");
    if (itemsNode != nullptr) {
        for (std::size_t i = 0; i < arr.size(); ++i) {
            std::string elemPath(path);
            elemPath.push_back('[');
            elemPath.append(std::to_string(i));
            elemPath.push_back(']');
            const std::expected<void, ValidationError> res
                = validateNode(arr[i], *itemsNode, elemPath, depth + 1, maxDepth);
            if (!res)
                return res;
        }
    }
    return {};
}

/// @brief Validates the schema `required` property list against `instance`.
/// @param[in] instance JSON object instance.
/// @param[in] schema JSON schema object.
/// @param[in] path Current JSONPath string.
/// @return Empty expected on success, or `ValidationError`.
/// @throws std::bad_alloc when formatting property paths fails.
/// @satisfies JSON-003-03
[[nodiscard]] std::expected<void, ValidationError> validateRequiredProps(
    const Value& instance, const Value& schema, std::string_view path)
{
    const Value* requiredNode = schema.find("required");
    if (!(requiredNode != nullptr))
        return {};
    if (!requiredNode->isArray())
        return makeError(ValidationErrorCode::InvalidSchema, path, "Schema 'required' must be an array");
    for (const Value& reqItem : requiredNode->asArray()) {
        if (!reqItem.isString())
            return makeError(ValidationErrorCode::InvalidSchema, path, "Schema 'required' entries must be strings");
        if (!(instance.find(reqItem.asString()) != nullptr)) {
            std::string propPath(path);
            propPath.push_back('.');
            propPath.append(reqItem.asString());
            return makeError(ValidationErrorCode::MissingRequiredProperty, propPath,
                "Missing required property '" + reqItem.asString() + "'");
        }
    }
    return {};
}

/// @brief Resolves the sub-schema for property `key`, or reports a disallowed-property error.
/// @param[in] key Object member name.
/// @param[in] propertiesNode Optional schema `properties` object.
/// @param[in] additionalNode Optional schema `additionalProperties` node.
/// @param[in] propPath Current JSONPath string for diagnostics.
/// @return Matching schema pointer, `nullptr` when unrestricted, or `ValidationError`.
/// @throws std::bad_alloc when formatting error details fails.
/// @satisfies JSON-003-03
[[nodiscard]] std::expected<const Value*, ValidationError> resolvePropertySchema(
    const std::string& key, const Value* propertiesNode, const Value* additionalNode, std::string_view propPath)
{
    const Value* propSchema = (propertiesNode != nullptr) ? propertiesNode->find(key) : nullptr;
    if (propSchema != nullptr)
        return propSchema;
    if (!(additionalNode != nullptr))
        return nullptr;
    if (additionalNode->isBool()) {
        return additionalNode->asBool() ? std::expected<const Value*, ValidationError>(nullptr)
                                        : std::unexpected(makeError(ValidationErrorCode::AdditionalPropertyNotAllowed,
                                              propPath, "Additional property '" + key + "' is not allowed")
                                                  .error());
    }
    return additionalNode;
}

/// @brief Appends `.key` onto `base` without temporary `std::string` rvalue chaining (`JSON-003`).
/// @param[in] base Parent JSONPath string view.
/// @param[in] key Child object property name.
/// @return Concatenated `base.key` path string.
/// @throws std::bad_alloc when string allocation fails.
/// @satisfies JSON-003-03
[[nodiscard]] std::string appendJsonPropertyPath(std::string_view base, std::string_view key)
{
    std::string out;
    out.reserve(base.size() + 1U + key.size());
    out.append(base);
    out.push_back('.');
    out.append(key);
    return out;
}

/// @brief Validates object (`required`, `properties`, `additionalProperties`) schema keywords.
/// @param[in] instance JSON object instance.
/// @param[in] schema JSON schema object.
/// @param[in] path Current JSONPath string.
/// @param[in] depth Current recursion depth.
/// @param[in] maxDepth Maximum permitted recursion depth.
/// @return Empty expected on success, or `ValidationError`.
/// @throws std::bad_alloc when formatting property paths fails.
/// @satisfies JSON-003-03
[[nodiscard]] std::expected<void, ValidationError> validateObjectKeywords(
    const Value& instance, const Value& schema, std::string_view path, std::size_t depth, std::size_t maxDepth)
{
    const std::expected<void, ValidationError> reqOk = validateRequiredProps(instance, schema, path);
    if (!reqOk)
        return reqOk;
    const Value* propertiesNode = schema.find("properties");
    if ((propertiesNode != nullptr) && !propertiesNode->isObject())
        return makeError(ValidationErrorCode::InvalidSchema, path, "Schema 'properties' must be an object");
    const Value* additionalNode = schema.find("additionalProperties");
    if ((additionalNode != nullptr) && !additionalNode->isBool() && !additionalNode->isObject())
        return makeError(ValidationErrorCode::InvalidSchema, path,
            "Schema 'additionalProperties' must be a boolean or schema object");
    for (const auto& [key, val] : instance.asObject()) {
        const std::string propPath = appendJsonPropertyPath(path, key);
        const std::expected<const Value*, ValidationError> sub
            = resolvePropertySchema(key, propertiesNode, additionalNode, propPath);
        if (!sub)
            return std::unexpected(sub.error());
        if ((*sub != nullptr)) {
            if (const std::expected<void, ValidationError> res
                = validateNode(val, **sub, propPath, depth + 1, maxDepth);
                !res)
                return res;
        }
    }
    return {};
}

/// @param[in] maxDepth Maximum permitted recursion depth.
/// @return Empty expected on success, or `ValidationError` on first failure.
/// @throws std::bad_alloc when constructing paths or details fails.
/// @satisfies JSON-003-03
[[nodiscard]] std::expected<void, ValidationError> validateNode(
    const Value& instance, const Value& schema, std::string_view path, std::size_t depth, std::size_t maxDepth)
{
    if (depth > maxDepth)
        return makeError(ValidationErrorCode::MaxDepthExceeded, path, "Schema validation depth exceeded maximum limit");
    if (!schema.isObject())
        return makeError(ValidationErrorCode::InvalidSchema, path, "Schema must be a JSON object");
    const std::expected<void, ValidationError> r = validateCoreKeywords(instance, schema, path);
    if (!r)
        return r;
    const std::expected<void, ValidationError> anyRes = validateAnyOfKeyword(instance, schema, path, depth, maxDepth);
    if (!anyRes)
        return anyRes;
    const std::expected<void, ValidationError> scalarRes = validateScalarKeywords(instance, schema, path);
    if (!scalarRes)
        return scalarRes;
    if (instance.isArray())
        return validateArrayKeywords(instance, schema, path, depth, maxDepth);
    if (instance.isObject())
        return validateObjectKeywords(instance, schema, path, depth, maxDepth);
    return {};
}

} // namespace

/// @satisfies JSON-003-03
std::expected<void, ValidationError> validate(const Value& instance, const Value& schema, std::size_t maxDepth)
{
    return validateNode(instance, schema, "$", 0, maxDepth);
}

/// @satisfies JSON-003-03
std::string_view describeValidationError(ValidationErrorCode code) noexcept
{
    static constexpr std::array<std::string_view, 13> descriptions {
        "Schema definition is invalid",
        "Instance value type does not match schema",
        "Required object property is missing",
        "Additional object property is not allowed",
        "Instance value does not match schema const",
        "Instance value does not match schema enum",
        "Numeric value is below schema minimum",
        "Numeric value exceeds schema maximum",
        "String length is below schema minLength",
        "Array length is below schema minItems",
        "Array length exceeds schema maxItems",
        "Instance value did not match any anyOf branch",
        "Schema validation recursion depth exceeded maximum limit",
    };
    const auto idx = static_cast<std::size_t>(code);
    if (idx < descriptions.size())
        return descriptions[idx];
    std::unreachable();
}

} // namespace json
