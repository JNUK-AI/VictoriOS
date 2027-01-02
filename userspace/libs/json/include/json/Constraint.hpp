#pragma once

// REQ-007, REQ-010, REQ-011, REQ-015 / JSON-005.
#include "json/Value.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace json {

/// @brief Recoverable compilation error codes returned by `JsonConstraint::fromSchema` (`REQ-015`, `JSON-005`).
/// @satisfies JSON-005-01
enum class ConstraintErrorCode : std::uint8_t {
    InvalidSchema, ///< Schema contains malformed keywords, bounds, types, or references.
    UnsupportedSchema, ///< Schema exceeds bounded compilation limits (e.g., closed object > 64 properties).
    MaxDepthExceeded ///< Schema nesting or `$ref` expansion exceeded `maxDepth`.
};

/// @brief Diagnostic describing why a JSON Schema failed to compile into a `JsonConstraint` (`JSON-005`).
/// @satisfies JSON-005-01
struct ConstraintError {
    ConstraintErrorCode code { ConstraintErrorCode::InvalidSchema }; ///< Category of compilation error.
    std::string detail; ///< Human-readable diagnostic explanation.
};

/// @brief Converts a `ConstraintErrorCode` enumerator to a human-readable string.
/// @details Maps every enumerator in a switch statement with a defensive default branch.
/// @param[in] code Error code to describe.
/// @return Static string view describing the compilation error.
/// @throws None (noexcept).
[[nodiscard]] std::string_view describeConstraintError(ConstraintErrorCode code) noexcept;

class JsonConstraint;

/// @brief Creates a constraint matching any valid RFC 8259 JSON object (`JSON-005`).
/// @param[in] maxDepth Maximum nesting depth permitted during decoding.
/// @return Compiled `JsonConstraint` anchored at an open JSON object root.
/// @throws std::bad_alloc when internal tables fail to allocate.
[[nodiscard]] JsonConstraint makeJsonObjectConstraint(std::size_t maxDepth);

/// @brief Compiles a Draft-07 JSON Schema into a `JsonConstraint` (`JSON-005`).
/// @param[in] schema Parsed JSON Schema Draft-07 object.
/// @param[in] maxDepth Maximum nesting and `$ref` recursion depth.
/// @return Compiled `JsonConstraint`, or `ConstraintError` when invalid or unsupported.
/// @throws std::bad_alloc when allocating compiled schema nodes fails.
[[nodiscard]] std::expected<JsonConstraint, ConstraintError> makeSchemaConstraint(
    const Value& schema, std::size_t maxDepth);

/// @brief Byte-level incremental RFC 8259 and Draft-07 schema pushdown automaton (`REQ-015`, `JSON-005`).
/// @details Maintains a bounded set of deterministic PDA branches compiled from a JSON Schema
///          Draft-07 document. Supports token-level constrained decoding via `canFeed()`, `feed()`,
///          `isComplete()`, and O(1) first-byte pruning via `allowedFirstBytes()`.
///          Pure C++23 with zero third-party or Herald back-dependencies (`REQ-007`, `REQ-010`).
/// @satisfies JSON-005-01
class JsonConstraint {
public:
    /// @brief Default maximum nesting depth permitted during compilation and decoding.
    static constexpr std::size_t defaultMaxDepth = 32;

    /// @brief Constructs a constraint matching any valid RFC 8259 JSON object (`{ ... }`).
    /// @param[in] maxDepth Maximum nesting depth permitted during decoding.
    /// @return Compiled `JsonConstraint` anchored at an open JSON object root.
    /// @throws std::bad_alloc when internal tables fail to allocate.
    [[nodiscard]] static JsonConstraint jsonObject(std::size_t maxDepth = defaultMaxDepth)
    {
        return makeJsonObjectConstraint(maxDepth);
    }

    /// @brief Compiles a Draft-07 JSON Schema into a `JsonConstraint` (`REQ-015`, `JSON-005`).
    /// @details Supports `type`, `properties`, `required`, `additionalProperties`, `items`,
    ///          `minItems`, `maxItems`, `minLength`, `maxLength`, `minimum`, `maximum`, `const`,
    ///          `enum`, `anyOf`, `oneOf`, and local `$defs`/`definitions` `$ref` resolution.
    /// @param[in] schema Parsed JSON Schema Draft-07 object.
    /// @param[in] maxDepth Maximum nesting and `$ref` recursion depth.
    /// @return Compiled `JsonConstraint`, or `ConstraintError` when invalid or unsupported.
    /// @throws std::bad_alloc when allocating compiled schema nodes fails.
    [[nodiscard]] static std::expected<JsonConstraint, ConstraintError> fromSchema(
        const Value& schema, std::size_t maxDepth = defaultMaxDepth)
    {
        return makeSchemaConstraint(schema, maxDepth);
    }

    /// @brief Reports whether feeding `bytes` leaves at least one live PDA branch without mutating state.
    /// @param[in] bytes Candidate UTF-8 byte sequence (for example, decoded token text).
    /// @return `true` when `bytes` is a valid continuation prefix, otherwise `false`.
    /// @throws std::bad_alloc when cloning active PDA branches fails.
    [[nodiscard]] bool canFeed(std::string_view bytes) const;

    /// @brief Advances the active PDA state set by `bytes`.
    /// @details If feeding `bytes` would kill every active branch, leaves the constraint state
    ///          unchanged and returns `false`.
    /// @param[in] bytes Accepted UTF-8 byte sequence.
    /// @return `true` when state advanced cleanly, `false` when rejected.
    /// @throws std::bad_alloc when cloning active PDA branches fails.
    [[nodiscard]] bool feed(std::string_view bytes);

    /// @brief Reports whether at least one active branch has completed the root value with empty stack.
    /// @details Used to gate EOS/stop token emission (`EosSoundnessInv` in `JsonConstraint.tla`).
    /// @return `true` when the generated prefix is a complete, schema-conforming JSON document.
    /// @throws None (noexcept).
    [[nodiscard]] bool isComplete() const noexcept;

    /// @brief Computes a 256-bit mask of bytes `b` for which feeding the single byte `b` stays alive.
    /// @details Bit `b` resides at word `b >> 6`, position `b & 63`. Enables fast vocabulary
    ///          pruning before invoking `canFeed()` on full token strings.
    /// @return Four 64-bit words forming the 256-bit allowed-first-byte mask.
    /// @throws std::bad_alloc when probing active PDA branches fails.
    [[nodiscard]] std::array<std::uint64_t, 4> allowedFirstBytes() const;

    /// @brief Resets the constraint back to its initial root state.
    /// @throws std::bad_alloc when restoring initial branch storage fails.
    void reset();

    /// @brief Opaque compiled schema representation owned via `std::shared_ptr`.
    struct CompiledSchema;

    /// @brief Opaque active grammar frame stored on a PDA branch stack.
    struct Frame;

    /// @brief Opaque deterministic PDA branch state.
    struct PdaState;

    /// @brief Destroys the constraint and its active PDA branches.
    /// @throws None (noexcept).
    ~JsonConstraint() noexcept;

    /// @brief Copy-constructs a constraint sharing the immutable compiled schema.
    /// @param[in] other Source constraint to copy.
    /// @throws std::bad_alloc when cloning active PDA branches fails.
    JsonConstraint(const JsonConstraint& other);

    /// @brief Copy-assigns a constraint sharing the immutable compiled schema.
    /// @param[in] other Source constraint to copy.
    /// @return Reference to `*this`.
    /// @throws std::bad_alloc when cloning active PDA branches fails.
    JsonConstraint& operator=(const JsonConstraint& other);

    /// @brief Move-constructs a constraint.
    /// @param[in,out] other Source constraint moved from.
    /// @throws None (noexcept).
    JsonConstraint(JsonConstraint&& other) noexcept;

    /// @brief Move-assigns a constraint.
    /// @param[in,out] other Source constraint moved from.
    /// @return Reference to `*this`.
    /// @throws None (noexcept).
    JsonConstraint& operator=(JsonConstraint&& other) noexcept;

private:
    /// @brief Constructs a constraint from a compiled schema and depth limit.
    /// @param[in] schema Immutable compiled schema graph.
    /// @param[in] maxDepth Maximum runtime nesting depth.
    /// @throws std::bad_alloc when initial state vector allocation fails.
    JsonConstraint(std::shared_ptr<const CompiledSchema> schema, std::size_t maxDepth);

    friend JsonConstraint makeJsonObjectConstraint(std::size_t maxDepth);
    friend std::expected<JsonConstraint, ConstraintError> makeSchemaConstraint(
        const Value& schema, std::size_t maxDepth);

    std::shared_ptr<const CompiledSchema> m_schema; ///< Immutable compiled schema graph.
    std::size_t m_maxDepth { defaultMaxDepth }; ///< Maximum runtime nesting depth.
    std::vector<PdaState> m_states; ///< Active live deterministic PDA branches.
};

/// @brief Internal schema-compiler and pushdown-automaton helpers for `json`.
namespace detail {

/// @brief Maximum live deterministic PDA branches retained across `anyOf`/`oneOf` forks.
constexpr std::size_t maxLiveBranches = 16;

/// @brief Maximum consecutive whitespace bytes permitted between JSON tokens.
constexpr std::size_t maxConsecutiveWs = 8;

/// @brief Maximum byte length of a single JSON number token during decoding.
constexpr std::size_t maxNumberBytes = 32;

/// @brief Maximum declared properties in a closed object (`additionalProperties: false`).
constexpr std::size_t maxClosedObjectProps = 64;

/// @brief Reports whether `ch` is an RFC 8259 §2 insignificant whitespace byte.
[[nodiscard]] bool isJsonWs(unsigned char ch) noexcept;
/// @brief Reports whether `ch` is an ASCII decimal digit.
[[nodiscard]] bool isAsciiDigit(unsigned char ch) noexcept;
/// @brief Reports whether `ch` is an ASCII hexadecimal digit.
[[nodiscard]] bool isHexDigit(unsigned char ch) noexcept;
/// @brief Reports whether `ch` is a valid JSON value terminator delimiter.
[[nodiscard]] bool isValueTerminator(unsigned char ch) noexcept;
/// @brief Parses a complete RFC 8259 number literal into a double.
[[nodiscard]] std::optional<double> parseNumberValue(std::string_view text) noexcept;
/// @brief Decodes a JSON string key body (including escapes) for property lookup.
[[nodiscard]] bool decodeKeyEscapes(std::string_view raw, std::string& out);

/// @brief Identifier indexing a compiled `SchemaNode`.
using NodeId = std::uint32_t;

/// @brief Sentinel representing an absent `NodeId`.
constexpr NodeId invalidNode = std::numeric_limits<NodeId>::max();

/// @brief Production kind of a compiled `SchemaNode`.
/// @satisfies JSON-005-01
enum class NodeKind : std::uint8_t {
    Any, ///< Any RFC 8259 value (`null`, `bool`, `number`, `string`, `array`, `object`).
    Literals, ///< Exact match against one of `literals` (`const`, `enum`, `null`, `true`/`false`).
    String, ///< RFC 8259 string with optional `minLength`/`maxLength` code-point bounds.
    Number, ///< RFC 8259 number or integer with optional `minimum`/`maximum` bounds.
    Array, ///< RFC 8259 array with item schema and `minItems`/`maxItems` bounds.
    Object, ///< RFC 8259 object with property schemas, `requiredMask`, and `additionalProperties`.
    AnyOf ///< Union branching across `branches` node IDs.
};

/// @brief Declared property descriptor stored inside an object `SchemaNode`.
/// @satisfies JSON-005-01
struct CompiledProperty {
    std::string key; ///< Decoded property name.
    std::string keyJson; ///< Compact JSON-quoted property name literal (e.g., `"name"`).
    NodeId schemaNode { invalidNode }; ///< Schema node validating this property's value.
};

/// @brief Immutable compiled node representing one JSON Schema production.
/// @satisfies JSON-005-01
struct SchemaNode {
    NodeKind kind { NodeKind::Any }; ///< Production kind.
    std::vector<std::string> literals {}; ///< Allowed serialized JSON literals (`Literals`).
    std::size_t minLen { 0 }; ///< Minimum UTF-8 code points (`String`) or items (`Array`).
    std::optional<std::size_t> maxLen {}; ///< Maximum UTF-8 code points (`String`) or items (`Array`).
    bool integerOnly { false }; ///< Forbids `.`, `e`, `E` when `true` (`Number`).
    std::optional<double> minimum {}; ///< Inclusive numeric lower bound (`Number`).
    std::optional<double> maximum {}; ///< Inclusive numeric upper bound (`Number`).
    NodeId itemNode { invalidNode }; ///< Element schema for `Array` (defaults to `Any`).
    std::vector<CompiledProperty> properties {}; ///< Declared object properties (`Object`).
    std::uint64_t requiredMask { 0 }; ///< Bitmask of required properties (`Object`).
    std::uint64_t allPropsMask { 0 }; ///< Bitmask of all declared properties (`Object`).
    bool allowAdditional { true }; ///< Permits undeclared object properties (`Object`).
    NodeId additionalNode { invalidNode }; ///< Schema for undeclared properties (`Object`).
    std::vector<NodeId> branches {}; ///< Alternative node IDs (`AnyOf`).
};

/// @brief Sub-state of a string frame tracking UTF-8 and escape sequences.
/// @satisfies JSON-005-01
enum class StrPhase : std::uint8_t {
    ExpectOpen, ///< Waiting for opening `"`.
    Body, ///< Inside string content.
    Escape, ///< Immediately after `\`.
    UnicodeHex ///< Reading 4 hexadecimal digits after `\u`.
};

/// @brief Sub-state of a number frame following RFC 8259 §6.
/// @satisfies JSON-005-01
enum class NumPhase : std::uint8_t {
    Start, ///< Initial byte (`-`, `0`, or `1`..`9`).
    AfterMinus, ///< After leading `-` (`0` or `1`..`9`).
    Zero, ///< After leading `0` (cannot take more integer digits).
    IntDigits, ///< Reading integer digits.
    Dot, ///< Immediately after `.` (must read digit).
    FracDigits, ///< Reading fractional digits.
    ExpSign, ///< Immediately after `e`/`E` (optional sign or digit).
    ExpFirstDigit, ///< Immediately after exponent sign (must read digit).
    ExpDigits ///< Reading exponent digits.
};

/// @brief Sub-state of an array frame.
/// @satisfies JSON-005-01
enum class ArrPhase : std::uint8_t {
    ExpectOpen, ///< Waiting for `[`.
    FirstOrClose, ///< Waiting for first element or `]`.
    AfterItem, ///< Waiting for `,` or `]`.
    ExpectItem ///< Immediately after `,`; must start next element.
};

/// @brief Sub-state of an object frame.
/// @satisfies JSON-005-01
enum class ObjPhase : std::uint8_t {
    ExpectOpen, ///< Waiting for `{`.
    FirstOrClose, ///< Waiting for first key or `}`.
    AfterValue, ///< Waiting for `,` or `}`.
    ExpectKey, ///< Immediately after `,`; must start next key.
    KeyLiteral, ///< Matching a declared property key literal byte-by-byte.
    KeyBodyStr, ///< Inside an arbitrary key string.
    KeyEscape, ///< Escape inside an arbitrary key string.
    KeyUnicodeHex, ///< `\uXXXX` inside an arbitrary key string.
    ExpectColon, ///< Waiting for `:` after key.
    ExpectValue ///< Waiting for value start after `:`.
};

/// @brief Frame kind stored on a deterministic PDA branch stack.
/// @satisfies JSON-005-05
enum class FrameKind : std::uint8_t {
    Any, ///< Dispatching any RFC 8259 value.
    Literal, ///< Matching one of `node.literals`.
    String, ///< Matching a JSON string.
    Number, ///< Matching a JSON number or integer.
    Array, ///< Matching a JSON array.
    Object ///< Matching a JSON object.
};

} // namespace detail

/// @brief Immutable compiled schema graph owned by `JsonConstraint`.
/// @satisfies JSON-005-05
struct JsonConstraint::CompiledSchema {
    std::vector<detail::SchemaNode> nodes; ///< Flat node table indexed by `NodeId`.
    detail::NodeId rootNode { 0 }; ///< Root schema production node ID.
};

/// @brief Active grammar frame on a PDA branch stack.
/// @satisfies JSON-005-05
struct JsonConstraint::Frame {
    detail::FrameKind kind { detail::FrameKind::Any }; ///< Frame production kind.
    /// @brief Associated compiled `SchemaNode` ID (`invalidNode` for generic `Any`).
    detail::NodeId nodeId { detail::invalidNode };
    std::size_t pos { 0 }; ///< Byte offset for `Literal` or `KeyLiteral`.
    std::uint64_t litMask { 0 }; ///< Candidate mask for `Literal` or declared property key match.
    std::string keyBuf {}; ///< Accumulated raw key bytes for open objects or matched literal text.
    std::uint32_t codePoints { 0 }; ///< Decoded code-point count for `String`.
    std::uint8_t utf8Rem { 0 }; ///< Remaining UTF-8 continuation bytes expected.
    std::uint8_t hexRem { 0 }; ///< Remaining `\uXXXX` hex digits expected.
    detail::StrPhase strPhase { detail::StrPhase::ExpectOpen }; ///< Active sub-state for `String`.
    detail::NumPhase numPhase { detail::NumPhase::Start }; ///< Active sub-state for `Number`.
    std::string numBuf {}; ///< Accumulated number bytes for bounds checking.
    detail::ArrPhase arrPhase { detail::ArrPhase::ExpectOpen }; ///< Active sub-state for `Array`.
    std::size_t itemCount { 0 }; ///< Emitted item count for `Array`.
    detail::ObjPhase objPhase { detail::ObjPhase::ExpectOpen }; ///< Active sub-state for `Object`.
    std::uint64_t seenMask { 0 }; ///< Bitmask of emitted declared properties for `Object`.
    std::size_t activePropIdx { 0 }; ///< Property index selected for the current object value.
};

/// @brief Single deterministic PDA branch state.
/// @satisfies JSON-005-05
struct JsonConstraint::PdaState {
    std::vector<Frame> stack; ///< Active frame stack (back is top of stack).
    std::uint8_t wsCount { 0 }; ///< Consecutive insignificant whitespace bytes emitted.
    bool done { false }; ///< `true` once the root value completed with an empty stack.
};

/// @brief Internal pushdown-automaton transition declarations.
namespace detail {

/// @brief Shared step context for PDA branch transitions (`JSON-005`).
/// @satisfies JSON-005-05
struct StepContext {
    const JsonConstraint::CompiledSchema& schema; ///< Immutable compiled schema graph.
    std::size_t maxDepth; ///< Maximum allowed runtime stack depth.
    std::vector<JsonConstraint::PdaState>& out; ///< Surviving successor states.
};

/// @brief Checks whether a finished `Number` literal satisfies schema bounds.
[[nodiscard]] bool isNumberComplete(const JsonConstraint::Frame& frame, const SchemaNode& node) noexcept;
/// @brief Marks `state` complete when its stack is empty, popping finished containers.
void finishTopFrame(JsonConstraint::PdaState& state) noexcept;
/// @brief Creates initial PDA states for a compiled `SchemaNode` (or generic `Any`).
/// @param[in] nodeId Node identifier to instantiate.
/// @param[in] prefixStack Existing parent frame stack prefix.
/// @param[in] wsCount Current consecutive whitespace byte count.
/// @param[in,out] ctx Shared step context receiving expanded states.
void pushNodeStates(
    NodeId nodeId, const std::vector<JsonConstraint::Frame>& prefixStack, std::uint8_t wsCount, StepContext& ctx);
/// @brief Reports whether `byte` is a single-character JSON escape letter.
[[nodiscard]] bool isSimpleEscapeByte(unsigned char byte) noexcept;
/// @brief Returns the expected UTF-8 continuation byte count for a lead byte.
[[nodiscard]] std::uint8_t utf8ContinuationCount(unsigned char byte) noexcept;
/// @brief Reports whether the top frame accepts insignificant whitespace before its next token.
[[nodiscard]] bool isExpectingValueStart(const JsonConstraint::Frame& top) noexcept;
/// @brief Advances a generic `Any` frame by one leading token byte.
void stepAnyFrame(const JsonConstraint::PdaState& state, unsigned char byte, StepContext& ctx);
/// @brief Advances a `Literal` frame by one byte.
void stepLiteralFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx);
/// @brief Advances a `String` frame by one byte.
void stepStringFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx);
/// @brief Advances a `Number` frame by one byte.
void stepNumberFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx);
/// @brief Advances an `Array` frame by one byte.
void stepArrayFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx);
/// @brief Advances an `Object` frame by one byte.
void stepObjectFrame(
    const JsonConstraint::PdaState& state, const SchemaNode* nodePtr, unsigned char byte, StepContext& ctx);
/// @brief Advances a single byte through `state` and appends surviving states to `ctx.out`.
/// @param[in] state Current PDA branch.
/// @param[in] byte Input byte to consume.
/// @param[in,out] ctx Shared step context.
void stepBranchByte(const JsonConstraint::PdaState& state, unsigned char byte, StepContext& ctx);

} // namespace detail

} // namespace json
