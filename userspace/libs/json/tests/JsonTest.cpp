#include "json/Constraint.hpp"
#include "json/Parser.hpp"
#include "json/Schema.hpp"
#include "json/Serializer.hpp"
#include "json/Value.hpp"
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string_view>

/// @brief Minimal standalone test helpers for `lib/json` (`REQ-007`, `REQ-010`, `REQ-011`).
/// @details Uses only the C++23 standard library (`ISO/IEC 14882:2024`) with zero third-party
///          testing frameworks.
namespace {

/// @brief Verifies a boolean test condition and aborts with diagnostics on failure.
/// @details Reports the failed assertion label to `std::cerr` and exits with `EXIT_FAILURE`.
/// @param[in] condition Predicate expected to evaluate to `true`.
/// @param[in] label Descriptive assertion label.
/// @throws None (stops process on failure).
void expect(bool condition, std::string_view label)
{
    EXPECT_TRUE(condition) << label;
}

/// @brief Tests RFC 8259 parsing across all value kinds, escapes, surrogates, and numbers (`JSON-001`).
/// @details Verifies valid parses, duplicate-key last-wins behaviour, and equality semantics.
/// @throws None (aborts via `expect` on failure).
void testParseValid()
{
    const auto nullVal = json::parse("  null \t\r\n");
    expect(nullVal.has_value() && nullVal->isNull(), "parse null");

    const auto trueVal = json::parse("true");
    expect(trueVal.has_value() && trueVal->isBool() && trueVal->asBool(), "parse true");

    const auto falseVal = json::parse("false");
    expect(falseVal.has_value() && falseVal->isBool() && !falseVal->asBool(), "parse false");

    const auto intVal = json::parse("-42");
    expect(
        intVal.has_value() && intVal->kind() == json::ValueKind::Integer && intVal->asInt64() == -42, "parse integer");

    const auto floatVal = json::parse("3.14e+1");
    expect(floatVal.has_value() && floatVal->isNumber() && std::abs(floatVal->asNumber() - 31.4) < 1e-9,
        "parse exponent number");

    const auto strVal = json::parse(R"("a\"b\\c\/d\b\f\n\r\t\u0041\uD83D\uDE00")");
    expect(strVal.has_value() && strVal->isString(), "parse escaped string with surrogate pair");
    expect(strVal->asString() == "a\"b\\c/d\b\f\n\r\tA\xF0\x9F\x98\x80", "decoded UTF-8 escapes match");

    const auto objA = json::parse(R"({"a":1,"b":[true,null,2.0],"a":3})");
    const auto objB = json::parse(R"({"b":[true,null,2],"a":3.0})");
    expect(objA.has_value() && objB.has_value(), "parse objects");
    expect(*objA == *objB, "Draft-07 numeric equality and unordered object equality");
    expect(objA->find("a")->asInt64() == 3, "duplicate key last-wins");
    expect(!(json::Value(true) == json::Value(std::int64_t { 1 })), "bool does not equal integer 1");
}

/// @brief Tests rejection of every RFC 8259 parse error category (`JSON-001`).
/// @details Covers EOF, unexpected chars, invalid literals/numbers/escapes/surrogates, control chars,
///          trailing content, and nesting depth limits (`DepthBoundedInv`).
/// @throws None (aborts via `expect` on failure).
void testParseErrors()
{
    const auto eof = json::parse("   ");
    expect(
        !eof.has_value() && eof.error().code == json::ParseErrorCode::UnexpectedEndOfInput, "reject empty/whitespace");

    const auto unexp = json::parse("{bad}");
    expect(
        !unexp.has_value() && unexp.error().code == json::ParseErrorCode::UnexpectedCharacter, "reject unquoted key");

    const auto badLit = json::parse("tru");
    expect(
        !badLit.has_value() && badLit.error().code == json::ParseErrorCode::InvalidLiteral, "reject truncated literal");

    const auto leadZero = json::parse("01");
    expect(
        !leadZero.has_value() && leadZero.error().code == json::ParseErrorCode::InvalidNumber, "reject leading zero");

    const auto leadPlus = json::parse("+1");
    expect(!leadPlus.has_value() && leadPlus.error().code == json::ParseErrorCode::UnexpectedCharacter,
        "reject leading plus");

    const auto badDot = json::parse("1.");
    expect(!badDot.has_value() && badDot.error().code == json::ParseErrorCode::InvalidNumber,
        "reject trailing decimal point");

    const auto badEsc = json::parse(R"("\x41")");
    expect(!badEsc.has_value() && badEsc.error().code == json::ParseErrorCode::InvalidStringEscape,
        "reject unknown escape");

    const auto ctrl = json::parse("\"a\nb\"");
    expect(!ctrl.has_value() && ctrl.error().code == json::ParseErrorCode::UnescapedControlCharacter,
        "reject unescaped LF");

    const auto loneHigh = json::parse(R"("\uD83D")");
    expect(!loneHigh.has_value() && loneHigh.error().code == json::ParseErrorCode::InvalidUtf16Surrogate,
        "reject unpaired high surrogate");

    const auto loneLow = json::parse(R"("\uDC00")");
    expect(!loneLow.has_value() && loneLow.error().code == json::ParseErrorCode::InvalidUtf16Surrogate,
        "reject unpaired low surrogate");

    const auto trailing = json::parse("true false");
    expect(!trailing.has_value() && trailing.error().code == json::ParseErrorCode::TrailingContent,
        "reject trailing content");

    const auto deep = json::parse("[[[1]]]", 2);
    expect(!deep.has_value() && deep.error().code == json::ParseErrorCode::MaxDepthExceeded,
        "reject nesting past maxDepth");

    expect(!json::describeParseError(json::ParseErrorCode::TrailingContent).empty(), "describeParseError non-empty");
}

/// @brief Tests compact single-line serialisation, escaping, round-trip, and errors (`JSON-002`).
/// @details Confirms serialised output never contains raw CR or LF (`REQ-003`) and rejects `NaN`/`Inf`.
/// @throws None (aborts via `expect` on failure).
void testSerialize()
{
    const auto parsed = json::parse(R"({ "msg": "line1\nline2\r\t\"\\\u0001", "n": 42, "ok": true })");
    expect(parsed.has_value(), "parse fixture for serialize");

    const auto compact = json::serialize(*parsed);
    expect(compact.has_value(), "serialize succeeds");
    expect(compact->find_first_of("\r\n") == std::string::npos, "serialized output is single-line");
    expect(*compact == R"({"msg":"line1\nline2\r\t\"\\\u0001","n":42,"ok":true})", "compact deterministic escaping");

    const auto roundTrip = json::parse(*compact);
    expect(roundTrip.has_value() && *roundTrip == *parsed, "round-trip parse(serialize(v)) == v");

    const auto nanRes = json::serialize(json::Value(std::numeric_limits<double>::quiet_NaN()));
    expect(!nanRes.has_value() && nanRes.error() == json::SerializeErrorCode::NonFiniteNumber, "reject NaN");

    const auto infRes = json::serialize(json::Value(std::numeric_limits<double>::infinity()));
    expect(!infRes.has_value() && infRes.error() == json::SerializeErrorCode::NonFiniteNumber, "reject Infinity");

    const auto deep = json::parse("[[[1]]]");
    expect(deep.has_value(), "parse nested array for serialize depth test");
    const auto deepSer = json::serialize(*deep, 2);
    expect(!deepSer.has_value() && deepSer.error() == json::SerializeErrorCode::MaxDepthExceeded,
        "serialize rejects depth overflow");

    expect(!json::describeSerializeError(json::SerializeErrorCode::NonFiniteNumber).empty(),
        "describeSerializeError non-empty");
}

/// @brief Tests all 13 Herald-scoped Draft-07 validation keywords (`JSON-003`).
/// @details Covers `type`, `properties`, `required`, `additionalProperties`, `items`, `minItems`,
///          `maxItems`, `minLength` (UTF-8 code points), `minimum`, `maximum`, `const`, `enum`, `anyOf`.
/// @throws None (aborts via `expect` on failure).
void testSchemaValidation()
{
    const auto reqSchema = json::parse(R"({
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
            "max_tokens": { "anyOf": [{ "type": "integer", "minimum": 1 }, { "type": "null" }] },
            "temperature": { "anyOf": [{ "type": "number", "minimum": 0, "maximum": 2 }, { "type": "null" }] },
            "stop": {
                "anyOf": [
                    { "type": "string" },
                    { "type": "array", "minItems": 1, "maxItems": 4, "items": { "type": "string" } },
                    { "type": "null" }
                ]
            }
        }
    })");
    expect(reqSchema.has_value(), "parse request schema");

    const auto validReq = json::parse(R"({
        "model": "qwen3.5-4b",
        "messages": [{ "role": "user", "content": "Hello" }],
        "stream": false,
        "max_tokens": 16,
        "temperature": 0.7,
        "stop": ["END"]
    })");
    expect(validReq.has_value(), "parse valid request");
    expect(json::validate(*validReq, *reqSchema).has_value(), "valid request passes Draft-07 schema");

    // additionalProperties: false
    const auto extraProp = json::parse(R"({"model":"m","messages":[{"role":"user","content":"hi"}],"extra":1})");
    const auto extraRes  = json::validate(*extraProp, *reqSchema);
    expect(!extraRes.has_value() && extraRes.error().code == json::ValidationErrorCode::AdditionalPropertyNotAllowed,
        "reject additional property");

    // required
    const auto missing = json::parse(R"({"model":"m"})");
    const auto missRes = json::validate(*missing, *reqSchema);
    expect(!missRes.has_value() && missRes.error().code == json::ValidationErrorCode::MissingRequiredProperty,
        "reject missing required property");

    // bool is not integer/number
    const auto boolAsInt
        = json::parse(R"({"model":"m","messages":[{"role":"user","content":"hi"}],"max_tokens":true})");
    const auto boolRes = json::validate(*boolAsInt, *reqSchema);
    expect(!boolRes.has_value() && boolRes.error().code == json::ValidationErrorCode::AnyOfMismatch,
        "reject boolean for integer|null anyOf");
    expect(boolRes.error().detail.find("got 'boolean'") != std::string::npos
            && boolRes.error().detail.find("closest failure") != std::string::npos,
        "anyOf diagnostic names nested type mismatch");

    // minimum / maximum
    const auto badTemp = json::parse(R"({"model":"m","messages":[{"role":"user","content":"hi"}],"temperature":2.5})");
    const auto tempRes = json::validate(*badTemp, *reqSchema);
    expect(!tempRes.has_value() && tempRes.error().code == json::ValidationErrorCode::AnyOfMismatch,
        "reject temperature > 2");
    expect(tempRes.error().detail.find("exceeds schema 'maximum'") != std::string::npos,
        "anyOf diagnostic preserves nested maximum violation");

    // minItems / maxItems
    const auto tooManyStops
        = json::parse(R"({"model":"m","messages":[{"role":"user","content":"hi"}],"stop":["a","b","c","d","e"]})");
    expect(!json::validate(*tooManyStops, *reqSchema).has_value(), "reject stop array > 4 items");

    // enum
    const auto badRole = json::parse(R"({"model":"m","messages":[{"role":"admin","content":"hi"}]})");
    const auto roleRes = json::validate(*badRole, *reqSchema);
    expect(!roleRes.has_value() && roleRes.error().code == json::ValidationErrorCode::EnumMismatch,
        "reject invalid role enum");
    expect(roleRes.error().detail.find("'admin'") != std::string::npos, "enum diagnostic includes offending value");

    // const & minLength (UTF-8 code points)
    const auto constSchema = json::parse(R"({"type":"string","const":"chat.completion"})");
    expect(json::validate(json::Value("chat.completion"), *constSchema).has_value(), "const matches");
    const auto badConst = json::validate(json::Value("other"), *constSchema);
    expect(!badConst.has_value() && badConst.error().code == json::ValidationErrorCode::ConstMismatch,
        "const rejects mismatch");

    const auto utf8LenSchema = json::parse(R"({"type":"string","minLength":2})");
    expect(!json::validate(json::Value("\xF0\x9F\x98\x80"), *utf8LenSchema).has_value(),
        "4-byte UTF-8 emoji counts as 1 code point for minLength");
    expect(json::validate(json::Value("\xF0\x9F\x98\x80\xF0\x9F\x98\x80"), *utf8LenSchema).has_value(),
        "two 4-byte UTF-8 emojis satisfy minLength 2");

    const auto numSchema = json::parse(R"({"type":"number","minimum":0,"maximum":1})");
    const auto lowRes    = json::validate(json::Value(-0.1), *numSchema);
    expect(
        !lowRes.has_value() && lowRes.error().code == json::ValidationErrorCode::MinimumViolation, "minimum violation");
    expect(lowRes.error().detail.find("less than schema 'minimum'") != std::string::npos,
        "minimum diagnostic includes bound");
    const auto highRes = json::validate(json::Value(1.1), *numSchema);
    expect(!highRes.has_value() && highRes.error().code == json::ValidationErrorCode::MaximumViolation,
        "maximum violation");
    expect(highRes.error().detail.find("exceeds schema 'maximum'") != std::string::npos,
        "maximum diagnostic includes bound");

    expect(!json::describeValidationError(json::ValidationErrorCode::EnumMismatch).empty(),
        "describeValidationError non-empty");
}

} // namespace

/// @brief Entry point for standalone `lib/json` unit tests (`REQ-001`, `REQ-002`, `REQ-004`, `REQ-005`, `REQ-006`,
/// `REQ-007`, `REQ-010`, `REQ-011`).
/// @details Runs RFC 8259 parsing, error, serialisation, and Draft-07 subset validation tests.
/// @return `EXIT_SUCCESS` when all assertions pass.
/// @throws None (aborts via `expect` on assertion failure).
/// @brief Verifies byte-level mask parity between `allowedFirstBytes()` and `canFeed()`.
/// @param[in] constraint Active constraint state to probe across all 256 byte values.
/// @param[in] label Descriptive assertion label.
/// @throws None.
void expectMaskParity(const json::JsonConstraint& constraint, std::string_view label)
{
    const auto mask = constraint.allowedFirstBytes();
    for (std::size_t b = 0; b < 256; ++b) {
        const char ch      = static_cast<char>(b);
        const bool maskBit = (mask[b >> 6] & (std::uint64_t { 1 } << (b & 63U))) != 0;
        const bool feedOk  = constraint.canFeed(std::string_view(&ch, 1));
        expect(maskBit == feedOk, label);
    }
}

/// @brief Feeds `input` byte-by-byte, verifying every byte is accepted and final completeness matches.
/// @param[in,out] constraint Constraint under test.
/// @param[in] input Full candidate JSON string.
/// @param[in] shouldComplete Expected `isComplete()` value at end of `input`.
/// @param[in] label Descriptive assertion label.
/// @throws None.
void expectAccepts(
    json::JsonConstraint& constraint, std::string_view input, bool shouldComplete, std::string_view label)
{
    constraint.reset();
    for (std::size_t i = 0; i < input.size(); ++i) {
        const std::string_view slice = input.substr(i, 1);
        expect(constraint.canFeed(slice), label);
        expect(constraint.feed(slice), label);
    }
    expect(constraint.isComplete() == shouldComplete, label);
}

/// @brief Verifies `JsonConstraint::jsonObject()`, `fromSchema()`, and Draft-07 parity (`REQ-015`, `JSON-005`).
/// @throws None.
void testConstraints()
{
    // 1. Generic jsonObject() accepting nested structures, escapes, and split UTF-8.
    auto obj = json::JsonConstraint::jsonObject();
    expect(!obj.isComplete(), "empty jsonObject not complete");
    expectMaskParity(obj, "jsonObject initial mask parity");
    expect(!obj.canFeed("prose"), "jsonObject rejects leading prose");
    expect(!obj.canFeed("[1,2]"), "jsonObject rejects top-level array");

    const std::string nested = R"({"msg":"hi\n\"🌍\"\u0041","arr":[1,-2.5,true,false,null,{}],"n":0})";
    expectAccepts(obj, nested, true, "jsonObject accepts nested JSON");
    const auto parsedNested = json::parse(nested);
    expect(parsedNested.has_value(), "accepted nested JSON parses");
    expectMaskParity(obj, "jsonObject post-complete mask parity");
    expect(!obj.canFeed("x"), "jsonObject rejects trailing token");

    // Incomplete prefix must fail isComplete().
    expectAccepts(obj, R"({"a":1)", false, "jsonObject incomplete");

    // 2. Closed strict object schema with required, string/num/enum/bool/array/nullable.
    const auto schemaVal = json::parse(R"({
        "$defs": {
            "status": { "type": "string", "enum": ["ok", "warn"] }
        },
        "type": "object",
        "additionalProperties": false,
        "required": ["name", "age", "status"],
        "properties": {
            "name": { "type": "string", "minLength": 2, "maxLength": 8 },
            "age": { "type": "integer", "minimum": 0, "maximum": 120 },
            "score": { "type": "number", "minimum": -1.5, "maximum": 100.0 },
            "status": { "$ref": "#/$defs/status" },
            "active": { "type": "boolean" },
            "tag": { "const": "v1" },
            "note": { "anyOf": [{ "type": "string" }, { "type": "null" }] },
            "nums": { "type": "array", "minItems": 1, "maxItems": 2, "items": { "type": "integer" } }
        }
    })");
    expect(schemaVal.has_value(), "constraint test schema parses");
    auto compiled = json::JsonConstraint::fromSchema(*schemaVal);
    expect(compiled.has_value(), "constraint schema compiles");

    const std::string goodDoc
        = R"({"name":"Ada","age":36,"score":-1.25,"status":"ok","active":true,"tag":"v1","note":null,"nums":[1,2]})";
    expectAccepts(*compiled, goodDoc, true, "schema accepts valid doc");
    const auto goodParsed = json::parse(goodDoc);
    expect(goodParsed.has_value(), "schema output parses");
    expect(json::validate(*goodParsed, *schemaVal).has_value(), "schema output passes Draft-07 validate");

    // Reject missing required, unknown prop, out-of-range int, bad enum, too short string, > maxItems.
    compiled->reset();
    expect(!compiled->canFeed(R"({"name":"Ada"})") || !([&]() {
        auto c         = *compiled;
        const bool fed = c.feed(R"({"name":"Ada"})");
        return fed && c.isComplete();
    })(),
        "schema rejects incomplete required set");
    compiled->reset();
    expect(!compiled->canFeed(R"({"extra":1})"), "schema rejects additional property");
    compiled->reset();
    expect(!compiled->canFeed(R"({"name":"A")"), "schema rejects string shorter than minLength");
    compiled->reset();
    expect(!compiled->canFeed(R"({"age":-1})"), "schema rejects negative integer when minimum=0");
    compiled->reset();
    expect(!compiled->canFeed(R"({"age":121})"), "schema rejects integer > maximum");
    compiled->reset();
    expect(!compiled->canFeed(R"({"age":1.5})"), "schema rejects float for integer");
    compiled->reset();
    expect(!compiled->canFeed(R"({"status":"bad"})"), "schema rejects invalid enum");
    compiled->reset();
    expect(!compiled->canFeed(R"({"nums":[1,2,3]})"), "schema rejects array > maxItems");
    compiled->reset();
    expect(!compiled->canFeed(R"({"nums":[]})"), "schema rejects array < minItems");
    compiled->reset();
    expectMaskParity(*compiled, "compiled schema initial mask parity");

    // Open object with typed additionalProperties.
    const auto openSchema = json::parse(R"({
        "type": "object",
        "properties": { "a": { "type": "integer" } },
        "additionalProperties": { "type": "boolean" }
    })");
    expect(openSchema.has_value(), "open schema parses");
    auto openC = json::JsonConstraint::fromSchema(*openSchema);
    expect(openC.has_value(), "open schema compiles");
    expectAccepts(*openC, R"({"a":1,"b":true,"c":false})", true, "open schema accepts typed extra keys");
    openC->reset();
    expect(!openC->canFeed(R"({"a":1,"a":2})"), "open schema rejects duplicate declared key");
    openC->reset();
    expect(!openC->canFeed(R"({"extra":"nope"})"), "open schema rejects wrong additionalProperties type");

    // Error diagnostics & describeConstraintError.
    expect(!json::describeConstraintError(json::ConstraintErrorCode::InvalidSchema).empty(), "describe InvalidSchema");
    expect(!json::describeConstraintError(json::ConstraintErrorCode::UnsupportedSchema).empty(),
        "describe UnsupportedSchema");
    expect(!json::describeConstraintError(json::ConstraintErrorCode::MaxDepthExceeded).empty(),
        "describe MaxDepthExceeded");

    const auto badType = json::parse(R"({"type":"bogus"})");
    expect(!json::JsonConstraint::fromSchema(*badType).has_value(), "reject bogus type");
    const auto badRange = json::parse(R"({"type":"integer","minimum":5,"maximum":1})");
    expect(!json::JsonConstraint::fromSchema(*badRange).has_value(), "reject min > max");
    const auto badEnum = json::parse(R"({"enum":[]})");
    expect(!json::JsonConstraint::fromSchema(*badEnum).has_value(), "reject empty enum");
    const auto badRef = json::parse(R"({"$ref":"#/$defs/missing"})");
    expect(!json::JsonConstraint::fromSchema(*badRef).has_value(), "reject missing $ref");
    const auto deepSchema = json::parse(R"({"type":"array","items":{"type":"array","items":{"type":"integer"}}})");
    expect(!json::JsonConstraint::fromSchema(*deepSchema, 1).has_value(), "reject schema exceeding maxDepth");

    // Root-level integer bounds, type array shorthand, and copy/move operations.
    const auto intSchema = json::parse(R"({"type":"integer","minimum":10,"maximum":20})");
    expect(intSchema.has_value(), "root int schema parses");
    auto intC = json::JsonConstraint::fromSchema(*intSchema);
    expect(intC.has_value(), "root int schema compiles");
    expect(!intC->canFeed("0"), "root int rejects 0 below minimum 10");
    expectAccepts(*intC, "15", true, "root int accepts 15 and completes immediately");

    auto copyC(*intC);
    copyC = *intC;
    auto moveC(std::move(copyC));
    moveC = std::move(*intC);
    expect(moveC.isComplete(), "copy/move preserves complete state");

    const auto typeArrSchema = json::parse(R"({"type":["string","null"]})");
    expect(typeArrSchema.has_value(), "type array schema parses");
    auto typeArrC = json::JsonConstraint::fromSchema(*typeArrSchema);
    expect(typeArrC.has_value(), "type array schema compiles");
    expectAccepts(*typeArrC, "null", true, "type array accepts null");
    expectAccepts(*typeArrC, R"("hi")", true, "type array accepts string");
    typeArrC->reset();
    expect(!typeArrC->canFeed("123"), "type array rejects integer");
}

TEST(JsonTest, ParseValid)
{
    testParseValid();
}

TEST(JsonTest, ParseErrors)
{
    testParseErrors();
}

TEST(JsonTest, Serialize)
{
    testSerialize();
}

TEST(JsonTest, SchemaValidation)
{
    testSchemaValidation();
}

TEST(JsonTest, Constraints)
{
    testConstraints();
}

namespace {
/// @brief Frozen single observation from the assurance history pilot (JSON-001).
constexpr std::string_view singleObservation = R"({"observation_id":"OBS-1","escapes_total":3,"escapes_prevented":2})";

/// @brief Second valid observation with all optional measures (JSON-001).
constexpr std::string_view fullObservation
    = R"({"observation_id":"OBS-2","escapes_total":2,"escapes_prevented":1,"escapes_closed":4,"escapes_reopened":1,)"
      R"("negative_fixtures_total":5,"negative_fixtures_killed":4,"confirmed_defects":3,"false_positives":1,)"
      R"("mutants_killed":7,"mutants_survived":2,"prevention_samples":2,"time_to_prevention_s":3.5,"cost_samples":2,)"
      R"("wall_time_s":0.25,"peak_rss_kb":16384,"consumers_eligible":4,"consumers_detecting":3,"debt_open":2,)"
      R"("obligations_expected":10,"obligations_completed":9})";

/// @brief Check an exact signed integer without coercing booleans or floating point numbers.
void checkCounter(const json::Value& record, std::string_view key, std::int64_t expected)
{
    SCOPED_TRACE(key);
    const auto* field = record.find(key);
    ASSERT_NE(field, nullptr);
    ASSERT_EQ(field->kind(), json::ValueKind::Integer);
    EXPECT_EQ(field->asInt64(), expected);
}

/// @brief Check the two valid records and all numeric fields (JSON-001).
TEST(JsonHistory, Valid)
{
    const auto first  = json::parse(singleObservation);
    const auto second = json::parse(fullObservation);
    ASSERT_TRUE(first && first->isObject());
    ASSERT_TRUE(second && second->isObject());
    EXPECT_EQ(first->asObject().size(), 3U);
    EXPECT_EQ(second->asObject().size(), 21U);
    ASSERT_NE(first->find("observation_id"), nullptr);
    ASSERT_NE(second->find("observation_id"), nullptr);
    EXPECT_EQ(first->find("observation_id")->asString(), "OBS-1");
    EXPECT_EQ(second->find("observation_id")->asString(), "OBS-2");
    checkCounter(*first, "escapes_total", 3);
    checkCounter(*first, "escapes_prevented", 2);
    checkCounter(*second, "escapes_total", 2);
    checkCounter(*second, "escapes_prevented", 1);
    checkCounter(*second, "escapes_closed", 4);
    checkCounter(*second, "escapes_reopened", 1);
    checkCounter(*second, "negative_fixtures_total", 5);
    checkCounter(*second, "negative_fixtures_killed", 4);
    checkCounter(*second, "confirmed_defects", 3);
    checkCounter(*second, "false_positives", 1);
    checkCounter(*second, "mutants_killed", 7);
    checkCounter(*second, "mutants_survived", 2);
    checkCounter(*second, "prevention_samples", 2);
    checkCounter(*second, "cost_samples", 2);
    checkCounter(*second, "peak_rss_kb", 16384);
    checkCounter(*second, "consumers_eligible", 4);
    checkCounter(*second, "consumers_detecting", 3);
    checkCounter(*second, "debt_open", 2);
    checkCounter(*second, "obligations_expected", 10);
    checkCounter(*second, "obligations_completed", 9);
    ASSERT_NE(second->find("time_to_prevention_s"), nullptr);
    ASSERT_NE(second->find("wall_time_s"), nullptr);
    EXPECT_DOUBLE_EQ(second->find("time_to_prevention_s")->asNumber(), 3.5);
    EXPECT_DOUBLE_EQ(second->find("wall_time_s")->asNumber(), 0.25);
}

/// @brief Leave identity and missing identifier policy to the caller (JSON-001).
TEST(JsonHistory, RecordPolicy)
{
    const auto first     = json::parse(singleObservation);
    const auto duplicate = json::parse(singleObservation);
    const auto conflict  = json::parse(R"({"observation_id":"OBS-1","escapes_total":4,"escapes_prevented":2})");
    const auto missing   = json::parse(R"({"escapes_total":1})");
    ASSERT_TRUE(first && duplicate && conflict && missing);
    EXPECT_EQ(*first, *duplicate);
    EXPECT_NE(*first, *conflict);
    ASSERT_NE(conflict->find("observation_id"), nullptr);
    EXPECT_EQ(conflict->find("observation_id")->asString(), "OBS-1");
    checkCounter(*conflict, "escapes_total", 4);
    checkCounter(*conflict, "escapes_prevented", 2);
    EXPECT_EQ(missing->find("observation_id"), nullptr);
    checkCounter(*missing, "escapes_total", 1);
    const auto array = json::parse("[]");
    ASSERT_TRUE(array);
    EXPECT_FALSE(array->isObject());
}

/// @brief Model the caller's character offset for a validated history document (JSON-001).
/// @details The parser points at the closing brace. The pilot points at the preceding comma.
std::size_t historyPosition(std::string_view text, const json::ParseError& error)
{
    std::string_view prefix = text.substr(0, error.offset);
    if (error.code == json::ParseErrorCode::UnexpectedCharacter && error.offset < text.size()
        && text[error.offset] == '}') {
        const auto last = prefix.find_last_not_of(" \r\n\t");
        if (last != std::string_view::npos && prefix[last] == ',')
            prefix = prefix.substr(0, last);
    }
    std::size_t position = 0;
    for (const char byte : prefix) {
        if ((static_cast<unsigned char>(byte) & 0xC0U) != 0x80U)
            ++position;
    }
    return position;
}

/// @brief Check both malformed variants from `VO-01-3-2` and the host diagnostic position.
TEST(JsonHistory, Malformed)
{
    constexpr std::string_view comma     = R"({"observation_id":"OBS-1","escapes_total":3,"escapes_prevented":2,})";
    constexpr std::string_view truncated = R"({"observation_id":"OBS-1","escapes_total":3,"escapes_prevented":2)";
    const auto extra                     = json::parse(comma);
    const auto incomplete                = json::parse(truncated);
    ASSERT_FALSE(extra);
    ASSERT_FALSE(incomplete);
    EXPECT_EQ(extra.error().code, json::ParseErrorCode::UnexpectedCharacter);
    EXPECT_EQ(extra.error().offset, 66U);
    EXPECT_EQ(incomplete.error().code, json::ParseErrorCode::UnexpectedEndOfInput);
    EXPECT_EQ(incomplete.error().offset, 65U);
    EXPECT_EQ(historyPosition(comma, extra.error()), 65U);
    EXPECT_EQ(historyPosition(truncated, incomplete.error()), 65U);
    EXPECT_TRUE(json::parse(singleObservation));
}

/// @brief Count Unicode scalar values only after the host validates the input.
TEST(JsonHistory, DiagnosticUnits)
{
    constexpr std::string_view text = R"({"id":"⚓",  })";
    const auto bad                  = json::parse(text);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().offset, 14U);
    EXPECT_EQ(historyPosition(text, bad.error()), 9U);
    constexpr std::string_view invalid = R"({"a":})";
    const auto other                   = json::parse(invalid);
    ASSERT_FALSE(other);
    EXPECT_EQ(historyPosition(invalid, other.error()), 5U);
}

TEST(JsonSecurity, RejectsHugeSchemaBoundsCyclesOneOfAndInvalidUtf8)
{
    const auto hugeSchema = json::parse(R"({"type":"string","minLength":1e30})");
    ASSERT_TRUE(hugeSchema.has_value());
    const auto strVal = json::parse(R"("hi")");
    ASSERT_TRUE(strVal.has_value());
    EXPECT_FALSE(json::validate(*strVal, *hugeSchema).has_value());

    const auto cyclicSchema = json::parse(R"({"$defs":{"a":{"$ref":"#/$defs/a"}},"$ref":"#/$defs/a"})");
    ASSERT_TRUE(cyclicSchema.has_value());
    EXPECT_FALSE(json::JsonConstraint::fromSchema(*cyclicSchema).has_value());

    const auto oneOfSchema = json::parse(R"({"oneOf":[{"type":"string"},{"type":"integer"}]})");
    ASSERT_TRUE(oneOfSchema.has_value());
    EXPECT_FALSE(json::JsonConstraint::fromSchema(*oneOfSchema).has_value());

    const auto escKeySchema
        = json::parse(R"({"type":"object","properties":{"role":{"const":"user"}},"additionalProperties":false})");
    ASSERT_TRUE(escKeySchema.has_value());
    const auto escConstraint = json::JsonConstraint::fromSchema(*escKeySchema);
    ASSERT_TRUE(escConstraint.has_value());

    EXPECT_FALSE(json::parse("\"\xFF\"").has_value());
    EXPECT_NE(json::Value(static_cast<std::int64_t>(9007199254740993LL)), json::Value(9007199254740992.0));
    EXPECT_EQ(json::Value(static_cast<std::int64_t>(9007199254740992LL)), json::Value(9007199254740992.0));
}
}
