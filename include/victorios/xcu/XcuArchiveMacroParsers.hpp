#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Sovereign `m4` macro expression and `pax` archive header parsers.
namespace victorios::xcu {

/// @brief Pattern substitution specification for `pax -s`.
/// @satisfies POSIX-2024-XCU-M4-01
struct PaxSubstSpec {
    /// @brief Input pathname.
    const char* path;
    /// @brief Literal substring pattern to match.
    const char* pat;
    /// @brief Replacement string.
    const char* rep;
    /// @brief Replace all non-overlapping matches when true.
    bool global;
};

/// @brief Shared low-level scanning helpers for `XCU` parsers.
namespace detail {

/// @brief Test whether `c` is an ASCII decimal digit.
/// @param c Byte value to classify.
/// @return True for `'0'..'9'`.
/// @satisfies POSIX-2024-XCU-M4-01
inline constexpr bool isDigit(char c) noexcept
{
    return (c >= '0') && (c <= '9');
}

/// @brief Test whether `c` is ASCII space or horizontal tab.
/// @param c Byte value to classify.
/// @return True for space or `0x09` tab.
/// @satisfies POSIX-2024-XCU-M4-01
inline constexpr bool isBlank(char c) noexcept
{
    return (c == ' ') || (c == '\t');
}

/// @brief Return bounded length of `s` up to `limit` bytes.
/// @param s Null-terminated string pointer.
/// @param limit Maximum bytes to scan.
/// @return Byte count before null or `limit`.
/// @satisfies POSIX-2024-XCU-M4-01
inline constexpr size_t boundedLen(const char* s, size_t limit) noexcept
{
    if (s == nullptr)
        return 0U;
    size_t n = 0U;
    while ((n < limit) && (s[n] != '\0'))
        ++n;
    return n;
}

/// @brief Parse a non-negative integer bounded by `maxVal`.
/// @param p Cursor advanced past parsed digits.
/// @param end Exclusive end pointer of buffer.
/// @param outVal Parsed integer result.
/// @return True when at least one digit was parsed.
/// @satisfies POSIX-2024-XCU-M4-01
inline constexpr bool parseUint(const char*& p, const char* end, size_t& outVal) noexcept
{
    size_t val    = 0U;
    size_t digits = 0U;
    while ((p < end) && isDigit(*p) && (digits < 16U)) {
        val = val * 10U + static_cast<size_t>(*p - '0');
        ++p;
        ++digits;
    }
    if (digits == 0U)
        return false;
    outVal = val;
    return true;
}

/// @brief Test whether `pat` occurs literally at `text[pos]`.
/// @param text Input string buffer.
/// @param pos Starting byte offset in `text`.
/// @param textLen Byte length of `text`.
/// @param pat Pattern bytes to match.
/// @param patLen Byte length of `pat`.
/// @return True when `pat` matches completely at `pos`.
/// @satisfies POSIX-2024-XCU-M4-01
inline bool matchLiteralAt(const char* text, size_t pos, size_t textLen, const char* pat, size_t patLen) noexcept
{
    if (pos + patLen > textLen)
        return false;
    for (size_t j = 0U; j < patLen; ++j) {
        if (text[pos + j] != pat[j])
            return false;
    }
    return true;
}

/// @brief Copy up to `outCap - 1` bytes from `src` into `out` with null termination.
/// @param src Input byte slice.
/// @param srcLen Byte length of `src`.
/// @param out Destination buffer.
/// @param outCap Destination capacity in bytes.
/// @satisfies POSIX-2024-XCU-M4-01
inline void copyBoundedSlice(const char* src, size_t srcLen, char* out, size_t outCap) noexcept
{
    const size_t copy = srcLen < outCap - 1U ? srcLen : outCap - 1U;
    for (size_t i = 0U; i < copy; ++i)
        out[i] = src[i];
    out[copy] = '\0';
}

} // namespace detail

/// @brief Bounded recursive-descent state for `m4` `eval()` expressions.
/// @satisfies POSIX-2024-XCU-M4-01
class M4ExprParser {
public:
    /// @brief Construct a parser over null-terminated expression `expr`.
    /// @param expr Input expression string.
    explicit constexpr M4ExprParser(const char* expr) noexcept
        : m_p(expr)
        , m_end(expr != nullptr ? expr + detail::boundedLen(expr, 512U) : nullptr)
    {
    }

    /// @brief Evaluate full expression and verify no trailing garbage remains.
    /// @param outVal Evaluated signed 64-bit integer result.
    /// @return True on valid expression syntax and defined arithmetic.
    bool evaluate(int64_t& outVal) noexcept
    {
        if (m_p == nullptr)
            return false;
        int64_t v = 0;
        if (!parseOr(v, 0))
            return false;
        skipSpaces();
        if (m_p != m_end)
            return false;
        outVal = v;
        return true;
    }

private:
    /// @brief Advance cursor past ASCII whitespace.
    void skipSpaces() noexcept
    {
        while ((m_p < m_end) && ((*m_p == ' ') || (*m_p == '\t') || (*m_p == '\n') || (*m_p == '\r')))
            ++m_p;
    }

    /// @brief Parse logical disjunction (`||`) expressions.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parseOr(int64_t& out, int depth) noexcept
    {
        if ((depth > 24) || !parseAnd(out, depth + 1))
            return false;
        for (int i = 0; i < 64; ++i) {
            skipSpaces();
            if ((m_end - m_p >= 2) && (m_p[0] == '|') && (m_p[1] == '|')) {
                m_p += 2;
                int64_t rhs = 0;
                if (!parseAnd(rhs, depth + 1))
                    return false;
                out = ((out != 0) || (rhs != 0)) ? 1 : 0;
            } else {
                break;
            }
        }
        return true;
    }

    /// @brief Parse logical conjunction (`&&`) expressions.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parseAnd(int64_t& out, int depth) noexcept
    {
        if ((depth > 24) || !parseEquality(out, depth + 1))
            return false;
        for (int i = 0; i < 64; ++i) {
            skipSpaces();
            if ((m_end - m_p >= 2) && (m_p[0] == '&') && (m_p[1] == '&')) {
                m_p += 2;
                int64_t rhs = 0;
                if (!parseEquality(rhs, depth + 1))
                    return false;
                out = ((out != 0) && (rhs != 0)) ? 1 : 0;
            } else {
                break;
            }
        }
        return true;
    }

    /// @brief Consume a two-character operator at the current cursor.
    /// @param a First expected byte.
    /// @param b Second expected byte.
    /// @return True when both bytes matched and were consumed.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool consumeTwo(char a, char b) noexcept
    {
        if ((m_end - m_p >= 2) && (m_p[0] == a) && (m_p[1] == b)) {
            m_p += 2;
            return true;
        }
        return false;
    }

    /// @brief Parse equality (`==`, `!=`) expressions.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parseEquality(int64_t& out, int depth) noexcept
    {
        if ((depth > 24) || !parseRel(out, depth + 1))
            return false;
        for (int i = 0; i < 64; ++i) {
            skipSpaces();
            const bool isEq = consumeTwo('=', '=');
            const bool isNe = !isEq && consumeTwo('!', '=');
            if (!isEq && !isNe)
                break;
            int64_t rhs = 0;
            if (!parseRel(rhs, depth + 1))
                return false;
            out = (isEq ? (out == rhs) : (out != rhs)) ? 1 : 0;
        }
        return true;
    }

    /// @brief Match and consume a relational operator (`<=`, `>=`, `<`, or `>`).
    /// @param outOp Operator code (`0..3`) written on match.
    /// @return True when a relational operator was consumed.
    bool consumeRelOp(uint8_t& outOp) noexcept
    {
        if (consumeTwo('<', '=')) {
            outOp = 0U;
            return true;
        }
        if (consumeTwo('>', '=')) {
            outOp = 1U;
            return true;
        }
        if ((m_p < m_end) && (*m_p == '<')) {
            ++m_p;
            outOp = 2U;
            return true;
        }
        if ((m_p < m_end) && (*m_p == '>')) {
            ++m_p;
            outOp = 3U;
            return true;
        }
        return false;
    }

    /// @brief Evaluate one relational operator code against two operands.
    /// @param op Operator code from `consumeRelOp`.
    /// @param lhs Left-hand operand.
    /// @param rhs Right-hand operand.
    /// @return `1` when true, or `0` when false.
    static constexpr int64_t evalRelOp(uint8_t op, int64_t lhs, int64_t rhs) noexcept
    {
        if (op == 0U)
            return (lhs <= rhs) ? 1 : 0;
        if (op == 1U)
            return (lhs >= rhs) ? 1 : 0;
        if (op == 2U)
            return (lhs < rhs) ? 1 : 0;
        return (lhs > rhs) ? 1 : 0;
    }

    /// @brief Parse relational (`<`, `<=`, `>`, `>=`) expressions.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parseRel(int64_t& out, int depth) noexcept
    {
        if ((depth > 24) || !parseAdd(out, depth + 1))
            return false;
        for (int i = 0; i < 64; ++i) {
            skipSpaces();
            uint8_t op = 0U;
            if (!consumeRelOp(op))
                break;
            int64_t rhs = 0;
            if (!parseAdd(rhs, depth + 1))
                return false;
            out = evalRelOp(op, out, rhs);
        }
        return true;
    }

    /// @brief Parse additive (`+`, `-`) expressions.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parseAdd(int64_t& out, int depth) noexcept
    {
        if ((depth > 24) || !parseMul(out, depth + 1))
            return false;
        for (int i = 0; i < 64; ++i) {
            skipSpaces();
            if ((m_p < m_end) && ((*m_p == '+') || (*m_p == '-'))) {
                const char op = *m_p++;
                int64_t rhs   = 0;
                if (!parseMul(rhs, depth + 1))
                    return false;
                if (op == '+') {
                    if (__builtin_add_overflow(out, rhs, &out))
                        return false;
                } else if (__builtin_sub_overflow(out, rhs, &out)) {
                    return false;
                }
            } else {
                break;
            }
        }
        return true;
    }

    /// @brief Apply one multiplicative operator (`*`, `/`, or `%`).
    /// @param op Operator character.
    /// @param out Accumulator updated in place.
    /// @param rhs Right-hand operand.
    /// @return False on division or modulo by zero.
    static constexpr bool applyMulOp(char op, int64_t& out, int64_t rhs) noexcept
    {
        if (op == '*')
            return !__builtin_mul_overflow(out, rhs, &out);
        if ((rhs == 0) || ((out == INT64_MIN) && (rhs == -1)))
            return false;
        out = (op == '/') ? (out / rhs) : (out % rhs);
        return true;
    }

    /// @brief Parse multiplicative (`*`, `/`, `%`) expressions.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parseMul(int64_t& out, int depth) noexcept
    {
        if ((depth > 24) || !parseUnary(out, depth + 1))
            return false;
        for (int i = 0; i < 64; ++i) {
            skipSpaces();
            if ((m_p >= m_end) || ((*m_p != '*') && (*m_p != '/') && (*m_p != '%')))
                break;
            const char op = *m_p++;
            int64_t rhs   = 0;
            if (!parseUnary(rhs, depth + 1) || !applyMulOp(op, out, rhs))
                return false;
        }
        return true;
    }

    /// @brief Parse unary (`+`, `-`, `!`) or primary expressions.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parseUnary(int64_t& out, int depth) noexcept
    {
        if (depth > 24)
            return false;
        skipSpaces();
        if ((m_p < m_end) && (*m_p == '+')) {
            ++m_p;
            return parseUnary(out, depth + 1);
        }
        if ((m_p < m_end) && (*m_p == '-')) {
            ++m_p;
            int64_t v = 0;
            if (!parseUnary(v, depth + 1))
                return false;
            if (v == INT64_MIN)
                return false;
            out = -v;
            return true;
        }
        if ((m_p < m_end) && (*m_p == '!')) {
            ++m_p;
            int64_t v = 0;
            if (!parseUnary(v, depth + 1))
                return false;
            out = (v == 0) ? 1 : 0;
            return true;
        }
        return parsePrimary(out, depth + 1);
    }

    /// @brief Convert one digit character in `base` to its numeric value.
    /// @param c Candidate digit byte.
    /// @param base Numeric base (`8`, `10`, or `16`).
    /// @return Digit value, or `-1` when invalid for `base`.
    static constexpr int digitValue(char c, int base) noexcept
    {
        int d = -1;
        if ((c >= '0') && (c <= '9'))
            d = c - '0';
        else if ((c >= 'a') && (c <= 'f'))
            d = 10 + (c - 'a');
        else if ((c >= 'A') && (c <= 'F'))
            d = 10 + (c - 'A');
        return ((d >= 0) && (d < base)) ? d : -1;
    }

    /// @brief Detect and consume a leading `0x`, `0X`, or `0` base prefix.
    /// @return Detected numeric base (`8`, `10`, or `16`).
    int detectIntBase() noexcept
    {
        if ((*m_p == '0') && (m_end - m_p >= 2) && ((m_p[1] == 'x') || (m_p[1] == 'X'))) {
            m_p += 2;
            return 16;
        }
        // else: intentionally unhandled
        if ((*m_p == '0') && (m_end - m_p >= 2) && detail::isDigit(m_p[1])) {
            ++m_p;
            return 8;
        }
        return 10;
    }

    /// @brief Parse a parenthesised `m4` subexpression starting at `(`.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parseParen(int64_t& out, int depth) noexcept
    {
        ++m_p;
        if (!parseOr(out, depth + 1))
            return false;
        skipSpaces();
        if ((m_p >= m_end) || (*m_p != ')'))
            return false;
        ++m_p;
        return true;
    }

    /// @brief Parse parenthesised expressions or decimal/octal/hex literals.
    /// @param out Output value.
    /// @param depth Current recursion depth.
    /// @return True on success.
    bool parsePrimary(int64_t& out, int depth) noexcept
    {
        if (depth > 24)
            return false;
        skipSpaces();
        if (m_p >= m_end)
            return false;
        if (*m_p == '(')
            return parseParen(out, depth);
        if (!detail::isDigit(*m_p))
            return false;

        const int base = detectIntBase();
        int64_t val    = 0;
        int digits     = 0;
        while ((m_p < m_end) && (digits < 32)) {
            const int d = digitValue(*m_p, base);
            if (d < 0)
                break;
            if (__builtin_mul_overflow(val, static_cast<int64_t>(base), &val)
                || __builtin_add_overflow(val, static_cast<int64_t>(d), &val))
                return false;
            ++m_p;
            ++digits;
        }
        if (digits == 0)
            return false;
        out = val;
        return true;
    }

    /// @brief Current parser cursor.
    const char* m_p;
    /// @brief Exclusive end pointer of input buffer.
    const char* m_end;
};

/// @brief Evaluate an `m4` integer expression with bounded recursion.
/// @param expr Null-terminated expression string.
/// @param outVal Output signed 64-bit integer result.
/// @return True when evaluation succeeds without syntax error or zero division.
/// @satisfies POSIX-2024-XCU-M4-01
inline bool evalM4Expr(const char* expr, int64_t& outVal) noexcept
{
    M4ExprParser parser(expr);
    return parser.evaluate(outVal);
}

/// @brief Perform `m4` `translit(str, from, to)` character translation.
/// @param str Source string.
/// @param from Characters to replace or delete.
/// @param to Replacement characters (shorter deletes trailing `from` entries).
/// @param out Output buffer.
/// @param outCap Capacity of `out` including trailing null byte.
/// @return Number of characters written excluding trailing null.
/// @satisfies POSIX-2024-XCU-M4-01
inline size_t translitM4(const char* str, const char* from, const char* to, char* out, size_t outCap) noexcept
{
    if ((out == nullptr) || (outCap == 0U))
        return 0U;
    out[0] = '\0';
    if (str == nullptr)
        return 0U;
    const size_t fromLen = detail::boundedLen(from, 256U);
    const size_t toLen   = detail::boundedLen(to, 256U);
    size_t w             = 0U;
    for (size_t i = 0U; (i < 1024U) && (str[i] != '\0') && (w + 1U < outCap); ++i) {
        const char c = str[i];
        bool found   = false;
        for (size_t j = 0U; j < fromLen; ++j) {
            if (from[j] == c) {
                found = true;
                if (j < toLen)
                    out[w++] = to[j];
                break;
            }
        }
        if (!found)
            out[w++] = c;
    }
    out[w] = '\0';
    return w;
}

/// @brief Extract a substring for `m4` `substr(str, start, len)`.
/// @param str Source string.
/// @param start Zero-based start index.
/// @param maxLen Maximum characters to copy (negative copies to end).
/// @param out Output buffer.
/// @param outCap Capacity of `out` including trailing null byte.
/// @return Number of characters written excluding trailing null.
/// @satisfies POSIX-2024-XCU-PAX-01
inline size_t substrM4(const char* str, int start, int maxLen, char* out, size_t outCap) noexcept
{
    if ((out == nullptr) || (outCap == 0U))
        return 0U;
    out[0] = '\0';
    if ((str == nullptr) || (start < 0))
        return 0U;
    const size_t len   = detail::boundedLen(str, 1024U);
    const size_t begin = static_cast<size_t>(start);
    if (begin >= len)
        return 0U;
    size_t avail = len - begin;
    if ((maxLen >= 0) && (static_cast<size_t>(maxLen) < avail))
        avail = static_cast<size_t>(maxLen);
    if (avail >= outCap)
        avail = outCap - 1U;
    for (size_t i = 0U; i < avail; ++i)
        out[i] = str[begin + i];
    out[avail] = '\0';
    return avail;
}

/// @brief Compute unsigned `USTAR` 512-byte header checksum.
/// @param hdr512 Pointer to 512-byte header block.
/// @return Unsigned sum treating checksum bytes `148..155` as ASCII spaces.
/// @satisfies POSIX-2024-XCU-PAX-01
inline uint32_t computeUstarChecksum(const uint8_t* hdr512) noexcept
{
    if (hdr512 == nullptr)
        return 0U;
    uint32_t sum = 0U;
    for (size_t i = 0U; i < 512U; ++i)
        sum += ((i >= 148U) && (i < 156U)) ? static_cast<uint32_t>(' ') : static_cast<uint32_t>(hdr512[i]);
    return sum;
}

/// @brief Parse an ASCII octal header field from a `USTAR` block.
/// @param field Pointer to field bytes.
/// @param len Field length in bytes.
/// @param outVal Output parsed value.
/// @return True when field contains valid octal digits.
/// @satisfies POSIX-2024-XCU-PAX-01
inline bool parseOctalField(const char* field, size_t len, uint64_t& outVal) noexcept
{
    outVal = 0ULL;
    if ((field == nullptr) || (len == 0U) || (len > 32U))
        return false;
    size_t i = 0U;
    while ((i < len) && ((field[i] == ' ') || (field[i] == '\0')))
        ++i;
    if (i == len)
        return true;
    uint64_t val  = 0ULL;
    size_t digits = 0U;
    while ((i < len) && (field[i] >= '0') && (field[i] <= '7')) {
        val = (val << 3U) | static_cast<uint64_t>(field[i] - '0');
        ++i;
        ++digits;
    }
    if (digits == 0U)
        return false;
    outVal = val;
    return true;
}

/// @brief Format an integer into a zero-padded `USTAR` octal field.
/// @param field Destination field buffer.
/// @param len Field length in bytes (must be at least 2).
/// @param val Value to encode.
/// @return True when `val` fits in `len - 1` octal digits.
/// @satisfies POSIX-2024-XCU-PAX-01
inline bool formatOctalField(char* field, size_t len, uint64_t val) noexcept
{
    if ((field == nullptr) || (len < 2U) || (len > 32U))
        return false;
    field[len - 1U] = '\0';
    for (size_t i = len - 1U; i > 0U; --i) {
        field[i - 1U] = static_cast<char>(static_cast<unsigned long long>('0') + (val & 7ULL));
        val >>= 3U;
    }
    return val == 0ULL;
}

/// @brief Apply literal `pax -s /old/new/[g]` pathname substitution.
/// @param spec Substitution request containing input path, pattern, replacement, and global flag.
/// @param out Output pathname buffer.
/// @param outCap Output capacity including trailing null.
/// @return True when at least one substitution occurred.
/// @satisfies POSIX-2024-XCU-PAX-01
inline bool applyPaxSubst(const PaxSubstSpec& spec, char* out, size_t outCap) noexcept
{
    if ((out == nullptr) || (outCap == 0U))
        return false;
    out[0] = '\0';
    if (spec.path == nullptr)
        return false;

    const size_t pathLen = detail::boundedLen(spec.path, 512U);
    const size_t patLen  = detail::boundedLen(spec.pat, 128U);
    const size_t repLen  = detail::boundedLen(spec.rep, 128U);
    if (patLen == 0U) {
        detail::copyBoundedSlice(spec.path, pathLen, out, outCap);
        return false;
    }

    size_t i     = 0U;
    size_t w     = 0U;
    bool changed = false;
    while ((i < pathLen) && (w + 1U < outCap)) {
        if ((!changed || spec.global) && detail::matchLiteralAt(spec.path, i, pathLen, spec.pat, patLen)) {
            for (size_t j = 0U; (j < repLen) && (w + 1U < outCap); ++j)
                out[w++] = spec.rep[j];
            i += patLen;
            changed = true;
        } else {
            out[w++] = spec.path[i++];
        }
    }
    out[w] = '\0';
    return changed;
}

} // namespace victorios::xcu
