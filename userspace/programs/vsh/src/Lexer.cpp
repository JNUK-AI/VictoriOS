#include "vsh/Lexer.hpp"

#include <array>
#include <cctype>
#include <string_view>

namespace vsh {

namespace {

/// @brief Keyword string to token kind lookup entry.
/// @satisfies VICTORIOS-VSH-028
struct KeywordEntry final {
    /// @brief Reserved keyword spelling.
    std::string_view word;
    /// @brief Matching keyword token kind.
    TokenKind kind;
};

/// @brief Single-character operator lookup entry.
/// @satisfies VICTORIOS-VSH-028
struct SingleOpEntry final {
    /// @brief Operator character.
    char ch;
    /// @brief Matching token kind.
    TokenKind kind;
};

/// @brief Multi-character operator lookup entry.
/// @satisfies VICTORIOS-VSH-028
struct MultiOpEntry final {
    /// @brief Operator literal prefix.
    std::string_view literal;
    /// @brief Matching token kind.
    TokenKind kind;
};

/// @brief Table mapping reserved keywords to token kinds.
constexpr std::array<KeywordEntry, 15U> kKeywords { {
    { "let", TokenKind::KwLet },
    { "fn", TokenKind::KwFn },
    { "if", TokenKind::KwIf },
    { "else", TokenKind::KwElse },
    { "for", TokenKind::KwFor },
    { "in", TokenKind::KwIn },
    { "while", TokenKind::KwWhile },
    { "try", TokenKind::KwTry },
    { "catch", TokenKind::KwCatch },
    { "return", TokenKind::KwReturn },
    { "break", TokenKind::KwBreak },
    { "continue", TokenKind::KwContinue },
    { "true", TokenKind::KwTrue },
    { "false", TokenKind::KwFalse },
    { "null", TokenKind::KwNull },
} };

/// @brief Table mapping multi-character operators to token kinds.
constexpr std::array<MultiOpEntry, 9U> kMultiOps { {
    { "2>&1", TokenKind::RedirErrToOut },
    { "2>", TokenKind::RedirErrOut },
    { "||", TokenKind::OrIf },
    { "&&", TokenKind::AndIf },
    { ">>", TokenKind::RedirAppend },
    { "==", TokenKind::Eq },
    { "!=", TokenKind::NotEq },
    { "<=", TokenKind::Le },
    { ">=", TokenKind::Ge },
} };

/// @brief Table mapping single-character operators to token kinds.
constexpr std::array<SingleOpEntry, 14U> kSingleOps { {
    { '\n', TokenKind::Newline },
    { ';', TokenKind::Semi },
    { '|', TokenKind::Pipe },
    { '{', TokenKind::LBrace },
    { '}', TokenKind::RBrace },
    { '[', TokenKind::LBracket },
    { ']', TokenKind::RBracket },
    { '(', TokenKind::LParen },
    { ')', TokenKind::RParen },
    { ',', TokenKind::Comma },
    { ':', TokenKind::Colon },
    { '<', TokenKind::RedirIn },
    { '>', TokenKind::RedirOut },
    { '=', TokenKind::Assign },
} };

/// @brief Map a bare word string to a matching reserved keyword token.
/// @param[in] word Raw word slice.
/// @return Matching keyword `TokenKind` or `TokenKind::Word`.
/// @satisfies VICTORIOS-VSH-028
[[nodiscard]] TokenKind classifyKeyword(std::string_view word) noexcept
{
    for (const KeywordEntry& entry : kKeywords) {
        if (entry.word == word) {
            return entry.kind;
        }
    }
    return TokenKind::Word;
}

/// @brief Build a constant lookup table marking bare-word delimiter bytes.
/// @return 256-entry delimiter classification table.
/// @satisfies VICTORIOS-VSH-007
[[nodiscard]] constexpr std::array<bool, 256U> makeDelimiterTable() noexcept
{
    std::array<bool, 256U> table {};
    constexpr std::string_view kDelims { " \t\r\n|&;{}[](),:<>=!'\"#" };
    for (const char ch : kDelims) {
        table[static_cast<unsigned char>(ch)] = true;
    }
    return table;
}

/// @brief Check whether a byte ends a bare shell word in constant time.
/// @param[in] ch Byte to inspect.
/// @return True on whitespace, comment, quote, or operator delimiter.
/// @satisfies VICTORIOS-VSH-028
[[nodiscard]] constexpr bool isDelimiter(char ch) noexcept
{
    static constexpr std::array<bool, 256U> kTable { makeDelimiterTable() };
    return kTable[static_cast<unsigned char>(ch)];
}

/// @brief Check whether a token string represents a signed decimal integer.
/// @param[in] text Candidate token text.
/// @return True when valid integer literal.
/// @satisfies VICTORIOS-VSH-028
[[nodiscard]] bool isIntText(std::string_view text) noexcept
{
    if (text.empty()) {
        return false;
    }
    std::size_t idx { (text[0] == '-') ? 1U : 0U };
    if (idx >= text.size()) {
        return false;
    }
    while (idx < text.size()) {
        if (std::isdigit(static_cast<unsigned char>(text[idx])) == 0) {
            return false;
        }
        ++idx;
    }
    return true;
}

/// @brief Read a quoted literal starting at `pos`, advancing past the closing quote.
/// @param[in] src Source string.
/// @param[in,out] pos Current byte offset.
/// @param[in] quote Quote delimiter (`'` or `"`).
/// @return Decoded token or diagnostic error.
/// @satisfies VICTORIOS-VSH-007
[[nodiscard]] std::expected<Token, std::string> lexQuoted(std::string_view src, std::size_t& pos, char quote)
{
    const std::size_t start { pos };
    ++pos;
    std::string decoded;
    while (pos < src.size()) {
        const char ch { src[pos] };
        if ((quote == '"') && (ch == '\\') && ((pos + 1U) < src.size())) {
            ++pos;
            const char esc { src[pos] };
            decoded.push_back((esc == 'n') ? '\n' : ((esc == 't') ? '\t' : esc));
            ++pos;
            continue;
        }
        if (ch == quote) {
            ++pos;
            const TokenKind kind { (quote == '\'') ? TokenKind::SingleQuoted : TokenKind::DoubleQuoted };
            return Token { kind, start, pos - start, std::move(decoded) };
        }
        decoded.push_back(ch);
        ++pos;
    }
    return std::unexpected("unterminated quoted string");
}

/// @brief Check whether `ch` is valid inside a variable identifier.
/// @param[in] ch Byte to inspect.
/// @return True for alphanumeric, underscore, or dot.
/// @satisfies VICTORIOS-VSH-028
[[nodiscard]] bool isVarChar(char ch) noexcept
{
    return (std::isalnum(static_cast<unsigned char>(ch)) != 0) || (ch == '_') || (ch == '.');
}

/// @brief Lex a `$name` or `${name}` variable reference or `...$name` spread token.
/// @param[in] src Source string.
/// @param[in,out] pos Current byte offset.
/// @param[in] isSpread True when preceded by `...`.
/// @return Token record or error string.
/// @satisfies VICTORIOS-VSH-007
[[nodiscard]] std::expected<Token, std::string> lexVariable(std::string_view src, std::size_t& pos, bool isSpread)
{
    const std::size_t start { isSpread ? (pos - 3U) : pos };
    ++pos;
    const bool braced { (pos < src.size()) && (src[pos] == '{') };
    if (braced) {
        ++pos;
    }
    const std::size_t nameStart { pos };
    while ((pos < src.size()) && isVarChar(src[pos])) {
        ++pos;
    }
    const std::string name { src.substr(nameStart, pos - nameStart) };
    if (name.empty()) {
        return std::unexpected("empty variable name after '$'");
    }
    if (braced) {
        if ((pos >= src.size()) || (src[pos] != '}')) {
            return std::unexpected("unterminated '${...}' variable reference");
        }
        ++pos;
    }
    return Token { isSpread ? TokenKind::Spread : TokenKind::Variable, start, pos - start, name };
}

/// @brief Lex single-character or paired shell operators starting at `pos`.
/// @param[in] src Source string.
/// @param[in,out] pos Current byte offset updated on match.
/// @param[out] out Populated token on match.
/// @return True when an operator matched.
/// @satisfies VICTORIOS-VSH-007
[[nodiscard]] bool tryLexOperator(std::string_view src, std::size_t& pos, Token& out)
{
    const std::string_view tail { src.substr(pos) };
    for (const MultiOpEntry& entry : kMultiOps) {
        if (tail.starts_with(entry.literal)) {
            out = Token { entry.kind, pos, entry.literal.size(), std::string(entry.literal) };
            pos += entry.literal.size();
            return true;
        }
    }
    const char ch { src[pos] };
    for (const SingleOpEntry& entry : kSingleOps) {
        if (entry.ch == ch) {
            out = Token { entry.kind, pos, 1U, std::string(1U, ch) };
            ++pos;
            return true;
        }
    }
    return false;
}

/// @brief Check whether a token kind is a reserved shell keyword.
/// @param[in] kind Token kind to test.
/// @return True for language keywords.
/// @satisfies VICTORIOS-VSH-028
[[nodiscard]] bool isKeywordKind(TokenKind kind) noexcept
{
    return (kind >= TokenKind::KwLet) && (kind <= TokenKind::KwNull);
}

/// @brief Check whether a token is a pipe, logical chain, separator, or redirection operator.
/// @param[in] kind Token kind to inspect.
/// @return True for operator highlight tokens.
/// @satisfies VICTORIOS-VSH-028
[[nodiscard]] bool isOperatorKind(TokenKind kind) noexcept
{
    constexpr std::array<TokenKind, 9U> kOps {
        TokenKind::Pipe,
        TokenKind::AndIf,
        TokenKind::OrIf,
        TokenKind::Semi,
        TokenKind::RedirIn,
        TokenKind::RedirOut,
        TokenKind::RedirAppend,
        TokenKind::RedirErrOut,
        TokenKind::RedirErrToOut,
    };
    for (const TokenKind op : kOps) {
        if (op == kind) {
            return true;
        }
    }
    return false;
}

/// @brief Map a word token to its command or flag highlight style.
/// @param[in] tok Word token to inspect.
/// @param[in] isCommandPos True when token sits in command position.
/// @param[in] resolver Optional command lookup callback.
/// @return Assigned `lineedit::TokenStyle`.
/// @satisfies VICTORIOS-VSH-007
[[nodiscard]] lineedit::TokenStyle styleForWord(const Token& tok, bool isCommandPos, const CommandResolverFn& resolver)
{
    if (tok.text.starts_with('-') && (!isCommandPos)) {
        return lineedit::TokenStyle::Flag;
    }
    if (isCommandPos && static_cast<bool>(resolver)) {
        return resolver(tok.text) ? lineedit::TokenStyle::CommandValid : lineedit::TokenStyle::CommandInvalid;
    }
    return lineedit::TokenStyle::Default;
}

/// @brief Map a token to its interactive syntax highlight style.
/// @param[in] tok Token to classify.
/// @param[in] isCommandPos True when token sits in command position.
/// @param[in] resolver Optional command resolver predicate.
/// @return Assigned `lineedit::TokenStyle`.
/// @satisfies VICTORIOS-VSH-028
[[nodiscard]] lineedit::TokenStyle styleForToken(const Token& tok, bool isCommandPos, const CommandResolverFn& resolver)
{
    if (isKeywordKind(tok.kind)) {
        return lineedit::TokenStyle::Keyword;
    }
    if ((tok.kind == TokenKind::SingleQuoted) || (tok.kind == TokenKind::DoubleQuoted)) {
        return lineedit::TokenStyle::String;
    }
    if ((tok.kind == TokenKind::Variable) || (tok.kind == TokenKind::Spread)) {
        return lineedit::TokenStyle::Variable;
    }
    if (isOperatorKind(tok.kind)) {
        return lineedit::TokenStyle::Operator;
    }
    return (tok.kind == TokenKind::Word) ? styleForWord(tok, isCommandPos, resolver) : lineedit::TokenStyle::Default;
}

/// @brief Skip spaces, tabs, carriage returns, and `#` comments at `pos`.
/// @param[in] src Source string.
/// @param[in,out] pos Current byte offset.
/// @satisfies VICTORIOS-VSH-007
void skipTrivia(std::string_view src, std::size_t& pos) noexcept
{
    while (pos < src.size()) {
        const char ch { src[pos] };
        if ((ch == ' ') || (ch == '\t') || (ch == '\r')) {
            ++pos;
            continue;
        }
        if (ch == '#') {
            while ((pos < src.size()) && (src[pos] != '\n')) {
                ++pos;
            }
            continue;
        }
        return;
    }
}

/// @brief Lex one bare word, keyword, or integer token starting at `pos`.
/// @param[in] src Source string.
/// @param[in,out] pos Current byte offset.
/// @return Decoded token or error string.
/// @satisfies VICTORIOS-VSH-007
[[nodiscard]] std::expected<Token, std::string> lexBareWord(std::string_view src, std::size_t& pos)
{
    const std::size_t start { pos };
    while ((pos < src.size()) && (!isDelimiter(src[pos]))) {
        ++pos;
    }
    if (pos == start) {
        return std::unexpected("unexpected delimiter byte in input");
    }
    const std::string_view slice { src.substr(start, pos - start) };
    TokenKind kind { classifyKeyword(slice) };
    if ((kind == TokenKind::Word) && isIntText(slice)) {
        kind = TokenKind::IntLiteral;
    }
    return Token { kind, start, slice.size(), std::string(slice) };
}

/// @brief Read one non-trivia token from `src` starting at `pos`.
/// @param[in] src Source string.
/// @param[in,out] pos Current byte offset.
/// @return Decoded token or error string.
/// @satisfies VICTORIOS-VSH-007
[[nodiscard]] std::expected<Token, std::string> lexOneToken(std::string_view src, std::size_t& pos)
{
    Token opTok;
    if (tryLexOperator(src, pos, opTok)) {
        return opTok;
    }
    const char ch { src[pos] };
    if ((ch == '\'') || (ch == '"')) {
        return lexQuoted(src, pos, ch);
    }
    if (src.substr(pos).starts_with("...$")) {
        pos += 3U;
        return lexVariable(src, pos, true);
    }
    if (ch == '$') {
        return lexVariable(src, pos, false);
    }
    if (ch == '&') {
        return std::unexpected("unexpected '&'; use '&&' for logical AND");
    }
    if (ch == '!') {
        const std::size_t bangPos { pos };
        ++pos;
        return Token { TokenKind::Word, bangPos, 1U, "!" };
    }
    return lexBareWord(src, pos);
}

} // namespace

/// @satisfies VICTORIOS-VSH-007
std::expected<std::vector<Token>, std::string> tokenize(std::string_view source)
{
    std::vector<Token> tokens;
    tokens.reserve((source.size() / 4U) + 8U);
    std::size_t pos { 0U };
    while (pos < source.size()) {
        skipTrivia(source, pos);
        if (pos >= source.size()) {
            break;
        }
        if (tokens.size() >= kMaxTokens) {
            return std::unexpected("input exceeds maximum token limit");
        }
        const std::expected<Token, std::string> tok { lexOneToken(source, pos) };
        if (!tok.has_value()) {
            return std::unexpected(tok.error());
        }
        tokens.push_back(*tok);
    }
    tokens.push_back(Token { TokenKind::EndOfInput, source.size(), 0U, "" });
    return tokens;
}

/// @satisfies VICTORIOS-VSH-007
std::vector<lineedit::HighlightSpan> classifyForHighlight(std::string_view source, const CommandResolverFn& resolver)
{
    std::vector<lineedit::HighlightSpan> spans;
    const std::expected<std::vector<Token>, std::string> lexed { tokenize(source) };
    if (!lexed.has_value()) {
        spans.push_back(lineedit::HighlightSpan { 0U, source.size(), lineedit::TokenStyle::Error });
        return spans;
    }
    bool commandPos { true };
    for (const Token& tok : *lexed) {
        if (tok.kind == TokenKind::EndOfInput) {
            break;
        }
        const lineedit::TokenStyle style { styleForToken(tok, commandPos, resolver) };
        if (style != lineedit::TokenStyle::Default) {
            spans.push_back(lineedit::HighlightSpan { tok.start, tok.length, style });
        }
        commandPos = (tok.kind == TokenKind::Pipe) || (tok.kind == TokenKind::AndIf) || (tok.kind == TokenKind::OrIf)
            || (tok.kind == TokenKind::Semi) || (tok.kind == TokenKind::Newline) || (tok.kind == TokenKind::LBrace);
    }
    return spans;
}

} // namespace vsh
