#pragma once

#include "vsh/Ast.hpp"
#include "vsh/Value.hpp"

#include <cstddef>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vsh {

/// @brief Maximum nested function call frames permitted at runtime.
/// @satisfies VICTORIOS-VSH-012
inline constexpr std::size_t kMaxCallDepth { 64U };

/// @brief Maximum iterations permitted inside a single `while` loop without break.
/// @satisfies VICTORIOS-VSH-012
inline constexpr std::size_t kMaxLoopIterations { 100000U };

/// @brief Maximum cumulative evaluation steps permitted per `evalProgram` call.
/// @satisfies VICTORIOS-VSH-012
inline constexpr std::size_t kMaxEvalSteps { 200000U };

/// @brief Structured error object exposed to `catch err { ... }` handlers.
/// @satisfies VICTORIOS-VSH-012
struct ShellError final {
    /// @brief Numeric exit or error status code.
    std::int64_t status { 1 };
    /// @brief Error category identifier (`runtime`, `unset_var`, `exit`, `syntax`, `limit`).
    std::string kind { "runtime" };
    /// @brief Human-readable error message.
    std::string message;

    /// @brief Convert this error into a `ValueKind::Record` `{status, kind, message}`.
    /// @return Record value bound inside `catch` blocks.
    [[nodiscard]] Value toRecord() const;
};

/// @brief User-defined lexical function bound in the evaluator.
/// @satisfies VICTORIOS-VSH-012
struct FunctionDef final {
    /// @brief Function identifier.
    std::string name;
    /// @brief Formal parameter names.
    std::vector<std::string> params;
    /// @brief Shared immutable arena holding the function body AST.
    std::shared_ptr<const AstProgram> program;
    /// @brief Body block node index inside `program`.
    NodeId bodyNode { kInvalidNode };
};

/// @brief Single command stage resolved for unified pipeline execution.
/// @satisfies VICTORIOS-VSH-012
struct ResolvedStage final {
    /// @brief Command name.
    std::string name;
    /// @brief Expanded argument strings (no implicit word-splitting).
    std::vector<std::string> args;
    /// @brief Raw typed values corresponding to `args`.
    std::vector<Value> rawArgs;
    /// @brief Redirection specifications attached to this stage.
    std::vector<Redirection> redirs;
};

/// @brief Callback interface invoked by `Evaluator` to execute pipelines and commands.
/// @satisfies VICTORIOS-VSH-012
using PipelineRunnerFn
    = std::function<std::expected<Value, ShellError>(const std::vector<ResolvedStage>&, const Value&)>;

/// @brief Lexical scope stack enforcing explicit variable definition and fail-closed lookup.
/// @satisfies VICTORIOS-VSH-012
class ScopeStack final {
public:
    /// @brief Construct a stack with one root global scope.
    ScopeStack();

    /// @brief Push a new child lexical scope.
    void pushScope();

    /// @brief Pop the innermost lexical scope when depth exceeds one.
    void popScope() noexcept;

    /// @brief Remove all bindings from the innermost scope without releasing the map container.
    void clearTopScope() noexcept;

    /// @brief Bind or update `name` in the current innermost scope.
    /// @param[in] name Variable name.
    /// @param[in] value Typed value to store.
    void define(std::string_view name, Value value);

    /// @brief Resolve `name` from innermost to outermost scope.
    /// @param[in] name Variable name to look up.
    /// @return Value pointer when found, or `nullptr`.
    [[nodiscard]] const Value* lookup(std::string_view name) const noexcept;

private:
    /// @brief Active lexical scope frames.
    std::vector<std::map<std::string, Value, std::less<>>> m_scopes;
};

/// @brief Iterative evaluator executing arena AST programs with fail-closed error handling.
/// @satisfies VICTORIOS-VSH-013
class Evaluator final {
public:
    /// @brief Construct an evaluator wired to a pipeline execution callback.
    /// @param[in] pipelineRunner Callback running builtin and external pipelines.
    explicit Evaluator(PipelineRunnerFn pipelineRunner);

    /// @brief Evaluate a complete parsed `AstProgram`.
    /// @param[in] program Parsed arena program.
    /// @return Final produced `Value`, or a structured `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalProgram(const AstProgram& program);

    /// @brief Define or replace a variable in the current scope.
    /// @param[in] name Variable identifier.
    /// @param[in] value Typed value.
    void setVar(std::string_view name, Value value);

    /// @brief Resolve a variable by name across lexical scopes.
    /// @param[in] name Variable identifier.
    /// @return Value pointer or `nullptr`.
    [[nodiscard]] const Value* getVar(std::string_view name) const noexcept;

    /// @brief Return whether a user-defined function exists.
    /// @param[in] name Function identifier.
    /// @return True when defined.
    [[nodiscard]] bool hasFunction(std::string_view name) const noexcept;

    /// @brief Return the exit code requested by the `exit` builtin.
    /// @return Exit code or `std::nullopt`.
    [[nodiscard]] std::optional<int> exitRequest() const noexcept;

    /// @brief Request session termination with exit status `code`.
    /// @param[in] code Exit status code.
    void requestExit(int code) noexcept;

    /// @brief Evaluate one expression node iteratively.
    /// @param[in] program Arena containing `nodeId`.
    /// @param[in] nodeId Expression node index.
    /// @return Computed `Value` or structured `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalExpr(const AstProgram& program, NodeId nodeId);

private:
    /// @brief Execute a block statement list iteratively with control-flow signalling.
    /// @param[in] program Owning program arena.
    /// @param[in] blockId Block node index.
    /// @param[in] callDepth Active call nesting depth.
    /// @return Result value or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalBlock(
        const AstProgram& program, NodeId blockId, std::size_t callDepth);

    /// @brief Execute a single non-block statement.
    /// @param[in] program Owning program arena.
    /// @param[in] stmtId Statement node index.
    /// @param[in] callDepth Active call nesting depth.
    /// @return Result value or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalStmt(
        const AstProgram& program, NodeId stmtId, std::size_t callDepth);

    /// @brief Evaluate a `Pipeline` node into resolved stages and execute it.
    /// @param[in] program Owning program arena.
    /// @param[in] pipeId Pipeline node index.
    /// @param[in] callDepth Active call nesting depth.
    /// @return Output `Value` or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalPipeline(
        const AstProgram& program, NodeId pipeId, std::size_t callDepth);

    /// @brief Evaluate an `IfStmt`, `ForStmt`, `WhileStmt`, or `TryStmt`.
    /// @param[in] program Owning program arena.
    /// @param[in] stmtId Control-flow statement node index.
    /// @param[in] callDepth Active call nesting depth.
    /// @return Output `Value` or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalControl(
        const AstProgram& program, NodeId stmtId, std::size_t callDepth);

    /// @brief Invoke a user-defined function within `kMaxCallDepth`.
    /// @param[in] fn Function definition record.
    /// @param[in] args Evaluated argument values.
    /// @param[in] callDepth Active call depth.
    /// @param[in] pipeInput Upstream pipeline value bound to `$in`.
    /// @return Function return value or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> invokeFunction(
        const FunctionDef& fn, const std::vector<Value>& args, std::size_t callDepth, const Value& pipeInput = {});

    /// @brief Evaluate one compound expression node.
    /// @param[in] program Arena containing `node`.
    /// @param[in] node Expression node record.
    /// @return Computed `Value` or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalCompoundExpr(const AstProgram& program, const AstNode& node);

    /// @brief Evaluate one field-access chain iteratively without C++ stack recursion.
    /// @param[in] program Arena containing `node`.
    /// @param[in] node Outer `FieldAccess` node record.
    /// @return Resolved field `Value` or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalFieldAccess(const AstProgram& program, const AstNode& node);

    /// @brief Evaluate a left-deep `AndOr` statement chain iteratively without C++ stack recursion.
    /// @param[in] program Owning program arena.
    /// @param[in] stmtId Outermost `AndOr` node index.
    /// @param[in] callDepth Active call nesting depth.
    /// @return Final chain `Value` or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalAndOr(
        const AstProgram& program, NodeId stmtId, std::size_t callDepth);

    /// @brief Evaluate one field-access or binary-comparison expression node.
    /// @param[in] program Arena containing `node`.
    /// @param[in] node Expression node record.
    /// @return Computed `Value` or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalBinaryOrField(const AstProgram& program, const AstNode& node);

    /// @brief Evaluate a `ForStmt` loop node over an iterable collection.
    /// @param[in] program Owning program arena.
    /// @param[in] node Loop statement node.
    /// @param[in] callDepth Active call depth.
    /// @return Loop result value or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalForLoop(
        const AstProgram& program, const AstNode& node, std::size_t callDepth);

    /// @brief Evaluate a `WhileStmt` loop node within `kMaxLoopIterations`.
    /// @param[in] program Owning program arena.
    /// @param[in] node Loop statement node.
    /// @param[in] callDepth Active call depth.
    /// @return Loop result value or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalWhileLoop(
        const AstProgram& program, const AstNode& node, std::size_t callDepth);

    /// @brief Evaluate a `ForStmt` or `WhileStmt` loop node iteratively.
    /// @param[in] program Owning program arena.
    /// @param[in] stmtId Loop statement node index.
    /// @param[in] callDepth Active call depth.
    /// @return Loop result value or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalLoop(
        const AstProgram& program, NodeId stmtId, std::size_t callDepth);

    /// @brief Evaluate a `ReturnStmt`, `BreakStmt`, or `ContinueStmt`.
    /// @param[in] program Owning program arena.
    /// @param[in] node Jump statement node.
    /// @return Result value or `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> evalJumpStmt(const AstProgram& program, const AstNode& node);

    /// @brief Callback executing builtin and POSIX external pipelines.
    PipelineRunnerFn m_pipelineRunner;
    /// @brief Lexical variable scope stack.
    ScopeStack m_scopes;
    /// @brief Registered user-defined functions.
    std::map<std::string, FunctionDef, std::less<>> m_functions;
    /// @brief Active loop break flag.
    bool m_breakFlag { false };
    /// @brief Active loop continue flag.
    bool m_continueFlag { false };
    /// @brief Active function return flag.
    bool m_returnFlag { false };
    /// @brief Last value captured for `return`.
    Value m_returnValue;
    /// @brief Requested shell exit status.
    std::optional<int> m_exitCode;
    /// @brief Cumulative statement and loop-iteration steps consumed in the active evaluation.
    std::size_t m_evalSteps { 0U };
    /// @brief Shared AST snapshot created lazily when the active program defines functions.
    std::shared_ptr<const AstProgram> m_activeProgram;
};

} // namespace vsh
