// REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-007, REQ-010, REQ-011.
#include "../../src/Constraint.cpp"
#include "../../src/ConstraintMask.cpp"
#include "../../src/ConstraintSchema.cpp"
#include "../../src/Parser.cpp"
#include "../../src/Schema.cpp"
#include "../../src/Serializer.cpp"
#include "../../src/Value.cpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string_view>

namespace {

/// @brief Returns a cached Draft-07 schema matching `chat_completion_request.schema.json`.
/// @return Parsed `json::Value` schema object.
/// @throws None (aborts when the static literal fails to parse).
[[nodiscard]] const json::Value& fuzzRequestSchema()
{
    static const json::Value schema = [] {
        auto parsed = json::parse(R"({
            "type": "object",
            "additionalProperties": false,
            "required": ["model", "messages"],
            "properties": {
                "model": { "type": "string", "minLength": 1 },
                "messages": {
                    "type": "array",
                    "minItems": 1,
                    "items": {
                        "type": "object",
                        "additionalProperties": false,
                        "required": ["role", "content"],
                        "properties": {
                            "role": { "type": "string", "enum": ["system", "user", "assistant", "tool"] },
                            "content": { "type": "string" }
                        }
                    }
                },
                "stream": { "type": "boolean" },
                "max_tokens": { "anyOf": [ { "type": "integer", "minimum": 1 }, { "type": "null" } ] },
                "temperature": { "anyOf": [ { "type": "number", "minimum": 0, "maximum": 2 }, { "type": "null" } ] },
                "top_p": { "anyOf": [ { "type": "number", "minimum": 0, "maximum": 1 }, { "type": "null" } ] },
                "top_k": { "anyOf": [ { "type": "integer", "minimum": 1 }, { "type": "null" } ] },
                "presence_penalty": { "anyOf": [ { "type": "number", "minimum": -2, "maximum": 2 }, { "type": "null" } ] },
                "enable_thinking": { "anyOf": [ { "type": "boolean" }, { "type": "null" } ] },
                "stop": {
                    "anyOf": [
                        { "type": "string" },
                        { "type": "array", "minItems": 1, "maxItems": 4, "items": { "type": "string" } },
                        { "type": "null" }
                    ]
                }
            }
        })");
        if (!parsed)
            std::abort();
        return std::move(*parsed);
    }();
    return schema;
}

/// @brief Returns a cached Draft-07 schema matching `api_error.schema.json`.
/// @return Parsed `json::Value` schema object.
/// @throws None (aborts when the static literal fails to parse).
[[nodiscard]] const json::Value& fuzzErrorSchema()
{
    static const json::Value schema = [] {
        auto parsed = json::parse(R"({
            "type": "object",
            "additionalProperties": false,
            "required": ["error"],
            "properties": {
                "error": {
                    "type": "object",
                    "additionalProperties": false,
                    "required": ["message", "type"],
                    "properties": {
                        "message": { "type": "string", "minLength": 1 },
                        "type": { "type": "string", "minLength": 1 },
                        "code": { "anyOf": [ { "type": "string" }, { "type": "null" } ] },
                        "param": { "anyOf": [ { "type": "string" }, { "type": "null" } ] }
                    }
                }
            }
        })");
        if (!parsed)
            std::abort();
        return std::move(*parsed);
    }();
    return schema;
}

} // namespace

/// @brief Bounded `libFuzzer` entry point for `lib/json` parser, serializer, and Draft-07 validator.
/// @details Verifies RFC 8259 parse-serialise-parse round-trip soundness and absence of crashes or
///          undefined behaviour under `ASan`/`UBSan` (`REQ-001`, `REQ-002`, `REQ-004`, `JsonCodec.tla`).
/// @param[in] data Pointer to fuzzer-supplied byte buffer.
/// @param[in] size Number of bytes in `data`.
/// @return Always `0` per the `libFuzzer` contract.
/// @throws None (aborts on invariant violation).
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const std::string_view input(reinterpret_cast<const char*>(data), size);
    const auto parsed = json::parse(input);
    if (!parsed.has_value())
        return 0;

    // Parsed RFC 8259 values must serialize cleanly without non-finite numbers and re-parse.
    const auto serialized = json::serialize(*parsed);
    if (!serialized.has_value())
        std::abort();
    if (!json::parse(*serialized).has_value())
        std::abort();

    (void)json::validate(*parsed, fuzzRequestSchema());
    (void)json::validate(*parsed, fuzzErrorSchema());
    (void)json::validate(fuzzRequestSchema(), *parsed);

    const std::expected<json::JsonConstraint, json::ConstraintError> constraint
        = json::JsonConstraint::fromSchema(*parsed, 16U);
    if (constraint.has_value()) {
        json::JsonConstraint active = *constraint;
        const std::size_t stepLimit = (size > 16U) ? 16U : size;
        for (std::size_t i = 0U; i < stepLimit; ++i) {
            if (!active.feed(input.substr(i, 1U)))
                break;
        }
    }
    return 0;
}
