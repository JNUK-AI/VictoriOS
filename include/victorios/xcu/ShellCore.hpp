#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::xcu {

/// @brief Maximum token count produced by one shell lexer call.
constexpr size_t kMaxShellTokens = 64U;

/// @brief Maximum input bytes scanned by bounded shell helpers.
constexpr size_t kMaxShellScan = 256U;

/// @brief Maximum recursion depth for shell arithmetic evaluation.
constexpr int kMaxShellArithDepth = 16;

/// @brief Lexical token kinds for the sovereign POSIX.1-2024 shell.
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

/// @brief Supported parameter expansion operator kinds.
enum class ParamOp : uint8_t {
    /// @brief Plain value lookup `${var}`.
    Plain = 0U,
    /// @brief String length lookup `${#var}`.
    Length = 1U,
    /// @brief Default word when unset `${var-word}`.
    DefaultIfUnset = 2U,
    /// @brief Default word when unset or empty `${var:-word}`.
    DefaultIfEmpty = 3U,
    /// @brief Assign word when unset or empty `${var:=word}`.
    AssignIfEmpty = 4U,
    /// @brief Fail with message when unset or empty `${var:?word}`.
    ErrorIfEmpty = 5U,
    /// @brief Alternate word when set and non-empty `${var:+word}`.
    AltIfSet = 6U,
    /// @brief Remove shortest matching prefix `${var#pat}`.
    TrimPrefixShort = 7U,
    /// @brief Remove longest matching prefix `${var##pat}`.
    TrimPrefixLong = 8U,
    /// @brief Remove shortest matching suffix `${var%pat}`.
    TrimSuffixShort = 9U,
    /// @brief Remove longest matching suffix `${var%%pat}`.
    TrimSuffixLong = 10U
};

/// @brief Parsed shell parameter expansion descriptor.
struct ParamSpec {
    /// @brief Start of the parameter name.
    const char* name;
    /// @brief Length of the parameter name in bytes.
    size_t nameLen;
    /// @brief Expansion operator.
    ParamOp op;
    /// @brief Start of the optional word or pattern operand.
    const char* word;
    /// @brief Length of the optional word or pattern operand.
    size_t wordLen;
};

/// @brief Internal helper routines for bounded shell parsing.
namespace shell_detail {

    /// @brief Check whether a byte is a shell horizontal blank.
    /// @param c Byte value to inspect.
    /// @return True for space or tab.
    inline constexpr bool isShellBlank(char c) noexcept
    {
        return c == ' ' || c == '\t';
    }

    /// @brief Check whether a byte is a decimal digit.
    /// @param c Byte value to inspect.
    /// @return True for digits `0` through `9`.
    inline constexpr bool isShellDigit(char c) noexcept
    {
        return c >= '0' && c <= '9';
    }

    /// @brief Convert one hexadecimal digit byte to its numeric value.
    /// @param c Hexadecimal digit byte.
    /// @return Numeric value `0..15`, or `-1` when invalid.
    inline constexpr int hexDigitValue(char c) noexcept
    {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return 10 + (c - 'a');
        if (c >= 'A' && c <= 'F')
            return 10 + (c - 'A');
        return -1;
    }

    /// @brief Compare two null-terminated strings with a fixed scan bound.
    /// @param a First string pointer.
    /// @param b Second string pointer.
    /// @param limit Maximum bytes compared.
    /// @return True when both strings match identically.
    inline bool shellStrEq(const char* a, const char* b, size_t limit) noexcept
    {
        if (a == nullptr || b == nullptr)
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
    inline constexpr bool isShellMeta(char c) noexcept
    {
        return c == ' ' || c == '\t' || c == '\n' || c == '|' || c == '&'
            || c == ';' || c == '(' || c == ')' || c == '<' || c == '>';
    }

    /// @brief Mutable parser cursor for shell arithmetic evaluation.
    struct ArithCursor {
        /// @brief Input expression string.
        const char* src;
        /// @brief Current byte offset within `src`.
        size_t pos;
        /// @brief Current recursion depth.
        int depth;
        /// @brief True when a syntax or arithmetic error occurred.
        bool failed;
    };

    /// @brief Advance cursor past horizontal blanks.
    /// @param cur Active arithmetic cursor.
    inline void skipArithBlanks(ArithCursor& cur) noexcept
    {
        for (size_t i = 0U; i < kMaxShellScan && cur.pos < kMaxShellScan; ++i) {
            if (!isShellBlank(cur.src[cur.pos]))
                break;
            ++cur.pos;
        }
    }

    /// @brief Forward declaration for top-level logical disjunction rule.
    inline int64_t parseArithOr(ArithCursor& cur) noexcept;

    /// @brief Parse an integer literal or parenthesized subexpression.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated primary value.
    inline int64_t parseArithPrimary(ArithCursor& cur) noexcept
    {
        skipArithBlanks(cur);
        if (cur.failed || cur.depth >= kMaxShellArithDepth || cur.pos >= kMaxShellScan) {
            cur.failed = true;
            return 0;
        }
        const char ch = cur.src[cur.pos];
        if (ch == '(') {
            ++cur.pos;
            ++cur.depth;
            const int64_t val = parseArithOr(cur);
            --cur.depth;
            skipArithBlanks(cur);
            if (cur.pos >= kMaxShellScan || cur.src[cur.pos] != ')') {
                cur.failed = true;
                return 0;
            }
            ++cur.pos;
            return val;
        }
        if (!isShellDigit(ch)) {
            cur.failed = true;
            return 0;
        }
        uint64_t base = 10U;
        if (ch == '0' && cur.pos + 1U < kMaxShellScan) {
            const char next = cur.src[cur.pos + 1U];
            if (next == 'x' || next == 'X') {
                base = 16U;
                cur.pos += 2U;
            } else if (next >= '0' && next <= '7') {
                base = 8U;
                ++cur.pos;
            }
        }
        uint64_t value = 0U;
        bool sawDigit = false;
        for (size_t i = 0U; i < 32U && cur.pos < kMaxShellScan; ++i) {
            const int d = hexDigitValue(cur.src[cur.pos]);
            if (d < 0 || static_cast<uint64_t>(d) >= base)
                break;
            sawDigit = true;
            if (value > (0x7FFFFFFFFFFFFFFFULL - static_cast<uint64_t>(d)) / base) {
                cur.failed = true;
                return 0;
            }
            value = value * base + static_cast<uint64_t>(d);
            ++cur.pos;
        }
        if (!sawDigit) {
            cur.failed = true;
            return 0;
        }
        return static_cast<int64_t>(value);
    }

    /// @brief Parse unary operators `+`, `-`, `!`, and `~`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated unary value.
    inline int64_t parseArithUnary(ArithCursor& cur) noexcept
    {
        skipArithBlanks(cur);
        if (cur.failed || cur.depth >= kMaxShellArithDepth || cur.pos >= kMaxShellScan) {
            cur.failed = true;
            return 0;
        }
        const char ch = cur.src[cur.pos];
        if (ch == '+') {
            ++cur.pos;
            ++cur.depth;
            const int64_t val = parseArithUnary(cur);
            --cur.depth;
            return val;
        }
        if (ch == '-') {
            ++cur.pos;
            ++cur.depth;
            const int64_t val = parseArithUnary(cur);
            --cur.depth;
            return static_cast<int64_t>(0ULL - static_cast<uint64_t>(val));
        }
        if (ch == '!') {
            ++cur.pos;
            ++cur.depth;
            const int64_t val = parseArithUnary(cur);
            --cur.depth;
            return val == 0 ? 1 : 0;
        }
        if (ch == '~') {
            ++cur.pos;
            ++cur.depth;
            const int64_t val = parseArithUnary(cur);
            --cur.depth;
            return static_cast<int64_t>(~static_cast<uint64_t>(val));
        }
        return parseArithPrimary(cur);
    }

    /// @brief Parse multiplicative operators `*`, `/`, and `%`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated product or quotient.
    inline int64_t parseArithMul(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithUnary(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos >= kMaxShellScan)
                break;
            const char op = cur.src[cur.pos];
            if (op != '*' && op != '/' && op != '%')
                break;
            ++cur.pos;
            const int64_t right = parseArithUnary(cur);
            if (cur.failed)
                return 0;
            if (op == '*') {
                left = static_cast<int64_t>(static_cast<uint64_t>(left) * static_cast<uint64_t>(right));
            } else {
                if (right == 0 || (left == (-9223372036854775807LL - 1LL) && right == -1)) {
                    cur.failed = true;
                    return 0;
                }
                left = (op == '/') ? (left / right) : (left % right);
            }
        }
        return left;
    }

    /// @brief Parse additive operators `+` and `-`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated sum or difference.
    inline int64_t parseArithAdd(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithMul(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos >= kMaxShellScan)
                break;
            const char op = cur.src[cur.pos];
            if (op != '+' && op != '-')
                break;
            ++cur.pos;
            const int64_t right = parseArithMul(cur);
            if (op == '+')
                left = static_cast<int64_t>(static_cast<uint64_t>(left) + static_cast<uint64_t>(right));
            else
                left = static_cast<int64_t>(static_cast<uint64_t>(left) - static_cast<uint64_t>(right));
        }
        return left;
    }

    /// @brief Parse bit shift operators `<<` and `>>`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated shifted value.
    inline int64_t parseArithShift(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithAdd(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos + 1U >= kMaxShellScan)
                break;
            const char c0 = cur.src[cur.pos];
            if (c0 == '\0')
                break;
            const char c1 = cur.src[cur.pos + 1U];
            if ((c0 == '<' && c1 == '<') || (c0 == '>' && c1 == '>')) {
                cur.pos += 2U;
                const int64_t right = parseArithAdd(cur);
                if (right < 0 || right >= 64) {
                    cur.failed = true;
                    return 0;
                }
                const uint64_t sh = static_cast<uint64_t>(right);
                if (c0 == '<')
                    left = static_cast<int64_t>(static_cast<uint64_t>(left) << sh);
                else
                    left = static_cast<int64_t>(static_cast<uint64_t>(left) >> sh);
            } else {
                break;
            }
        }
        return left;
    }

    /// @brief Parse relational operators `<`, `<=`, `>`, and `>=`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated boolean integer (`0` or `1`).
    inline int64_t parseArithRel(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithShift(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos >= kMaxShellScan)
                break;
            const char c0 = cur.src[cur.pos];
            if (c0 == '\0')
                break;
            const char c1 = (cur.pos + 1U < kMaxShellScan) ? cur.src[cur.pos + 1U] : '\0';
            if (c0 == '<' && c1 == '=') {
                cur.pos += 2U;
                left = (left <= parseArithShift(cur)) ? 1 : 0;
            } else if (c0 == '>' && c1 == '=') {
                cur.pos += 2U;
                left = (left >= parseArithShift(cur)) ? 1 : 0;
            } else if (c0 == '<' && c1 != '<') {
                ++cur.pos;
                left = (left < parseArithShift(cur)) ? 1 : 0;
            } else if (c0 == '>' && c1 != '>') {
                ++cur.pos;
                left = (left > parseArithShift(cur)) ? 1 : 0;
            } else {
                break;
            }
        }
        return left;
    }

    /// @brief Parse equality operators `==` and `!=`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated equality result (`0` or `1`).
    inline int64_t parseArithEq(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithRel(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos + 1U >= kMaxShellScan)
                break;
            const char c0 = cur.src[cur.pos];
            if (c0 == '\0')
                break;
            const char c1 = cur.src[cur.pos + 1U];
            if (c0 == '=' && c1 == '=') {
                cur.pos += 2U;
                left = (left == parseArithRel(cur)) ? 1 : 0;
            } else if (c0 == '!' && c1 == '=') {
                cur.pos += 2U;
                left = (left != parseArithRel(cur)) ? 1 : 0;
            } else {
                break;
            }
        }
        return left;
    }

    /// @brief Parse bitwise conjunction operator `&`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated bitwise value.
    inline int64_t parseArithBitAnd(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithEq(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos >= kMaxShellScan || cur.src[cur.pos] != '&')
                break;
            if (cur.pos + 1U < kMaxShellScan && cur.src[cur.pos + 1U] == '&')
                break;
            ++cur.pos;
            const int64_t right = parseArithEq(cur);
            left = static_cast<int64_t>(static_cast<uint64_t>(left) & static_cast<uint64_t>(right));
        }
        return left;
    }

    /// @brief Parse bitwise exclusive-or operator `^`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated bitwise value.
    inline int64_t parseArithBitXor(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithBitAnd(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos >= kMaxShellScan || cur.src[cur.pos] != '^')
                break;
            ++cur.pos;
            const int64_t right = parseArithBitAnd(cur);
            left = static_cast<int64_t>(static_cast<uint64_t>(left) ^ static_cast<uint64_t>(right));
        }
        return left;
    }

    /// @brief Parse bitwise disjunction operator `|`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated bitwise value.
    inline int64_t parseArithBitOr(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithBitXor(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos >= kMaxShellScan || cur.src[cur.pos] != '|')
                break;
            if (cur.pos + 1U < kMaxShellScan && cur.src[cur.pos + 1U] == '|')
                break;
            ++cur.pos;
            const int64_t right = parseArithBitXor(cur);
            left = static_cast<int64_t>(static_cast<uint64_t>(left) | static_cast<uint64_t>(right));
        }
        return left;
    }

    /// @brief Parse logical conjunction operator `&&`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated logical value (`0` or `1`).
    inline int64_t parseArithAnd(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithBitOr(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos + 1U >= kMaxShellScan || cur.src[cur.pos] == '\0' || cur.src[cur.pos] != '&' || cur.src[cur.pos + 1U] != '&')
                break;
            cur.pos += 2U;
            const int64_t right = parseArithBitOr(cur);
            left = (left != 0 && right != 0) ? 1 : 0;
        }
        return left;
    }

    /// @brief Parse logical disjunction operator `||`.
    /// @param cur Active arithmetic cursor.
    /// @return Evaluated logical value (`0` or `1`).
    inline int64_t parseArithOr(ArithCursor& cur) noexcept
    {
        int64_t left = parseArithAnd(cur);
        for (size_t i = 0U; i < kMaxShellScan && !cur.failed; ++i) {
            skipArithBlanks(cur);
            if (cur.pos + 1U >= kMaxShellScan || cur.src[cur.pos] == '\0' || cur.src[cur.pos] != '|' || cur.src[cur.pos + 1U] != '|')
                break;
            cur.pos += 2U;
            const int64_t right = parseArithAnd(cur);
            left = (left != 0 || right != 0) ? 1 : 0;
        }
        return left;
    }

} // namespace shell_detail

/// @brief Tokenise one shell command line into bounded token slices.
/// @param line Source line buffer.
/// @param lineLen Length of the source line in bytes.
/// @param out Output token array.
/// @param maxToks Maximum tokens to write into `out`.
/// @return Number of tokens stored in `out`.
inline size_t lexShellLine(const char* line, size_t lineLen, ShellToken* out, size_t maxToks) noexcept
{
    if (line == nullptr || out == nullptr || maxToks == 0U)
        return 0U;

    const size_t limit = lineLen < kMaxShellScan ? lineLen : kMaxShellScan;
    const size_t cap = maxToks < kMaxShellTokens ? maxToks : kMaxShellTokens;
    size_t i = 0U;
    size_t count = 0U;

    while (i < limit && count < cap) {
        while (i < limit && shell_detail::isShellBlank(line[i]))
            ++i;
        if (i >= limit)
            break;

        const char ch = line[i];
        if (ch == '#') {
            while (i < limit && line[i] != '\n')
                ++i;
            continue;
        }
        if (ch == '\n') {
            out[count++] = ShellToken { ShellTokKind::Newline, &line[i], 1U, -1 };
            ++i;
            continue;
        }
        if (ch == ';') {
            out[count++] = ShellToken { ShellTokKind::Semi, &line[i], 1U, -1 };
            ++i;
            continue;
        }
        if (ch == '(') {
            out[count++] = ShellToken { ShellTokKind::LParen, &line[i], 1U, -1 };
            ++i;
            continue;
        }
        if (ch == ')') {
            out[count++] = ShellToken { ShellTokKind::RParen, &line[i], 1U, -1 };
            ++i;
            continue;
        }
        if (ch == '|') {
            if (i + 1U < limit && line[i + 1U] == '|') {
                out[count++] = ShellToken { ShellTokKind::OrIf, &line[i], 2U, -1 };
                i += 2U;
            } else {
                out[count++] = ShellToken { ShellTokKind::Pipe, &line[i], 1U, -1 };
                ++i;
            }
            continue;
        }
        if (ch == '&') {
            if (i + 1U < limit && line[i + 1U] == '&') {
                out[count++] = ShellToken { ShellTokKind::AndIf, &line[i], 2U, -1 };
                i += 2U;
            } else {
                out[count++] = ShellToken { ShellTokKind::Amp, &line[i], 1U, -1 };
                ++i;
            }
            continue;
        }

        int fd = -1;
        size_t opIdx = i;
        if (shell_detail::isShellDigit(ch) && i + 1U < limit
            && (line[i + 1U] == '<' || line[i + 1U] == '>')) {
            fd = ch - '0';
            opIdx = i + 1U;
        }

        if (line[opIdx] == '<') {
            if (opIdx + 1U < limit && line[opIdx + 1U] == '<') {
                out[count++] = ShellToken { ShellTokKind::RedirHeredoc, &line[i], (opIdx - i) + 2U, fd };
                i = opIdx + 2U;
            } else if (opIdx + 1U < limit && line[opIdx + 1U] == '&') {
                out[count++] = ShellToken { ShellTokKind::RedirDupIn, &line[i], (opIdx - i) + 2U, fd };
                i = opIdx + 2U;
            } else {
                out[count++] = ShellToken { ShellTokKind::RedirIn, &line[i], (opIdx - i) + 1U, fd };
                i = opIdx + 1U;
            }
            continue;
        }
        if (line[opIdx] == '>') {
            if (opIdx + 1U < limit && line[opIdx + 1U] == '>') {
                out[count++] = ShellToken { ShellTokKind::RedirAppend, &line[i], (opIdx - i) + 2U, fd };
                i = opIdx + 2U;
            } else if (opIdx + 1U < limit && line[opIdx + 1U] == '&') {
                out[count++] = ShellToken { ShellTokKind::RedirDupOut, &line[i], (opIdx - i) + 2U, fd };
                i = opIdx + 2U;
            } else {
                out[count++] = ShellToken { ShellTokKind::RedirOut, &line[i], (opIdx - i) + 1U, fd };
                i = opIdx + 1U;
            }
            continue;
        }

        const size_t start = i;
        uint8_t quote = 0U;
        while (i < limit) {
            const char cur = line[i];
            if (quote == 0U) {
                if (shell_detail::isShellMeta(cur))
                    break;
                if (cur == '\\') {
                    i += (i + 1U < limit) ? 2U : 1U;
                } else if (cur == '\'') {
                    quote = 1U;
                    ++i;
                } else if (cur == '"') {
                    quote = 2U;
                    ++i;
                } else if (cur == '$' && i + 1U < limit && line[i + 1U] == '\'') {
                    quote = 3U;
                    i += 2U;
                } else {
                    ++i;
                }
            } else if (quote == 1U) {
                if (cur == '\'')
                    quote = 0U;
                ++i;
            } else if (quote == 2U) {
                if (cur == '\\' && i + 1U < limit) {
                    i += 2U;
                } else {
                    if (cur == '"')
                        quote = 0U;
                    ++i;
                }
            } else {
                if (cur == '\\' && i + 1U < limit) {
                    i += 2U;
                } else {
                    if (cur == '\'')
                        quote = 0U;
                    ++i;
                }
            }
        }
        out[count++] = ShellToken { ShellTokKind::Word, &line[start], i - start, -1 };
    }
    return count;
}

/// @brief Decode Issue 8 dollar-single-quote escape sequences into a bounded buffer.
/// @param src Escaped input body without surrounding quotes.
/// @param srcLen Length of `src` in bytes.
/// @param dst Output buffer for decoded bytes.
/// @param dstCap Capacity of `dst` in bytes.
/// @return Number of decoded bytes excluding the null terminator.
inline size_t decodeAnsiCString(const char* src, size_t srcLen, char* dst, size_t dstCap) noexcept
{
    if (dst == nullptr || dstCap == 0U)
        return 0U;
    if (src == nullptr) {
        dst[0] = '\0';
        return 0U;
    }

    const size_t limit = srcLen < kMaxShellScan ? srcLen : kMaxShellScan;
    const size_t maxOut = dstCap - 1U;
    size_t out = 0U;

    for (size_t i = 0U; i < limit && out < maxOut; ++i) {
        if (src[i] == '\\' && i + 1U < limit) {
            ++i;
            switch (src[i]) {
            case 'a':
                dst[out++] = '\a';
                break;
            case 'b':
                dst[out++] = '\b';
                break;
            case 'e':
                dst[out++] = '\x1b';
                break;
            case 'f':
                dst[out++] = '\f';
                break;
            case 'n':
                dst[out++] = '\n';
                break;
            case 'r':
                dst[out++] = '\r';
                break;
            case 't':
                dst[out++] = '\t';
                break;
            case 'v':
                dst[out++] = '\v';
                break;
            case '\\':
                dst[out++] = '\\';
                break;
            case '\'':
                dst[out++] = '\'';
                break;
            case '"':
                dst[out++] = '"';
                break;
            case 'x': {
                int val = 0;
                size_t digits = 0U;
                while (digits < 2U && i + 1U < limit) {
                    const int d = shell_detail::hexDigitValue(src[i + 1U]);
                    if (d < 0)
                        break;
                    val = (val << 4) | d;
                    ++i;
                    ++digits;
                }
                if (digits > 0U)
                    dst[out++] = static_cast<char>(val & 0xFF);
                else
                    dst[out++] = 'x';
                break;
            }
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7': {
                int val = src[i] - '0';
                size_t digits = 1U;
                while (digits < 3U && i + 1U < limit && src[i + 1U] >= '0' && src[i + 1U] <= '7') {
                    val = (val << 3) | (src[i + 1U] - '0');
                    ++i;
                    ++digits;
                }
                dst[out++] = static_cast<char>(val & 0xFF);
                break;
            }
            default:
                dst[out++] = '\\';
                if (out < maxOut)
                    dst[out++] = src[i];
                break;
            }
        } else {
            dst[out++] = src[i];
        }
    }
    dst[out] = '\0';
    return out;
}

/// @brief Evaluate a bounded integer shell arithmetic expression.
/// @param expr Null-terminated arithmetic expression text.
/// @param outVal Output value written on success.
/// @return True when evaluation succeeds with no trailing garbage.
inline bool evalShellArith(const char* expr, int64_t& outVal) noexcept
{
    outVal = 0;
    if (expr == nullptr || expr[0] == '\0')
        return false;

    shell_detail::ArithCursor cur { expr, 0U, 0, false };
    const int64_t result = shell_detail::parseArithOr(cur);
    shell_detail::skipArithBlanks(cur);
    if (cur.failed || cur.pos >= kMaxShellScan || cur.src[cur.pos] != '\0')
        return false;
    outVal = result;
    return true;
}

/// @brief Parse the interior of a shell `${...}` parameter expansion.
/// @param expr Interior expression text without outer braces.
/// @param len Length of `expr` in bytes.
/// @param out Parsed parameter specification written on success.
/// @return True when the expansion syntax is valid.
inline bool parseParamExpansion(const char* expr, size_t len, ParamSpec& out) noexcept
{
    out = ParamSpec { nullptr, 0U, ParamOp::Plain, nullptr, 0U };
    if (expr == nullptr || len == 0U || len > kMaxShellScan)
        return false;

    size_t pos = 0U;
    bool lengthMode = false;
    if (expr[0] == '#' && len > 1U) {
        lengthMode = true;
        pos = 1U;
    }

    const size_t nameStart = pos;
    while (pos < len) {
        const char ch = expr[pos];
        const bool isNameChar = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
            || (ch >= '0' && ch <= '9') || ch == '_';
        if (!isNameChar)
            break;
        ++pos;
    }
    if (pos == nameStart && pos < len) {
        const char ch = expr[pos];
        if (ch == '?' || ch == '$' || ch == '#' || ch == '@' || ch == '*' || ch == '-' || ch == '!')
            ++pos;
    }
    if (pos == nameStart)
        return false;

    out.name = &expr[nameStart];
    out.nameLen = pos - nameStart;

    if (lengthMode) {
        if (pos != len)
            return false;
        out.op = ParamOp::Length;
        return true;
    }

    if (pos == len) {
        out.op = ParamOp::Plain;
        return true;
    }

    const char c0 = expr[pos];
    const char c1 = (pos + 1U < len) ? expr[pos + 1U] : '\0';
    if (c0 == ':' && c1 == '-') {
        out.op = ParamOp::DefaultIfEmpty;
        pos += 2U;
    } else if (c0 == '-') {
        out.op = ParamOp::DefaultIfUnset;
        ++pos;
    } else if (c0 == ':' && c1 == '=') {
        out.op = ParamOp::AssignIfEmpty;
        pos += 2U;
    } else if (c0 == ':' && c1 == '?') {
        out.op = ParamOp::ErrorIfEmpty;
        pos += 2U;
    } else if (c0 == ':' && c1 == '+') {
        out.op = ParamOp::AltIfSet;
        pos += 2U;
    } else if (c0 == '#' && c1 == '#') {
        out.op = ParamOp::TrimPrefixLong;
        pos += 2U;
    } else if (c0 == '#') {
        out.op = ParamOp::TrimPrefixShort;
        ++pos;
    } else if (c0 == '%' && c1 == '%') {
        out.op = ParamOp::TrimSuffixLong;
        pos += 2U;
    } else if (c0 == '%') {
        out.op = ParamOp::TrimSuffixShort;
        ++pos;
    } else {
        return false;
    }

    out.word = &expr[pos];
    out.wordLen = len - pos;
    return true;
}

/// @brief Check whether a command name is a POSIX.1-2024 special built-in.
/// @param name Null-terminated command name.
/// @return True when `name` matches one of the special built-ins.
inline bool isPosixSpecialBuiltin(const char* name) noexcept
{
    if (name == nullptr || name[0] == '\0')
        return false;
    return shell_detail::shellStrEq(name, ":", kMaxShellScan)
        || shell_detail::shellStrEq(name, ".", kMaxShellScan)
        || shell_detail::shellStrEq(name, "break", kMaxShellScan)
        || shell_detail::shellStrEq(name, "continue", kMaxShellScan)
        || shell_detail::shellStrEq(name, "eval", kMaxShellScan)
        || shell_detail::shellStrEq(name, "exec", kMaxShellScan)
        || shell_detail::shellStrEq(name, "exit", kMaxShellScan)
        || shell_detail::shellStrEq(name, "export", kMaxShellScan)
        || shell_detail::shellStrEq(name, "readonly", kMaxShellScan)
        || shell_detail::shellStrEq(name, "return", kMaxShellScan)
        || shell_detail::shellStrEq(name, "set", kMaxShellScan)
        || shell_detail::shellStrEq(name, "shift", kMaxShellScan)
        || shell_detail::shellStrEq(name, "times", kMaxShellScan)
        || shell_detail::shellStrEq(name, "trap", kMaxShellScan)
        || shell_detail::shellStrEq(name, "unset", kMaxShellScan);
}

} // namespace victorios::xcu
