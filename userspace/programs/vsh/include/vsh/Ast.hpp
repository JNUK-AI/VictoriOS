#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace vsh {

/// @brief Compact index referencing an `AstNode` stored in `AstProgram::nodes`.
/// @satisfies VICTORIOS-VSH-008
using NodeId = std::uint32_t;

/// @brief Sentinel representing an absent syntax tree child reference.
/// @satisfies VICTORIOS-VSH-008
inline constexpr NodeId kInvalidNode { UINT32_MAX };

/// @brief Redirection descriptor attached to one command pipeline stage.
/// @satisfies VICTORIOS-VSH-008
enum class RedirKind : std::uint8_t {
    In, ///< Redirect stdin from file `<`.
    OutTrunc, ///< Redirect stdout truncating file `>`.
    OutAppend, ///< Redirect stdout appending file `>>`.
    ErrTrunc, ///< Redirect stderr truncating file `2>`.
    ErrToOut ///< Merge stderr into stdout `2>&1`.
};

/// @brief Single redirection specification on a command node.
/// @satisfies VICTORIOS-VSH-008
struct Redirection final {
    /// @brief Redirection operator kind.
    RedirKind kind { RedirKind::OutTrunc };
    /// @brief Target file path expression (unused for `ErrToOut`).
    std::string target;
};

/// @brief Argument element passed to a simple command preserving expansion intent.
/// @satisfies VICTORIOS-VSH-008
struct CommandArg final {
    /// @brief Expression node producing this argument value.
    NodeId expr { kInvalidNode };
    /// @brief True only when written with explicit `...$list` spread syntax.
    bool spread { false };
};

/// @brief Discriminant for arena-allocated `vsh` syntax tree nodes.
/// @satisfies VICTORIOS-VSH-008
enum class NodeKind : std::uint8_t {
    Block, ///< Sequence of statements executed in order.
    Pipeline, ///< One or more stages connected by `|`.
    AndOr, ///< Conditional chain connected by `&&` or `||`.
    Command, ///< Builtin, function, or external command invocation.
    LetStmt, ///< Variable binding `let name = expr`.
    FnDecl, ///< Function declaration `fn name(params) { body }`.
    IfStmt, ///< Conditional `if cond { then } else { alt }`.
    ForStmt, ///< Loop `for name in iterable { body }`.
    WhileStmt, ///< Loop `while cond { body }`.
    TryStmt, ///< Guard `try { body } catch err { handler }`.
    ReturnStmt, ///< Function return statement.
    BreakStmt, ///< Loop break statement.
    ContinueStmt, ///< Loop continue statement.
    LiteralString, ///< Quoted or bare string literal.
    LiteralInt, ///< Signed 64-bit integer literal.
    LiteralBool, ///< Boolean literal.
    LiteralNull, ///< Null literal.
    VarRef, ///< Variable lookup `$name`.
    FieldAccess, ///< Field lookup `$rec.field`.
    ListLiteral, ///< List literal `[e1, e2, ...]`.
    RecordLiteral, ///< Record literal `{k: v, ...}`.
    BinaryCmp ///< Comparison expression `lhs op rhs`.
};

/// @brief Flat arena node representing any `vsh` statement or expression.
/// @satisfies VICTORIOS-VSH-008
struct AstNode final {
    /// @brief Node category discriminant.
    NodeKind kind { NodeKind::LiteralNull };
    /// @brief Identifier, operator, or string literal payload.
    std::string text;
    /// @brief Integer literal payload or boolean (`0`/`1`).
    std::int64_t intVal { 0 };
    /// @brief Primary child node indices (statements, stages, elements).
    std::vector<NodeId> children;
    /// @brief Secondary child node (condition, rhs, else branch, or catch handler).
    NodeId auxA { kInvalidNode };
    /// @brief Tertiary child node (else branch or catch body).
    NodeId auxB { kInvalidNode };
    /// @brief Parameter names for `FnDecl` or record keys for `RecordLiteral`.
    std::vector<std::string> names;
    /// @brief Command arguments with explicit spread flags.
    std::vector<CommandArg> args;
    /// @brief Redirection specifications attached to a `Command`.
    std::vector<Redirection> redirs;
};

/// @brief Flat arena owning all parsed nodes of one `vsh` program or script line.
/// @satisfies VICTORIOS-VSH-008
struct AstProgram final {
    /// @brief Owned node storage indexed by `NodeId`.
    std::vector<AstNode> nodes;
    /// @brief Root block node index.
    NodeId root { kInvalidNode };

    /// @brief Append a new node into the arena and return its stable `NodeId`.
    /// @param[in] node Node record to store.
    /// @return Index of the stored node.
    [[nodiscard]] NodeId emplace(AstNode node)
    {
        const NodeId id { static_cast<NodeId>(nodes.size()) };
        nodes.push_back(std::move(node));
        return id;
    }
};

} // namespace vsh
