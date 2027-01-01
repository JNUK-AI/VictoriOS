#include "vsh/Parser.hpp"

#include <charconv>
#include <limits>
#include <system_error>

namespace vsh {

namespace {

/// @brief Check whether a token ends the current command or argument list.
/// @param[in] kind Token kind to inspect.
/// @return True for separators, pipes, or closing braces.
/// @satisfies VICTORIOS-VSH-010
[[nodiscard]] bool isCommandStop(TokenKind kind) noexcept
{
    return (kind == TokenKind::EndOfInput) || (kind == TokenKind::Newline) || (kind == TokenKind::Semi)
        || (kind == TokenKind::Pipe) || (kind == TokenKind::AndIf) || (kind == TokenKind::OrIf)
        || (kind == TokenKind::RBrace);
}

/// @brief Check whether a token represents a redirection operator.
/// @param[in] kind Token kind to inspect.
/// @return True for `<`, `>`, `>>`, `2>`, or `2>&1`.
/// @satisfies VICTORIOS-VSH-010
[[nodiscard]] bool isRedirToken(TokenKind kind) noexcept
{
    return (kind == TokenKind::RedirIn) || (kind == TokenKind::RedirOut) || (kind == TokenKind::RedirAppend)
        || (kind == TokenKind::RedirErrOut) || (kind == TokenKind::RedirErrToOut);
}

/// @brief Check whether a token is a binary comparison operator.
/// @param[in] kind Token kind to inspect.
/// @return True for `==`, `!=`, `<`, `<=`, `>`, or `>=`.
/// @satisfies VICTORIOS-VSH-010
[[nodiscard]] bool isCmpToken(TokenKind kind) noexcept
{
    return (kind == TokenKind::Eq) || (kind == TokenKind::NotEq) || (kind == TokenKind::Lt) || (kind == TokenKind::Le)
        || (kind == TokenKind::Gt) || (kind == TokenKind::Ge) || (kind == TokenKind::RedirIn)
        || (kind == TokenKind::RedirOut);
}

/// @brief Parse a signed 64-bit integer string safely.
/// @param[in] text Decimal digits text.
/// @param[in] offset Byte offset for diagnostic error reporting.
/// @return Parsed integer or `ParseError`.
/// @satisfies VICTORIOS-VSH-010
[[nodiscard]] std::expected<std::int64_t, ParseError> parseInt64(std::string_view text, std::size_t offset)
{
    std::int64_t value { 0 };
    const char* begin { text.data() };
    const char* end { begin + text.size() };
    const std::from_chars_result res { std::from_chars(begin, end, value) };
    if ((res.ec != std::errc {}) || (res.ptr != end)) {
        return std::unexpected(ParseError { offset, "invalid integer literal: " + std::string(text) });
    }
    return value;
}

/// @brief Frame kind used by the strictly iterative brace-block parser.
/// @satisfies VICTORIOS-VSH-010
enum class FrameKind : std::uint8_t {
    Block, ///< Accumulating statements inside root or `{ ... }`.
    IfCond, ///< Completed `if` then-block awaiting optional `else`.
    TryBody, ///< Completed `try` block awaiting `catch`.
    ForBody, ///< Completed `for` loop body.
    WhileBody, ///< Completed `while` loop body.
    FnBody, ///< Completed `fn` body.
    CatchBody ///< Completed `catch` handler body.
};

/// @brief Open block context stored on the explicit parser stack.
/// @satisfies VICTORIOS-VSH-010
struct OpenBlock final {
    /// @brief Frame role defining closing-brace behaviour.
    FrameKind kind { FrameKind::Block };
    /// @brief Block node index receiving parsed statements.
    NodeId blockNode { kInvalidNode };
    /// @brief Owning compound statement node index (for `If`/`Try`/`For`/`While`/`Fn`).
    NodeId ownerNode { kInvalidNode };
};

/// @brief Non-recursive parser state operating over a flat token stream.
/// @satisfies VICTORIOS-VSH-010
class IterativeParser final {
public:
    /// @brief Construct a parser over a token vector and maximum depth bound.
    /// @param[in] tokens Token stream ending in `EndOfInput`.
    /// @param[in] maxDepth Maximum block/expression nesting depth.
    IterativeParser(const std::vector<Token>& tokens, std::size_t maxDepth)
        : m_tokens(tokens)
        , m_maxDepth((maxDepth == 0U) ? 1U : ((maxDepth > kMaxParseDepth) ? kMaxParseDepth : maxDepth))
    {
    }

    /// @brief Parse the complete token stream into an `AstProgram`.
    /// @return Parsed `AstProgram` or `ParseError`.
    [[nodiscard]] std::expected<AstProgram, ParseError> run()
    {
        m_program.nodes.reserve(m_tokens.size() + 2U);
        const NodeId rootId { m_program.emplace(
            AstNode { NodeKind::Block, "", 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} }) };
        m_program.root = rootId;
        m_stack.push_back(OpenBlock { FrameKind::Block, rootId, kInvalidNode });
        while (peek().kind != TokenKind::EndOfInput) {
            skipSeparators();
            if (peek().kind == TokenKind::EndOfInput) {
                break;
            }
            if (peek().kind == TokenKind::RBrace) {
                const std::expected<void, ParseError> closed { closeActiveBlock() };
                if (!closed.has_value()) {
                    return std::unexpected(closed.error());
                }
                continue;
            }
            const NodeId targetBlock { m_stack.back().blockNode };
            const std::expected<NodeId, ParseError> stmtRes { parseStatement() };
            if (!stmtRes.has_value()) {
                return std::unexpected(stmtRes.error());
            }
            if (*stmtRes != kInvalidNode) {
                m_program.nodes[targetBlock].children.push_back(*stmtRes);
            }
        }
        if (m_stack.size() != 1U) {
            return std::unexpected(ParseError { peek().start, "unclosed '{' block" });
        }
        return std::move(m_program);
    }

private:
    /// @brief Peek the current token safely.
    /// @return Const reference to current token.
    [[nodiscard]] const Token& peek() const noexcept
    {
        return (m_pos < m_tokens.size()) ? m_tokens[m_pos] : m_tokens.back();
    }

    /// @brief Advance and return the current token.
    /// @return Consumed token reference.
    const Token& advance() noexcept
    {
        const Token& tok { peek() };
        if (m_pos + 1U < m_tokens.size()) {
            ++m_pos;
        }
        return tok;
    }

    /// @brief Skip consecutive `;` and newline tokens.
    void skipSeparators() noexcept
    {
        while ((peek().kind == TokenKind::Newline) || (peek().kind == TokenKind::Semi)) {
            advance();
        }
    }

    /// @brief Parse a single primary value expression (no recursion beyond flat lists/records).
    /// @return Node index or `ParseError`.
    /// @satisfies VICTORIOS-VSH-011
    [[nodiscard]] std::expected<NodeId, ParseError> parsePrimaryExpr()
    {
        if (peek().kind == TokenKind::LBracket) {
            return parseListLiteral();
        }
        if (peek().kind == TokenKind::LBrace) {
            return parseRecordLiteral();
        }
        return parsePrimaryScalar();
    }

    /// @brief Construct a `VarRef` or chained `FieldAccess` node from `a.b.c`.
    /// @param[in] raw Variable name possibly containing `.` field segments.
    /// @return Node index.
    /// @satisfies VICTORIOS-VSH-011
    [[nodiscard]] NodeId makeVarOrField(std::string_view raw)
    {
        const std::size_t dot { raw.find('.') };
        if (dot == std::string_view::npos) {
            return m_program.emplace(
                AstNode { NodeKind::VarRef, std::string(raw), 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} });
        }
        NodeId current { m_program.emplace(AstNode {
            NodeKind::VarRef, std::string(raw.substr(0U, dot)), 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} }) };
        std::size_t start { dot + 1U };
        while (start < raw.size()) {
            const std::size_t nextDot { raw.find('.', start) };
            const std::string_view field { (nextDot == std::string_view::npos) ? raw.substr(start)
                                                                               : raw.substr(start, nextDot - start) };
            current = m_program.emplace(AstNode {
                NodeKind::FieldAccess, std::string(field), 0, { current }, kInvalidNode, kInvalidNode, {}, {}, {} });
            if (nextDot == std::string_view::npos) {
                break;
            }
            start = nextDot + 1U;
        }
        return current;
    }

    /// @brief Parse a flat list literal `[elem, ...]` containing primary expressions.
    /// @return Node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseListLiteral()
    {
        const std::size_t openOffset { advance().start };
        AstNode node;
        node.kind = NodeKind::ListLiteral;
        while (peek().kind != TokenKind::RBracket) {
            if (peek().kind == TokenKind::EndOfInput) {
                return std::unexpected(ParseError { openOffset, "unterminated list literal" });
            }
            const std::expected<NodeId, ParseError> elem { parsePrimaryScalar() };
            if (!elem.has_value()) {
                return std::unexpected(elem.error());
            }
            node.children.push_back(*elem);
            if (peek().kind == TokenKind::Comma) {
                advance();
            }
        }
        advance();
        return m_program.emplace(std::move(node));
    }

    /// @brief Parse a flat record literal `{key: val, ...}`.
    /// @return Node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseRecordLiteral()
    {
        const std::size_t openOffset { advance().start };
        AstNode node;
        node.kind = NodeKind::RecordLiteral;
        while (peek().kind != TokenKind::RBrace) {
            if (peek().kind == TokenKind::EndOfInput) {
                return std::unexpected(ParseError { openOffset, "unterminated record literal" });
            }
            if ((peek().kind != TokenKind::Word) && (peek().kind != TokenKind::DoubleQuoted)
                && (peek().kind != TokenKind::SingleQuoted)) {
                return std::unexpected(ParseError { peek().start, "expected record key" });
            }
            node.names.push_back(advance().text);
            if (peek().kind != TokenKind::Colon) {
                return std::unexpected(ParseError { peek().start, "expected ':' after record key" });
            }
            advance();
            const std::expected<NodeId, ParseError> val { parsePrimaryScalar() };
            if (!val.has_value()) {
                return std::unexpected(val.error());
            }
            node.children.push_back(*val);
            if (peek().kind == TokenKind::Comma) {
                advance();
            }
        }
        advance();
        return m_program.emplace(std::move(node));
    }

    /// @brief Parse a single scalar/variable expression without recursive nesting.
    /// @return Node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parsePrimaryScalar()
    {
        const Token& tok { peek() };
        switch (tok.kind) {
        case TokenKind::Word:
        case TokenKind::SingleQuoted:
        case TokenKind::DoubleQuoted:
            return m_program.emplace(
                AstNode { NodeKind::LiteralString, advance().text, 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} });
        case TokenKind::IntLiteral: {
            const Token t { advance() };
            const std::expected<std::int64_t, ParseError> num { parseInt64(t.text, t.start) };
            if (!num.has_value()) {
                return std::unexpected(num.error());
            }
            return m_program.emplace(
                AstNode { NodeKind::LiteralInt, t.text, *num, {}, kInvalidNode, kInvalidNode, {}, {}, {} });
        }
        case TokenKind::KwTrue:
        case TokenKind::KwFalse: {
            const Token t { advance() };
            const std::int64_t flag { (t.kind == TokenKind::KwTrue) ? 1 : 0 };
            return m_program.emplace(
                AstNode { NodeKind::LiteralBool, t.text, flag, {}, kInvalidNode, kInvalidNode, {}, {}, {} });
        }
        case TokenKind::KwNull:
            advance();
            return m_program.emplace(
                AstNode { NodeKind::LiteralNull, "", 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} });
        case TokenKind::Variable:
            return makeVarOrField(advance().text);
        default:
            return std::unexpected(ParseError { tok.start, "expected scalar expression, got: " + tok.text });
        }
    }

    /// @brief Parse a primary expression or binary comparison `lhs op rhs`.
    /// @return Expression node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseExpr()
    {
        const std::expected<NodeId, ParseError> lhs { parsePrimaryExpr() };
        if (!lhs.has_value()) {
            return std::unexpected(lhs.error());
        }
        if (isCmpToken(peek().kind)) {
            const Token op { advance() };
            const std::expected<NodeId, ParseError> rhs { parsePrimaryScalar() };
            if (!rhs.has_value()) {
                return std::unexpected(rhs.error());
            }
            return m_program.emplace(
                AstNode { NodeKind::BinaryCmp, op.text, 0, { *lhs }, *rhs, kInvalidNode, {}, {}, {} });
        }
        return *lhs;
    }

    /// @brief Parse a redirection operator and optional target word.
    /// @param[out] redir Populated redirection descriptor.
    /// @return Empty expected or `ParseError`.
    [[nodiscard]] std::expected<void, ParseError> parseRedir(Redirection& redir)
    {
        const Token op { advance() };
        if (op.kind == TokenKind::RedirErrToOut) {
            redir = Redirection { RedirKind::ErrToOut, "" };
            return {};
        }
        if ((peek().kind != TokenKind::Word) && (peek().kind != TokenKind::DoubleQuoted)
            && (peek().kind != TokenKind::SingleQuoted)) {
            return std::unexpected(ParseError { peek().start, "expected redirection target path" });
        }
        RedirKind kind { RedirKind::OutTrunc };
        if (op.kind == TokenKind::RedirIn) {
            kind = RedirKind::In;
        } else if (op.kind == TokenKind::RedirAppend) {
            kind = RedirKind::OutAppend;
        } else if (op.kind == TokenKind::RedirErrOut) {
            kind = RedirKind::ErrTrunc;
        } else {
            // Keep default RedirKind::OutTrunc for '>'.
        }
        redir = Redirection { kind, advance().text };
        return {};
    }

    /// @brief Parse one command argument or redirection item into `cmd`.
    /// @param[in,out] cmd Command node receiving the parsed element.
    /// @return Empty expected or `ParseError`.
    /// @satisfies VICTORIOS-VSH-011
    [[nodiscard]] std::expected<void, ParseError> parseOneCommandItem(AstNode& cmd)
    {
        const TokenKind tk { peek().kind };
        if ((cmd.text == "where") && ((tk == TokenKind::RedirIn) || (tk == TokenKind::RedirOut) || isCmpToken(tk))) {
            const Token op { advance() };
            cmd.args.push_back(CommandArg { m_program.emplace(AstNode { NodeKind::LiteralString, op.text, 0, {},
                                                kInvalidNode, kInvalidNode, {}, {}, {} }),
                false });
            return {};
        }
        if (isRedirToken(tk)) {
            Redirection redir;
            const std::expected<void, ParseError> ok { parseRedir(redir) };
            if (!ok.has_value()) {
                return std::unexpected(ok.error());
            }
            cmd.redirs.push_back(std::move(redir));
            return {};
        }
        if (tk == TokenKind::Spread) {
            const Token sp { advance() };
            cmd.args.push_back(CommandArg { makeVarOrField(sp.text), true });
            return {};
        }
        const std::expected<NodeId, ParseError> argExpr { parsePrimaryExpr() };
        if (!argExpr.has_value()) {
            return std::unexpected(argExpr.error());
        }
        cmd.args.push_back(CommandArg { *argExpr, false });
        return {};
    }

    /// @brief Parse a single command stage with arguments, explicit spreads, and redirections.
    /// @return Command node index or `ParseError`.
    /// @satisfies VICTORIOS-VSH-011
    [[nodiscard]] std::expected<NodeId, ParseError> parseCommand()
    {
        const Token& first { peek() };
        if ((first.kind != TokenKind::Word) && (first.kind != TokenKind::DoubleQuoted)
            && (first.kind != TokenKind::SingleQuoted)) {
            return std::unexpected(ParseError { first.start, "expected command name, got: " + first.text });
        }
        AstNode cmd;
        cmd.kind = NodeKind::Command;
        cmd.text = advance().text;
        while (!isCommandStop(peek().kind)) {
            const std::expected<void, ParseError> itemRes { parseOneCommandItem(cmd) };
            if (!itemRes.has_value()) {
                return std::unexpected(itemRes.error());
            }
        }
        return m_program.emplace(std::move(cmd));
    }

    /// @brief Parse a pipeline `cmd1 | cmd2 | ...`.
    /// @return Pipeline node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parsePipeline()
    {
        const std::expected<NodeId, ParseError> firstStage { parseCommand() };
        if (!firstStage.has_value()) {
            return std::unexpected(firstStage.error());
        }
        AstNode pipeNode;
        pipeNode.kind = NodeKind::Pipeline;
        pipeNode.children.push_back(*firstStage);
        while (peek().kind == TokenKind::Pipe) {
            advance();
            const std::expected<NodeId, ParseError> nextStage { parseCommand() };
            if (!nextStage.has_value()) {
                return std::unexpected(nextStage.error());
            }
            pipeNode.children.push_back(*nextStage);
        }
        return m_program.emplace(std::move(pipeNode));
    }

    /// @brief Parse a pipeline `cmd1 | cmd2 | ...` and optional `&&` / `||` chain.
    /// @return Pipeline or `AndOr` node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseAndOr()
    {
        const std::expected<NodeId, ParseError> firstPipe { parsePipeline() };
        if (!firstPipe.has_value()) {
            return std::unexpected(firstPipe.error());
        }
        NodeId current { *firstPipe };
        while ((peek().kind == TokenKind::AndIf) || (peek().kind == TokenKind::OrIf)) {
            const Token op { advance() };
            const std::expected<NodeId, ParseError> rhsPipe { parsePipeline() };
            if (!rhsPipe.has_value()) {
                return std::unexpected(rhsPipe.error());
            }
            current = m_program.emplace(
                AstNode { NodeKind::AndOr, op.text, 0, { current }, *rhsPipe, kInvalidNode, {}, {}, {} });
        }
        return current;
    }

    /// @brief Push an opening `{` block onto the explicit parser stack within `m_maxDepth`.
    /// @param[in] kind Frame role.
    /// @param[in] ownerNode Owning compound statement node.
    /// @return Newly created block node index or `ParseError`.
    /// @satisfies VICTORIOS-VSH-010
    [[nodiscard]] std::expected<NodeId, ParseError> openBlock(FrameKind kind, NodeId ownerNode)
    {
        if (peek().kind != TokenKind::LBrace) {
            return std::unexpected(ParseError { peek().start, "expected '{' to start block" });
        }
        advance();
        if (m_stack.size() >= m_maxDepth) {
            return std::unexpected(ParseError { peek().start, "maximum block nesting depth exceeded" });
        }
        const NodeId blockId { m_program.emplace(
            AstNode { NodeKind::Block, "", 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} }) };
        m_stack.push_back(OpenBlock { kind, blockId, ownerNode });
        return blockId;
    }

    /// @brief Close the active `{` block and handle optional `else` or required `catch`.
    /// @return Empty expected or `ParseError`.
    /// @satisfies VICTORIOS-VSH-010
    [[nodiscard]] std::expected<void, ParseError> closeActiveBlock()
    {
        if (m_stack.size() <= 1U) {
            return std::unexpected(ParseError { peek().start, "unexpected '}' outside block" });
        }
        advance();
        const OpenBlock closed { m_stack.back() };
        m_stack.pop_back();
        if ((closed.kind == FrameKind::IfCond) && (peek().kind == TokenKind::KwElse)) {
            advance();
            const std::expected<NodeId, ParseError> elseBlock { openBlock(FrameKind::Block, closed.ownerNode) };
            if (!elseBlock.has_value()) {
                return std::unexpected(elseBlock.error());
            }
            m_program.nodes[closed.ownerNode].auxB = *elseBlock;
            return {};
        }
        if (closed.kind == FrameKind::TryBody) {
            if (peek().kind != TokenKind::KwCatch) {
                return std::unexpected(ParseError { peek().start, "expected 'catch' after try block" });
            }
            advance();
            if (peek().kind != TokenKind::Word) {
                return std::unexpected(ParseError { peek().start, "expected error binding name after 'catch'" });
            }
            m_program.nodes[closed.ownerNode].text = advance().text;
            const std::expected<NodeId, ParseError> catchBlock { openBlock(FrameKind::CatchBody, closed.ownerNode) };
            if (!catchBlock.has_value()) {
                return std::unexpected(catchBlock.error());
            }
            m_program.nodes[closed.ownerNode].auxB = *catchBlock;
        }
        return {};
    }

    /// @brief Parse `let name = expr`.
    /// @return `LetStmt` node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseLetStmt()
    {
        advance();
        if (peek().kind != TokenKind::Word) {
            return std::unexpected(ParseError { peek().start, "expected variable name after 'let'" });
        }
        const std::string name { advance().text };
        if (peek().kind != TokenKind::Assign) {
            return std::unexpected(ParseError { peek().start, "expected '=' in let statement" });
        }
        advance();
        const std::expected<NodeId, ParseError> valExpr { parseExpr() };
        if (!valExpr.has_value()) {
            return std::unexpected(valExpr.error());
        }
        return m_program.emplace(
            AstNode { NodeKind::LetStmt, name, 0, { *valExpr }, kInvalidNode, kInvalidNode, {}, {}, {} });
    }

    /// @brief Parse `try { ... }` opening its body frame.
    /// @return `TryStmt` node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseTryStmt()
    {
        advance();
        const NodeId tryId { m_program.emplace(
            AstNode { NodeKind::TryStmt, "", 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} }) };
        const std::expected<NodeId, ParseError> bodyId { openBlock(FrameKind::TryBody, tryId) };
        if (!bodyId.has_value()) {
            return std::unexpected(bodyId.error());
        }
        m_program.nodes[tryId].auxA = *bodyId;
        return tryId;
    }

    /// @brief Parse `return [expr]`.
    /// @return `ReturnStmt` node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseReturnStmt()
    {
        advance();
        NodeId valId { kInvalidNode };
        if (!isCommandStop(peek().kind)) {
            const std::expected<NodeId, ParseError> retExpr { parseExpr() };
            if (!retExpr.has_value()) {
                return std::unexpected(retExpr.error());
            }
            valId = *retExpr;
        }
        return m_program.emplace(
            AstNode { NodeKind::ReturnStmt, "", 0, { valId }, kInvalidNode, kInvalidNode, {}, {}, {} });
    }

    /// @brief Parse one statement or open a compound block frame.
    /// @return Statement node index (or `kInvalidNode` when handled implicitly).
    /// @satisfies VICTORIOS-VSH-010
    [[nodiscard]] std::expected<NodeId, ParseError> parseStatement()
    {
        switch (peek().kind) {
        case TokenKind::KwLet:
            return parseLetStmt();
        case TokenKind::KwFn:
            return parseFnDecl();
        case TokenKind::KwIf:
            return parseIfStmt();
        case TokenKind::KwFor:
            return parseForStmt();
        case TokenKind::KwWhile:
            return parseWhileStmt();
        case TokenKind::KwTry:
            return parseTryStmt();
        case TokenKind::KwReturn:
            return parseReturnStmt();
        case TokenKind::KwBreak:
            advance();
            return m_program.emplace(
                AstNode { NodeKind::BreakStmt, "", 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} });
        case TokenKind::KwContinue:
            advance();
            return m_program.emplace(
                AstNode { NodeKind::ContinueStmt, "", 0, {}, kInvalidNode, kInvalidNode, {}, {}, {} });
        default:
            return parseAndOr();
        }
    }

    /// @brief Parse `fn name(p1, p2) { ... }` opening its body frame.
    /// @return `FnDecl` node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseFnDecl()
    {
        advance();
        if (peek().kind != TokenKind::Word) {
            return std::unexpected(ParseError { peek().start, "expected function name after 'fn'" });
        }
        AstNode node;
        node.kind = NodeKind::FnDecl;
        node.text = advance().text;
        if (peek().kind != TokenKind::LParen) {
            return std::unexpected(ParseError { peek().start, "expected '(' in fn declaration" });
        }
        advance();
        while (peek().kind != TokenKind::RParen) {
            if (peek().kind != TokenKind::Word) {
                return std::unexpected(ParseError { peek().start, "expected parameter name in fn declaration" });
            }
            node.names.push_back(advance().text);
            if (peek().kind == TokenKind::Comma) {
                advance();
            }
        }
        advance();
        const NodeId fnId { m_program.emplace(std::move(node)) };
        const std::expected<NodeId, ParseError> bodyId { openBlock(FrameKind::FnBody, fnId) };
        if (!bodyId.has_value()) {
            return std::unexpected(bodyId.error());
        }
        m_program.nodes[fnId].auxA = *bodyId;
        return fnId;
    }

    /// @brief Parse `if cond { ... }` opening its then-branch frame.
    /// @return `IfStmt` node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseIfStmt()
    {
        advance();
        const std::expected<NodeId, ParseError> cond { parseExpr() };
        if (!cond.has_value()) {
            return std::unexpected(cond.error());
        }
        const NodeId ifId { m_program.emplace(
            AstNode { NodeKind::IfStmt, "", 0, { *cond }, kInvalidNode, kInvalidNode, {}, {}, {} }) };
        const std::expected<NodeId, ParseError> thenId { openBlock(FrameKind::IfCond, ifId) };
        if (!thenId.has_value()) {
            return std::unexpected(thenId.error());
        }
        m_program.nodes[ifId].auxA = *thenId;
        return ifId;
    }

    /// @brief Parse `for name in expr { ... }` opening its loop body frame.
    /// @return `ForStmt` node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseForStmt()
    {
        advance();
        if (peek().kind != TokenKind::Word) {
            return std::unexpected(ParseError { peek().start, "expected loop variable after 'for'" });
        }
        const std::string varName { advance().text };
        if (peek().kind != TokenKind::KwIn) {
            return std::unexpected(ParseError { peek().start, "expected 'in' in for statement" });
        }
        advance();
        const std::expected<NodeId, ParseError> iterExpr { parseExpr() };
        if (!iterExpr.has_value()) {
            return std::unexpected(iterExpr.error());
        }
        const NodeId forId { m_program.emplace(
            AstNode { NodeKind::ForStmt, varName, 0, { *iterExpr }, kInvalidNode, kInvalidNode, {}, {}, {} }) };
        const std::expected<NodeId, ParseError> bodyId { openBlock(FrameKind::ForBody, forId) };
        if (!bodyId.has_value()) {
            return std::unexpected(bodyId.error());
        }
        m_program.nodes[forId].auxA = *bodyId;
        return forId;
    }

    /// @brief Parse `while cond { ... }` opening its loop body frame.
    /// @return `WhileStmt` node index or `ParseError`.
    [[nodiscard]] std::expected<NodeId, ParseError> parseWhileStmt()
    {
        advance();
        const std::expected<NodeId, ParseError> cond { parseExpr() };
        if (!cond.has_value()) {
            return std::unexpected(cond.error());
        }
        const NodeId whileId { m_program.emplace(
            AstNode { NodeKind::WhileStmt, "", 0, { *cond }, kInvalidNode, kInvalidNode, {}, {}, {} }) };
        const std::expected<NodeId, ParseError> bodyId { openBlock(FrameKind::WhileBody, whileId) };
        if (!bodyId.has_value()) {
            return std::unexpected(bodyId.error());
        }
        m_program.nodes[whileId].auxA = *bodyId;
        return whileId;
    }

    /// @brief Source token stream.
    const std::vector<Token>& m_tokens;
    /// @brief Maximum nesting depth.
    std::size_t m_maxDepth { kMaxParseDepth };
    /// @brief Current token read position.
    std::size_t m_pos { 0U };
    /// @brief Output arena program.
    AstProgram m_program;
    /// @brief Explicit open block stack.
    std::vector<OpenBlock> m_stack;
};

} // namespace

/// @satisfies VICTORIOS-VSH-010
std::expected<AstProgram, ParseError> parse(std::string_view source, std::size_t maxDepth)
{
    const std::expected<std::vector<Token>, std::string> tokens { tokenize(source) };
    if (!tokens.has_value()) {
        return std::unexpected(ParseError { 0U, tokens.error() });
    }
    IterativeParser parser(*tokens, maxDepth);
    return parser.run();
}

} // namespace vsh
