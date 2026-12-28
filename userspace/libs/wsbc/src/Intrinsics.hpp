#pragma once

#include "Names.hpp"
#include "Types.hpp"

#include <cstddef>
#include <map>
#include <string>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {

/// Describe a built-in pure intrinsic call signature template.
/// @satisfies VICTORIOS-WSBC-007
struct IntrinsicSpec final {
    /// Expected argument types in order.
    /// @satisfies VICTORIOS-WSBC-007
    std::vector<std::string> params;
    /// Result type of the intrinsic call.
    /// @satisfies VICTORIOS-WSBC-007
    std::string result;
};

/// @brief Resolve one qualified built-in Text intrinsic call signature.
/// @satisfies VICTORIOS-WSBC-007
/// @param qualified Qualified.
/// @param out Destination.
/// @return Resolve one qualified built-in text intrinsic call signature.
inline bool resolveTextIntrinsic(const std::string& qualified, IntrinsicSpec& out)
{
    static const StringMap<IntrinsicSpec> table = {
        { "Text::len", { { "text" }, "int" } },
        { "Text::is_empty", { { "text" }, "bool" } },
        { "Text::concat", { { "text", "text" }, "text" } },
        { "Text::contains", { { "text", "text" }, "bool" } },
        { "Text::starts_with", { { "text", "text" }, "bool" } },
        { "Text::ends_with", { { "text", "text" }, "bool" } },
        { "Text::code_unit_at", { { "text", "int" }, "Option<int>" } },
        { "Text::slice", { { "text", "int", "int" }, "Option<text>" } },
    };
    const StringMap<IntrinsicSpec>::const_iterator found = table.find(qualified);
    if (found == table.end()) {
        return false;
    }
    out = found->second;
    return true;
}

/// @brief Resolve one qualified built-in Bytes intrinsic call signature.
/// @satisfies VICTORIOS-WSBC-007
/// @param qualified Qualified.
/// @param out Destination.
/// @return Resolve one qualified built-in bytes intrinsic call signature.
inline bool resolveBytesIntrinsic(const std::string& qualified, IntrinsicSpec& out)
{
    static const StringMap<IntrinsicSpec> table = {
        { "Bytes::empty", { {}, "bytes" } },
        { "Bytes::len", { { "bytes" }, "int" } },
        { "Bytes::is_empty", { { "bytes" }, "bool" } },
        { "Bytes::get", { { "bytes", "int" }, "Option<int>" } },
        { "Bytes::push", { { "bytes", "int" }, "Option<bytes>" } },
        { "Bytes::from_list", { { "[int]" }, "Option<bytes>" } },
        { "Bytes::to_list", { { "bytes" }, "[int]" } },
        { "Bytes::concat", { { "bytes", "bytes" }, "bytes" } },
        { "Bytes::slice", { { "bytes", "int", "int" }, "Option<bytes>" } },
        { "Bytes::from_utf8", { { "text" }, "Option<bytes>" } },
        { "Bytes::to_utf8", { { "bytes" }, "Option<text>" } },
    };
    const StringMap<IntrinsicSpec>::const_iterator found = table.find(qualified);
    if (found == table.end()) {
        return false;
    }
    out = found->second;
    return true;
}

/// @brief Resolve one qualified built-in intrinsic name for numeric, text, or byte
/// types.
/// @satisfies VICTORIOS-WSBC-007
/// @param qualified Qualified.
/// @param out Destination.
/// @return Resolve one qualified built-in intrinsic name for numeric, text, or byte.
inline bool resolveIntrinsic(const std::string& qualified, IntrinsicSpec& out)
{
    if (qualified.starts_with("Text::")) {
        return resolveTextIntrinsic(qualified, out);
    }
    if (qualified.starts_with("Bytes::")) {
        return resolveBytesIntrinsic(qualified, out);
    }
    static const StringMap<IntrinsicSpec> table = {
        { "F64::abs", { { "f64" }, "f64" } },
        { "F64::near", { { "f64", "f64", "f64" }, "bool" } },
        { "I64::from_int", { { "int" }, "i64" } },
        { "F64::from_int", { { "int" }, "f64" } },
        { "Int::from_i64", { { "i64" }, "int" } },
        { "F64::from_i64", { { "i64" }, "f64" } },
        { "Int::trunc_f64", { { "f64" }, "int" } },
        { "Int::floor_f64", { { "f64" }, "int" } },
        { "Int::ceil_f64", { { "f64" }, "int" } },
        { "Int::round_f64", { { "f64" }, "int" } },
        { "I64::trunc_f64", { { "f64" }, "i64" } },
        { "I64::floor_f64", { { "f64" }, "i64" } },
        { "I64::ceil_f64", { { "f64" }, "i64" } },
        { "I64::round_f64", { { "f64" }, "i64" } },
    };
    const StringMap<IntrinsicSpec>::const_iterator found = table.find(qualified);
    if (found == table.end()) {
        return false;
    }
    out = found->second;
    return true;
}

/// @brief argument 1.
/// @satisfies VICTORIOS-WSBC-007
/// @param lex Type name cursor.
/// @param member Member.
/// @param firstType First type.
/// @param expected Expected.
/// @param resultType Result type.
inline void bindListIntrinsicFirstArg(const TypeCursor& lex, const std::string& member, const std::string& firstType,
    std::vector<std::string>& expected, std::string& resultType)
{
    if (!firstType.starts_with("[") || !firstType.ends_with("]")) {
        lex.fail("List::" + member + " expects a list first argument");
    }
    const std::string elem = firstType.substr(1, firstType.size() - 2);
    expected               = { firstType };
    if (member == "len") {
        resultType = "int";
    } else if (member == "is_empty") {
        resultType = "bool";
    } else if (member == "get") {
        expected.push_back("int");
        resultType = "Option<" + elem + ">";
    } else if (member == "push") {
        expected.push_back(elem);
        resultType = firstType;
    } else if (member == "concat") {
        expected.push_back(firstType);
        resultType = firstType;
    } else {
        expected.push_back("int");
        expected.push_back("int");
        resultType = "Option<" + firstType + ">";
    }
    checkConstructedTypeDepth(lex, resultType);
}
/// @brief argument 1.
/// @satisfies VICTORIOS-WSBC-007
/// @param lex Type name cursor.
/// @param member Member.
/// @param firstType First type.
/// @param expected Expected.
/// @param resultType Result type.
inline void bindMapIntrinsicFirstArg(const TypeCursor& lex, const std::string& member, const std::string& firstType,
    std::vector<std::string>& expected, std::string& resultType)
{
    std::string keyType;
    std::string valType;
    if (!splitBinaryType(firstType, "Map<", keyType, valType)) {
        lex.fail("Map::" + member + " expects a map first argument");
    }
    expected = { firstType };
    if (member == "len") {
        resultType = "int";
    } else if (member == "is_empty") {
        resultType = "bool";
    } else if (member == "contains_key") {
        expected.push_back(keyType);
        resultType = "bool";
    } else if (member == "get") {
        expected.push_back(keyType);
        resultType = "Option<" + valType + ">";
    } else if (member == "set") {
        expected.push_back(keyType);
        expected.push_back(valType);
        resultType = firstType;
    } else if (member == "remove") {
        expected.push_back(keyType);
        resultType = firstType;
    } else if (member == "keys") {
        resultType = "[" + keyType + "]";
    } else {
        resultType = "[" + valType + "]";
    }
    checkConstructedTypeDepth(lex, resultType);
}

} // namespace wsbc
