// REQ-007, REQ-010, REQ-011, REQ-015 / JSON-005.
#include "json/Constraint.hpp"

#include "json/Serializer.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <utility>

/// @brief JSON Schema Draft-07 constraint compiler implementation.
namespace json {

/// @brief Shared schema-compiler helper functions.
namespace detail {

/// @brief Reports whether `ch` is an RFC 8259 §2 insignificant whitespace byte.
/// @param[in] ch Candidate byte.
/// @return `true` for space, tab, LF, or CR.
/// @throws None (noexcept).
/// @satisfies JSON-005-03
[[nodiscard]] bool isJsonWs(unsigned char ch) noexcept
{
    return (ch == ' ') || (ch == '\t') || (ch == '\n') || (ch == '\r');
}

/// @brief Reports whether `ch` is an ASCII decimal digit.
/// @param[in] ch Candidate byte.
/// @return `true` for `'0'`..`'9'`.
/// @throws None (noexcept).
/// @satisfies JSON-005-03
[[nodiscard]] bool isAsciiDigit(unsigned char ch) noexcept
{
    return (ch >= '0') && (ch <= '9');
}

/// @brief Reports whether `ch` is an ASCII hexadecimal digit.
/// @param[in] ch Candidate byte.
/// @return `true` for `'0'`..`'9'`, `'a'`..`'f'`, `'A'`..`'F'`.
/// @throws None (noexcept).
/// @satisfies JSON-005-03
[[nodiscard]] bool isHexDigit(unsigned char ch) noexcept
{
    return isAsciiDigit(ch) || ((ch >= 'a') && (ch <= 'f')) || ((ch >= 'A') && (ch <= 'F'));
}

/// @brief Reports whether `ch` is a valid JSON value terminator delimiter.
/// @param[in] ch Candidate byte.
/// @return `true` for `,`, `]`, `}`, or whitespace.
/// @throws None (noexcept).
/// @satisfies JSON-005-03
[[nodiscard]] bool isValueTerminator(unsigned char ch) noexcept
{
    return isJsonWs(ch) || (ch == ',') || (ch == ']') || (ch == '}');
}

/// @brief Reject leading whitespace, signs, and hex prefixes before `strtod`.
/// @param[in] text Number literal bytes.
/// @return True when `text` starts as a valid decimal JSON number.
/// @throws None (noexcept).
/// @satisfies JSON-005-03
[[nodiscard]] bool isStrictJsonNumberPrefix(std::string_view text) noexcept
{
    if (text.empty() || (text.size() >= 128U))
        return false;
    const unsigned char first = static_cast<unsigned char>(text[0]);
    if (((first < '0') || (first > '9')) && (first != '-'))
        return false;
    return !((text.size() >= 2U) && (text[0] == '0') && ((text[1] == 'x') || (text[1] == 'X')));
}

/// @brief Parses a complete RFC 8259 number literal into a double.
/// @param[in] text Number literal bytes.
/// @return Parsed finite double value, or `std::nullopt` on error.
/// @throws None (noexcept).
/// @satisfies JSON-005-03
[[nodiscard]] std::optional<double> parseNumberValue(std::string_view text) noexcept
{
#if defined(_LIBCPP_VERSION)
    if (!isStrictJsonNumberPrefix(text))
        return std::nullopt;
    char buf[128] {};
    std::memcpy(buf, text.data(), text.size());
    char* end          = nullptr;
    const double value = std::strtod(buf, &end);
    if ((end != (buf + text.size())) || !std::isfinite(value))
        return std::nullopt;
    return value;
#else
    double value         = 0.0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if ((ec != std::errc {}) || (ptr != text.data() + text.size()) || !std::isfinite(value))
        return std::nullopt;
    return value;
#endif
}

/// @brief Parses four hexadecimal digits into a 16-bit code unit.
/// @param[in] hex Four-character hexadecimal slice.
/// @return Parsed `uint16_t` code unit, or `std::nullopt` on invalid digits.
/// @throws None (noexcept).
/// @satisfies JSON-005-09
[[nodiscard]] std::optional<std::uint16_t> parseHexUnit4(std::string_view hex) noexcept
{
    if (hex.size() != 4U)
        return std::nullopt;
    std::uint32_t val = 0U;
    for (const char ch : hex) {
        std::uint32_t d = 0U;
        if ((ch >= '0') && (ch <= '9'))
            d = static_cast<std::uint32_t>(ch - '0');
        else if ((ch >= 'a') && (ch <= 'f'))
            d = static_cast<std::uint32_t>(10 + (ch - 'a'));
        else if ((ch >= 'A') && (ch <= 'F'))
            d = static_cast<std::uint32_t>(10 + (ch - 'A'));
        else
            return std::nullopt;
        val = (val << 4U) | d;
    }
    return static_cast<std::uint16_t>(val);
}

/// @brief Encodes a Unicode scalar value (`U+0000..U+10FFFF`, excluding surrogates) as UTF-8.
/// @param[in] cp Code point value.
/// @param[out] out Destination string.
/// @throws std::bad_alloc when growing `out` fails.
/// @satisfies JSON-005-09
void appendUtf8Scalar(std::uint32_t cp, std::string& out)
{
    if (cp < 0x80U) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800U) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp < 0x10000U) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

/// @brief Parses the trailing `\uDC00..\uDFFF` low surrogate starting right after a high surrogate.
/// @param[in] raw Raw key content bytes inside quotes.
/// @param[in] idx Index of the last byte of the high-surrogate escape.
/// @return Decoded low surrogate code unit, or `std::nullopt` when absent or out of range.
/// @throws None (noexcept).
/// @satisfies JSON-005-09
[[nodiscard]] std::optional<std::uint16_t> parseLowSurrogate(std::string_view raw, std::size_t idx) noexcept
{
    if (((idx + 6U) >= raw.size()) || (raw[idx + 1U] != '\\') || (raw[idx + 2U] != 'u'))
        return std::nullopt;
    const std::optional<std::uint16_t> second = parseHexUnit4(raw.substr(idx + 3U, 4U));
    if (!second.has_value() || (*second < 0xDC00U) || (*second > 0xDFFFU))
        return std::nullopt;
    return second;
}

/// @brief Decodes one four-digit hexadecimal Unicode escape and optional low surrogate.
/// @param[in] raw Raw key content bytes inside quotes.
/// @param[in,out] idx Offset of the escape letter advanced to the last consumed byte.
/// @param[out] out Destination UTF-8 string.
/// @return `true` when decoded cleanly, `false` on malformed escape or lone surrogate.
/// @throws std::bad_alloc when growing `out` fails.
/// @satisfies JSON-005-09
[[nodiscard]] bool decodeUnicodeEscape(std::string_view raw, std::size_t& idx, std::string& out)
{
    if ((idx + 4U) >= raw.size())
        return false;
    const std::optional<std::uint16_t> first = parseHexUnit4(raw.substr(idx + 1U, 4U));
    if (!first.has_value())
        return false;
    idx += 4U;
    std::uint32_t cp = *first;
    if ((cp >= 0xDC00U) && (cp <= 0xDFFFU))
        return false;
    if ((cp >= 0xD800U) && (cp <= 0xDBFFU)) {
        const std::optional<std::uint16_t> second = parseLowSurrogate(raw, idx);
        if (!second.has_value())
            return false;
        const std::uint32_t hi = static_cast<std::uint32_t>(*first) - 0xD800U;
        const std::uint32_t lo = static_cast<std::uint32_t>(*second) - 0xDC00U;
        cp                     = 0x10000U + ((hi << 10U) | lo);
        idx += 6U;
    }
    appendUtf8Scalar(cp, out);
    return true;
}

/// @brief Decodes a JSON string key body (including `\uXXXX` and surrogate pairs) into UTF-8.
/// @param[in] raw Raw key content bytes inside quotes.
/// @param[out] out Decoded UTF-8 key string.
/// @return `true` when decoded cleanly, `false` on malformed escape or lone surrogate.
/// @throws std::bad_alloc when growing `out` fails.
/// @satisfies JSON-005-09
[[nodiscard]] bool decodeKeyEscapes(std::string_view raw, std::string& out)
{
    out.clear();
    out.reserve(raw.size());
    static constexpr std::string_view kSimple { "\"\\/bfnrt" };
    static constexpr std::string_view kVals { "\"\\/\b\f\n\r\t" };
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] != '\\') {
            out.push_back(raw[i]);
            continue;
        }
        if (i + 1 >= raw.size())
            return false;
        const char esc = raw[++i];
        if (esc == 'u') {
            if (!decodeUnicodeEscape(raw, i, out))
                return false;
            continue;
        }
        const std::size_t idx = kSimple.find(esc);
        if (idx == std::string_view::npos)
            return false;
        out.push_back(kVals[idx]);
    }
    return true;
}

/// @brief Compiles a JSON Schema Draft-07 document into an immutable `CompiledSchema`.
/// @satisfies JSON-005-03
class SchemaCompiler {
public:
    /// @brief Constructs a compiler rooted at `rootDoc` for resolving local `$ref` targets.
    /// @param[in] rootDoc Top-level schema document.
    /// @param[in] maxDepth Maximum compilation and `$ref` recursion depth.
    /// @throws None (noexcept).
    SchemaCompiler(const Value& rootDoc, std::size_t maxDepth) noexcept
        : m_rootDoc(rootDoc)
        , m_maxDepth(maxDepth)
    {
    }

    /// @brief Compiles `schema` into a node graph and returns the root `NodeId`.
    /// @param[in] schema Parsed schema object.
    /// @param[out] out Compiled schema storage.
    /// @return Root node ID on success, or `ConstraintError` on invalid/unsupported schema.
    /// @throws std::bad_alloc when appending nodes fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compile(const Value& schema, std::vector<SchemaNode>& out)
    {
        return compileNode(schema, 0, out);
    }

private:
    /// @brief Resolves a local `#/$defs/<name>` or `#/definitions/<name>` reference.
    /// @param[in] ref Reference string.
    /// @return Pointer to referenced schema object, or `nullptr` when missing/unsupported.
    /// @throws None (noexcept).
    [[nodiscard]] const Value* resolveLocalRef(std::string_view ref) const noexcept
    {
        constexpr std::string_view defsPrefix   = "#/$defs/";
        constexpr std::string_view legacyPrefix = "#/definitions/";
        const Value* container                  = nullptr;
        std::string_view name;
        if (ref.starts_with(defsPrefix)) {
            container = m_rootDoc.find("$defs");
            name      = ref.substr(defsPrefix.size());
        } else if (ref.starts_with(legacyPrefix)) {
            container = m_rootDoc.find("definitions");
            name      = ref.substr(legacyPrefix.size());
        } else {
            return nullptr;
        }
        if (!(container != nullptr) || !container->isObject() || name.empty())
            return nullptr;
        return container->find(name);
    }

    /// @brief Adds a `SchemaNode` to `out` and returns its `NodeId`.
    /// @param[in] node Node value to store.
    /// @param[out] out Destination node table.
    /// @return Assigned `NodeId`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] static NodeId pushNode(SchemaNode node, std::vector<SchemaNode>& out)
    {
        const auto id = static_cast<NodeId>(out.size());
        out.push_back(std::move(node));
        return id;
    }

    /// @brief Compiles a string schema node with optional `minLength` and `maxLength`.
    /// @param[in] schema Schema object defining string constraints.
    /// @param[out] out Compiled node storage.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileStringType(
        const Value& schema, std::vector<SchemaNode>& out) const
    {
        SchemaNode node;
        node.kind         = NodeKind::String;
        const Value* minN = schema.find("minLength");
        if (minN != nullptr) {
            const std::optional<std::size_t> minLen = minN->tryAsSizeT();
            if (!minLen.has_value())
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "minLength must be a non-negative integer" });
            node.minLen = *minLen;
        }
        const Value* maxN = schema.find("maxLength");
        if (maxN != nullptr) {
            const std::optional<std::size_t> maxLen = maxN->tryAsSizeT();
            if (!maxLen.has_value())
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "maxLength must be a non-negative integer" });
            node.maxLen = *maxLen;
        }
        if (node.maxLen.has_value() && (node.minLen > *node.maxLen))
            return std::unexpected(
                ConstraintError { ConstraintErrorCode::InvalidSchema, "minLength exceeds maxLength" });
        return pushNode(std::move(node), out);
    }

    /// @brief Compiles an integer or number schema node with optional `minimum` and `maximum`.
    /// @param[in] integerOnly True for `"integer"` schemas.
    /// @param[in] schema Schema object defining numeric bounds.
    /// @param[out] out Compiled node storage.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileNumberType(
        bool integerOnly, const Value& schema, std::vector<SchemaNode>& out) const
    {
        SchemaNode node;
        node.kind         = NodeKind::Number;
        node.integerOnly  = integerOnly;
        const Value* minN = schema.find("minimum");
        if (minN != nullptr) {
            if (!minN->isNumber() || !std::isfinite(minN->asNumber()))
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "minimum must be a finite number" });
            node.minimum = minN->asNumber();
        }
        const Value* maxN = schema.find("maximum");
        if (maxN != nullptr) {
            if (!maxN->isNumber() || !std::isfinite(maxN->asNumber()))
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "maximum must be a finite number" });
            node.maximum = maxN->asNumber();
        }
        if (node.minimum.has_value() && node.maximum.has_value() && (*node.minimum > *node.maximum))
            return std::unexpected(ConstraintError { ConstraintErrorCode::InvalidSchema, "minimum exceeds maximum" });
        return pushNode(std::move(node), out);
    }

    /// @brief Compiles an array schema node with optional `minItems`, `maxItems`, and `items`.
    /// @param[in] schema Schema object defining array constraints.
    /// @param[in] depth Current compilation depth.
    /// @param[out] out Compiled node storage.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileArrayType(
        const Value& schema, std::size_t depth, std::vector<SchemaNode>& out)
    {
        SchemaNode node;
        node.kind         = NodeKind::Array;
        const Value* minN = schema.find("minItems");
        if (minN != nullptr) {
            const std::optional<std::size_t> minLen = minN->tryAsSizeT();
            if (!minLen.has_value())
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "minItems must be a non-negative integer" });
            node.minLen = *minLen;
        }
        const Value* maxN = schema.find("maxItems");
        if (maxN != nullptr) {
            const std::optional<std::size_t> maxLen = maxN->tryAsSizeT();
            if (!maxLen.has_value())
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "maxItems must be a non-negative integer" });
            node.maxLen = *maxLen;
        }
        if (node.maxLen.has_value() && (node.minLen > *node.maxLen))
            return std::unexpected(ConstraintError { ConstraintErrorCode::InvalidSchema, "minItems exceeds maxItems" });
        const Value* itemsN = schema.find("items");
        if (itemsN != nullptr) {
            const std::expected<NodeId, ConstraintError> item = compileNode(*itemsN, depth + 1, out);
            if (!item)
                return std::unexpected(item.error());
            node.itemNode = *item;
        } else {
            node.itemNode = pushNode(SchemaNode { .kind = NodeKind::Any }, out);
        }
        return pushNode(std::move(node), out);
    }

    /// @brief Compiles the `additionalProperties` policy of an object schema into `node`.
    /// @param[in] schema Object schema node.
    /// @param[in] depth Current compilation depth.
    /// @param[in,out] node Target compiled object node.
    /// @param[out] out Compiled node storage.
    /// @return Empty expected on success, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<void, ConstraintError> compileAdditionalProps(
        const Value& schema, std::size_t depth, SchemaNode& node, std::vector<SchemaNode>& out)
    {
        const Value* addlN = schema.find("additionalProperties");
        if (!(addlN != nullptr)) {
            node.allowAdditional = true;
            node.additionalNode  = pushNode(SchemaNode { .kind = NodeKind::Any }, out);
            return {};
        }
        if (addlN->isBool()) {
            node.allowAdditional = addlN->asBool();
            if (node.allowAdditional)
                node.additionalNode = pushNode(SchemaNode { .kind = NodeKind::Any }, out);
            return {};
        }
        if (!addlN->isObject()) {
            return std::unexpected(ConstraintError {
                ConstraintErrorCode::InvalidSchema, "additionalProperties must be boolean or object" });
        }
        node.allowAdditional                                      = true;
        const std::expected<NodeId, ConstraintError> compiledAddl = compileNode(*addlN, depth + 1, out);
        if (!compiledAddl)
            return std::unexpected(compiledAddl.error());
        node.additionalNode = *compiledAddl;
        return {};
    }

    /// @brief Compiles the `properties` map of an object schema into `node`.
    /// @param[in] schema Object schema node.
    /// @param[in] depth Current compilation depth.
    /// @param[in,out] node Target compiled object node.
    /// @param[out] out Compiled node storage.
    /// @return Empty expected on success, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<void, ConstraintError> compileObjectProps(
        const Value& schema, std::size_t depth, SchemaNode& node, std::vector<SchemaNode>& out)
    {
        const Value* propsN = schema.find("properties");
        if (!(propsN != nullptr))
            return {};
        if (!propsN->isObject())
            return std::unexpected(
                ConstraintError { ConstraintErrorCode::InvalidSchema, "properties must be an object" });
        const Value::Object& obj = propsN->asObject();
        if (!node.allowAdditional && (obj.size() > maxClosedObjectProps))
            return std::unexpected(ConstraintError {
                ConstraintErrorCode::UnsupportedSchema, "Closed object exceeds 64 properties limit" });
        for (const auto& [k, v] : obj) {
            const std::expected<NodeId, ConstraintError> propNode = compileNode(v, depth + 1, out);
            if (!propNode)
                return std::unexpected(propNode.error());
            std::expected<std::string, SerializeErrorCode> keySer = json::serialize(Value(k));
            if (!keySer)
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "Failed to serialize property key" });
            const std::size_t idx = node.properties.size();
            if (idx < maxClosedObjectProps)
                node.allPropsMask |= (std::uint64_t { 1 } << idx);
            node.properties.push_back(
                CompiledProperty { .key = k, .keyJson = std::move(*keySer), .schemaNode = *propNode });
        }
        return {};
    }

    /// @brief Compiles the `required` property list into `node.requiredMask`.
    /// @param[in] schema Object schema node.
    /// @param[in,out] node Target compiled object node.
    /// @return Empty expected on success, or `ConstraintError`.
    /// @throws std::bad_alloc when constructing error messages fails.
    [[nodiscard]] static std::expected<void, ConstraintError> compileObjectRequired(
        const Value& schema, SchemaNode& node)
    {
        const Value* reqN = schema.find("required");
        if (!(reqN != nullptr))
            return {};
        if (!reqN->isArray())
            return std::unexpected(ConstraintError { ConstraintErrorCode::InvalidSchema, "required must be an array" });
        for (const Value& entry : reqN->asArray()) {
            if (!entry.isString())
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "required entries must be strings" });
            const std::string& reqKey = entry.asString();
            std::size_t foundIdx      = 0;
            while ((foundIdx < node.properties.size()) && node.properties[foundIdx].key != reqKey)
                ++foundIdx;
            if (foundIdx == node.properties.size()) {
                if (!node.allowAdditional)
                    return std::unexpected(ConstraintError { ConstraintErrorCode::InvalidSchema,
                        "required property '" + reqKey + "' missing with additionalProperties: false" });
                continue;
            }
            if (foundIdx < maxClosedObjectProps)
                node.requiredMask |= (std::uint64_t { 1 } << foundIdx);
        }
        return {};
    }

    /// @brief Compiles an object schema node with additional, property, and required metadata.
    /// @param[in] schema Object schema value.
    /// @param[in] depth Current compilation depth.
    /// @param[out] out Compiled node storage.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileObjectType(
        const Value& schema, std::size_t depth, std::vector<SchemaNode>& out)
    {
        SchemaNode node;
        node.kind                                     = NodeKind::Object;
        const std::expected<void, ConstraintError> ok = compileAdditionalProps(schema, depth, node, out);
        if (!ok)
            return std::unexpected(ok.error());
        const std::expected<void, ConstraintError> propsOk = compileObjectProps(schema, depth, node, out);
        if (!propsOk)
            return std::unexpected(propsOk.error());
        const std::expected<void, ConstraintError> reqOk = compileObjectRequired(schema, node);
        if (!reqOk)
            return std::unexpected(reqOk.error());
        return pushNode(std::move(node), out);
    }

    /// @brief Compiles one JSON Schema type keyword into a `SchemaNode`.
    /// @param[in] typeName JSON Schema type name string.
    /// @param[in] schema Full schema object supplying bounds/children.
    /// @param[in] depth Current compilation depth.
    /// @param[out] out Node storage.
    /// @return Compiled `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileSingleType(
        std::string_view typeName, const Value& schema, std::size_t depth, std::vector<SchemaNode>& out)
    {
        if (typeName == "null") {
            SchemaNode node;
            node.kind = NodeKind::Literals;
            node.literals.emplace_back("null");
            return pushNode(std::move(node), out);
        }
        if (typeName == "boolean") {
            SchemaNode node;
            node.kind = NodeKind::Literals;
            node.literals.emplace_back("true");
            node.literals.emplace_back("false");
            return pushNode(std::move(node), out);
        }
        if (typeName == "string")
            return compileStringType(schema, out);
        if ((typeName == "integer") || (typeName == "number"))
            return compileNumberType(typeName == "integer", schema, out);
        if (typeName == "array")
            return compileArrayType(schema, depth, out);
        if (typeName == "object")
            return compileObjectType(schema, depth, out);
        return std::unexpected(ConstraintError {
            ConstraintErrorCode::InvalidSchema, "Unknown schema type '" + std::string(typeName) + "'" });
    }

    /// @brief Resolves and compiles a local `$ref` schema reference with cycle placeholder caching.
    /// @param[in] refN `$ref` JSON value node.
    /// @param[in] depth Current compilation depth.
    /// @param[out] out Compiled node storage.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileRefNode(
        const Value& refN, std::size_t depth, std::vector<SchemaNode>& out)
    {
        if (!refN.isString())
            return std::unexpected(ConstraintError { ConstraintErrorCode::InvalidSchema, "$ref must be a string" });
        const std::string& refStr = refN.asString();
        for (const std::string& active : m_activeRefs) {
            if (active == refStr)
                return std::unexpected(ConstraintError {
                    ConstraintErrorCode::InvalidSchema, "Cyclic unproductive $ref '" + refStr + "'" });
        }
        const std::unordered_map<std::string, NodeId>::const_iterator it = m_refCache.find(refStr);
        if (it != m_refCache.end())
            return it->second;
        const Value* target = resolveLocalRef(refStr);
        if (!(target != nullptr))
            return std::unexpected(
                ConstraintError { ConstraintErrorCode::InvalidSchema, "Unresolved local $ref '" + refStr + "'" });
        const NodeId placeholder = pushNode(SchemaNode { .kind = NodeKind::Any }, out);
        m_refCache.emplace(refStr, placeholder);
        m_activeRefs.push_back(refStr);
        const std::expected<NodeId, ConstraintError> compiled = compileNode(*target, depth + 1, out);
        m_activeRefs.pop_back();
        if (!compiled)
            return std::unexpected(compiled.error());
        out[placeholder] = out[*compiled];
        return placeholder;
    }

    /// @brief Compiles a `const` or `enum` schema node into a literal set.
    /// @param[in] schema Schema object holding `const` or `enum`.
    /// @param[out] out Compiled node storage.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileLiteralNode(
        const Value& schema, std::vector<SchemaNode>& out) const
    {
        SchemaNode node;
        node.kind           = NodeKind::Literals;
        const Value* constN = schema.find("const");
        if (constN != nullptr) {
            std::expected<std::string, SerializeErrorCode> ser = json::serialize(*constN);
            if (!ser)
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "Failed to serialize const value" });
            node.literals.push_back(std::move(*ser));
            return pushNode(std::move(node), out);
        }
        const Value* enumN = schema.find("enum");
        if (!enumN->isArray() || enumN->asArray().empty())
            return std::unexpected(
                ConstraintError { ConstraintErrorCode::InvalidSchema, "enum must be a non-empty array" });
        for (const Value& entry : enumN->asArray()) {
            std::expected<std::string, SerializeErrorCode> ser = json::serialize(entry);
            if (!ser)
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "Failed to serialize enum value" });
            node.literals.push_back(std::move(*ser));
        }
        return pushNode(std::move(node), out);
    }

    /// @brief Compiles an `anyOf` or `oneOf` union node.
    /// @param[in] unionN Non-null union array schema node.
    /// @param[in] depth Current compilation depth.
    /// @param[out] out Compiled node storage.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileUnionNode(
        const Value& unionN, std::size_t depth, std::vector<SchemaNode>& out)
    {
        if (!unionN.isArray() || unionN.asArray().empty())
            return std::unexpected(
                ConstraintError { ConstraintErrorCode::InvalidSchema, "anyOf/oneOf must be a non-empty array" });
        SchemaNode node;
        node.kind = NodeKind::AnyOf;
        for (const Value& branch : unionN.asArray()) {
            const std::expected<NodeId, ConstraintError> compiledBranch = compileNode(branch, depth + 1, out);
            if (!compiledBranch)
                return std::unexpected(compiledBranch.error());
            node.branches.push_back(*compiledBranch);
        }
        return pushNode(std::move(node), out);
    }

    /// @brief Compiles a `type` keyword (string or array of strings).
    /// @param[in] typeN `type` schema value.
    /// @param[in] schema Enclosing schema object.
    /// @param[in] depth Current compilation depth.
    /// @param[out] out Compiled node storage.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileTypeKeyword(
        const Value& typeN, const Value& schema, std::size_t depth, std::vector<SchemaNode>& out)
    {
        if (typeN.isString())
            return compileSingleType(typeN.asString(), schema, depth, out);
        if (!typeN.isArray() || typeN.asArray().empty())
            return std::unexpected(ConstraintError {
                ConstraintErrorCode::InvalidSchema, "type must be a string or non-empty string array" });
        SchemaNode unionNode;
        unionNode.kind = NodeKind::AnyOf;
        for (const Value& tEntry : typeN.asArray()) {
            if (!tEntry.isString())
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "type array entries must be strings" });
            const std::expected<NodeId, ConstraintError> compiledType
                = compileSingleType(tEntry.asString(), schema, depth, out);
            if (!compiledType)
                return std::unexpected(compiledType.error());
            unionNode.branches.push_back(*compiledType);
        }
        return pushNode(std::move(unionNode), out);
    }

    /// @brief Compiles an object or array schema inferred from presence of structural keywords.
    /// @param[in] schema Parsed schema object.
    /// @param[in] depth Current nesting depth.
    /// @param[out] out Compiled node table.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileInferredType(
        const Value& schema, std::size_t depth, std::vector<SchemaNode>& out)
    {
        if ((schema.find("properties") != nullptr) || (schema.find("required") != nullptr)
            || (schema.find("additionalProperties") != nullptr))
            return compileSingleType("object", schema, depth, out);
        if ((schema.find("items") != nullptr) || (schema.find("minItems") != nullptr)
            || (schema.find("maxItems") != nullptr))
            return compileSingleType("array", schema, depth, out);
        return pushNode(SchemaNode { .kind = NodeKind::Any }, out);
    }

    /// @brief Returns `true` when `$ref` appears alongside unsupported sibling keywords.
    /// @param[in] schema Parsed schema object.
    /// @return `true` if any conflicting sibling keyword is present.
    /// @throws None (noexcept).
    [[nodiscard]] static bool hasDisallowedRefSiblings(const Value& schema) noexcept
    {
        return (schema.find("const") != nullptr) || (schema.find("enum") != nullptr) || (schema.find("type") != nullptr)
            || (schema.find("anyOf") != nullptr) || (schema.find("oneOf") != nullptr);
    }

    /// @brief Returns `true` when a schema object declares `anyOf` or `oneOf`.
    /// @param[in] schema Parsed schema object.
    /// @return `true` when either combinator key is present.
    /// @throws None (noexcept).
    [[nodiscard]] static bool hasAnyOrOneOf(const Value& schema) noexcept
    {
        return (schema.find("anyOf") != nullptr) || (schema.find("oneOf") != nullptr);
    }

    /// @brief Compiles an arbitrary schema object recursively with cycle/depth checks.
    /// @param[in] schema Parsed schema value.
    /// @param[in] depth Current nesting depth.
    /// @param[out] out Compiled node table.
    /// @return Assigned `NodeId`, or `ConstraintError`.
    /// @throws std::bad_alloc when vector growth fails.
    [[nodiscard]] std::expected<NodeId, ConstraintError> compileNode(
        const Value& schema, std::size_t depth, std::vector<SchemaNode>& out)
    {
        if (depth > m_maxDepth)
            return std::unexpected(ConstraintError {
                ConstraintErrorCode::MaxDepthExceeded, "Schema nesting or $ref depth exceeded limit" });
        if (!schema.isObject())
            return std::unexpected(
                ConstraintError { ConstraintErrorCode::InvalidSchema, "Schema must be a JSON object" });
        const Value* refN = schema.find("$ref");
        if (refN != nullptr) {
            if (hasDisallowedRefSiblings(schema))
                return std::unexpected(ConstraintError {
                    ConstraintErrorCode::UnsupportedSchema, "$ref combined with sibling keywords is unsupported" });
            return compileRefNode(*refN, depth, out);
        }
        if ((schema.find("const") != nullptr) || (schema.find("enum") != nullptr)) {
            if (hasAnyOrOneOf(schema))
                return std::unexpected(ConstraintError {
                    ConstraintErrorCode::UnsupportedSchema, "const/enum combined with anyOf/oneOf is unsupported" });
            return compileLiteralNode(schema, out);
        }
        if (schema.find("oneOf") != nullptr)
            return std::unexpected(ConstraintError {
                ConstraintErrorCode::UnsupportedSchema, "oneOf exact-exclusivity constraint is unsupported" });
        const Value* unionN = schema.find("anyOf");
        if (unionN != nullptr) {
            if (schema.find("type") != nullptr)
                return std::unexpected(ConstraintError {
                    ConstraintErrorCode::UnsupportedSchema, "anyOf combined with sibling type is unsupported" });
            return compileUnionNode(*unionN, depth, out);
        }
        const Value* typeN = schema.find("type");
        return (typeN != nullptr) ? compileTypeKeyword(*typeN, schema, depth, out)
                                  : compileInferredType(schema, depth, out);
    }

    const Value& m_rootDoc; ///< Root document for local `$ref` lookup.
    std::size_t m_maxDepth { 32 }; ///< Maximum compilation depth.
    std::unordered_map<std::string, NodeId> m_refCache; ///< Resolved local `$ref` cache.
    std::vector<std::string> m_activeRefs; ///< Active `$ref` expansion stack for cycle detection.
};

} // namespace detail

/// @satisfies JSON-005-03
std::expected<JsonConstraint, ConstraintError> makeSchemaConstraint(const Value& schema, std::size_t maxDepth)
{
    auto compiled = std::make_shared<JsonConstraint::CompiledSchema>();
    detail::SchemaCompiler compiler(schema, maxDepth);
    const std::expected<detail::NodeId, ConstraintError> rootId = compiler.compile(schema, compiled->nodes);
    if (!rootId)
        return std::unexpected(rootId.error());
    compiled->rootNode = *rootId;
    return JsonConstraint(std::move(compiled), maxDepth);
}

} // namespace json
