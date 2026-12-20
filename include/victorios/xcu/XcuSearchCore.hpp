#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::xcu {

/// @brief Maximum bytes scanned by bounded search and edit helpers.
constexpr size_t kMaxSearchScan = 256U;

/// @brief Maximum recursion depth for regular expression matching.
constexpr int kMaxRegexDepth = 32;

/// @brief Parsed address range and command byte for `sed`.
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
namespace search_detail {

    /// @brief Fold an uppercase byte to lowercase when `ignoreCase` is true.
    /// @param c Byte value to normalize.
    /// @param ignoreCase True to enable case folding.
    /// @return Normalized byte value.
    inline constexpr char foldByte(char c, bool ignoreCase) noexcept
    {
        if (ignoreCase && c >= 'A' && c <= 'Z')
            return static_cast<char>(c - 'A' + 'a');
        return c;
    }

    /// @brief Match one bracket character expression `[...]` against a byte.
    /// @param pat Pattern pointer pointing right after `'['`.
    /// @param ch Input byte to test.
    /// @param ignoreCase True for case-insensitive matching.
    /// @param outConsumed Bytes consumed including the closing `']'`.
    /// @return True when `ch` matches the bracket expression.
    inline bool matchClass(const char* pat, char ch, bool ignoreCase, size_t& outConsumed) noexcept
    {
        outConsumed = 0U;
        size_t i = 0U;
        bool negate = false;
        if (pat[i] == '^') {
            negate = true;
            ++i;
        }
        const char target = foldByte(ch, ignoreCase);
        bool matched = false;
        while (i < 64U && pat[i] != '\0') {
            if (i > (negate ? 1U : 0U) && pat[i] == ']') {
                outConsumed = i + 1U;
                return negate ? !matched : matched;
            }
            const char first = foldByte(pat[i], ignoreCase);
            if (i + 2U < 64U && pat[i + 1U] == '-' && pat[i + 2U] != ']' && pat[i + 2U] != '\0') {
                const char last = foldByte(pat[i + 2U], ignoreCase);
                if (target >= first && target <= last)
                    matched = true;
                i += 3U;
            } else {
                if (target == first)
                    matched = true;
                ++i;
            }
        }
        return false;
    }

    /// @brief Match one pattern atom at the current positions.
    /// @param pat Current pattern pointer.
    /// @param ch Input byte to test.
    /// @param ignoreCase True for case-insensitive matching.
    /// @param outAtomLen Length of the consumed pattern atom.
    /// @return True when `ch` matches the atom.
    inline bool matchAtom(const char* pat, char ch, bool ignoreCase, size_t& outAtomLen) noexcept
    {
        outAtomLen = 0U;
        if (pat[0] == '\0' || ch == '\0')
            return false;
        if (pat[0] == '.') {
            outAtomLen = 1U;
            return true;
        }
        if (pat[0] == '\\' && pat[1] != '\0') {
            outAtomLen = 2U;
            return foldByte(pat[1], ignoreCase) == foldByte(ch, ignoreCase);
        }
        if (pat[0] == '[') {
            size_t consumed = 0U;
            const bool ok = matchClass(&pat[1], ch, ignoreCase, consumed);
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
    inline size_t atomLength(const char* pat) noexcept
    {
        if (pat[0] == '\0')
            return 0U;
        if (pat[0] == '\\' && pat[1] != '\0')
            return 2U;
        if (pat[0] == '[') {
            size_t i = 1U;
            if (pat[i] == '^')
                ++i;
            if (pat[i] == ']')
                ++i;
            while (i < 64U && pat[i] != '\0') {
                if (pat[i] == ']')
                    return i + 1U;
                ++i;
            }
            return 1U;
        }
        return 1U;
    }

    /// @brief Recursive bounded matcher anchored at `text`.
    /// @param pat Remaining pattern string.
    /// @param text Remaining input string.
    /// @param ignoreCase True for case-insensitive matching.
    /// @param depth Current recursion depth.
    /// @return True when `pat` matches a prefix of `text`.
    inline bool matchHere(const char* pat, const char* text, bool ignoreCase, int depth) noexcept
    {
        if (depth >= kMaxRegexDepth)
            return false;
        if (pat[0] == '\0')
            return true;
        if (pat[0] == '$' && pat[1] == '\0')
            return text[0] == '\0';

        const size_t aLen = atomLength(pat);
        if (aLen == 0U)
            return true;
        const char quant = pat[aLen];
        if (quant == '*' || quant == '+' || quant == '?') {
            const char* rest = &pat[aLen + 1U];
            if (quant == '?') {
                size_t dummy = 0U;
                if (text[0] != '\0' && matchAtom(pat, text[0], ignoreCase, dummy)
                    && matchHere(rest, &text[1], ignoreCase, depth + 1)) {
                    return true;
                }
                return matchHere(rest, text, ignoreCase, depth + 1);
            }
            size_t consumed = 0U;
            if (quant == '+') {
                if (text[0] == '\0' || !matchAtom(pat, text[0], ignoreCase, consumed))
                    return false;
                ++text;
            }
            for (size_t step = 0U; step < kMaxSearchScan; ++step) {
                if (matchHere(rest, text, ignoreCase, depth + 1))
                    return true;
                if (text[0] == '\0' || !matchAtom(pat, text[0], ignoreCase, consumed))
                    break;
                ++text;
            }
            return false;
        }

        size_t consumed = 0U;
        if (text[0] == '\0' || !matchAtom(pat, text[0], ignoreCase, consumed))
            return false;
        return matchHere(&pat[aLen], &text[1], ignoreCase, depth + 1);
    }

} // namespace search_detail

/// @brief Match a bounded regular expression against an input line.
/// @param pattern Null-terminated pattern string.
/// @param text Null-terminated input string.
/// @param ignoreCase True for case-insensitive matching.
/// @return True when `pattern` matches anywhere in `text`.
inline bool matchSimpleRegex(const char* pattern, const char* text, bool ignoreCase) noexcept
{
    if (pattern == nullptr || text == nullptr)
        return false;
    if (pattern[0] == '^')
        return search_detail::matchHere(&pattern[1], text, ignoreCase, 0);

    for (size_t i = 0U; i < kMaxSearchScan; ++i) {
        if (search_detail::matchHere(pattern, &text[i], ignoreCase, 0))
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
inline bool parseSedCommandHeader(const char* script, SedRange& out) noexcept
{
    out = SedRange { 0, 0, false, '\0' };
    if (script == nullptr || script[0] == '\0')
        return false;

    size_t i = 0U;
    while (i < kMaxSearchScan && (script[i] == ' ' || script[i] == '\t'))
        ++i;

    auto readAddr = [&](int32_t& lineNo, bool& isEof) noexcept -> bool {
        lineNo = 0;
        isEof = false;
        if (i < kMaxSearchScan && script[i] == '$') {
            isEof = true;
            ++i;
            return true;
        }
        bool saw = false;
        int64_t val = 0;
        while (i < kMaxSearchScan && script[i] >= '0' && script[i] <= '9') {
            saw = true;
            val = val * 10 + (script[i] - '0');
            if (val > 10000000)
                return false;
            ++i;
        }
        if (!saw)
            return false;
        lineNo = static_cast<int32_t>(val);
        return true;
    };

    bool eof1 = false;
    if (readAddr(out.startLine, eof1)) {
        if (eof1)
            out.toEof = true;
        if (i < kMaxSearchScan && script[i] == ',') {
            ++i;
            bool eof2 = false;
            if (!readAddr(out.endLine, eof2))
                return false;
            if (eof2)
                out.toEof = true;
        }
    }

    while (i < kMaxSearchScan && (script[i] == ' ' || script[i] == '\t'))
        ++i;
    if (i >= kMaxSearchScan || script[i] == '\0')
        return false;

    const char cmd = script[i];
    switch (cmd) {
    case 'p':
    case 'd':
    case 's':
    case 'q':
    case 'a':
    case 'i':
    case 'c':
    case 'y':
    case '=':
        out.cmd = cmd;
        return true;
    default:
        return false;
    }
}

/// @brief Parse a unified diff hunk header line (`@@ -a,b +c,d @@`).
/// @param line Null-terminated header line text.
/// @param out Output header structure populated on success.
/// @return True when the line is a valid unified diff hunk header.
inline bool parseUnifiedHunkHeader(const char* line, DiffHunkHeader& out) noexcept
{
    out = DiffHunkHeader { 0U, 1U, 0U, 1U };
    if (line == nullptr)
        return false;
    if (line[0] != '@' || line[1] != '@' || line[2] != ' ' || line[3] != '-')
        return false;

    size_t i = 4U;
    auto readUint = [&](uint32_t& val) noexcept -> bool {
        val = 0U;
        bool saw = false;
        while (i < kMaxSearchScan && line[i] >= '0' && line[i] <= '9') {
            saw = true;
            const uint32_t digit = static_cast<uint32_t>(line[i] - '0');
            if (val > (UINT32_MAX - digit) / 10U)
                return false;
            val = val * 10U + digit;
            ++i;
        }
        return saw;
    };

    if (!readUint(out.oldStart))
        return false;
    if (i < kMaxSearchScan && line[i] == ',') {
        ++i;
        if (!readUint(out.oldCount))
            return false;
    }
    if (i + 2U >= kMaxSearchScan || line[i] != ' ' || line[i + 1U] != '+')
        return false;
    i += 2U;
    if (!readUint(out.newStart))
        return false;
    if (i < kMaxSearchScan && line[i] == ',') {
        ++i;
        if (!readUint(out.newCount))
            return false;
    }
    return i + 2U < kMaxSearchScan && line[i] == ' ' && line[i + 1U] == '@' && line[i + 2U] == '@';
}

/// @brief Parse an `ed` line address (`.`, `$`, `N`, `+N`, or `-N`).
/// @param expr Null-terminated address string.
/// @param curLine Current active line number.
/// @param lastLine Last valid line number in the buffer.
/// @param outLine Resolved line number written on success.
/// @return True when the address parses and fits within `[0, lastLine]`.
inline bool parseEdAddress(const char* expr, int32_t curLine, int32_t lastLine, int32_t& outLine) noexcept
{
    outLine = 0;
    if (expr == nullptr || expr[0] == '\0' || lastLine < 0)
        return false;

    int64_t resolved = 0;
    if (expr[0] == '.' && expr[1] == '\0') {
        resolved = curLine;
    } else if (expr[0] == '$' && expr[1] == '\0') {
        resolved = lastLine;
    } else if (expr[0] == '+' || expr[0] == '-') {
        const bool isPlus = (expr[0] == '+');
        size_t i = 1U;
        int64_t delta = 0;
        if (expr[i] == '\0') {
            delta = 1;
        } else {
            while (i < 16U && expr[i] >= '0' && expr[i] <= '9') {
                delta = delta * 10 + (expr[i] - '0');
                ++i;
            }
            if (expr[i] != '\0')
                return false;
        }
        resolved = isPlus ? (static_cast<int64_t>(curLine) + delta)
                          : (static_cast<int64_t>(curLine) - delta);
    } else {
        size_t i = 0U;
        int64_t val = 0;
        while (i < 16U && expr[i] >= '0' && expr[i] <= '9') {
            val = val * 10 + (expr[i] - '0');
            ++i;
        }
        if (i == 0U || expr[i] != '\0')
            return false;
        resolved = val;
    }

    if (resolved < 0 || resolved > lastLine)
        return false;
    outLine = static_cast<int32_t>(resolved);
    return true;
}

} // namespace victorios::xcu
