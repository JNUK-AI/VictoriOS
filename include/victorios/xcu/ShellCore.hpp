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
namespace detail {

/// @brief Check whether a byte is a shell horizontal blank.
/// @param c Byte value to inspect.
/// @return True for space or tab.
inline constexpr bool isShellBlank(char c) noexcept
{
    return (c == ' ') || (c == '\t');
}

/// @brief Check whether a byte is a decimal digit.
/// @param c Byte value to inspect.
/// @return True for digits `0` through `9`.
inline constexpr bool isShellDigit(char c) noexcept
{
    return (c >= '0') && (c <= '9');
}

/// @brief Convert one hexadecimal digit byte to its numeric value.
/// @param c Hexadecimal digit byte.
/// @return Numeric value `0..15`, or `-1` when invalid.
inline constexpr int hexDigitValue(char c) noexcept
{
    if ((c >= '0') && (c <= '9'))
        return c - '0';
    if ((c >= 'a') && (c <= 'f'))
        return 10 + (c - 'a');
    if ((c >= 'A') && (c <= 'F'))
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
inline constexpr bool isShellMeta(char c) noexcept
{
    return (c == ' ') || (c == '\t') || (c == '\n') || (c == '|') || (c == '&') || (c == ';') || (c == '(')
        || (c == ')') || (c == '<') || (c == '>');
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
    for (size_t i = 0U; (i < kMaxShellScan) && (cur.pos < kMaxShellScan); ++i) {
        if (!isShellBlank(cur.src[cur.pos]))
            break;
        ++cur.pos;
    }
}

/// @brief Forward declaration for top-level logical disjunction rule.
inline int64_t parseArithOr(ArithCursor& cur) noexcept;

/// @brief Parse a parenthesised arithmetic subexpression starting at `(`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated inner value.
inline int64_t parseArithParen(ArithCursor& cur) noexcept
{
    ++cur.pos;
    ++cur.depth;
    const int64_t val = parseArithOr(cur);
    --cur.depth;
    skipArithBlanks(cur);
    if ((cur.pos >= kMaxShellScan) || (cur.src[cur.pos] != ')')) {
        cur.failed = true;
        return 0;
    }
    ++cur.pos;
    return val;
}

/// @brief Detect and consume a shell arithmetic `0x`, `0X`, or `0` base prefix.
/// @param cur Active arithmetic cursor.
/// @return Detected numeric base (`8`, `10`, or `16`).
inline uint64_t detectArithBase(ArithCursor& cur) noexcept
{
    if ((cur.src[cur.pos] == '0') && (cur.pos + 1U < kMaxShellScan)) {
        const char next = cur.src[cur.pos + 1U];
        if ((next == 'x') || (next == 'X')) {
            cur.pos += 2U;
            return 16U;
        }
        if ((next >= '0') && (next <= '7')) {
            ++cur.pos;
            return 8U;
        }
    }
    return 10U;
}

/// @brief Parse an unsigned shell arithmetic literal in the detected base.
/// @param cur Active arithmetic cursor.
/// @return Evaluated signed 64-bit integer value.
inline int64_t parseArithNumber(ArithCursor& cur) noexcept
{
    const uint64_t base = detectArithBase(cur);
    uint64_t value      = 0U;
    bool sawDigit       = false;
    for (size_t i = 0U; (i < 32U) && (cur.pos < kMaxShellScan); ++i) {
        const int d = hexDigitValue(cur.src[cur.pos]);
        if ((d < 0) || (static_cast<uint64_t>(d) >= base))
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

/// @brief Parse an integer literal or parenthesised subexpression.
/// @param cur Active arithmetic cursor.
/// @return Evaluated primary value.
inline int64_t parseArithPrimary(ArithCursor& cur) noexcept
{
    skipArithBlanks(cur);
    if (cur.failed || (cur.depth >= kMaxShellArithDepth) || (cur.pos >= kMaxShellScan)) {
        cur.failed = true;
        return 0;
    }
    const char ch = cur.src[cur.pos];
    if (ch == '(')
        return parseArithParen(cur);
    if (!isShellDigit(ch)) {
        cur.failed = true;
        return 0;
    }
    return parseArithNumber(cur);
}

/// @brief Apply one unary arithmetic operator (`+`, `-`, `!`, or `~`) to `val`.
/// @param op Unary operator character.
/// @param val Operand value.
/// @return Evaluated result.
inline int64_t applyArithUnaryOp(char op, int64_t val) noexcept
{
    if (op == '-')
        return static_cast<int64_t>(0ULL - static_cast<uint64_t>(val));
    if (op == '!')
        return val == 0 ? 1 : 0;
    if (op == '~')
        return static_cast<int64_t>(~static_cast<uint64_t>(val));
    return val;
}

/// @brief Parse unary operators `+`, `-`, `!`, and `~`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated unary value.
inline int64_t parseArithUnary(ArithCursor& cur) noexcept
{
    char ops[kMaxShellArithDepth] { };
    size_t opCount = 0U;
    for (size_t step = 0U; step <= static_cast<unsigned long>(kMaxShellArithDepth); ++step) {
        skipArithBlanks(cur);
        if (cur.failed || (cur.depth >= kMaxShellArithDepth) || (cur.pos >= kMaxShellScan)) {
            cur.failed = true;
            return 0;
        }
        const char ch = cur.src[cur.pos];
        if ((ch != '+') && (ch != '-') && (ch != '!') && (ch != '~'))
            break;
        if (opCount >= static_cast<unsigned long>(kMaxShellArithDepth)) {
            cur.failed = true;
            return 0;
        }
        ops[opCount++] = ch;
        ++cur.pos;
        ++cur.depth;
    }
    int64_t val = parseArithPrimary(cur);
    while (opCount > 0U) {
        val = applyArithUnaryOp(ops[--opCount], val);
        --cur.depth;
    }
    return val;
}

/// @brief Apply one multiplicative shell arithmetic operator (`*`, `/`, or `%`).
/// @param op Operator byte.
/// @param left Left-hand operand.
/// @param right Right-hand operand.
/// @param cur Active arithmetic cursor marked failed on error.
/// @return Evaluated result, or zero on error.
inline int64_t applyArithMulOp(char op, int64_t left, int64_t right, ArithCursor& cur) noexcept
{
    if (op == '*')
        return static_cast<int64_t>(static_cast<uint64_t>(left) * static_cast<uint64_t>(right));
    if ((right == 0) || ((left == (-9223372036854775807LL - 1LL)) && (right == -1))) {
        cur.failed = true;
        return 0;
    }
    return (op == '/') ? (left / right) : (left % right);
}

/// @brief Parse multiplicative operators `*`, `/`, and `%`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated product or quotient.
inline int64_t parseArithMul(ArithCursor& cur) noexcept
{
    int64_t left = parseArithUnary(cur);
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if (cur.pos >= kMaxShellScan)
            break;
        const char op = cur.src[cur.pos];
        if ((op != '*') && (op != '/') && (op != '%'))
            break;
        ++cur.pos;
        const int64_t right = parseArithUnary(cur);
        if (cur.failed)
            return 0;
        left = applyArithMulOp(op, left, right, cur);
    }
    return left;
}

/// @brief Parse additive operators `+` and `-`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated sum or difference.
inline int64_t parseArithAdd(ArithCursor& cur) noexcept
{
    int64_t left = parseArithMul(cur);
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if (cur.pos >= kMaxShellScan)
            break;
        const char op = cur.src[cur.pos];
        if ((op != '+') && (op != '-'))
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
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if (cur.pos + 1U >= kMaxShellScan)
            break;
        const char c0 = cur.src[cur.pos];
        if (c0 == '\0')
            break;
        const char c1 = cur.src[cur.pos + 1U];
        if (((c0 == '<') && (c1 == '<')) || ((c0 == '>') && (c1 == '>'))) {
            cur.pos += 2U;
            const int64_t right = parseArithAdd(cur);
            if ((right < 0) || (right >= 64)) {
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

/// @brief Match a shell arithmetic relational operator (`<=`, `>=`, `<`, or `>`).
/// @param cur Active arithmetic cursor advanced past the operator on match.
/// @param outOp Operator code (`0..3`) written on match.
/// @return True when a relational operator was consumed.
inline bool matchArithRelOp(ArithCursor& cur, uint8_t& outOp) noexcept
{
    const char c0 = cur.src[cur.pos];
    if ((c0 != '<') && (c0 != '>'))
        return false;
    const char c1 = (cur.pos + 1U < kMaxShellScan) ? cur.src[cur.pos + 1U] : '\0';
    if (c1 == '=') {
        cur.pos += 2U;
        outOp = static_cast<unsigned char>((c0 == '<') ? 0U : 1U);
        return true;
    }
    if (c1 == c0)
        return false;
    ++cur.pos;
    outOp = static_cast<unsigned char>((c0 == '<') ? 2U : 3U);
    return true;
}

/// @brief Evaluate one relational operator code against two operands.
/// @param op Operator code from `matchArithRelOp`.
/// @param lhs Left-hand operand.
/// @param rhs Right-hand operand.
/// @return `1` when true, or `0` when false.
inline constexpr int64_t evalArithRelOp(uint8_t op, int64_t lhs, int64_t rhs) noexcept
{
    if (op == 0U)
        return (lhs <= rhs) ? 1 : 0;
    if (op == 1U)
        return (lhs >= rhs) ? 1 : 0;
    if (op == 2U)
        return (lhs < rhs) ? 1 : 0;
    return (lhs > rhs) ? 1 : 0;
}

/// @brief Parse relational operators `<`, `<=`, `>`, and `>=`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated boolean integer (`0` or `1`).
inline int64_t parseArithRel(ArithCursor& cur) noexcept
{
    int64_t left = parseArithShift(cur);
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if ((cur.pos >= kMaxShellScan) || (cur.src[cur.pos] == '\0'))
            break;
        uint8_t op = 0U;
        if (!matchArithRelOp(cur, op))
            break;
        left = evalArithRelOp(op, left, parseArithShift(cur));
    }
    return left;
}

/// @brief Parse equality operators `==` and `!=`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated equality result (`0` or `1`).
inline int64_t parseArithEq(ArithCursor& cur) noexcept
{
    int64_t left = parseArithRel(cur);
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if (cur.pos + 1U >= kMaxShellScan)
            break;
        const char c0 = cur.src[cur.pos];
        if (c0 == '\0')
            break;
        const char c1 = cur.src[cur.pos + 1U];
        if ((c0 == '=') && (c1 == '=')) {
            cur.pos += 2U;
            left = (left == parseArithRel(cur)) ? 1 : 0;
        } else if ((c0 == '!') && (c1 == '=')) {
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
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if ((cur.pos >= kMaxShellScan) || (cur.src[cur.pos] != '&'))
            break;
        if ((cur.pos + 1U < kMaxShellScan) && (cur.src[cur.pos + 1U] == '&'))
            break;
        ++cur.pos;
        const int64_t right = parseArithEq(cur);
        left                = static_cast<int64_t>(static_cast<uint64_t>(left) & static_cast<uint64_t>(right));
    }
    return left;
}

/// @brief Parse bitwise exclusive-or operator `^`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated bitwise value.
inline int64_t parseArithBitXor(ArithCursor& cur) noexcept
{
    int64_t left = parseArithBitAnd(cur);
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if ((cur.pos >= kMaxShellScan) || (cur.src[cur.pos] != '^'))
            break;
        ++cur.pos;
        const int64_t right = parseArithBitAnd(cur);
        left                = static_cast<int64_t>(static_cast<uint64_t>(left) ^ static_cast<uint64_t>(right));
    }
    return left;
}

/// @brief Parse bitwise disjunction operator `|`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated bitwise value.
inline int64_t parseArithBitOr(ArithCursor& cur) noexcept
{
    int64_t left = parseArithBitXor(cur);
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if ((cur.pos >= kMaxShellScan) || (cur.src[cur.pos] != '|'))
            break;
        if ((cur.pos + 1U < kMaxShellScan) && (cur.src[cur.pos + 1U] == '|'))
            break;
        ++cur.pos;
        const int64_t right = parseArithBitXor(cur);
        left                = static_cast<int64_t>(static_cast<uint64_t>(left) | static_cast<uint64_t>(right));
    }
    return left;
}

/// @brief Parse logical conjunction operator `&&`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated logical value (`0` or `1`).
inline int64_t parseArithAnd(ArithCursor& cur) noexcept
{
    int64_t left = parseArithBitOr(cur);
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if ((cur.pos + 1U >= kMaxShellScan) || (cur.src[cur.pos] == '\0') || (cur.src[cur.pos] != '&')
            || (cur.src[cur.pos + 1U] != '&'))
            break;
        cur.pos += 2U;
        const int64_t right = parseArithBitOr(cur);
        left                = ((left != 0) && (right != 0)) ? 1 : 0;
    }
    return left;
}

/// @brief Parse logical disjunction operator `||`.
/// @param cur Active arithmetic cursor.
/// @return Evaluated logical value (`0` or `1`).
inline int64_t parseArithOr(ArithCursor& cur) noexcept
{
    int64_t left = parseArithAnd(cur);
    for (size_t i = 0U; (i < kMaxShellScan) && !cur.failed; ++i) {
        skipArithBlanks(cur);
        if ((cur.pos + 1U >= kMaxShellScan) || (cur.src[cur.pos] == '\0') || (cur.src[cur.pos] != '|')
            || (cur.src[cur.pos + 1U] != '|'))
            break;
        cur.pos += 2U;
        const int64_t right = parseArithAnd(cur);
        left                = ((left != 0) || (right != 0)) ? 1 : 0;
    }
    return left;
}

/// @brief Try to lex a single-character or paired shell control operator.
/// @param line Source line buffer.
/// @param limit Bounded line length.
/// @param pos Current offset updated past the operator on match.
/// @param tok Output token written on match.
/// @return True when a control operator was matched.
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

/// @brief Mutable output buffer for dollar-single-quote string decoding.
struct AnsiOutBuf {
    /// @brief Destination buffer pointer.
    char* dst;
    /// @brief Maximum writable bytes excluding trailing null.
    size_t maxOut;
    /// @brief Bytes written so far.
    size_t out;
};

/// @brief Decode one single-character dollar-single-quote escape code.
/// @param code Escaped character following `\`.
/// @param outCh Decoded byte written on match.
/// @return True when `code` is a recognised single-character escape.
inline bool decodeAnsiSimpleEscape(char code, char& outCh) noexcept
{
    /// @brief Table entry mapping an escape letter to its decoded byte.
    struct EscapeEntry {
        /// @brief Escape letter following backslash.
        char code;
        /// @brief Decoded ASCII byte.
        char value;
    };
    static constexpr EscapeEntry kEscapes[] = { { 'a', '\a' }, { 'b', '\b' }, { 'e', '\x1b' }, { 'f', '\f' },
        { 'n', '\n' }, { 'r', '\r' }, { 't', '\t' }, { 'v', '\v' }, { '\\', '\\' }, { '\'', '\'' }, { '"', '"' } };
    for (const EscapeEntry& entry : kEscapes) {
        if (entry.code == code) {
            outCh = entry.value;
            return true;
        }
    }
    return false;
}

/// @brief Decode up to two hexadecimal digits following `\x`.
/// @param src Input escaped string.
/// @param limit Bounded length of `src`.
/// @param pos Index pointing at `x`, updated past consumed hex digits.
/// @return Decoded byte, or `'x'` when no hex digits follow.
inline char decodeAnsiHexEscape(const char* src, size_t limit, size_t& pos) noexcept
{
    int val       = 0;
    size_t digits = 0U;
    while ((digits < 2U) && (pos + 1U < limit)) {
        const int d = hexDigitValue(src[pos + 1U]);
        if (d < 0)
            break;
        val = static_cast<int>((static_cast<unsigned int>(val) << 4U) | static_cast<unsigned int>(d));
        ++pos;
        ++digits;
    }
    return digits > 0U ? static_cast<char>(static_cast<unsigned int>(val) & 0xFFU) : 'x';
}

/// @brief Decode up to three octal digits in a dollar-single-quote escape sequence.
/// @param src Input escaped string.
/// @param limit Bounded length of `src`.
/// @param pos Index pointing at the first octal digit, updated past digits.
/// @return Decoded 8-bit character value.
inline char decodeAnsiOctalEscape(const char* src, size_t limit, size_t& pos) noexcept
{
    int val       = src[pos] - '0';
    size_t digits = 1U;
    while ((digits < 3U) && (pos + 1U < limit) && (src[pos + 1U] >= '0') && (src[pos + 1U] <= '7')) {
        val = static_cast<int>(
            (static_cast<unsigned int>(val) << 3U) | static_cast<unsigned int>((src[pos + 1U] - '0')));
        ++pos;
        ++digits;
    }
    return static_cast<char>(static_cast<unsigned int>(val) & 0xFFU);
}

/// @brief Decode one backslash escape sequence into `buf`.
/// @param src Input escaped string.
/// @param limit Bounded length of `src`.
/// @param pos Index pointing at the escaped character, updated in place.
/// @param buf Output buffer state updated in place.
inline void decodeAnsiEscape(const char* src, size_t limit, size_t& pos, AnsiOutBuf& buf) noexcept
{
    const char code = src[pos];
    char decoded    = '\0';
    if (decodeAnsiSimpleEscape(code, decoded)) {
        buf.dst[buf.out++] = decoded;
        return;
    }
    if (code == 'x') {
        buf.dst[buf.out++] = decodeAnsiHexEscape(src, limit, pos);
        return;
    }
    if ((code >= '0') && (code <= '7')) {
        buf.dst[buf.out++] = decodeAnsiOctalEscape(src, limit, pos);
        return;
    }
    buf.dst[buf.out++] = '\\';
    if (buf.out < buf.maxOut)
        buf.dst[buf.out++] = code;
}

/// @brief Check whether a character is valid inside a shell variable name.
/// @param ch Byte value to inspect.
/// @return True for ASCII letters, digits, or underscore.
inline constexpr bool isParamNameChar(char ch) noexcept
{
    return ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z')) || ((ch >= '0') && (ch <= '9')) || (ch == '_');
}

/// @brief Check whether a character names a POSIX special shell parameter.
/// @param ch Byte value to inspect.
/// @return True for `?`, `$`, `#`, `@`, `*`, `-`, or `!`.
inline constexpr bool isSpecialParamChar(char ch) noexcept
{
    static constexpr char kSpecials[] = "?$#@*-!";
    for (size_t i = 0U; i < sizeof(kSpecials) - 1U; ++i) {
        if (kSpecials[i] == ch)
            return true;
    }
    return false;
}

/// @brief Scan a shell parameter name or single special parameter at `pos`.
/// @param expr Parameter expansion interior string.
/// @param len Byte length of `expr`.
/// @param pos Current offset updated past the parameter name.
/// @return True when a non-empty parameter name was scanned.
inline bool scanParamName(const char* expr, size_t len, size_t& pos) noexcept
{
    const size_t nameStart = pos;
    while ((pos < len) && isParamNameChar(expr[pos]))
        ++pos;
    if ((pos == nameStart) && (pos < len) && isSpecialParamChar(expr[pos]))
        ++pos;
    return pos > nameStart;
}

/// @brief Parse a shell parameter expansion operator at `pos`.
/// @param expr Parameter expansion interior string.
/// @param len Byte length of `expr`.
/// @param pos Current offset advanced past the operator on match.
/// @param outOp Parsed `ParamOp` written on match.
/// @return True when a valid operator was matched.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates pos through pointer, reference, or compound operator
inline bool parseParamOp(const char* expr, size_t len, size_t& pos, ParamOp& outOp) noexcept
{
    /// @brief Table entry for one parameter expansion operator token.
    struct ParamOpEntry {
        /// @brief First operator byte.
        char c0;
        /// @brief Second operator byte, or null for single-byte operators.
        char c1;
        /// @brief Corresponding `ParamOp` enumerator.
        ParamOp op;
    };
    static constexpr ParamOpEntry kOps[] = { { ':', '-', ParamOp::DefaultIfEmpty },
        { '-', '\0', ParamOp::DefaultIfUnset }, { ':', '=', ParamOp::AssignIfEmpty },
        { ':', '?', ParamOp::ErrorIfEmpty }, { ':', '+', ParamOp::AltIfSet }, { '#', '#', ParamOp::TrimPrefixLong },
        { '#', '\0', ParamOp::TrimPrefixShort }, { '%', '%', ParamOp::TrimSuffixLong },
        { '%', '\0', ParamOp::TrimSuffixShort } };
    const char c0                        = expr[pos];
    const char c1                        = (pos + 1U < len) ? expr[pos + 1U] : '\0';
    for (const ParamOpEntry& entry : kOps) {
        if ((entry.c0 == c0) && ((entry.c1 == '\0') || (entry.c1 == c1))) {
            outOp = entry.op;
            pos += (entry.c1 == '\0') ? 1U : 2U;
            return true;
        }
    }
    return false;
}

} // namespace detail

/// @brief Tokenise one shell command line into bounded token slices.
/// @param line Source line buffer.
/// @param lineLen Length of the source line in bytes.
/// @param out Output token array.
/// @param maxToks Maximum tokens to write into `out`.
/// @return Number of tokens stored in `out`.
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
        ShellToken tok { };
        if (detail::tryLexSimpleOp(line, limit, i, tok) || detail::tryLexRedirOp(line, limit, i, tok)) {
            out[count++] = tok;
            continue;
        }
        out[count++] = detail::lexShellWord(line, limit, i);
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
    if ((dst == nullptr) || (dstCap == 0U))
        return 0U;
    if (src == nullptr) {
        dst[0] = '\0';
        return 0U;
    }

    const size_t limit = srcLen < kMaxShellScan ? srcLen : kMaxShellScan;
    detail::AnsiOutBuf buf { dst, dstCap - 1U, 0U };

    for (size_t i = 0U; (i < limit) && (buf.out < buf.maxOut); ++i) {
        if ((src[i] == '\\') && (i + 1U < limit)) {
            ++i;
            detail::decodeAnsiEscape(src, limit, i, buf);
        } else {
            buf.dst[buf.out++] = src[i];
        }
    }
    buf.dst[buf.out] = '\0';
    return buf.out;
}

/// @brief Evaluate a bounded integer shell arithmetic expression.
/// @param expr Null-terminated arithmetic expression text.
/// @param outVal Output value written on success.
/// @return True when evaluation succeeds with no trailing garbage.
inline bool evalShellArith(const char* expr, int64_t& outVal) noexcept
{
    outVal = 0;
    if ((expr == nullptr) || (expr[0] == '\0'))
        return false;

    detail::ArithCursor cur { expr, 0U, 0, false };
    const int64_t result = detail::parseArithOr(cur);
    detail::skipArithBlanks(cur);
    if (cur.failed || (cur.pos >= kMaxShellScan) || (cur.src[cur.pos] != '\0'))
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
    if ((expr == nullptr) || (len == 0U) || (len > kMaxShellScan))
        return false;

    size_t pos            = 0U;
    const bool lengthMode = ((expr[0] == '#') && (len > 1U));
    if (lengthMode)
        pos = 1U;

    const size_t nameStart = pos;
    if (!detail::scanParamName(expr, len, pos))
        return false;

    out.name    = &expr[nameStart];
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
    if (!detail::parseParamOp(expr, len, pos, out.op))
        return false;

    out.word    = &expr[pos];
    out.wordLen = len - pos;
    return true;
}

/// @brief Check whether a command name is a POSIX.1-2024 special built-in.
/// @param name Null-terminated command name.
/// @return True when `name` matches one of the special built-ins.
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
