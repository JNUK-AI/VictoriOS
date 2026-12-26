// REQ-007, REQ-010, REQ-011, REQ-015 / JSON-005.
#include "json/Constraint.hpp"

#include "json/Serializer.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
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

/// @brief Parses a complete RFC 8259 number literal into a double.
/// @param[in] text Number literal bytes.
/// @return Parsed finite double value, or `std::nullopt` on error.
/// @throws None (noexcept).
/// @satisfies JSON-005-03
[[nodiscard]] std::optional<double> parseNumberValue(std::string_view text) noexcept
{
    double value         = 0.0;
    const auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if ((ec != std::errc {}) || (ptr != text.data() + text.size()) || !std::isfinite(value))
        return std::nullopt;
    return value;
}

/// @brief Decodes a JSON string key body (including escape sequences) for property lookup.
/// @param[in] raw Raw key content bytes inside quotes.
/// @param[out] out Decoded UTF-8 key string.
/// @return `true` when decoded cleanly, `false` on malformed escape.
/// @throws std::bad_alloc when growing `out` fails.
/// @satisfies JSON-005-03
[[nodiscard]] bool decodeKeyEscapes(std::string_view raw, std::string& out)
{
    out.clear();
    out.reserve(raw.size());
    static constexpr std::string_view kSimple { "\"\\/bfnrt" };
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] != '\\') {
            out.push_back(raw[i]);
            continue;
        }
        if (i + 1 >= raw.size())
            return false;
        const char esc = raw[++i];
        if (esc == 'u') {
            if (i + 4 >= raw.size())
                return false;
            out.append("\\u");
            out.append(raw.substr(i + 1, 4));
            i += 4;
            continue;
        }
        static constexpr std::string_view kVals { "\"\\/\b\f\n\r\t" };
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
            if (!minN->isInteger() || (minN->asNumber() < 0.0))
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "minLength must be a non-negative integer" });
            node.minLen = static_cast<std::size_t>(minN->asNumber());
        }
        const Value* maxN = schema.find("maxLength");
        if (maxN != nullptr) {
            if (!maxN->isInteger() || (maxN->asNumber() < 0.0))
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "maxLength must be a non-negative integer" });
            node.maxLen = static_cast<std::size_t>(maxN->asNumber());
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
            if (!minN->isInteger() || (minN->asNumber() < 0.0))
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "minItems must be a non-negative integer" });
            node.minLen = static_cast<std::size_t>(minN->asNumber());
        }
        const Value* maxN = schema.find("maxItems");
        if (maxN != nullptr) {
            if (!maxN->isInteger() || (maxN->asNumber() < 0.0))
                return std::unexpected(
                    ConstraintError { ConstraintErrorCode::InvalidSchema, "maxItems must be a non-negative integer" });
            node.maxLen = static_cast<std::size_t>(maxN->asNumber());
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
        const std::string& refStr                                        = refN.asString();
        const std::unordered_map<std::string, NodeId>::const_iterator it = m_refCache.find(refStr);
        if (it != m_refCache.end())
            return it->second;
        const Value* target = resolveLocalRef(refStr);
        if (!(target != nullptr))
            return std::unexpected(
                ConstraintError { ConstraintErrorCode::InvalidSchema, "Unresolved local $ref '" + refStr + "'" });
        const NodeId placeholder = pushNode(SchemaNode { .kind = NodeKind::Any }, out);
        m_refCache.emplace(refStr, placeholder);
        const std::expected<NodeId, ConstraintError> compiled = compileNode(*target, depth + 1, out);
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
        if (refN != nullptr)
            return compileRefNode(*refN, depth, out);
        if ((schema.find("const") != nullptr) || (schema.find("enum") != nullptr))
            return compileLiteralNode(schema, out);
        const Value* unionN = (schema.find("anyOf") != nullptr) ? schema.find("anyOf") : schema.find("oneOf");
        if (unionN != nullptr)
            return compileUnionNode(*unionN, depth, out);
        const Value* typeN = schema.find("type");
        if (typeN != nullptr)
            return compileTypeKeyword(*typeN, schema, depth, out);
        return compileInferredType(schema, depth, out);
    }

    const Value& m_rootDoc; ///< Root document for local `$ref` lookup.
    std::size_t m_maxDepth { 32 }; ///< Maximum compilation depth.
    std::unordered_map<std::string, NodeId> m_refCache; ///< Resolved local `$ref` cache.
};

} // namespace detail

/// @satisfies JSON-005-03
std::string_view describeConstraintError(ConstraintErrorCode code) noexcept
{
    switch (code) {
    case ConstraintErrorCode::InvalidSchema:
        return "Invalid JSON Schema definition for constrained decoding";
    case ConstraintErrorCode::UnsupportedSchema:
        return "JSON Schema exceeds bounded constrained decoding limits";
    case ConstraintErrorCode::MaxDepthExceeded:
        return "JSON Schema nesting or $ref depth exceeded limit";
    default:
        return "Unknown JSON Schema constraint error";
    }
}

/// @satisfies JSON-005-03
JsonConstraint makeJsonObjectConstraint(std::size_t maxDepth)
{
    auto compiled = std::make_shared<JsonConstraint::CompiledSchema>();
    detail::SchemaNode root;
    root.kind            = detail::NodeKind::Object;
    root.allowAdditional = true;
    root.additionalNode  = detail::invalidNode;
    compiled->rootNode   = 0;
    compiled->nodes.push_back(std::move(root));
    return JsonConstraint(std::move(compiled), maxDepth);
}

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
