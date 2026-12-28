#pragma once

#include "Names.hpp"

#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

/// Warspite bytecode verification and execution.
namespace wsbc {
/// Store parameter types and return type for one declared module function.
/// @satisfies VICTORIOS-WSBC-003
struct Signature final {
    /// Ordered parameter type strings.
    /// @satisfies VICTORIOS-WSBC-003
    std::vector<std::string> params;
    /// Declared return type string.
    /// @satisfies VICTORIOS-WSBC-003
    std::string result;
};

/// Describe one user-declared record or monomorphic union type.
/// @satisfies VICTORIOS-WSBC-003
struct TypeDecl final {
    /// True for a record declaration and false for a union declaration.
    /// @satisfies VICTORIOS-WSBC-003
    bool isRecord = false;
    /// Ordered record fields as name and type pairs.
    /// @satisfies VICTORIOS-WSBC-003
    std::vector<std::pair<std::string, std::string>> fields;
    /// Ordered union variants as name and optional payload type pairs.
    /// @satisfies VICTORIOS-WSBC-003
    std::vector<std::pair<std::string, std::string>> variants;
    /// True when every nested scalar leaf excludes f64.
    /// @satisfies VICTORIOS-WSBC-003
    bool equatable = true;
    /// True when any nested value requires outgoing boundary cloning.
    /// @satisfies VICTORIOS-WSBC-003
    bool boundaryClone = false;
};

/// Describe one user-declared capability interface of synchronous host
/// operations.
/// @satisfies VICTORIOS-WSBC-004
struct CapabilityDecl final {
    /// Ordered operation names and data-type signatures.
    /// @satisfies VICTORIOS-WSBC-004
    std::vector<std::pair<std::string, Signature>> ops;
};

/// Maintain module-level types, functions, and active block-local bindings.
/// @satisfies VICTORIOS-WSBC-004
struct ModuleEnv final {
    /// Declared user records and unions indexed by type name.
    /// @satisfies VICTORIOS-WSBC-004
    StringMap<TypeDecl> types;
    /// Ordered list of user type names for deterministic runtime emission.
    /// @satisfies VICTORIOS-WSBC-004
    std::vector<std::string> typeOrder;
    /// Declared capability interfaces indexed by UpperCamelCase name.
    /// @satisfies VICTORIOS-WSBC-004
    StringMap<CapabilityDecl> capabilities;
    /// Ordered list of capability names for deterministic runtime emission.
    /// @satisfies VICTORIOS-WSBC-004
    std::vector<std::string> capOrder;
};
/// @brief Return true when a token names one of the six scalar types.
/// @satisfies VICTORIOS-WSBC-004
/// @param tok Tok.
/// @return True when a token names one of the six scalar types.
inline bool isScalarType(const std::string& tok)
{
    return (tok == "int") || (tok == "i64") || (tok == "f64") || (tok == "bool") || (tok == "text") || (tok == "bytes");
}

/// @brief Return true when a token names a valid associative map key type.
/// @satisfies VICTORIOS-WSBC-004
/// @param tok Tok.
/// @return True when a token names a valid associative map key type.
inline bool isMapKeyType(const std::string& tok)
{
    return (tok == "int") || (tok == "i64") || (tok == "bool") || (tok == "text") || (tok == "bytes");
}

/// @brief Enforce the 128-level maximum nesting depth for composite type expressions.
/// @satisfies VICTORIOS-WSBC-005
/// @param lex Type name cursor.
/// @param nextDepth Next depth.
inline void checkTypeDepth(const TypeCursor& lex, std::size_t nextDepth)
{
    if (nextDepth > 128) {
        lex.fail("compiler nesting limit");
    }
}

/// @brief Compute the maximum syntactic nesting depth of a canonical type string.
/// @satisfies VICTORIOS-WSBC-005
/// @param typeStr Type str.
/// @return Compute the maximum syntactic nesting depth of a canonical type string.
inline std::size_t measureTypeDepth(const std::string& typeStr)
{
    std::size_t depth = 0;
    std::size_t peak  = 0;
    for (char ch : typeStr) {
        if ((ch == '[') || (ch == '<')) {
            ++depth;
            if (depth > peak) {
                peak = depth;
            }
        } else if ((ch == ']') || (ch == '>')) {
            if (depth > 0) {
                --depth;
            }
        } else {
            // Leaf type names and commas do not alter constructor nesting.
        }
    }
    return peak + 1;
}

/// @brief Reject constructed or inferred composite type strings deeper than 128
/// levels.
/// @satisfies VICTORIOS-WSBC-005
/// @param lex Type name cursor.
/// @param typeStr Type str.
inline void checkConstructedTypeDepth(const TypeCursor& lex, const std::string& typeStr)
{
    if (measureTypeDepth(typeStr) > 128) {
        lex.fail("compiler nesting limit");
    }
}

/// @brief Split the top-level arguments of a canonical Result or Map type string.
/// @satisfies VICTORIOS-WSBC-005
/// @param typeStr Type str.
/// @param prefix Prefix.
/// @param firstOut First out.
/// @param secondOut Second out.
/// @return Split the top-level arguments of a canonical result or map type string.
inline bool splitBinaryType(
    const std::string& typeStr, const std::string& prefix, std::string& firstOut, std::string& secondOut)
{
    if (!typeStr.starts_with(prefix) || !typeStr.ends_with(">")) {
        return false;
    }
    const std::string inner = typeStr.substr(prefix.size(), typeStr.size() - prefix.size() - 1);
    int depth               = 0;
    for (std::size_t i = 0; i < inner.size(); ++i) {
        const char ch = inner[i];
        if ((ch == '<') || (ch == '[')) {
            ++depth;
        } else if ((ch == '>') || (ch == ']')) {
            --depth;
        } else if ((ch == ',') && (depth == 0)) {
            const std::size_t start = inner.find_first_not_of(' ', i + 1);
            firstOut.assign(inner, 0, i);
            if (start == std::string::npos) {
                secondOut.clear();
            } else {
                secondOut.assign(inner, start, std::string::npos);
            }
            return !firstOut.empty() && !secondOut.empty();
        } else {
            // Keep scanning until a top-level comma separates both arguments.
        }
    }
    return false;
}

/// State entry for iterative parsing of nested composite type expressions.
/// @satisfies VICTORIOS-WSBC-005
struct TypeFrame final {
    /// Constructor kind: 0 list, 1 option, 2/3 result, 4/5 map.
    /// @satisfies VICTORIOS-WSBC-005
    int kind = 0;
    /// Completed first argument when kind equals 3 or 5.
    /// @satisfies VICTORIOS-WSBC-005
    std::string first;
};

/// @brief Parse one type leaf (scalar or declared user type name) at the current
/// token.
/// @satisfies VICTORIOS-WSBC-005
/// @param lex Type name cursor.
/// @param env Module declaration table.
/// @return Parse one type leaf (scalar or declared user type name) at the current.
inline std::string parseTypeLeaf(TypeCursor& lex, const ModuleEnv& env)
{
    const std::string tok = lex.token;
    if (isScalarType(tok)) {
        lex.advance();
        return tok;
    }
    if (isTypeName(tok) && env.types.contains(tok)) {
        lex.advance();
        return tok;
    }
    lex.fail("expected int, bool or text");
}

/// @brief Advance past one opening composite type constructor or leaf type.
/// @satisfies VICTORIOS-WSBC-005
/// @param lex Type name cursor.
/// @param env Module declaration table.
/// @param stack Stack.
/// @param current Current.
/// @return Advance past one opening composite type constructor or leaf type.
inline bool openTypeStep(TypeCursor& lex, const ModuleEnv& env, std::vector<TypeFrame>& stack, std::string& current)
{
    checkTypeDepth(lex, stack.size() + 1);
    if (lex.take("[")) {
        stack.push_back(TypeFrame { 0, {} });
        return true;
    }
    if (lex.token == "Option") {
        lex.advance();
        lex.need("<");
        stack.push_back(TypeFrame { 1, {} });
        return true;
    }
    if (lex.token == "Result") {
        lex.advance();
        lex.need("<");
        stack.push_back(TypeFrame { 2, {} });
        return true;
    }
    if (lex.token == "Map") {
        lex.advance();
        lex.need("<");
        stack.push_back(TypeFrame { 4, {} });
        return true;
    }
    current = parseTypeLeaf(lex, env);
    return false;
}

/// @brief Parse one type expression iteratively while enforcing the 128-level depth
/// limit.
/// @satisfies VICTORIOS-WSBC-005
/// @param lex Type name cursor.
/// @param env Module declaration table.
/// @return Parse one type expression iteratively while enforcing the 128-level depth.
inline std::string parseType(TypeCursor& lex, const ModuleEnv& env)
{
    std::vector<TypeFrame> stack;
    std::string current;
    bool expectingType = true;
    for (;;) {
        if (expectingType) {
            expectingType = openTypeStep(lex, env, stack, current);
            continue;
        }
        if (stack.empty()) {
            return current;
        }
        TypeFrame frame = std::move(stack.back());
        stack.pop_back();
        if (frame.kind == 0) {
            lex.need("]");
            current = "[" + current + "]";
        } else if (frame.kind == 1) {
            lex.need(">");
            current = "Option<" + current + ">";
        } else if ((frame.kind == 2) || (frame.kind == 4)) {
            if ((frame.kind == 4) && !isMapKeyType(current)) {
                lex.fail("invalid map key type " + current);
            }
            lex.need(",");
            frame.kind  = (frame.kind == 2) ? 3 : 5;
            frame.first = std::move(current);
            stack.push_back(std::move(frame));
            expectingType = true;
        } else {
            lex.need(">");
            const std::string head = (frame.kind == 3) ? "Result<" : "Map<";
            current                = head + frame.first + ", " + current + ">";
        }
    }
}

/// @brief Enqueue direct child types of one composite type or verify leaf equatability.
/// @satisfies VICTORIOS-WSBC-006
/// @param env Module declaration table.
/// @param cur Cur.
/// @param pending Pending.
/// @return Enqueue direct child types of one composite type or verify leaf equatability.
inline bool stepEquatableType(const ModuleEnv& env, const std::string& cur, std::vector<std::string>& pending)
{
    if (cur.starts_with("[")) {
        pending.push_back(cur.substr(1, cur.size() - 2));
        return true;
    }
    if (cur.starts_with("Option<")) {
        pending.push_back(cur.substr(7, cur.size() - 8));
        return true;
    }
    std::string firstT;
    std::string secondT;
    if (splitBinaryType(cur, "Result<", firstT, secondT) || splitBinaryType(cur, "Map<", firstT, secondT)) {
        pending.push_back(std::move(firstT));
        pending.push_back(std::move(secondT));
        return true;
    }
    if (env.types.contains(cur)) {
        return env.types.at(cur).equatable;
    }
    return isMapKeyType(cur);
}

/// @brief Return true when a canonical type contains no f64 leaf at any depth.
/// @satisfies VICTORIOS-WSBC-006
/// @param env Module declaration table.
/// @param typeStr Type str.
/// @return True when a canonical type contains no f64 leaf at any depth.
inline bool isEquatable(const ModuleEnv& env, const std::string& typeStr)
{
    std::vector<std::string> pending { typeStr };
    while (!pending.empty()) {
        const std::string cur = std::move(pending.back());
        pending.pop_back();
        if (!stepEquatableType(env, cur, pending)) {
            return false;
        }
    }
    return true;
}

/// @brief Enqueue direct child types or return true when a type requires cloning.
/// @satisfies VICTORIOS-WSBC-006
/// @param env Module declaration table.
/// @param cur Cur.
/// @param pending Pending.
/// @return Enqueue direct child types or return true when a type requires cloning.
inline bool stepBoundaryCloneType(const ModuleEnv& env, const std::string& cur, std::vector<std::string>& pending)
{
    if ((cur == "bytes") || cur.starts_with("Map<")) {
        return true;
    }
    if (cur.starts_with("[")) {
        pending.push_back(cur.substr(1, cur.size() - 2));
        return false;
    }
    if (cur.starts_with("Option<")) {
        pending.push_back(cur.substr(7, cur.size() - 8));
        return false;
    }
    std::string okT;
    std::string errT;
    if (splitBinaryType(cur, "Result<", okT, errT)) {
        pending.push_back(std::move(okT));
        pending.push_back(std::move(errT));
        return false;
    }
    if (env.types.contains(cur)) {
        return env.types.at(cur).boundaryClone;
    }
    return false;
}

/// @brief Return true when a canonical type contains bytes or Map at any depth.
/// @satisfies VICTORIOS-WSBC-006
/// @param env Module declaration table.
/// @param typeStr Type str.
/// @return True when a canonical type contains bytes or map at any depth.
inline bool needsBoundaryClone(const ModuleEnv& env, const std::string& typeStr)
{
    std::vector<std::string> pending { typeStr };
    while (!pending.empty()) {
        const std::string cur = std::move(pending.back());
        pending.pop_back();
        if (stepBoundaryCloneType(env, cur, pending)) {
            return true;
        }
    }
    return false;
}

} // namespace wsbc
