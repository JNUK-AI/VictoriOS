#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding parsers and helpers for `POSIX.1-2024` base `XCU` utilities.
namespace victorios::xcu {

/// @brief Classification of one parsed `gencat` source line.
enum class GencatLineKind : uint8_t {
    /// @brief Blank line or `$` comment line.
    EmptyOrComment = 0U,
    /// @brief `$set N` directive selecting active message set.
    SetDirective = 1U,
    /// @brief `$delset N` directive deleting message set `N`.
    DelSetDirective = 2U,
    /// @brief `$quote [c]` directive setting or clearing message quote character.
    QuoteDirective = 3U,
    /// @brief Message definition `<msgnum> <text>`.
    Message = 4U,
    /// @brief Malformed or unrecognized line.
    Invalid = 5U
};

/// @brief Field extraction request for a `join` input line.
struct JoinFieldSpec {
    /// @brief Null-terminated input line.
    const char* line;
    /// @brief One-based field index.
    size_t fieldNum;
    /// @brief Explicit field delimiter when `useDelim` is true.
    char delim;
    /// @brief True to split strictly on `delim`; false for blanks.
    bool useDelim;
};

/// @brief Pattern substitution specification for `pax -s`.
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

/// @brief Internal bounded helper routines for `XCU` utility parsers.
namespace detail {

/// @brief Test whether `c` is an ASCII decimal digit.
/// @param c Byte value to classify.
/// @return True for `'0'..'9'`.
inline constexpr bool isDigit(char c) noexcept
{
    return (c >= '0') && (c <= '9');
}

/// @brief Test whether `c` is ASCII space or horizontal tab.
/// @param c Byte value to classify.
/// @return True for space or `0x09` tab.
inline constexpr bool isBlank(char c) noexcept
{
    return (c == ' ') || (c == '\t');
}

/// @brief Test whether `c` is in the POSIX portable filename character set.
/// @param c Byte value to classify.
/// @return True for `A-Z`, `a-z`, `0-9`, `.`, `_`, or `-`.
inline constexpr bool isPortableFileChar(char c) noexcept
{
    return ((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')) || (c == '.')
        || (c == '_') || (c == '-');
}

/// @brief Return bounded length of `s` up to `limit` bytes.
/// @param s Null-terminated string pointer.
/// @param limit Maximum bytes to scan.
/// @return Byte count before null or `limit`.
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

/// @brief Check whether one non-slash pathname byte satisfies `pathchk` rules.
/// @param c Candidate byte inside a path component.
/// @param portable Enforce the POSIX portable filename character set.
/// @param extraChecks Reject a leading hyphen at component start.
/// @param compStart True when `c` is the first byte of a component.
/// @return True when `c` is permitted.
inline constexpr bool isValidPathComponentChar(char c, bool portable, bool extraChecks, bool compStart) noexcept
{
    if (compStart && extraChecks && (c == '-'))
        return false;
    if (portable && !isPortableFileChar(c))
        return false;
    return true;
}

/// @brief Match a `gencat` directive keyword followed by end-of-line or blank.
/// @param p Cursor advanced past the keyword and trailing blanks on match.
/// @param end Exclusive end pointer of the line buffer.
/// @param kw Null-terminated directive keyword.
/// @param kwLen Byte length of `kw`.
/// @return True when `kw` matches at `p`.
inline bool matchGencatKeyword(const char*& p, const char* end, const char* kw, size_t kwLen) noexcept
{
    if (static_cast<size_t>(end - p) < kwLen)
        return false;
    for (size_t i = 0U; i < kwLen; ++i) {
        if (p[i] != kw[i])
            return false;
    }
    if ((static_cast<size_t>(end - p) > kwLen) && !isBlank(p[kwLen]))
        return false;
    p += kwLen;
    while ((p < end) && isBlank(*p))
        ++p;
    return true;
}

/// @brief Parse a `$` directive line in a `gencat` message source file.
/// @param p Cursor positioned right after `$`.
/// @param end Exclusive end pointer of the line buffer.
/// @param quoteChar Active quote character updated by `$quote`.
/// @param outId Parsed set identifier written for `$set` and `$delset`.
/// @return Classified `GencatLineKind`.
inline GencatLineKind parseGencatDirective(const char* p, const char* end, char& quoteChar, int& outId) noexcept
{
    if ((p >= end) || isBlank(*p))
        return GencatLineKind::EmptyOrComment;
    if (matchGencatKeyword(p, end, "set", 3U)) {
        size_t id = 0U;
        if (!parseUint(p, end, id))
            return GencatLineKind::Invalid;
        outId = static_cast<int>(id);
        return GencatLineKind::SetDirective;
    }
    if (matchGencatKeyword(p, end, "delset", 6U)) {
        size_t id = 0U;
        if (!parseUint(p, end, id))
            return GencatLineKind::Invalid;
        outId = static_cast<int>(id);
        return GencatLineKind::DelSetDirective;
    }
    if (matchGencatKeyword(p, end, "quote", 5U)) {
        quoteChar = (p < end) ? *p : '\0';
        return GencatLineKind::QuoteDirective;
    }
    return GencatLineKind::EmptyOrComment;
}

/// @brief Output text slice extracted from a `gencat` message line.
struct GencatTextSlice {
    /// @brief Pointer to start of message text.
    const char* text;
    /// @brief Byte length of message text.
    size_t len;
};

/// @brief Parse a `<msgnum> <text>` message line in a `gencat` source file.
/// @param p Cursor positioned at the leading message number digit.
/// @param end Exclusive end pointer of the line buffer.
/// @param quoteChar Active quote character, or null when unquoted.
/// @param outId Parsed message number written on success.
/// @param outSlice Output message text slice written on success.
/// @return `GencatLineKind::Message` on success, or `GencatLineKind::Invalid`.
inline GencatLineKind parseGencatMessage(
    const char* p, const char* end, char quoteChar, int& outId, GencatTextSlice& outSlice) noexcept
{
    size_t id = 0U;
    if (!parseUint(p, end, id))
        return GencatLineKind::Invalid;
    if ((p < end) && isBlank(*p))
        ++p;
    if ((quoteChar != '\0') && (p < end) && (*p == quoteChar)) {
        ++p;
        const char* start = p;
        while ((p < end) && (*p != quoteChar))
            ++p;
        outSlice = GencatTextSlice { start, static_cast<size_t>(p - start) };
    } else {
        outSlice = GencatTextSlice { p, static_cast<size_t>(end - p) };
    }
    outId = static_cast<int>(id);
    return GencatLineKind::Message;
}

/// @brief Extract a blank-delimited 1-based field from a `join` line.
/// @param p Start of line buffer.
/// @param end Exclusive end of line buffer.
/// @param fieldNum One-based target field index.
/// @param outStart Output pointer to matched field start.
/// @param outLen Output length of matched field.
/// @return True when the field exists.
inline bool extractJoinBlankField(
    const char* p, const char* end, size_t fieldNum, const char*& outStart, size_t& outLen) noexcept
{
    size_t cur = 1U;
    for (size_t iter = 0U; iter < 4096U; ++iter) {
        while ((p < end) && isBlank(*p))
            ++p;
        if (p >= end)
            return false;
        const char* start = p;
        while ((p < end) && !isBlank(*p))
            ++p;
        if (cur == fieldNum) {
            outStart = start;
            outLen   = static_cast<size_t>(p - start);
            return true;
        }
        ++cur;
    }
    return false;
}

/// @brief Extract a single-delimiter 1-based field from a `join` line.
/// @param spec Join field extraction specification.
/// @param end Exclusive end of line buffer.
/// @param outStart Output pointer to matched field start.
/// @param outLen Output length of matched field.
/// @return True when the field exists.
inline bool extractJoinDelimField(
    const JoinFieldSpec& spec, const char* end, const char*& outStart, size_t& outLen) noexcept
{
    const char* p = spec.line;
    size_t cur    = 1U;
    for (size_t iter = 0U; iter < 4096U; ++iter) {
        const char* start = p;
        while ((p < end) && (*p != spec.delim))
            ++p;
        if (cur == spec.fieldNum) {
            outStart = start;
            outLen   = static_cast<size_t>(p - start);
            return true;
        }
        if (p >= end)
            return false;
        ++p;
        ++cur;
    }
    return false;
}

/// @brief Test whether `pat` occurs literally at `text[pos]`.
/// @param text Input string buffer.
/// @param pos Starting byte offset in `text`.
/// @param textLen Byte length of `text`.
/// @param pat Pattern bytes to match.
/// @param patLen Byte length of `pat`.
/// @return True when `pat` matches completely at `pos`.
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
inline void copyBoundedSlice(const char* src, size_t srcLen, char* out, size_t outCap) noexcept
{
    const size_t copy = srcLen < outCap - 1U ? srcLen : outCap - 1U;
    for (size_t i = 0U; i < copy; ++i)
        out[i] = src[i];
    out[copy] = '\0';
}

} // namespace detail

/// @brief Validate a pathname for `pathchk` portability and length rules.
/// @param path Null-terminated candidate pathname.
/// @param portable Enforce portable filename character set and `14`/`256` limits.
/// @param extraChecks Reject empty path and components starting with hyphen `-`.
/// @param maxPath Maximum total pathname length.
/// @param maxName Maximum single component length.
/// @return True when `path` passes all requested checks.
inline bool validatePathName(const char* path, bool portable, bool extraChecks, size_t maxPath, size_t maxName) noexcept
{
    if (path == nullptr)
        return false;
    if (path[0] == '\0')
        return !extraChecks;

    const size_t effMaxPath = portable ? 256U : (maxPath > 0U ? maxPath : 256U);
    const size_t effMaxName = portable ? 14U : (maxName > 0U ? maxName : 255U);

    size_t total   = 0U;
    size_t compLen = 0U;
    bool compStart = true;

    while (path[total] != '\0') {
        if (total >= 4096U)
            return false;
        const char c = path[total++];
        if (c == '/') {
            compLen   = 0U;
            compStart = true;
            continue;
        }
        if (!detail::isValidPathComponentChar(c, portable, extraChecks, compStart))
            return false;
        if (++compLen > effMaxName)
            return false;
        compStart = false;
    }
    return total < effMaxPath;
}

/// @brief Parse one `gencat` source line into directive or message components.
/// @param line Null-terminated source line without trailing newline.
/// @param quoteChar Active quote character updated by `$quote`.
/// @param outId Parsed set or message number.
/// @param outText Output pointer to message text slice.
/// @param outTextLen Output length of message text slice.
/// @return Classified `GencatLineKind`.
inline GencatLineKind parseGencatLine(
    const char* line, char& quoteChar, int& outId, const char*& outText, size_t& outTextLen) noexcept
{
    outId      = 0;
    outText    = nullptr;
    outTextLen = 0U;
    if (line == nullptr)
        return GencatLineKind::Invalid;

    const size_t len = detail::boundedLen(line, 1024U);
    const char* end  = line + len;
    const char* p    = line;
    while ((p < end) && detail::isBlank(*p))
        ++p;
    if (p >= end)
        return GencatLineKind::EmptyOrComment;
    if (*p == '$')
        return detail::parseGencatDirective(p + 1, end, quoteChar, outId);
    if (!detail::isDigit(*p))
        return GencatLineKind::Invalid;

    detail::GencatTextSlice slice { nullptr, 0U };
    const GencatLineKind kind = detail::parseGencatMessage(p, end, quoteChar, outId, slice);
    outText                   = slice.text;
    outTextLen                = slice.len;
    return kind;
}

/// @brief Extract one 1-based field from a `join` input line.
/// @param spec Field extraction request specifying line, index, and delimiter mode.
/// @param outStart Output pointer to start of matched field.
/// @param outLen Output length of matched field.
/// @return True when the requested field exists in `spec.line`.
inline bool extractJoinField(const JoinFieldSpec& spec, const char*& outStart, size_t& outLen) noexcept
{
    outStart = nullptr;
    outLen   = 0U;
    if ((spec.line == nullptr) || (spec.fieldNum == 0U))
        return false;

    const char* end = spec.line + detail::boundedLen(spec.line, 4096U);
    if (!spec.useDelim)
        return detail::extractJoinBlankField(spec.line, end, spec.fieldNum, outStart, outLen);
    return detail::extractJoinDelimField(spec, end, outStart, outLen);
}

/// @brief Parse one `join -o` output specifier (`0`, `1.N`, or `2.N`).
/// @param tok Null-terminated token string.
/// @param outFile Output file selector (`0` for join key, `1`, or `2`).
/// @param outField Output 1-based field number (`0` when `outFile == 0`).
/// @return True on valid token syntax.
inline bool parseJoinOutToken(const char* tok, int& outFile, size_t& outField) noexcept
{
    outFile  = 0;
    outField = 0U;
    if ((tok == nullptr) || (tok[0] == '\0'))
        return false;
    if ((tok[0] == '0') && (tok[1] == '\0'))
        return true;
    if (((tok[0] != '1') && (tok[0] != '2')) || (tok[1] != '.'))
        return false;
    const char* p    = tok + 2;
    const size_t rem = detail::boundedLen(p, 32U);
    size_t field     = 0U;
    if (!detail::parseUint(p, p + rem, field) || (field == 0U) || (*p != '\0'))
        return false;
    outFile  = tok[0] - '0';
    outField = field;
    return true;
}

/// @brief Parse `pr` positional page (`+PAGE`) or column (`-COLS`) flag.
/// @param arg Null-terminated argument string.
/// @param outFirstPage Updated first page when `arg` is `+PAGE`.
/// @param outColumns Updated column count when `arg` is `-COLS`.
/// @return True when `arg` matched a valid `+PAGE` or `-COLS` token.
inline bool parsePrPageSpec(const char* arg, int& outFirstPage, int& outColumns) noexcept
{
    if ((arg == nullptr) || (arg[0] == '\0'))
        return false;
    if (arg[0] == '+') {
        const char* p    = arg + 1;
        const size_t rem = detail::boundedLen(p, 16U);
        size_t page      = 0U;
        if (!detail::parseUint(p, p + rem, page) || (page == 0U) || (*p != '\0'))
            return false;
        outFirstPage = static_cast<int>(page);
        return true;
    }
    if ((arg[0] == '-') && detail::isDigit(arg[1])) {
        const char* p    = arg + 1;
        const size_t rem = detail::boundedLen(p, 16U);
        size_t cols      = 0U;
        if (!detail::parseUint(p, p + rem, cols) || (cols == 0U) || (*p != '\0'))
            return false;
        outColumns = static_cast<int>(cols);
        return true;
    }
    return false;
}

/// @brief Bounded recursive-descent state for `m4` `eval()` expressions.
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
                out = (op == '+') ? (out + rhs) : (out - rhs);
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
        if (op == '*') {
            out *= rhs;
            return true;
        }
        if (rhs == 0)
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
            val = val * base + d;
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
