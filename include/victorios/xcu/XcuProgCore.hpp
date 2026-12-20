#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::xcu {

/// @brief Maximum bytes scanned by bounded programmable utility helpers.
constexpr size_t kMaxProgScan = 256U;

/// @brief Maximum exponent allowed by bounded `bc` integer exponentiation.
constexpr int64_t kMaxBcExponent = 30;

/// @brief Maximum recursion depth for `bc` expression evaluation.
constexpr int kMaxBcDepth = 16;

/// @brief Field slice referencing an `awk` input record.
struct AwkField {
    /// @brief Pointer to the first byte of the field.
    const char* start;
    /// @brief Field length in bytes.
    size_t len;
};

/// @brief Parsed `printf` conversion specification.
struct PrintfSpec {
    /// @brief True when the `-` left-align flag is set.
    bool leftAlign;
    /// @brief True when the `0` zero-padding flag is set.
    bool zeroPad;
    /// @brief True when the `+` sign flag is set.
    bool plusSign;
    /// @brief Minimum field width, or `-1` when omitted.
    int width;
    /// @brief Precision value, or `-1` when omitted.
    int precision;
    /// @brief Conversion specifier character.
    char conv;
    /// @brief Total input bytes consumed including `%` and specifier.
    size_t consumed;
};

/// @brief Classification of a `find` primary or logical operator.
enum class FindPredKind : uint8_t {
    /// @brief Unrecognized argument token.
    Unknown = 0U,
    /// @brief Filename pattern test `-name`.
    Name = 1U,
    /// @brief Entry type test `-type`.
    Type = 2U,
    /// @brief Entry size test `-size`.
    Size = 3U,
    /// @brief Standard newline-terminated print action `-print`.
    Print = 4U,
    /// @brief Null-terminated print action `-print0`.
    Print0 = 5U,
    /// @brief Logical conjunction operator `-a`.
    And = 6U,
    /// @brief Logical disjunction operator `-o`.
    Or = 7U,
    /// @brief Logical negation operator `!`.
    Not = 8U
};

/// @brief Internal helpers for bounded programmable utility parsers.
namespace prog_detail {

    /// @brief Compare two null-terminated strings within a fixed byte bound.
    /// @param a First string pointer.
    /// @param b Second string pointer.
    /// @param limit Maximum bytes compared.
    /// @return True when both strings match identically.
    inline bool progStrEq(const char* a, const char* b, size_t limit) noexcept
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

    /// @brief Parse a signed 64-bit decimal integer strictly.
    /// @param text Null-terminated decimal string.
    /// @param outVal Parsed integer value written on success.
    /// @return True when the entire string is a valid signed integer.
    inline bool parseStrictInt64(const char* text, int64_t& outVal) noexcept
    {
        outVal = 0;
        if (text == nullptr || text[0] == '\0')
            return false;
        size_t i = 0U;
        bool neg = false;
        if (text[i] == '-') {
            neg = true;
            ++i;
        } else if (text[i] == '+') {
            ++i;
        }
        if (text[i] < '0' || text[i] > '9')
            return false;
        uint64_t acc = 0U;
        const uint64_t limit = neg ? 9223372036854775808ULL : 9223372036854775807ULL;
        while (i < 32U && text[i] >= '0' && text[i] <= '9') {
            const uint64_t digit = static_cast<uint64_t>(text[i] - '0');
            if (acc > (limit - digit) / 10U)
                return false;
            acc = acc * 10U + digit;
            ++i;
        }
        if (text[i] != '\0')
            return false;
        outVal = neg ? static_cast<int64_t>(0ULL - acc) : static_cast<int64_t>(acc);
        return true;
    }

    /// @brief Mutable parser cursor for `bc` integer expressions.
    struct BcCursor {
        /// @brief Input expression string.
        const char* src;
        /// @brief Current byte offset within `src`.
        size_t pos;
        /// @brief Current recursion depth.
        int depth;
        /// @brief True when a syntax or arithmetic error occurred.
        bool failed;
    };

    /// @brief Advance cursor past ASCII space and tab characters.
    /// @param cur Active parser cursor.
    inline void skipBcBlanks(BcCursor& cur) noexcept
    {
        for (size_t i = 0U; i < kMaxProgScan && cur.pos < kMaxProgScan; ++i) {
            const char ch = cur.src[cur.pos];
            if (ch != ' ' && ch != '\t')
                break;
            ++cur.pos;
        }
    }

    /// @brief Forward declaration for top-level comparison expression.
    inline int64_t parseBcCmp(BcCursor& cur) noexcept;

    /// @brief Parse a decimal literal or parenthesized subexpression.
    /// @param cur Active parser cursor.
    /// @return Evaluated primary value.
    inline int64_t parseBcPrimary(BcCursor& cur) noexcept
    {
        skipBcBlanks(cur);
        if (cur.failed || cur.depth >= kMaxBcDepth || cur.pos >= kMaxProgScan) {
            cur.failed = true;
            return 0;
        }
        if (cur.src[cur.pos] == '-') {
            ++cur.pos;
            ++cur.depth;
            const int64_t val = parseBcPrimary(cur);
            --cur.depth;
            return static_cast<int64_t>(0ULL - static_cast<uint64_t>(val));
        }
        if (cur.src[cur.pos] == '(') {
            ++cur.pos;
            ++cur.depth;
            const int64_t val = parseBcCmp(cur);
            --cur.depth;
            skipBcBlanks(cur);
            if (cur.pos >= kMaxProgScan || cur.src[cur.pos] != ')') {
                cur.failed = true;
                return 0;
            }
            ++cur.pos;
            return val;
        }
        uint64_t val = 0U;
        bool saw = false;
        for (size_t i = 0U; i < 32U && cur.pos < kMaxProgScan; ++i) {
            const char ch = cur.src[cur.pos];
            if (ch < '0' || ch > '9')
                break;
            saw = true;
            const uint64_t d = static_cast<uint64_t>(ch - '0');
            if (val > (0x7FFFFFFFFFFFFFFFULL - d) / 10U) {
                cur.failed = true;
                return 0;
            }
            val = val * 10U + d;
            ++cur.pos;
        }
        if (!saw) {
            cur.failed = true;
            return 0;
        }
        return static_cast<int64_t>(val);
    }

    /// @brief Parse right-associative integer exponentiation `^`.
    /// @param cur Active parser cursor.
    /// @return Evaluated power value.
    inline int64_t parseBcPow(BcCursor& cur) noexcept
    {
        int64_t base = parseBcPrimary(cur);
        skipBcBlanks(cur);
        if (!cur.failed && cur.pos < kMaxProgScan && cur.src[cur.pos] == '^') {
            ++cur.pos;
            const int64_t exp = parseBcPrimary(cur);
            if (cur.failed || exp < 0 || exp > kMaxBcExponent) {
                cur.failed = true;
                return 0;
            }
            uint64_t result = 1U;
            const uint64_t factor = static_cast<uint64_t>(base);
            for (int64_t i = 0; i < exp; ++i)
                result *= factor;
            return static_cast<int64_t>(result);
        }
        return base;
    }

    /// @brief Parse multiplicative operators `*`, `/`, and `%`.
    /// @param cur Active parser cursor.
    /// @return Evaluated product or quotient.
    inline int64_t parseBcMul(BcCursor& cur) noexcept
    {
        int64_t left = parseBcPow(cur);
        for (size_t i = 0U; i < kMaxProgScan && !cur.failed; ++i) {
            skipBcBlanks(cur);
            if (cur.pos >= kMaxProgScan)
                break;
            const char op = cur.src[cur.pos];
            if (op != '*' && op != '/' && op != '%')
                break;
            ++cur.pos;
            const int64_t right = parseBcPow(cur);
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
    /// @param cur Active parser cursor.
    /// @return Evaluated sum or difference.
    inline int64_t parseBcAdd(BcCursor& cur) noexcept
    {
        int64_t left = parseBcMul(cur);
        for (size_t i = 0U; i < kMaxProgScan && !cur.failed; ++i) {
            skipBcBlanks(cur);
            if (cur.pos >= kMaxProgScan)
                break;
            const char op = cur.src[cur.pos];
            if (op != '+' && op != '-')
                break;
            ++cur.pos;
            const int64_t right = parseBcMul(cur);
            if (op == '+')
                left = static_cast<int64_t>(static_cast<uint64_t>(left) + static_cast<uint64_t>(right));
            else
                left = static_cast<int64_t>(static_cast<uint64_t>(left) - static_cast<uint64_t>(right));
        }
        return left;
    }

    /// @brief Parse comparison operators `==`, `!=`, `<`, `<=`, `>`, and `>=`.
    /// @param cur Active parser cursor.
    /// @return Evaluated comparison value (`0` or `1`).
    inline int64_t parseBcCmp(BcCursor& cur) noexcept
    {
        int64_t left = parseBcAdd(cur);
        skipBcBlanks(cur);
        if (!cur.failed && cur.pos < kMaxProgScan) {
            const char c0 = cur.src[cur.pos];
            if (c0 == '\0')
                return left;
            const char c1 = (cur.pos + 1U < kMaxProgScan) ? cur.src[cur.pos + 1U] : '\0';
            if (c0 == '=' && c1 == '=') {
                cur.pos += 2U;
                left = (left == parseBcAdd(cur)) ? 1 : 0;
            } else if (c0 == '!' && c1 == '=') {
                cur.pos += 2U;
                left = (left != parseBcAdd(cur)) ? 1 : 0;
            } else if (c0 == '<' && c1 == '=') {
                cur.pos += 2U;
                left = (left <= parseBcAdd(cur)) ? 1 : 0;
            } else if (c0 == '>' && c1 == '=') {
                cur.pos += 2U;
                left = (left >= parseBcAdd(cur)) ? 1 : 0;
            } else if (c0 == '<') {
                ++cur.pos;
                left = (left < parseBcAdd(cur)) ? 1 : 0;
            } else if (c0 == '>') {
                ++cur.pos;
                left = (left > parseBcAdd(cur)) ? 1 : 0;
            }
        }
        return left;
    }

} // namespace prog_detail

/// @brief Split an `awk` input record into bounded field slices.
/// @param line Input record pointer.
/// @param len Length of `line` in bytes.
/// @param fs Single-character field separator when `defaultWhitespace` is false.
/// @param defaultWhitespace True to split on runs of spaces and tabs.
/// @param out Output field array.
/// @param maxFields Maximum number of fields to store.
/// @return Number of fields written into `out`.
inline size_t splitAwkFields(
    const char* line,
    size_t len,
    char fs,
    bool defaultWhitespace,
    AwkField* out,
    size_t maxFields) noexcept
{
    if (line == nullptr || out == nullptr || maxFields == 0U)
        return 0U;

    const size_t limit = len < kMaxProgScan ? len : kMaxProgScan;
    size_t i = 0U;
    size_t count = 0U;

    if (defaultWhitespace) {
        while (i < limit && count < maxFields) {
            while (i < limit && (line[i] == ' ' || line[i] == '\t'))
                ++i;
            if (i >= limit)
                break;
            const size_t start = i;
            while (i < limit && line[i] != ' ' && line[i] != '\t')
                ++i;
            out[count++] = AwkField { &line[start], i - start };
        }
        return count;
    }

    if (limit == 0U)
        return 0U;

    while (count < maxFields) {
        const size_t start = i;
        while (i < limit && line[i] != fs)
            ++i;
        out[count++] = AwkField { &line[start], i - start };
        if (i >= limit)
            break;
        ++i;
    }
    return count;
}

/// @brief Evaluate a bounded `bc` integer expression.
/// @param expr Null-terminated expression text.
/// @param outVal Computed value written on success.
/// @return True when evaluation succeeds with no trailing garbage.
inline bool evalBcIntegerExpr(const char* expr, int64_t& outVal) noexcept
{
    outVal = 0;
    if (expr == nullptr || expr[0] == '\0')
        return false;

    prog_detail::BcCursor cur { expr, 0U, 0, false };
    const int64_t val = prog_detail::parseBcCmp(cur);
    prog_detail::skipBcBlanks(cur);
    if (cur.failed || cur.pos >= kMaxProgScan || cur.src[cur.pos] != '\0')
        return false;
    outVal = val;
    return true;
}

/// @brief Parse a `printf` conversion specification starting at `%`.
/// @param fmt Null-terminated format string starting with `%`.
/// @param out Output descriptor populated on success.
/// @return True when a valid conversion specification is parsed.
inline bool parsePrintfSpec(const char* fmt, PrintfSpec& out) noexcept
{
    out = PrintfSpec { false, false, false, -1, -1, '\0', 0U };
    if (fmt == nullptr || fmt[0] != '%')
        return false;

    size_t i = 1U;
    while (i < 16U) {
        const char ch = fmt[i];
        if (ch == '-')
            out.leftAlign = true;
        else if (ch == '0')
            out.zeroPad = true;
        else if (ch == '+')
            out.plusSign = true;
        else
            break;
        ++i;
    }

    if (i < 32U && fmt[i] >= '0' && fmt[i] <= '9') {
        int w = 0;
        while (i < 32U && fmt[i] >= '0' && fmt[i] <= '9') {
            w = w * 10 + (fmt[i] - '0');
            if (w > 4096)
                return false;
            ++i;
        }
        out.width = w;
    }

    if (i < 32U && fmt[i] == '.') {
        ++i;
        int p = 0;
        while (i < 48U && fmt[i] >= '0' && fmt[i] <= '9') {
            p = p * 10 + (fmt[i] - '0');
            if (p > 4096)
                return false;
            ++i;
        }
        out.precision = p;
    }

    if (i >= 48U)
        return false;
    const char conv = fmt[i];
    switch (conv) {
    case '%':
    case 'c':
    case 's':
    case 'd':
    case 'i':
    case 'u':
    case 'o':
    case 'x':
    case 'X':
    case 'b':
        out.conv = conv;
        out.consumed = i + 1U;
        return true;
    default:
        return false;
    }
}

/// @brief Evaluate a POSIX `test` binary comparison operator.
/// @param lhs Left operand string.
/// @param op Binary operator string.
/// @param rhs Right operand string.
/// @param outResult Comparison result written on success.
/// @return True when the operator and operands are valid.
inline bool evalTestBinaryOp(const char* lhs, const char* op, const char* rhs, bool& outResult) noexcept
{
    outResult = false;
    if (lhs == nullptr || op == nullptr || rhs == nullptr)
        return false;

    if (prog_detail::progStrEq(op, "=", kMaxProgScan)) {
        outResult = prog_detail::progStrEq(lhs, rhs, kMaxProgScan);
        return true;
    }
    if (prog_detail::progStrEq(op, "!=", kMaxProgScan)) {
        outResult = !prog_detail::progStrEq(lhs, rhs, kMaxProgScan);
        return true;
    }

    int64_t a = 0;
    int64_t b = 0;
    if (!prog_detail::parseStrictInt64(lhs, a) || !prog_detail::parseStrictInt64(rhs, b))
        return false;

    if (prog_detail::progStrEq(op, "-eq", kMaxProgScan)) {
        outResult = (a == b);
        return true;
    }
    if (prog_detail::progStrEq(op, "-ne", kMaxProgScan)) {
        outResult = (a != b);
        return true;
    }
    if (prog_detail::progStrEq(op, "-lt", kMaxProgScan)) {
        outResult = (a < b);
        return true;
    }
    if (prog_detail::progStrEq(op, "-le", kMaxProgScan)) {
        outResult = (a <= b);
        return true;
    }
    if (prog_detail::progStrEq(op, "-gt", kMaxProgScan)) {
        outResult = (a > b);
        return true;
    }
    if (prog_detail::progStrEq(op, "-ge", kMaxProgScan)) {
        outResult = (a >= b);
        return true;
    }
    return false;
}

/// @brief Classify a `find` primary or logical operator token.
/// @param arg Null-terminated argument string.
/// @return Matching predicate classification enumerator.
inline FindPredKind classifyFindPredicate(const char* arg) noexcept
{
    if (arg == nullptr || arg[0] == '\0')
        return FindPredKind::Unknown;
    if (prog_detail::progStrEq(arg, "-name", kMaxProgScan))
        return FindPredKind::Name;
    if (prog_detail::progStrEq(arg, "-type", kMaxProgScan))
        return FindPredKind::Type;
    if (prog_detail::progStrEq(arg, "-size", kMaxProgScan))
        return FindPredKind::Size;
    if (prog_detail::progStrEq(arg, "-print", kMaxProgScan))
        return FindPredKind::Print;
    if (prog_detail::progStrEq(arg, "-print0", kMaxProgScan))
        return FindPredKind::Print0;
    if (prog_detail::progStrEq(arg, "-a", kMaxProgScan))
        return FindPredKind::And;
    if (prog_detail::progStrEq(arg, "-o", kMaxProgScan))
        return FindPredKind::Or;
    if (prog_detail::progStrEq(arg, "!", kMaxProgScan))
        return FindPredKind::Not;
    return FindPredKind::Unknown;
}

} // namespace victorios::xcu
