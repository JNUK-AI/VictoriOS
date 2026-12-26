#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_ALLOW_UNSIGNED_WRAP
#if defined(__clang__)
#define VICTORIOS_ALLOW_UNSIGNED_WRAP [[clang::no_sanitize("unsigned-integer-overflow")]]
#else
#define VICTORIOS_ALLOW_UNSIGNED_WRAP
#endif
#endif

namespace victorios::xcu {

/// @brief Maximum bytes scanned by bounded programmable utility helpers.
constexpr size_t kMaxProgScan = 256U;

/// @brief Maximum exponent allowed by bounded `bc` integer exponentiation.
constexpr int64_t kMaxBcExponent = 30;

/// @brief Maximum recursion depth for `bc` expression evaluation.
constexpr int kMaxBcDepth = 16;

/// @brief Field slice referencing an `awk` input record.
/// @satisfies POSIX-2024-XCU-BC
struct AwkField {
    /// @brief Pointer to the first byte of the field.
    const char* start;
    /// @brief Field length in bytes.
    size_t len;
};

/// @brief Parsed `printf` conversion specification.
/// @satisfies POSIX-2024-XCU-BC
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
/// @satisfies POSIX-2024-XCU-BC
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

/// @brief Input specification for splitting an `awk` record into fields.
/// @satisfies POSIX-2024-XCU-BC
struct AwkSplitRequest {
    /// @brief Input record pointer.
    const char* line;
    /// @brief Length of `line` in bytes.
    size_t len;
    /// @brief Single-character field separator when `defaultWhitespace` is false.
    char fs;
    /// @brief True to split on runs of spaces and tabs.
    bool defaultWhitespace;
};

/// @brief Internal helpers for bounded programmable utility parsers.
namespace detail {

/// @brief Compare two null-terminated strings within a fixed byte bound.
/// @param a First string pointer.
/// @param b Second string pointer.
/// @param limit Maximum bytes compared.
/// @return True when both strings match identically.
/// @satisfies POSIX-2024-XCU-BC
inline bool progStrEq(const char* a, const char* b, size_t limit) noexcept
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

/// @brief Consume an optional leading `+` or `-` sign.
/// @param text Null-terminated numeric string.
/// @param pos Current index advanced past the sign when present.
/// @param neg Output flag set true when `-` was consumed.
/// @satisfies POSIX-2024-XCU-BC
inline void parseOptionalSign(const char* text, size_t& pos, bool& neg) noexcept
{
    neg = false;
    if (text[pos] == '-') {
        neg = true;
        ++pos;
    } else if (text[pos] == '+') {
        ++pos;
    }
    // else: intentionally unhandled
}

/// @brief Parse a signed 64-bit decimal integer strictly.
/// @param text Null-terminated decimal string.
/// @param outVal Parsed integer value written on success.
/// @return True when the entire string is a valid signed integer.
/// @satisfies POSIX-2024-XCU-BC
VICTORIOS_ALLOW_UNSIGNED_WRAP
inline bool parseStrictInt64(const char* text, int64_t& outVal) noexcept
{
    outVal = 0;
    if ((text == nullptr) || (text[0] == '\0'))
        return false;
    size_t i = 0U;
    bool neg = false;
    parseOptionalSign(text, i, neg);
    if ((text[i] < '0') || (text[i] > '9'))
        return false;
    uint64_t acc         = 0U;
    const uint64_t limit = neg ? 9223372036854775808ULL : 9223372036854775807ULL;
    while ((i < 32U) && (text[i] >= '0') && (text[i] <= '9')) {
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
/// @satisfies POSIX-2024-XCU-BC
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
/// @satisfies POSIX-2024-XCU-BC
inline void skipBcBlanks(BcCursor& cur) noexcept
{
    for (size_t i = 0U; (i < kMaxProgScan) && (cur.pos < kMaxProgScan); ++i) {
        const char ch = cur.src[cur.pos];
        if ((ch != ' ') && (ch != '\t'))
            break;
        ++cur.pos;
    }
}

/// @brief Forward declaration for top-level comparison expression.
inline int64_t parseBcCmp(BcCursor& cur) noexcept;

/// @brief Parse a parenthesised `bc` subexpression starting at `(`.
/// @param cur Active parser cursor.
/// @return Evaluated inner value.
/// @satisfies POSIX-2024-XCU-BC
inline int64_t parseBcParen(BcCursor& cur) noexcept
{
    ++cur.pos;
    ++cur.depth;
    const int64_t val = parseBcCmp(cur);
    --cur.depth;
    skipBcBlanks(cur);
    if ((cur.pos >= kMaxProgScan) || (cur.src[cur.pos] != ')')) {
        cur.failed = true;
        return 0;
    }
    ++cur.pos;
    return val;
}

/// @brief Parse an unsigned decimal integer literal for `bc`.
/// @param cur Active parser cursor.
/// @return Evaluated integer literal value.
/// @satisfies POSIX-2024-XCU-DATE
inline int64_t parseBcDecimal(BcCursor& cur) noexcept
{
    uint64_t val = 0U;
    bool saw     = false;
    for (size_t i = 0U; (i < 32U) && (cur.pos < kMaxProgScan); ++i) {
        const char ch = cur.src[cur.pos];
        if ((ch < '0') || (ch > '9'))
            break;
        saw              = true;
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

/// @brief Parse a decimal literal or parenthesised subexpression.
/// @param cur Active parser cursor.
/// @return Evaluated primary value.
/// @satisfies POSIX-2024-XCU-DATE
VICTORIOS_ALLOW_UNSIGNED_WRAP
inline int64_t parseBcPrimary(BcCursor& cur) noexcept
{
    bool negate = false;
    int pushed  = 0;
    for (int step = 0; step <= kMaxBcDepth; ++step) {
        skipBcBlanks(cur);
        if (cur.failed || (cur.depth >= kMaxBcDepth) || (cur.pos >= kMaxProgScan)) {
            cur.failed = true;
            cur.depth -= pushed;
            return 0;
        }
        if (cur.src[cur.pos] != '-')
            break;
        ++cur.pos;
        ++cur.depth;
        ++pushed;
        negate = !negate;
    }
    const int64_t val = (cur.src[cur.pos] == '(') ? parseBcParen(cur) : parseBcDecimal(cur);
    cur.depth -= pushed;
    return negate ? static_cast<int64_t>(0ULL - static_cast<uint64_t>(val)) : val;
}

/// @brief Parse right-associative integer exponentiation `^`.
/// @param cur Active parser cursor.
/// @return Evaluated power value.
/// @satisfies POSIX-2024-XCU-DATE
inline int64_t parseBcPow(BcCursor& cur) noexcept
{
    int64_t base = parseBcPrimary(cur);
    skipBcBlanks(cur);
    if (!cur.failed && (cur.pos < kMaxProgScan) && (cur.src[cur.pos] == '^')) {
        ++cur.pos;
        const int64_t exp = parseBcPrimary(cur);
        if (cur.failed || (exp < 0) || (exp > kMaxBcExponent)) {
            cur.failed = true;
            return 0;
        }
        uint64_t result       = 1U;
        const uint64_t factor = static_cast<uint64_t>(base);
        for (int64_t i = 0; i < exp; ++i)
            result *= factor;
        return static_cast<int64_t>(result);
    }
    return base;
}

/// @brief Apply one multiplicative `bc` operator (`*`, `/`, or `%`).
/// @param op Operator character.
/// @param left Left-hand operand.
/// @param right Right-hand operand.
/// @param cur Parser cursor marked failed on divide-by-zero or overflow.
/// @return Evaluated result, or zero on error.
/// @satisfies POSIX-2024-XCU-DATE
inline int64_t applyBcMulOp(char op, int64_t left, int64_t right, BcCursor& cur) noexcept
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
/// @param cur Active parser cursor.
/// @return Evaluated product or quotient.
/// @satisfies POSIX-2024-XCU-DATE
inline int64_t parseBcMul(BcCursor& cur) noexcept
{
    int64_t left = parseBcPow(cur);
    for (size_t i = 0U; (i < kMaxProgScan) && !cur.failed; ++i) {
        skipBcBlanks(cur);
        if (cur.pos >= kMaxProgScan)
            break;
        const char op = cur.src[cur.pos];
        if ((op != '*') && (op != '/') && (op != '%'))
            break;
        ++cur.pos;
        const int64_t right = parseBcPow(cur);
        if (cur.failed)
            return 0;
        left = applyBcMulOp(op, left, right, cur);
    }
    return left;
}

/// @brief Parse additive operators `+` and `-`.
/// @param cur Active parser cursor.
/// @return Evaluated sum or difference.
/// @satisfies POSIX-2024-XCU-DATE
VICTORIOS_ALLOW_UNSIGNED_WRAP
inline int64_t parseBcAdd(BcCursor& cur) noexcept
{
    int64_t left = parseBcMul(cur);
    for (size_t i = 0U; (i < kMaxProgScan) && !cur.failed; ++i) {
        skipBcBlanks(cur);
        if (cur.pos >= kMaxProgScan)
            break;
        const char op = cur.src[cur.pos];
        if ((op != '+') && (op != '-'))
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

/// @brief Match a `bc` comparison operator token at the cursor.
/// @param cur Active parser cursor advanced past the operator on match.
/// @param outOp Operator code (`0..5` for `==`, `!=`, `<=`, `>=`, `<`, `>`).
/// @return True when a comparison operator was matched.
/// @satisfies POSIX-2024-XCU-DATE
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates cur through pointer, reference, or compound operator
inline bool matchBcCmpOp(BcCursor& cur, uint8_t& outOp) noexcept
{
    /// @brief Table entry for one `bc` comparison operator.
    struct CmpEntry {
        /// @brief First operator byte.
        char c0;
        /// @brief Second operator byte, or null for single-byte operators.
        char c1;
        /// @brief Operator code.
        uint8_t op;
    };
    static constexpr CmpEntry kOps[] = { { '=', '=', 0U }, { '!', '=', 1U }, { '<', '=', 2U }, { '>', '=', 3U },
        { '<', '\0', 4U }, { '>', '\0', 5U } };
    const char c0                    = cur.src[cur.pos];
    const char c1                    = (cur.pos + 1U < kMaxProgScan) ? cur.src[cur.pos + 1U] : '\0';
    for (const CmpEntry& entry : kOps) {
        if ((entry.c0 == c0) && ((entry.c1 == '\0') || (entry.c1 == c1))) {
            cur.pos += (entry.c1 == '\0') ? 1U : 2U;
            outOp = entry.op;
            return true;
        }
    }
    return false;
}

/// @brief Evaluate one `bc` comparison operator code.
/// @param op Operator code from `matchBcCmpOp`.
/// @param lhs Left-hand integer operand.
/// @param rhs Right-hand integer operand.
/// @return `1` when true, or `0` when false.
/// @satisfies POSIX-2024-XCU-DATE
inline int64_t evalBcCmpOp(uint8_t op, int64_t lhs, int64_t rhs) noexcept
{
    if (op == 0U)
        return (lhs == rhs) ? 1 : 0;
    if (op == 1U)
        return (lhs != rhs) ? 1 : 0;
    if (op == 2U)
        return (lhs <= rhs) ? 1 : 0;
    if (op == 3U)
        return (lhs >= rhs) ? 1 : 0;
    if (op == 4U)
        return (lhs < rhs) ? 1 : 0;
    return (lhs > rhs) ? 1 : 0;
}

/// @brief Parse comparison operators `==`, `!=`, `<`, `<=`, `>`, and `>=`.
/// @param cur Active parser cursor.
/// @return Evaluated comparison value (`0` or `1`).
/// @satisfies POSIX-2024-XCU-DATE
inline int64_t parseBcCmp(BcCursor& cur) noexcept
{
    const int64_t left = parseBcAdd(cur);
    skipBcBlanks(cur);
    if (cur.failed || (cur.pos >= kMaxProgScan) || (cur.src[cur.pos] == '\0'))
        return left;
    uint8_t op = 0U;
    if (!matchBcCmpOp(cur, op))
        return left;
    return evalBcCmpOp(op, left, parseBcAdd(cur));
}

/// @brief Split an `awk` record on runs of spaces and tabs.
/// @param line Input record pointer.
/// @param limit Bounded record length.
/// @param out Output field array.
/// @param maxFields Capacity of `out`.
/// @return Number of fields stored in `out`.
/// @satisfies POSIX-2024-XCU-DATE
inline size_t splitAwkWhitespace(const char* line, size_t limit, AwkField* out, size_t maxFields) noexcept
{
    size_t i     = 0U;
    size_t count = 0U;
    while ((i < limit) && (count < maxFields)) {
        while ((i < limit) && ((line[i] == ' ') || (line[i] == '\t')))
            ++i;
        if (i >= limit)
            break;
        const size_t start = i;
        while ((i < limit) && (line[i] != ' ') && (line[i] != '\t'))
            ++i;
        out[count++] = AwkField { &line[start], i - start };
    }
    return count;
}

/// @brief Split an `awk` record on a single explicit delimiter character.
/// @param req Split request specifying line, length, and separator.
/// @param out Output field array.
/// @param maxFields Capacity of `out`.
/// @return Number of fields stored in `out`.
/// @satisfies POSIX-2024-XCU-DF
inline size_t splitAwkDelim(const AwkSplitRequest& req, AwkField* out, size_t maxFields) noexcept
{
    const size_t limit = req.len < kMaxProgScan ? req.len : kMaxProgScan;
    if (limit == 0U)
        return 0U;
    size_t i     = 0U;
    size_t count = 0U;
    while (count < maxFields) {
        const size_t start = i;
        while ((i < limit) && (req.line[i] != req.fs))
            ++i;
        out[count++] = AwkField { &req.line[start], i - start };
        if (i >= limit)
            break;
        ++i;
    }
    return count;
}

/// @brief Parse leading `printf` flag characters (`-`, `0`, `+`).
/// @param fmt Format string starting with `%`.
/// @param pos Current offset updated past flags.
/// @param out Descriptor flags updated in place.
/// @satisfies POSIX-2024-XCU-DF
inline void parsePrintfFlags(const char* fmt, size_t& pos, PrintfSpec& out) noexcept
{
    while (pos < 16U) {
        const char ch = fmt[pos];
        if (ch == '-')
            out.leftAlign = true;
        else if (ch == '0')
            out.zeroPad = true;
        else if (ch == '+')
            out.plusSign = true;
        else
            break;
        ++pos;
    }
}

/// @brief Parse a bounded non-negative `printf` width or precision integer.
/// @param fmt Format string.
/// @param pos Current offset updated past digits.
/// @param maxPos Upper scan bound.
/// @param outVal Parsed integer written on success.
/// @return False when the parsed value exceeds `4096`.
/// @satisfies POSIX-2024-XCU-DF
inline bool parsePrintfNumber(const char* fmt, size_t& pos, size_t maxPos, int& outVal) noexcept
{
    int value = 0;
    while ((pos < maxPos) && (fmt[pos] >= '0') && (fmt[pos] <= '9')) {
        value = value * 10 + (fmt[pos] - '0');
        if (value > 4096)
            return false;
        ++pos;
    }
    outVal = value;
    return true;
}

/// @brief Check whether a character is a supported `printf` conversion specifier.
/// @param conv Candidate conversion character.
/// @return True when `conv` is recognised.
/// @satisfies POSIX-2024-XCU-DF
inline bool isPrintfConvChar(char conv) noexcept
{
    static constexpr char kConvs[] = "%csdiuoxXb";
    for (size_t i = 0U; i < sizeof(kConvs) - 1U; ++i) {
        if (kConvs[i] == conv)
            return true;
    }
    return false;
}

/// @brief Evaluate an integer comparison operator for POSIX `test`.
/// @param op Null-terminated integer operator string (`-eq`, `-ne`, `-lt`, `-le`, `-gt`, `-ge`).
/// @param a Left integer operand.
/// @param b Right integer operand.
/// @param outResult Comparison result written on success.
/// @return True when `op` is a recognised integer comparison operator.
/// @satisfies POSIX-2024-XCU-DF
inline bool evalTestIntOp(const char* op, int64_t a, int64_t b, bool& outResult) noexcept
{
    if (progStrEq(op, "-eq", kMaxProgScan)) {
        outResult = (a == b);
        return true;
    }
    if (progStrEq(op, "-ne", kMaxProgScan)) {
        outResult = (a != b);
        return true;
    }
    if (progStrEq(op, "-lt", kMaxProgScan)) {
        outResult = (a < b);
        return true;
    }
    if (progStrEq(op, "-le", kMaxProgScan)) {
        outResult = (a <= b);
        return true;
    }
    if (progStrEq(op, "-gt", kMaxProgScan)) {
        outResult = (a > b);
        return true;
    }
    if (progStrEq(op, "-ge", kMaxProgScan)) {
        outResult = (a >= b);
        return true;
    }
    return false;
}

} // namespace detail

/// @brief Split an `awk` input record into bounded field slices.
/// @param req Input record and field separator specification.
/// @param out Output field array.
/// @param maxFields Maximum number of fields to store.
/// @return Number of fields written into `out`.
/// @satisfies POSIX-2024-XCU-DF
inline size_t splitAwkFields(const AwkSplitRequest& req, AwkField* out, size_t maxFields) noexcept
{
    if ((req.line == nullptr) || (out == nullptr) || (maxFields == 0U))
        return 0U;
    if (req.defaultWhitespace) {
        const size_t limit = req.len < kMaxProgScan ? req.len : kMaxProgScan;
        return detail::splitAwkWhitespace(req.line, limit, out, maxFields);
    }
    return detail::splitAwkDelim(req, out, maxFields);
}

/// @brief Evaluate a bounded `bc` integer expression.
/// @param expr Null-terminated expression text.
/// @param outVal Computed value written on success.
/// @return True when evaluation succeeds with no trailing garbage.
/// @satisfies POSIX-2024-XCU-DF
inline bool evalBcIntegerExpr(const char* expr, int64_t& outVal) noexcept
{
    outVal = 0;
    if ((expr == nullptr) || (expr[0] == '\0'))
        return false;

    detail::BcCursor cur { expr, 0U, 0, false };
    const int64_t val = detail::parseBcCmp(cur);
    detail::skipBcBlanks(cur);
    if (cur.failed || (cur.pos >= kMaxProgScan) || (cur.src[cur.pos] != '\0'))
        return false;
    outVal = val;
    return true;
}

/// @brief Parse a `printf` conversion specification starting at `%`.
/// @param fmt Null-terminated format string starting with `%`.
/// @param out Output descriptor populated on success.
/// @return True when a valid conversion specification is parsed.
/// @satisfies POSIX-2024-XCU-DF
inline bool parsePrintfSpec(const char* fmt, PrintfSpec& out) noexcept
{
    out = PrintfSpec { false, false, false, -1, -1, '\0', 0U };
    if ((fmt == nullptr) || (fmt[0] != '%'))
        return false;

    size_t i = 1U;
    detail::parsePrintfFlags(fmt, i, out);

    if ((i < 32U) && (fmt[i] >= '0') && (fmt[i] <= '9')) {
        if (!detail::parsePrintfNumber(fmt, i, 32U, out.width))
            return false;
    }
    if ((i < 32U) && (fmt[i] == '.')) {
        ++i;
        if (!detail::parsePrintfNumber(fmt, i, 48U, out.precision))
            return false;
    }
    if ((i >= 48U) || !detail::isPrintfConvChar(fmt[i]))
        return false;
    out.conv     = fmt[i];
    out.consumed = i + 1U;
    return true;
}

/// @brief Evaluate a POSIX `test` binary comparison operator.
/// @param lhs Left operand string.
/// @param op Binary operator string.
/// @param rhs Right operand string.
/// @param outResult Comparison result written on success.
/// @return True when the operator and operands are valid.
/// @satisfies POSIX-2024-XCU-DF
inline bool evalTestBinaryOp(const char* lhs, const char* op, const char* rhs, bool& outResult) noexcept
{
    outResult = false;
    if ((lhs == nullptr) || (op == nullptr) || (rhs == nullptr))
        return false;

    if (detail::progStrEq(op, "=", kMaxProgScan)) {
        outResult = detail::progStrEq(lhs, rhs, kMaxProgScan);
        return true;
    }
    if (detail::progStrEq(op, "!=", kMaxProgScan)) {
        outResult = !detail::progStrEq(lhs, rhs, kMaxProgScan);
        return true;
    }

    int64_t a = 0;
    int64_t b = 0;
    if (!detail::parseStrictInt64(lhs, a) || !detail::parseStrictInt64(rhs, b))
        return false;
    return detail::evalTestIntOp(op, a, b, outResult);
}

/// @brief Classify a `find` primary or logical operator token.
/// @param arg Null-terminated argument string.
/// @return Matching predicate classification enumerator.
/// @satisfies POSIX-2024-XCU-DF
inline FindPredKind classifyFindPredicate(const char* arg) noexcept
{
    if ((arg == nullptr) || (arg[0] == '\0'))
        return FindPredKind::Unknown;
    if (detail::progStrEq(arg, "-name", kMaxProgScan))
        return FindPredKind::Name;
    if (detail::progStrEq(arg, "-type", kMaxProgScan))
        return FindPredKind::Type;
    if (detail::progStrEq(arg, "-size", kMaxProgScan))
        return FindPredKind::Size;
    if (detail::progStrEq(arg, "-print", kMaxProgScan))
        return FindPredKind::Print;
    if (detail::progStrEq(arg, "-print0", kMaxProgScan))
        return FindPredKind::Print0;
    if (detail::progStrEq(arg, "-a", kMaxProgScan))
        return FindPredKind::And;
    if (detail::progStrEq(arg, "-o", kMaxProgScan))
        return FindPredKind::Or;
    if (detail::progStrEq(arg, "!", kMaxProgScan))
        return FindPredKind::Not;
    return FindPredKind::Unknown;
}

} // namespace victorios::xcu
