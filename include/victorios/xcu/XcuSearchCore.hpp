#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::xcu {

/// @brief Maximum bytes scanned by bounded search and edit helpers.
constexpr size_t kMaxSearchScan = 256U;

/// @brief Maximum recursion depth for regular expression matching.
constexpr int kMaxRegexDepth = 32;

/// @brief Parsed address range and command byte for `sed`.
/// @satisfies POSIX-2024-XCU-DIFF
struct SedRange {
    /// @brief Start 1-based line number, or zero when omitted.
    int32_t startLine;
    /// @brief End 1-based line number, or zero when omitted.
    int32_t endLine;
    /// @brief True when the range extends to the last line (`$`).
    bool toEof;
    /// @brief Single-character `sed` command identifier.
    char cmd;
};

/// @brief Parsed header values from a unified diff hunk (`@@ -a,b +c,d @@`).
/// @satisfies POSIX-2024-XCU-DIFF
struct DiffHunkHeader {
    /// @brief Old file start line number.
    uint32_t oldStart;
    /// @brief Old file line count.
    uint32_t oldCount;
    /// @brief New file start line number.
    uint32_t newStart;
    /// @brief New file line count.
    uint32_t newCount;
};

/// @brief Internal helper routines for bounded regular expression matching.
namespace detail {

/// @brief Fold an uppercase byte to lowercase when `ignoreCase` is true.
/// @param c Byte value to normalise.
/// @param ignoreCase True to enable case folding.
/// @return Normalised byte value.
/// @satisfies POSIX-2024-XCU-DIFF
inline constexpr char foldByte(char c, bool ignoreCase) noexcept
{
    if (ignoreCase && (c >= 'A') && (c <= 'Z'))
        return static_cast<char>(c - 'A' + 'a');
    return c;
}

/// @brief Match one literal or range entry inside a bracket class.
/// @param pat Pattern pointer pointing inside `[...]`.
/// @param pos Current index updated past the consumed entry.
/// @param target Folded input byte to test.
/// @param ignoreCase True for case-insensitive matching.
/// @return True when `target` matches this entry.
/// @satisfies POSIX-2024-XCU-DIFF
inline bool matchClassEntry(const char* pat, size_t& pos, char target, bool ignoreCase) noexcept
{
    const char first = foldByte(pat[pos], ignoreCase);
    if ((pos + 2U < 64U) && (pat[pos + 1U] == '-') && (pat[pos + 2U] != ']') && (pat[pos + 2U] != '\0')) {
        const char last = foldByte(pat[pos + 2U], ignoreCase);
        pos += 3U;
        return (target >= first) && (target <= last);
    }
    ++pos;
    return target == first;
}

/// @brief Match one bracket character expression `[...]` against a byte.
/// @param pat Pattern pointer pointing right after `[`.
/// @param ch Input byte to test.
/// @param ignoreCase True for case-insensitive matching.
/// @param outConsumed Bytes consumed including the closing `]`.
/// @return True when `ch` matches the bracket expression.
/// @satisfies POSIX-2024-XCU-DIFF
inline bool matchClass(const char* pat, char ch, bool ignoreCase, size_t& outConsumed) noexcept
{
    outConsumed = 0U;
    size_t i    = 0U;
    bool negate = false;
    if (pat[i] == '^') {
        negate = true;
        ++i;
    }
    const size_t minClose = negate ? 1U : 0U;
    const char target     = foldByte(ch, ignoreCase);
    bool matched          = false;
    while ((i < 64U) && (pat[i] != '\0')) {
        if ((i > minClose) && (pat[i] == ']')) {
            outConsumed = i + 1U;
            return negate ? !matched : matched;
        }
        if (matchClassEntry(pat, i, target, ignoreCase))
            matched = true;
    }
    return false;
}

/// @brief Match one pattern atom at the current positions.
/// @param pat Current pattern pointer.
/// @param ch Input byte to test.
/// @param ignoreCase True for case-insensitive matching.
/// @param outAtomLen Length of the consumed pattern atom.
/// @return True when `ch` matches the atom.
/// @satisfies POSIX-2024-XCU-DIFF
inline bool matchAtom(const char* pat, char ch, bool ignoreCase, size_t& outAtomLen) noexcept
{
    outAtomLen = 0U;
    if ((pat[0] == '\0') || (ch == '\0'))
        return false;
    if (pat[0] == '.') {
        outAtomLen = 1U;
        return true;
    }
    if ((pat[0] == '\\') && (pat[1] != '\0')) {
        outAtomLen = 2U;
        return foldByte(pat[1], ignoreCase) == foldByte(ch, ignoreCase);
    }
    if (pat[0] == '[') {
        size_t consumed = 0U;
        const bool ok   = matchClass(&pat[1], ch, ignoreCase, consumed);
        if (consumed == 0U) {
            outAtomLen = 1U;
            return ch == '[';
        }
        outAtomLen = consumed + 1U;
        return ok;
    }
    outAtomLen = 1U;
    return foldByte(pat[0], ignoreCase) == foldByte(ch, ignoreCase);
}

/// @brief Return the byte length of one pattern atom without matching text.
/// @param pat Pattern pointer.
/// @return Byte length of the leading atom.
/// @satisfies POSIX-2024-XCU-DIFF
inline size_t atomLength(const char* pat) noexcept
{
    if (pat[0] == '\0')
        return 0U;
    if ((pat[0] == '\\') && (pat[1] != '\0'))
        return 2U;
    if (pat[0] == '[') {
        size_t i = 1U;
        if (pat[i] == '^')
            ++i;
        if (pat[i] == ']')
            ++i;
        while ((i < 64U) && (pat[i] != '\0')) {
            if (pat[i] == ']')
                return i + 1U;
            ++i;
        }
        return 1U;
    }
    return 1U;
}

/// @brief Forward declaration for anchored bounded regex matching.
inline bool matchHere(const char* pat, const char* text, bool ignoreCase, int depth) noexcept;

/// @brief Match a `?` optional quantified atom against `text`.
/// @param pat Pattern pointing at the quantified atom.
/// @param rest Pattern slice after the quantifier.
/// @param text Current input string.
/// @param ignoreCase True for case-insensitive matching.
/// @param depth Current recursion depth.
/// @return True when the optional atom and remaining pattern match.
/// @satisfies POSIX-2024-XCU-DIFF
inline bool matchOptionalAtom(const char* pat, const char* rest, const char* text, bool ignoreCase, int depth) noexcept
{
    size_t dummy = 0U;
    if ((text[0] != '\0') && matchAtom(pat, text[0], ignoreCase, dummy)
        && matchHere(rest, &text[1], ignoreCase, depth + 1)) {
        return true;
    }
    return matchHere(rest, text, ignoreCase, depth + 1);
}

/// @brief Match a `*` or `+` repeated atom against `text`.
/// @param pat Pattern pointing at the quantified atom.
/// @param aLen Byte length of the leading atom.
/// @param text Current input string.
/// @param ignoreCase True for case-insensitive matching.
/// @param depth Current recursion depth.
/// @return True when the repeated atom and remaining pattern match.
/// @satisfies POSIX-2024-XCU-DIFF
inline bool matchRepeatedAtom(const char* pat, size_t aLen, const char* text, bool ignoreCase, int depth) noexcept
{
    const char quant = pat[aLen];
    const char* rest = &pat[aLen + 1U];
    size_t consumed  = 0U;
    if (quant == '+') {
        if ((text[0] == '\0') || !matchAtom(pat, text[0], ignoreCase, consumed))
            return false;
        ++text;
    }
    for (size_t step = 0U; step < kMaxSearchScan; ++step) {
        if (matchHere(rest, text, ignoreCase, depth + 1))
            return true;
        if ((text[0] == '\0') || !matchAtom(pat, text[0], ignoreCase, consumed))
            break;
        ++text;
    }
    return false;
}

/// @brief Recursive bounded matcher anchored at `text`.
/// @param pat Remaining pattern string.
/// @param text Remaining input string.
/// @param ignoreCase True for case-insensitive matching.
/// @param depth Current recursion depth.
/// @return True when `pat` matches a prefix of `text`.
/// @satisfies POSIX-2024-XCU-DIFF
inline bool matchHere(const char* pat, const char* text, bool ignoreCase, int depth) noexcept
{
    for (int d = depth; d < kMaxRegexDepth; ++d) {
        if (pat[0] == '\0')
            return true;
        if ((pat[0] == '$') && (pat[1] == '\0'))
            return text[0] == '\0';

        const size_t aLen = atomLength(pat);
        if (aLen == 0U)
            return true;
        const char quant = pat[aLen];
        if (quant == '?')
            return matchOptionalAtom(pat, &pat[aLen + 1U], text, ignoreCase, d);
        if ((quant == '*') || (quant == '+'))
            return matchRepeatedAtom(pat, aLen, text, ignoreCase, d);

        size_t consumed = 0U;
        if ((text[0] == '\0') || !matchAtom(pat, text[0], ignoreCase, consumed))
            return false;
        pat  = &pat[aLen];
        text = &text[1];
    }
    return false;
}

/// @brief Advance `pos` past ASCII spaces and tabs in a search string.
/// @param text Input string buffer.
/// @param pos Current cursor offset updated in place.
/// @satisfies POSIX-2024-XCU-ED
inline void skipSearchBlanks(const char* text, size_t& pos) noexcept
{
    while ((pos < kMaxSearchScan) && ((text[pos] == ' ') || (text[pos] == '\t')))
        ++pos;
}

/// @brief Parse one `sed` numeric line address or `$` end-of-file marker.
/// @param script Input `sed` command string.
/// @param pos Current cursor offset updated past the address.
/// @param lineNo Output 1-based line number.
/// @param isEof Output flag set when `$` was parsed.
/// @return True when a valid address was parsed.
/// @satisfies POSIX-2024-XCU-ED
inline bool readSedAddr(const char* script, size_t& pos, int32_t& lineNo, bool& isEof) noexcept
{
    lineNo = 0;
    isEof  = false;
    if ((pos < kMaxSearchScan) && (script[pos] == '$')) {
        isEof = true;
        ++pos;
        return true;
    }
    bool saw    = false;
    int64_t val = 0;
    while ((pos < kMaxSearchScan) && (script[pos] >= '0') && (script[pos] <= '9')) {
        saw = true;
        val = val * 10 + (script[pos] - '0');
        if (val > 10000000)
            return false;
        ++pos;
    }
    if (!saw)
        return false;
    lineNo = static_cast<int32_t>(val);
    return true;
}

/// @brief Check whether a byte names a supported `sed` command.
/// @param cmd Candidate command byte.
/// @return True when `cmd` is a recognised `sed` command.
/// @satisfies POSIX-2024-XCU-ED
inline bool isSedCommandChar(char cmd) noexcept
{
    static constexpr char kCmds[] = "pdsqaicy=";
    for (size_t i = 0U; i < sizeof(kCmds) - 1U; ++i) {
        if (kCmds[i] == cmd)
            return true;
    }
    return false;
}

/// @brief Parse a bounded unsigned 32-bit decimal integer in a diff hunk header.
/// @param line Input header line.
/// @param pos Current cursor offset updated past digits.
/// @param val Parsed integer written on success.
/// @return True when at least one non-overflowing digit was parsed.
/// @satisfies POSIX-2024-XCU-ED
inline bool readHunkUint(const char* line, size_t& pos, uint32_t& val) noexcept
{
    val      = 0U;
    bool saw = false;
    while ((pos < kMaxSearchScan) && (line[pos] >= '0') && (line[pos] <= '9')) {
        saw                  = true;
        const uint32_t digit = static_cast<uint32_t>(line[pos] - '0');
        if (val > (UINT32_MAX - digit) / 10U)
            return false;
        val = val * 10U + digit;
        ++pos;
    }
    return saw;
}

/// @brief Parse a `start[,count]` pair from a unified diff hunk header.
/// @param line Input header line.
/// @param pos Current cursor offset updated past the range.
/// @param start Output start line number.
/// @param count Output line count (unchanged when omitted).
/// @return True when the range syntax is valid.
/// @satisfies POSIX-2024-XCU-ED
inline bool readHunkRange(const char* line, size_t& pos, uint32_t& start, uint32_t& count) noexcept
{
    if (!readHunkUint(line, pos, start))
        return false;
    if ((pos < kMaxSearchScan) && (line[pos] == ',')) {
        ++pos;
        return readHunkUint(line, pos, count);
    }
    return true;
}

/// @brief Match an exact literal byte sequence at `pos` in a hunk header.
/// @param line Input header line.
/// @param pos Current cursor offset advanced past `lit` on match.
/// @param lit Literal string to match.
/// @param litLen Byte length of `lit`.
/// @return True when `lit` matches at `pos`.
/// @satisfies POSIX-2024-XCU-ED
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates pos through pointer, reference, or compound operator
inline bool matchHunkLiteral(const char* line, size_t& pos, const char* lit, size_t litLen) noexcept
{
    if (pos + litLen > kMaxSearchScan)
        return false;
    for (size_t i = 0U; i < litLen; ++i) {
        if (line[pos + i] != lit[i])
            return false;
    }
    pos += litLen;
    return true;
}

/// @brief Parse a non-empty bounded unsigned decimal integer for `ed`.
/// @param text Null-terminated digit string.
/// @param outVal Parsed non-negative value written on success.
/// @return True when `text` consists exclusively of 1 to 16 decimal digits.
/// @satisfies POSIX-2024-XCU-ED
inline bool parseEdUint(const char* text, int64_t& outVal) noexcept
{
    size_t i    = 0U;
    int64_t val = 0;
    while ((i < 16U) && (text[i] >= '0') && (text[i] <= '9')) {
        val = val * 10 + (text[i] - '0');
        ++i;
    }
    if ((i == 0U) || (text[i] != '\0'))
        return false;
    outVal = val;
    return true;
}

/// @brief Parse a relative `ed` address (`+`, `-`, `+N`, or `-N`).
/// @param expr Null-terminated relative address string.
/// @param curLine Current active line number.
/// @param resolved Output resolved line number.
/// @return True when the relative address syntax is valid.
/// @satisfies POSIX-2024-XCU-ED
inline bool parseEdRelative(const char* expr, int32_t curLine, int64_t& resolved) noexcept
{
    const bool isPlus = (expr[0] == '+');
    int64_t delta     = 1;
    if ((expr[1] != '\0') && !parseEdUint(&expr[1], delta))
        return false;
    resolved = isPlus ? (static_cast<int64_t>(curLine) + delta) : (static_cast<int64_t>(curLine) - delta);
    return true;
}

/// @brief Resolve an `ed` address string into a signed 64-bit target line.
/// @param expr Non-empty null-terminated address string.
/// @param curLine Current active line number.
/// @param lastLine Last valid line number in the buffer.
/// @param resolved Output resolved line number.
/// @return True when the address syntax is valid.
/// @satisfies POSIX-2024-XCU-ED
inline bool resolveEdTarget(const char* expr, int32_t curLine, int32_t lastLine, int64_t& resolved) noexcept
{
    if ((expr[0] == '.') && (expr[1] == '\0')) {
        resolved = curLine;
        return true;
    }
    if ((expr[0] == '$') && (expr[1] == '\0')) {
        resolved = lastLine;
        return true;
    }
    if ((expr[0] == '+') || (expr[0] == '-'))
        return parseEdRelative(expr, curLine, resolved);
    return parseEdUint(expr, resolved);
}

} // namespace detail

/// @brief Match a bounded regular expression against an input line.
/// @param pattern Null-terminated pattern string.
/// @param text Null-terminated input string.
/// @param ignoreCase True for case-insensitive matching.
/// @return True when `pattern` matches anywhere in `text`.
/// @satisfies POSIX-2024-XCU-ED
inline bool matchSimpleRegex(const char* pattern, const char* text, bool ignoreCase) noexcept
{
    if ((pattern == nullptr) || (text == nullptr))
        return false;
    if (pattern[0] == '^')
        return detail::matchHere(&pattern[1], text, ignoreCase, 0);

    for (size_t i = 0U; i < kMaxSearchScan; ++i) {
        if (detail::matchHere(pattern, &text[i], ignoreCase, 0))
            return true;
        if (text[i] == '\0')
            break;
    }
    return false;
}

/// @brief Parse a `sed` numeric address range and command identifier.
/// @param script Null-terminated single `sed` command string.
/// @param out Output descriptor populated on success.
/// @return True when a valid command header is present.
/// @satisfies POSIX-2024-XCU-PATCH
inline bool parseSedCommandHeader(const char* script, SedRange& out) noexcept
{
    out = SedRange { 0, 0, false, '\0' };
    if ((script == nullptr) || (script[0] == '\0'))
        return false;

    size_t i = 0U;
    detail::skipSearchBlanks(script, i);

    bool eof1 = false;
    if (detail::readSedAddr(script, i, out.startLine, eof1)) {
        if (eof1)
            out.toEof = true;
        if ((i < kMaxSearchScan) && (script[i] == ',')) {
            ++i;
            bool eof2 = false;
            if (!detail::readSedAddr(script, i, out.endLine, eof2))
                return false;
            if (eof2)
                out.toEof = true;
        }
    }

    detail::skipSearchBlanks(script, i);
    if ((i >= kMaxSearchScan) || !detail::isSedCommandChar(script[i]))
        return false;
    out.cmd = script[i];
    return true;
}

/// @brief Parse a unified diff hunk header line (`@@ -a,b +c,d @@`).
/// @param line Null-terminated header line text.
/// @param out Output header structure populated on success.
/// @return True when the line is a valid unified diff hunk header.
/// @satisfies POSIX-2024-XCU-PATCH
inline bool parseUnifiedHunkHeader(const char* line, DiffHunkHeader& out) noexcept
{
    out = DiffHunkHeader { 0U, 1U, 0U, 1U };
    if (line == nullptr)
        return false;

    size_t i = 0U;
    if (!detail::matchHunkLiteral(line, i, "@@ -", 4U))
        return false;
    if (!detail::readHunkRange(line, i, out.oldStart, out.oldCount))
        return false;
    if (!detail::matchHunkLiteral(line, i, " +", 2U))
        return false;
    if (!detail::readHunkRange(line, i, out.newStart, out.newCount))
        return false;
    return detail::matchHunkLiteral(line, i, " @@", 3U);
}

/// @brief Parse an `ed` line address (`.`, `$`, `N`, `+N`, or `-N`).
/// @param expr Null-terminated address string.
/// @param curLine Current active line number.
/// @param lastLine Last valid line number in the buffer.
/// @param outLine Resolved line number written on success.
/// @return True when the address parses and fits within `[0, lastLine]`.
/// @satisfies POSIX-2024-XCU-PATCH
inline bool parseEdAddress(const char* expr, int32_t curLine, int32_t lastLine, int32_t& outLine) noexcept
{
    outLine = 0;
    if ((expr == nullptr) || (expr[0] == '\0') || (lastLine < 0))
        return false;

    int64_t resolved = 0;
    if (!detail::resolveEdTarget(expr, curLine, lastLine, resolved))
        return false;
    if ((resolved < 0) || (resolved > lastLine))
        return false;
    outLine = static_cast<int32_t>(resolved);
    return true;
}

} // namespace victorios::xcu
