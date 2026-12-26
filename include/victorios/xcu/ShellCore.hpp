#pragma once

#include "victorios/xcu/ShellArithExpand.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Sovereign POSIX `sh` lexer, arithmetic evaluator, and expansion helpers.
namespace victorios::xcu {

/// @brief Maximum token count produced by one shell lexer call.
constexpr size_t kMaxShellTokens = 64U;

/// @brief Lexical token kinds for the sovereign POSIX.1-2024 shell.
/// @satisfies POSIX-2024-XCU-SH-01
enum class ShellTokKind : uint8_t {
    /// @brief Regular word or quoted word segment.
    Word = 0U,
    /// @brief Pipeline operator `|`.
    Pipe = 1U,
    /// @brief Sequential command separator `;`.
    Semi = 2U,
    /// @brief Asynchronous command operator `&`.
    Amp = 3U,
    /// @brief Conditional conjunction operator `&&`.
    AndIf = 4U,
    /// @brief Conditional disjunction operator `||`.
    OrIf = 5U,
    /// @brief Input redirection operator `<`.
    RedirIn = 6U,
    /// @brief Output truncation redirection operator `>`.
    RedirOut = 7U,
    /// @brief Output append redirection operator `>>`.
    RedirAppend = 8U,
    /// @brief Here-document redirection operator `<<`.
    RedirHeredoc = 9U,
    /// @brief Output descriptor duplication operator `>&`.
    RedirDupOut = 10U,
    /// @brief Input descriptor duplication operator `<&`.
    RedirDupIn = 11U,
    /// @brief Command-terminating newline token.
    Newline = 12U,
    /// @brief Subshell open parenthesis `(`.
    LParen = 13U,
    /// @brief Subshell close parenthesis `)`.
    RParen = 14U
};

/// @brief Token slice referencing the original shell input buffer.
/// @satisfies POSIX-2024-XCU-SH-01
struct ShellToken {
    /// @brief Classified token kind.
    ShellTokKind kind;
    /// @brief Start pointer within the source line.
    const char* start;
    /// @brief Token length in bytes.
    size_t len;
    /// @brief File descriptor prefix for redirections, or `-1`.
    int fd;
};

/// @brief Internal shell lexer helpers.
namespace detail {

/// @brief Compare two null-terminated strings with a fixed scan bound.
/// @param a First string pointer.
/// @param b Second string pointer.
/// @param limit Maximum bytes compared.
/// @return True when both strings match identically.
/// @satisfies POSIX-2024-XCU-SH-01
inline bool shellStrEq(const char* a, const char* b, size_t limit) noexcept
{
    if ((a == nullptr) || (b == nullptr))
        return false;
    for (size_t i = 0U; i < limit; ++i) {
        if (a[i] != b[i])
            return false;
        if (a[i] == '\0')
            return true;
    }
    return false;
}

/// @brief Check whether a byte ends a shell word token.
/// @param c Byte value to inspect.
/// @return True for operator or whitespace boundaries.
/// @satisfies POSIX-2024-XCU-SH-01
inline constexpr bool isShellMeta(char c) noexcept
{
    return (c == ' ') || (c == '\t') || (c == '\n') || (c == '|') || (c == '&') || (c == ';') || (c == '(')
        || (c == ')') || (c == '<') || (c == '>');
}

/// @brief Try to lex a single-character or paired shell control operator.
/// @param line Source line buffer.
/// @param limit Bounded line length.
/// @param pos Current offset updated past the operator on match.
/// @param tok Output token written on match.
/// @return True when a control operator was matched.
/// @satisfies POSIX-2024-XCU-SH-01
inline bool tryLexSimpleOp(const char* line, size_t limit, size_t& pos, ShellToken& tok) noexcept
{
    /// @brief Table entry for single-byte shell separator tokens.
    struct SingleOpEntry {
        /// @brief Operator character.
        char ch;
        /// @brief Token kind for this operator.
        ShellTokKind kind;
    };
    static constexpr SingleOpEntry kSingles[] = { { '\n', ShellTokKind::Newline }, { ';', ShellTokKind::Semi },
        { '(', ShellTokKind::LParen }, { ')', ShellTokKind::RParen } };
    const char ch                             = line[pos];
    for (const SingleOpEntry& entry : kSingles) {
        if (ch == entry.ch) {
            tok = ShellToken { entry.kind, &line[pos], 1U, -1 };
            ++pos;
            return true;
        }
    }
    if ((ch == '|') || (ch == '&')) {
        const bool doubled      = ((pos + 1U < limit) && (line[pos + 1U] == ch));
        const ShellTokKind kind = (ch == '|') ? (doubled ? ShellTokKind::OrIf : ShellTokKind::Pipe)
                                              : (doubled ? ShellTokKind::AndIf : ShellTokKind::Amp);
        const size_t step       = doubled ? 2U : 1U;
        tok                     = ShellToken { kind, &line[pos], step, -1 };
        pos += step;
        return true;
    }
    return false;
}

/// @brief Classify a shell redirection operator and its byte width.
/// @param op Leading redirection character (`<` or `>`).
/// @param next Following character, or null at end of line.
/// @param opLen Output operator width (`1` or `2`).
/// @return Matching `ShellTokKind` enumerator.
/// @satisfies POSIX-2024-XCU-SH-01
inline ShellTokKind classifyRedirOp(char op, char next, size_t& opLen) noexcept
{
    if (next == op) {
        opLen = 2U;
        return (op == '<') ? ShellTokKind::RedirHeredoc : ShellTokKind::RedirAppend;
    }
    if (next == '&') {
        opLen = 2U;
        return (op == '<') ? ShellTokKind::RedirDupIn : ShellTokKind::RedirDupOut;
    }
    opLen = 1U;
    return (op == '<') ? ShellTokKind::RedirIn : ShellTokKind::RedirOut;
}

/// @brief Try to lex a shell redirection operator with optional leading fd digit.
/// @param line Source line buffer.
/// @param limit Bounded line length.
/// @param pos Current offset updated past the redirection on match.
/// @param tok Output token written on match.
/// @return True when a redirection operator was matched.
/// @satisfies POSIX-2024-XCU-SH-01
inline bool tryLexRedirOp(const char* line, size_t limit, size_t& pos, ShellToken& tok) noexcept
{
    int fd       = -1;
    size_t opIdx = pos;
    if (isShellDigit(line[pos]) && (pos + 1U < limit) && ((line[pos + 1U] == '<') || (line[pos + 1U] == '>'))) {
        fd    = line[pos] - '0';
        opIdx = pos + 1U;
    }
    const char op = line[opIdx];
    if ((op != '<') && (op != '>'))
        return false;

    const char next         = (opIdx + 1U < limit) ? line[opIdx + 1U] : '\0';
    size_t opLen            = 1U;
    const ShellTokKind kind = classifyRedirOp(op, next, opLen);
    tok                     = ShellToken { kind, &line[pos], (opIdx - pos) + opLen, fd };
    pos                     = opIdx + opLen;
    return true;
}

/// @brief Advance `pos` past horizontal blanks and `#` comments up to newline.
/// @param line Source line buffer.
/// @param limit Bounded line length.
/// @param pos Current offset updated in place.
/// @satisfies POSIX-2024-XCU-SH-01
inline void skipShellBlanksAndComments(const char* line, size_t limit, size_t& pos) noexcept
{
    while (pos < limit) {
        while ((pos < limit) && isShellBlank(line[pos]))
            ++pos;
        if ((pos < limit) && (line[pos] == '#')) {
            while ((pos < limit) && (line[pos] != '\n'))
                ++pos;
            continue;
        }
        break;
    }
}

/// @brief Advance one step inside an unquoted shell word segment.
/// @param line Source line buffer.
/// @param limit Bounded line length.
/// @param pos Current offset updated in place.
/// @param quote Active quote state updated when entering a quoted span.
/// @return False when an unquoted metacharacter ends the word.
/// @satisfies POSIX-2024-XCU-SH-01
inline bool stepUnquotedWord(const char* line, size_t limit, size_t& pos, uint8_t& quote) noexcept
{
    const char cur = line[pos];
    if (isShellMeta(cur))
        return false;
    if (cur == '\\') {
        pos += (pos + 1U < limit) ? 2U : 1U;
    } else if (cur == '\'') {
        quote = 1U;
        ++pos;
    } else if (cur == '"') {
        quote = 2U;
        ++pos;
    } else if ((cur == '$') && (pos + 1U < limit) && (line[pos + 1U] == '\'')) {
        quote = 3U;
        pos += 2U;
    } else {
        ++pos;
    }
    return true;
}

/// @brief Lex one shell word token respecting single, double, and `$'...'` quotes.
/// @param line Source line buffer.
/// @param limit Bounded line length.
/// @param pos Current offset updated to the end of the word.
/// @return Parsed word token slice.
/// @satisfies POSIX-2024-XCU-SH-01
inline ShellToken lexShellWord(const char* line, size_t limit, size_t& pos) noexcept
{
    const size_t start = pos;
    uint8_t quote      = 0U;
    while (pos < limit) {
        if (quote == 0U) {
            if (!stepUnquotedWord(line, limit, pos, quote))
                break;
            continue;
        }
        const char cur = line[pos];
        if ((quote != 1U) && (cur == '\\') && (pos + 1U < limit)) {
            pos += 2U;
            continue;
        }
        const char endQuote = (quote == 2U) ? '"' : '\'';
        if (cur == endQuote)
            quote = 0U;
        ++pos;
    }
    return ShellToken { ShellTokKind::Word, &line[start], pos - start, -1 };
}

} // namespace detail

/// @brief Tokenise one shell command line into bounded token slices.
/// @param line Source line buffer.
/// @param lineLen Length of the source line in bytes.
/// @param out Output token array.
/// @param maxToks Maximum tokens to write into `out`.
/// @return Number of tokens stored in `out`.
/// @satisfies POSIX-2024-XCU-SH-11
inline size_t lexShellLine(const char* line, size_t lineLen, ShellToken* out, size_t maxToks) noexcept
{
    if ((line == nullptr) || (out == nullptr) || (maxToks == 0U))
        return 0U;

    const size_t limit = lineLen < kMaxShellScan ? lineLen : kMaxShellScan;
    const size_t cap   = maxToks < kMaxShellTokens ? maxToks : kMaxShellTokens;
    size_t i           = 0U;
    size_t count       = 0U;

    while ((i < limit) && (count < cap)) {
        detail::skipShellBlanksAndComments(line, limit, i);
        if (i >= limit)
            break;
        ShellToken tok {};
        if (detail::tryLexSimpleOp(line, limit, i, tok) || detail::tryLexRedirOp(line, limit, i, tok)) {
            out[count++] = tok;
            continue;
        }
        out[count++] = detail::lexShellWord(line, limit, i);
    }
    return count;
}

/// @brief Check whether a command name is a POSIX.1-2024 special built-in.
/// @param name Null-terminated command name.
/// @return True when `name` matches one of the special built-ins.
/// @satisfies POSIX-2024-XCU-SH-11
inline bool isPosixSpecialBuiltin(const char* name) noexcept
{
    if ((name == nullptr) || (name[0] == '\0'))
        return false;
    static constexpr const char* const kBuiltins[] = { ":", ".", "break", "continue", "eval", "exec", "exit", "export",
        "readonly", "return", "set", "shift", "times", "trap", "unset" };
    for (const char* builtin : kBuiltins) {
        if (detail::shellStrEq(name, builtin, kMaxShellScan))
            return true;
    }
    return false;
}

} // namespace victorios::xcu
