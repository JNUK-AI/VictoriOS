#include "vsh/Evaluator.hpp"

#include <utility>

namespace vsh {

namespace {

/// @brief Evaluate a binary comparison between two typed shell values.
/// @param[in] lhs Left-hand operand.
/// @param[in] op Comparison operator string.
/// @param[in] rhs Right-hand operand.
/// @return Boolean `Value` result.
/// @satisfies VICTORIOS-VSH-014
[[nodiscard]] Value evalComparison(const Value& lhs, std::string_view op, const Value& rhs)
{
    int cmp { 0 };
    if ((lhs.kind() == ValueKind::Int) && (rhs.kind() == ValueKind::Int)) {
        const std::int64_t a { *lhs.asInt() };
        const std::int64_t b { *rhs.asInt() };
        cmp = (a < b) ? -1 : ((a > b) ? 1 : 0);
    } else {
        cmp = lhs.toText().compare(rhs.toText());
    }
    bool result { false };
    if (op == "==") {
        result = (cmp == 0);
    } else if (op == "!=") {
        result = (cmp != 0);
    } else if (op == "<") {
        result = (cmp < 0);
    } else if (op == "<=") {
        result = (cmp <= 0);
    } else if (op == ">") {
        result = (cmp > 0);
    } else if (op == ">=") {
        result = (cmp >= 0);
    } else {
        result = false;
    }
    return Value(result);
}

/// @brief Extract iterable items from a `List`, `Table`, or `String` value.
/// @param[in] iterable Source collection value.
/// @return Vector of element values.
/// @satisfies VICTORIOS-VSH-015
[[nodiscard]] std::vector<Value> extractIterable(const Value& iterable)
{
    if (iterable.kind() == ValueKind::List) {
        return *iterable.asList();
    }
    if (iterable.kind() == ValueKind::Table) {
        std::vector<Value> out;
        const TableData* table { iterable.asTable() };
        for (const std::vector<std::string>& row : table->rows) {
            Value::Record rec;
            for (std::size_t col { 0U }; col < table->columns.size(); ++col) {
                rec.emplace_back(table->columns[col], Value((col < row.size()) ? row[col] : ""));
            }
            out.emplace_back(std::move(rec));
        }
        return out;
    }
    return { iterable };
}

} // namespace

/// @satisfies VICTORIOS-VSH-014
Value ShellError::toRecord() const
{
    Value::Record rec;
    rec.emplace_back("status", Value(status));
    rec.emplace_back("kind", Value(kind));
    rec.emplace_back("message", Value(message));
    return Value(std::move(rec));
}

/// @satisfies VICTORIOS-VSH-014
ScopeStack::ScopeStack()
{
    m_scopes.emplace_back();
}

/// @satisfies VICTORIOS-VSH-014
void ScopeStack::pushScope()
{
    m_scopes.emplace_back();
}

/// @satisfies VICTORIOS-VSH-014
void ScopeStack::popScope() noexcept
{
    if (m_scopes.size() > 1U) {
        m_scopes.pop_back();
    }
}

/// @satisfies VICTORIOS-VSH-014
void ScopeStack::clearTopScope() noexcept
{
    m_scopes.back().clear();
}

/// @satisfies VICTORIOS-VSH-014
void ScopeStack::define(std::string_view name, Value value)
{
    std::map<std::string, Value, std::less<>>& top { m_scopes.back() };
    const std::map<std::string, Value, std::less<>>::iterator it { top.find(name) };
    if (it != top.end()) {
        it->second = std::move(value);
        return;
    }
    top.emplace(std::string(name), std::move(value));
}

/// @satisfies VICTORIOS-VSH-014
const Value* ScopeStack::lookup(std::string_view name) const noexcept
{
    for (std::size_t i { m_scopes.size() }; i > 0U; --i) {
        const std::map<std::string, Value, std::less<>>::const_iterator it { m_scopes[i - 1U].find(name) };
        if (it != m_scopes[i - 1U].end()) {
            return &it->second;
        }
    }
    return nullptr;
}

/// @satisfies VICTORIOS-VSH-015
Evaluator::Evaluator(PipelineRunnerFn pipelineRunner)
    : m_pipelineRunner(std::move(pipelineRunner))
{
}

/// @satisfies VICTORIOS-VSH-014
void Evaluator::setVar(std::string_view name, Value value)
{
    m_scopes.define(name, std::move(value));
}

/// @satisfies VICTORIOS-VSH-014
const Value* Evaluator::getVar(std::string_view name) const noexcept
{
    return m_scopes.lookup(name);
}

/// @satisfies VICTORIOS-VSH-015
bool Evaluator::hasFunction(std::string_view name) const noexcept
{
    return m_functions.find(name) != m_functions.end();
}

/// @satisfies VICTORIOS-VSH-015
std::optional<int> Evaluator::exitRequest() const noexcept
{
    return m_exitCode;
}

/// @satisfies VICTORIOS-VSH-015
void Evaluator::requestExit(int code) noexcept
{
    m_exitCode = code;
}

/// @satisfies VICTORIOS-VSH-032
std::expected<Value, ShellError> Evaluator::evalFieldAccess(const AstProgram& program, const AstNode& node)
{
    std::vector<std::string_view> fields;
    fields.push_back(node.text);
    NodeId cur { node.children.empty() ? kInvalidNode : node.children[0] };
    while ((cur < program.nodes.size()) && (program.nodes[cur].kind == NodeKind::FieldAccess)) {
        const AstNode& parent { program.nodes[cur] };
        fields.push_back(parent.text);
        cur = parent.children.empty() ? kInvalidNode : parent.children[0];
    }
    std::expected<Value, ShellError> base { evalExpr(program, cur) };
    if (!base.has_value()) {
        return std::unexpected(base.error());
    }
    for (std::size_t i { fields.size() }; i > 0U; --i) {
        const std::string_view fieldName { fields[i - 1U] };
        const Value* field { base->findField(fieldName) };
        if (field == nullptr) {
            return std::unexpected(ShellError { 1, "unset_var", "missing field: ." + std::string(fieldName) });
        }
        base = *field;
    }
    return base;
}

/// @satisfies VICTORIOS-VSH-032
std::expected<Value, ShellError> Evaluator::evalAndOr(const AstProgram& program, NodeId stmtId, std::size_t callDepth)
{
    /// @brief One link in an iteratively flattened `&&` or `||` chain.
    /// @satisfies VICTORIOS-VSH-032
    struct ChainLink final {
        /// @brief Right-hand statement node index.
        NodeId rhs { kInvalidNode };
        /// @brief True for `&&`, false for `||`.
        bool isAnd { true };
    };
    std::vector<ChainLink> links;
    NodeId cur { stmtId };
    while ((cur < program.nodes.size()) && (program.nodes[cur].kind == NodeKind::AndOr)) {
        const AstNode& node { program.nodes[cur] };
        links.push_back(ChainLink { node.auxA, node.text == "&&" });
        cur = node.children.empty() ? kInvalidNode : node.children[0];
    }
    std::expected<Value, ShellError> res { evalStmt(program, cur, callDepth) };
    for (std::size_t i { links.size() }; i > 0U; --i) {
        const ChainLink& link { links[i - 1U] };
        const bool wantRhs { link.isAnd ? res.has_value() : (!res.has_value()) };
        if (wantRhs) {
            res = evalStmt(program, link.rhs, callDepth);
        }
    }
    return res;
}

/// @satisfies VICTORIOS-VSH-014
std::expected<Value, ShellError> Evaluator::evalBinaryOrField(const AstProgram& program, const AstNode& node)
{
    if (node.kind == NodeKind::FieldAccess) {
        return evalFieldAccess(program, node);
    }
    const std::expected<Value, ShellError> lhs { evalExpr(
        program, node.children.empty() ? kInvalidNode : node.children[0]) };
    if (!lhs.has_value()) {
        return std::unexpected(lhs.error());
    }
    const std::expected<Value, ShellError> rhs { evalExpr(program, node.auxA) };
    return rhs.has_value() ? std::expected<Value, ShellError>(evalComparison(*lhs, node.text, *rhs))
                           : std::unexpected(rhs.error());
}

/// @satisfies VICTORIOS-VSH-014
std::expected<Value, ShellError> Evaluator::evalCompoundExpr(const AstProgram& program, const AstNode& node)
{
    if ((node.kind == NodeKind::FieldAccess) || (node.kind == NodeKind::BinaryCmp)) {
        return evalBinaryOrField(program, node);
    }
    if (node.kind == NodeKind::ListLiteral) {
        Value::List list;
        for (const NodeId elemId : node.children) {
            const std::expected<Value, ShellError> elem { evalExpr(program, elemId) };
            if (!elem.has_value()) {
                return std::unexpected(elem.error());
            }
            list.push_back(*elem);
        }
        return Value(std::move(list));
    }
    if (node.kind == NodeKind::RecordLiteral) {
        Value::Record rec;
        for (std::size_t i { 0U }; i < node.names.size(); ++i) {
            const std::expected<Value, ShellError> val { evalExpr(program, node.children[i]) };
            if (!val.has_value()) {
                return std::unexpected(val.error());
            }
            rec.emplace_back(node.names[i], *val);
        }
        return Value(std::move(rec));
    }
    return std::unexpected(ShellError { 1, "runtime", "unsupported expression node" });
}

/// @satisfies VICTORIOS-VSH-014
std::expected<Value, ShellError> Evaluator::evalExpr(const AstProgram& program, NodeId nodeId)
{
    if (nodeId >= program.nodes.size()) {
        return Value {};
    }
    const AstNode& node { program.nodes[nodeId] };
    switch (node.kind) {
    case NodeKind::LiteralString:
        return Value(node.text);
    case NodeKind::LiteralInt:
        return Value(node.intVal);
    case NodeKind::LiteralBool:
        return Value(node.intVal != 0);
    case NodeKind::LiteralNull:
        return Value {};
    case NodeKind::VarRef: {
        const Value* found { m_scopes.lookup(node.text) };
        if (found == nullptr) {
            return std::unexpected(ShellError { 1, "unset_var", "unset variable: $" + node.text });
        }
        return *found;
    }
    default:
        return evalCompoundExpr(program, node);
    }
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalPipeline(
    const AstProgram& program, NodeId pipeId, std::size_t callDepth)
{
    const AstNode& pipeNode { program.nodes[pipeId] };
    Value current;
    std::vector<ResolvedStage> batch;
    for (const NodeId cmdId : pipeNode.children) {
        const AstNode& cmdNode { program.nodes[cmdId] };
        ResolvedStage stage;
        stage.name   = cmdNode.text;
        stage.redirs = cmdNode.redirs;
        for (const CommandArg& argSpec : cmdNode.args) {
            const std::expected<Value, ShellError> val { evalExpr(program, argSpec.expr) };
            if (!val.has_value()) {
                return std::unexpected(val.error());
            }
            if (argSpec.spread) {
                if (val->kind() != ValueKind::List) {
                    return std::unexpected(ShellError { 2, "runtime", "spread '...$' requires a list value" });
                }
                for (const Value& item : *val->asList()) {
                    stage.args.push_back(item.toText());
                    stage.rawArgs.push_back(item);
                }
            } else {
                stage.args.push_back(val->toText());
                stage.rawArgs.push_back(*val);
            }
        }
        if (hasFunction(stage.name)) {
            if (!batch.empty()) {
                const std::expected<Value, ShellError> flushed { m_pipelineRunner(batch, current) };
                if (!flushed.has_value()) {
                    return std::unexpected(flushed.error());
                }
                current = *flushed;
                batch.clear();
            }
            const FunctionDef& fn { m_functions.at(stage.name) };
            const std::expected<Value, ShellError> fnRes { invokeFunction(fn, stage.rawArgs, callDepth + 1U, current) };
            if (!fnRes.has_value()) {
                return std::unexpected(fnRes.error());
            }
            current = *fnRes;
        } else {
            batch.push_back(std::move(stage));
        }
    }
    return batch.empty() ? std::expected<Value, ShellError>(current) : m_pipelineRunner(batch, current);
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::invokeFunction(
    const FunctionDef& fn, const std::vector<Value>& args, std::size_t callDepth, const Value& pipeInput)
{
    if (callDepth > kMaxCallDepth) {
        return std::unexpected(ShellError { 1, "limit", "maximum call depth exceeded" });
    }
    m_scopes.pushScope();
    m_scopes.define("in", pipeInput);
    for (std::size_t i { 0U }; i < fn.params.size(); ++i) {
        const Value val { (i < args.size()) ? args[i] : Value {} };
        m_scopes.define(fn.params[i], val);
    }
    const bool savedBreak { m_breakFlag };
    const bool savedContinue { m_continueFlag };
    const bool savedReturn { m_returnFlag };
    const Value savedReturnValue { m_returnValue };
    m_breakFlag    = false;
    m_continueFlag = false;
    m_returnFlag   = false;
    m_returnValue  = Value {};
    const std::expected<Value, ShellError> res { (fn.program != nullptr)
            ? evalBlock(*fn.program, fn.bodyNode, callDepth)
            : std::expected<Value, ShellError>(Value {}) };
    const bool returned { m_returnFlag };
    const Value retVal { m_returnValue };
    m_breakFlag    = savedBreak;
    m_continueFlag = savedContinue;
    m_returnFlag   = savedReturn;
    m_returnValue  = savedReturnValue;
    m_scopes.popScope();
    if (!res.has_value()) {
        return std::unexpected(res.error());
    }
    return returned ? retVal : *res;
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalForLoop(
    const AstProgram& program, const AstNode& node, std::size_t callDepth)
{
    const std::expected<Value, ShellError> iterVal { evalExpr(program, node.children[0]) };
    if (!iterVal.has_value()) {
        return std::unexpected(iterVal.error());
    }
    Value last;
    m_scopes.pushScope();
    for (const Value& item : extractIterable(*iterVal)) {
        if (++m_evalSteps > kMaxEvalSteps) {
            m_scopes.popScope();
            return std::unexpected(ShellError { 1, "limit", "maximum evaluation step budget exceeded" });
        }
        m_scopes.clearTopScope();
        m_scopes.define(node.text, item);
        const std::expected<Value, ShellError> bodyRes { evalBlock(program, node.auxA, callDepth) };
        if (!bodyRes.has_value()) {
            m_scopes.popScope();
            return std::unexpected(bodyRes.error());
        }
        last = *bodyRes;
        if (m_breakFlag || m_returnFlag || m_exitCode.has_value()) {
            m_breakFlag = false;
            break;
        }
        m_continueFlag = false;
    }
    m_scopes.popScope();
    return last;
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalWhileLoop(
    const AstProgram& program, const AstNode& node, std::size_t callDepth)
{
    Value last;
    for (std::size_t iter { 0U }; iter < kMaxLoopIterations; ++iter) {
        if (++m_evalSteps > kMaxEvalSteps) {
            return std::unexpected(ShellError { 1, "limit", "maximum evaluation step budget exceeded" });
        }
        const std::expected<Value, ShellError> cond { evalExpr(program, node.children[0]) };
        if (!cond.has_value()) {
            return std::unexpected(cond.error());
        }
        if (!cond->isTruthy()) {
            return last;
        }
        const std::expected<Value, ShellError> bodyRes { evalBlock(program, node.auxA, callDepth) };
        if (!bodyRes.has_value()) {
            return std::unexpected(bodyRes.error());
        }
        last = *bodyRes;
        if (m_breakFlag || m_returnFlag || m_exitCode.has_value()) {
            m_breakFlag = false;
            return last;
        }
        m_continueFlag = false;
    }
    return std::unexpected(ShellError { 1, "limit", "while loop exceeded iteration ceiling" });
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalLoop(const AstProgram& program, NodeId stmtId, std::size_t callDepth)
{
    const AstNode& node { program.nodes[stmtId] };
    return (node.kind == NodeKind::ForStmt) ? evalForLoop(program, node, callDepth)
                                            : evalWhileLoop(program, node, callDepth);
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalControl(const AstProgram& program, NodeId stmtId, std::size_t callDepth)
{
    const AstNode& node { program.nodes[stmtId] };
    if (node.kind == NodeKind::IfStmt) {
        const std::expected<Value, ShellError> cond { evalExpr(program, node.children[0]) };
        if (!cond.has_value()) {
            return std::unexpected(cond.error());
        }
        if (cond->isTruthy()) {
            return evalBlock(program, node.auxA, callDepth);
        }
        return (node.auxB != kInvalidNode) ? evalBlock(program, node.auxB, callDepth)
                                           : std::expected<Value, ShellError>(Value {});
    }
    if (node.kind == NodeKind::TryStmt) {
        const std::expected<Value, ShellError> bodyRes { evalBlock(program, node.auxA, callDepth) };
        if (bodyRes.has_value()) {
            return bodyRes;
        }
        m_scopes.pushScope();
        m_scopes.define(node.text, bodyRes.error().toRecord());
        const std::expected<Value, ShellError> catchRes { evalBlock(program, node.auxB, callDepth) };
        m_scopes.popScope();
        return catchRes;
    }
    return evalLoop(program, stmtId, callDepth);
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalJumpStmt(const AstProgram& program, const AstNode& node)
{
    if (node.kind == NodeKind::BreakStmt) {
        m_breakFlag = true;
        return Value {};
    }
    if (node.kind == NodeKind::ContinueStmt) {
        m_continueFlag = true;
        return Value {};
    }
    if (!node.children.empty() && (node.children[0] != kInvalidNode)) {
        const std::expected<Value, ShellError> val { evalExpr(program, node.children[0]) };
        if (!val.has_value()) {
            return std::unexpected(val.error());
        }
        m_returnValue = *val;
    } else {
        m_returnValue = Value {};
    }
    m_returnFlag = true;
    return m_returnValue;
}

/// @brief Enforce depth, step-budget, and arena-bounds checks before evaluating a statement.
/// @param[in] program Owning AST arena.
/// @param[in] stmtId Candidate statement index.
/// @param[in] callDepth Active call nesting depth.
/// @param[in,out] evalSteps Cumulative step counter incremented per statement.
/// @return Empty expected when safe to execute, or a `ShellError`.
/// @satisfies VICTORIOS-VSH-032
[[nodiscard]] std::expected<void, ShellError> checkStmtPreconditions(
    const AstProgram& program, NodeId stmtId, std::size_t callDepth, std::size_t& evalSteps)
{
    if (callDepth > kMaxCallDepth) {
        return std::unexpected(ShellError { 1, "limit", "maximum evaluation depth exceeded" });
    }
    if (++evalSteps > kMaxEvalSteps) {
        return std::unexpected(ShellError { 1, "limit", "maximum evaluation step budget exceeded" });
    }
    if (stmtId >= program.nodes.size()) {
        return std::unexpected(ShellError { 1, "runtime", "invalid statement node index" });
    }
    return {};
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalStmt(const AstProgram& program, NodeId stmtId, std::size_t callDepth)
{
    const std::expected<void, ShellError> pre { checkStmtPreconditions(program, stmtId, callDepth, m_evalSteps) };
    if (!pre.has_value()) {
        return std::unexpected(pre.error());
    }
    const AstNode& node { program.nodes[stmtId] };
    if (node.kind == NodeKind::LetStmt) {
        const std::expected<Value, ShellError> val { evalExpr(program, node.children[0]) };
        if (!val.has_value()) {
            return std::unexpected(val.error());
        }
        m_scopes.define(node.text, *val);
        return *val;
    }
    if (node.kind == NodeKind::FnDecl) {
        if (m_activeProgram == nullptr) {
            m_activeProgram = std::make_shared<const AstProgram>(program);
        }
        m_functions[node.text] = FunctionDef { node.text, node.names, m_activeProgram, node.auxA };
        return Value {};
    }
    if (node.kind == NodeKind::Pipeline) {
        return evalPipeline(program, stmtId, callDepth);
    }
    if (node.kind == NodeKind::AndOr) {
        return evalAndOr(program, stmtId, callDepth);
    }
    if ((node.kind >= NodeKind::IfStmt) && (node.kind <= NodeKind::TryStmt)) {
        return evalControl(program, stmtId, callDepth);
    }
    if ((node.kind >= NodeKind::ReturnStmt) && (node.kind <= NodeKind::ContinueStmt)) {
        return evalJumpStmt(program, node);
    }
    return evalExpr(program, stmtId);
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalBlock(const AstProgram& program, NodeId blockId, std::size_t callDepth)
{
    if (blockId >= program.nodes.size()) {
        return Value {};
    }
    if (callDepth > kMaxCallDepth) {
        return std::unexpected(ShellError { 1, "limit", "maximum block evaluation depth exceeded" });
    }
    Value last;
    const AstNode& block { program.nodes[blockId] };
    for (const NodeId stmtId : block.children) {
        const std::expected<Value, ShellError> res { evalStmt(program, stmtId, callDepth + 1U) };
        if (!res.has_value()) {
            return std::unexpected(res.error());
        }
        last = *res;
        if (m_breakFlag || m_continueFlag || m_returnFlag || m_exitCode.has_value()) {
            break;
        }
    }
    return last;
}

/// @satisfies VICTORIOS-VSH-015
std::expected<Value, ShellError> Evaluator::evalProgram(const AstProgram& program)
{
    m_breakFlag    = false;
    m_continueFlag = false;
    m_returnFlag   = false;
    m_evalSteps    = 0U;
    m_activeProgram.reset();
    return evalBlock(program, program.root, 0U);
}

} // namespace vsh
