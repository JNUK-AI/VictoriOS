#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding pattern matching, `IPv4` parsing, `getopt`, and `POSIX` regex helpers.
namespace victorios::libc {

/// @brief Match `FNM_PATHNAME` flag requiring slash to match slash explicitly.
inline constexpr int kFnmPathname = static_cast<int>(1U << 0U);
/// @brief Match `FNM_NOESCAPE` flag disabling backslash escaping.
inline constexpr int kFnmNoEscape = static_cast<int>(1U << 1U);
/// @brief Match `FNM_PERIOD` flag requiring explicit leading dot.
inline constexpr int kFnmPeriod = static_cast<int>(1U << 2U);
/// @brief Match `FNM_CASEFOLD` flag for case-insensitive matching.
inline constexpr int kFnmCaseFold = static_cast<int>(1U << 4U);

/// @brief Regex compile flag enabling `ERE` syntax (`REG_EXTENDED`).
inline constexpr int kRegExtended = static_cast<int>(1U << 0U);
/// @brief Regex compile flag enabling case-insensitive matching (`REG_ICASE`).
inline constexpr int kRegIcase = static_cast<int>(1U << 1U);
/// @brief Regex compile flag making anchors and dot newline-aware (`REG_NEWLINE`).
inline constexpr int kRegNewline = static_cast<int>(1U << 2U);
/// @brief Regex compile flag omitting capture offsets (`REG_NOSUB`).
inline constexpr int kRegNosub = static_cast<int>(1U << 3U);

/// @brief Regex execute flag disabling start-of-line match at index zero (`REG_NOTBOL`).
inline constexpr int kRegNotBol = static_cast<int>(1U << 0U);
/// @brief Regex execute flag disabling end-of-line match at end of string (`REG_NOTEOL`).
inline constexpr int kRegNotEol = static_cast<int>(1U << 1U);

/// @brief Regex error code indicating no match (`REG_NOMATCH`).
inline constexpr int kRegNoMatch = 1;
/// @brief Regex error code for invalid pattern syntax (`REG_BADPAT`).
inline constexpr int kRegBadPat = 2;

/// @brief Maximum nodes in a compiled `RegexProgram`.
inline constexpr size_t kMaxRegexNodes = 256U;
/// @brief Maximum character classes in a compiled `RegexProgram`.
inline constexpr size_t kMaxRegexClasses = 32U;
/// @brief Maximum capture groups tracked by `RegexProgram`.
inline constexpr size_t kMaxRegexGroups = 16U;
/// @brief Maximum nested parenthesized group depth accepted by `RegexParser`.
inline constexpr size_t kMaxRegexDepth = 32U;
/// @brief Maximum repeat bound accepted in `{m,n}` intervals (`RE_DUP_MAX`).
inline constexpr int16_t kRegDupMax = 255;

/// @brief Check whether `RegexParser` can enter another parenthesized group safely.
/// @param depth Current nested group depth.
/// @param subCount Current total group count in `RegexProgram`.
/// @return True when `depth < kMaxRegexDepth` and `subCount < kMaxRegexNodes`.
inline constexpr bool canEnterRegexGroup(size_t depth, size_t subCount) noexcept
{
    return (depth < kMaxRegexDepth) && (subCount < kMaxRegexNodes);
}

/// @brief Internal pattern-matching helper functions.
namespace detail {

/// @brief Convert ASCII character to lowercase.
/// @param c Input byte character.
/// @return Lowercase ASCII character.
inline constexpr char toLowerAscii(char c) noexcept
{
    return ((c >= 'A') && (c <= 'Z')) ? static_cast<char>(c + ('a' - 'A')) : c;
}

/// @brief Convert ASCII character to uppercase.
/// @param c Input byte character.
/// @return Uppercase ASCII character.
inline constexpr char toUpperAscii(char c) noexcept
{
    return ((c >= 'a') && (c <= 'z')) ? static_cast<char>(c - ('a' - 'A')) : c;
}

/// @brief Compare two characters with optional case folding.
/// @param a First character.
/// @param b Second character.
/// @param icase True to ignore ASCII case differences.
/// @return True when characters match.
inline constexpr bool charsEqual(char a, char b, bool icase) noexcept
{
    return icase ? (toLowerAscii(a) == toLowerAscii(b)) : (a == b);
}

/// @brief Length of the valid `UTF-8` sequence starting at lead byte `c`.
/// @param c Lead byte value.
/// @return Sequence length (`1..4`), or `0` when `c` cannot start a sequence.
inline constexpr int utf8LeadLen(unsigned char c) noexcept
{
    if (c < 0x80U)
        return 1;
    if (c < 0xC2U)
        return 0;
    if (c < 0xE0U)
        return 2;
    if (c < 0xF0U)
        return 3;
    if (c < 0xF5U)
        return 4;
    return 0;
}

/// @brief Validate the `UTF-8` sequence at `p` (a zero byte ends the pattern).
/// @param p Cursor at a possible multibyte lead byte.
/// @return Sequence length (`1..4`), or `0` on an invalid sequence.
inline constexpr int utf8ValidLen(const char* p) noexcept
{
    const unsigned char lead = static_cast<unsigned char>(*p);
    const int len            = utf8LeadLen(lead);
    if (len == 0)
        return 0;
    if (len == 1)
        return 1;
    unsigned char lo = 0x80U;
    unsigned char hi = 0xBFU;
    if (lead == 0xE0U)
        lo = 0xA0U;
    else if (lead == 0xEDU)
        hi = 0x9FU;
    else if (lead == 0xF0U)
        lo = 0x90U;
    else if (lead == 0xF4U)
        hi = 0x8FU;
    const unsigned char second = static_cast<unsigned char>(p[1]);
    if ((second < lo) || (second > hi))
        return 0;
    for (int i = 2; i < len; ++i) {
        const unsigned char cont = static_cast<unsigned char>(p[i]);
        if ((cont < 0x80U) || (cont > 0xBFU))
            return 0;
    }
    // else: intentionally unhandled
    return len;
}

/// @brief Compare a slice `[name, name + nameLen)` to a null-terminated literal.
/// @param name Slice pointer.
/// @param nameLen Slice byte length.
/// @param lit Null-terminated literal.
/// @return True when equal.
constexpr bool sliceEq(const char* name, size_t nameLen, const char* lit) noexcept
{
    size_t i = 0U;
    while ((lit[i] != '\0') && (i < nameLen)) {
        if (name[i] != lit[i])
            return false;
        ++i;
    }
    return (lit[i] == '\0') && (i == nameLen);
}

/// @brief Test whether `ch` is an ASCII decimal digit.
/// @param ch Byte value.
/// @return True for `'0'..'9'`.
constexpr bool isPosixDigit(unsigned char ch) noexcept
{
    return (ch >= '0') && (ch <= '9');
}

/// @brief Test whether `ch` is an ASCII lowercase letter.
/// @param ch Byte value.
/// @return True for `'a'..'z'`.
constexpr bool isPosixLower(unsigned char ch) noexcept
{
    return (ch >= 'a') && (ch <= 'z');
}

/// @brief Test whether `ch` is an ASCII uppercase letter.
/// @param ch Byte value.
/// @return True for `'A'..'Z'`.
constexpr bool isPosixUpper(unsigned char ch) noexcept
{
    return (ch >= 'A') && (ch <= 'Z');
}

/// @brief Test whether `ch` is an ASCII letter.
/// @param ch Byte value.
/// @return True for letters.
constexpr bool isPosixAlpha(unsigned char ch) noexcept
{
    return isPosixLower(ch) || isPosixUpper(ch);
}

/// @brief Test whether `ch` is ASCII alphanumeric.
/// @param ch Byte value.
/// @return True for letters or digits.
constexpr bool isPosixAlnum(unsigned char ch) noexcept
{
    return isPosixAlpha(ch) || isPosixDigit(ch);
}

/// @brief Test whether `ch` is an ASCII hexadecimal digit.
/// @param ch Byte value.
/// @return True for hexadecimal digits.
constexpr bool isPosixXdigit(unsigned char ch) noexcept
{
    return isPosixDigit(ch) || ((ch >= 'a') && (ch <= 'f')) || ((ch >= 'A') && (ch <= 'F'));
}

/// @brief Test whether `ch` is ASCII whitespace.
/// @param ch Byte value.
/// @return True for whitespace.
constexpr bool isPosixSpace(unsigned char ch) noexcept
{
    return (ch == ' ') || ((ch >= '\t') && (ch <= '\r'));
}

/// @brief Test whether `ch` is ASCII blank (space or tab).
/// @param ch Byte value.
/// @return True for space or tab.
constexpr bool isPosixBlank(unsigned char ch) noexcept
{
    return (ch == ' ') || (ch == '\t');
}

/// @brief Test whether `ch` is printable ASCII.
/// @param ch Byte value.
/// @return True for `0x20..0x7E`.
constexpr bool isPosixPrint(unsigned char ch) noexcept
{
    return (ch >= 0x20U) && (ch <= 0x7EU);
}

/// @brief Test whether `ch` is visible ASCII.
/// @param ch Byte value.
/// @return True for `0x21..0x7E`.
constexpr bool isPosixGraph(unsigned char ch) noexcept
{
    return (ch >= 0x21U) && (ch <= 0x7EU);
}

/// @brief Test whether `ch` is an ASCII control byte.
/// @param ch Byte value.
/// @return True for `< 0x20` or `0x7F`.
constexpr bool isPosixCntrl(unsigned char ch) noexcept
{
    return (ch < 0x20U) || (ch == 0x7FU);
}

/// @brief Test whether `ch` is ASCII punctuation.
/// @param ch Byte value.
/// @return True for visible non-alphanumeric bytes.
constexpr bool isPosixPunct(unsigned char ch) noexcept
{
    return isPosixGraph(ch) && !isPosixAlnum(ch);
}

/// @brief Evaluate a named `POSIX` character class (`alpha`, `digit`, and others).
/// @param name Class name slice without `[:` and `:]`.
/// @param nameLen Byte length of `name`.
/// @param c Candidate character.
/// @return True when `c` belongs to the named class.
inline bool matchPosixClass(const char* name, size_t nameLen, unsigned char c) noexcept
{
    /// @brief Mapping from POSIX class name to character predicate.
    struct ClassEntry {
        /// @brief POSIX class name.
        const char* label;
        /// @brief Predicate testing byte membership.
        bool (*pred)(unsigned char) noexcept;
    };
    static constexpr ClassEntry kClasses[] = {
        { "digit", &isPosixDigit },
        { "lower", &isPosixLower },
        { "upper", &isPosixUpper },
        { "alpha", &isPosixAlpha },
        { "alnum", &isPosixAlnum },
        { "xdigit", &isPosixXdigit },
        { "space", &isPosixSpace },
        { "blank", &isPosixBlank },
        { "print", &isPosixPrint },
        { "graph", &isPosixGraph },
        { "cntrl", &isPosixCntrl },
        { "punct", &isPosixPunct },
    };
    for (size_t i = 0U; i < sizeof(kClasses) / sizeof(kClasses[0]); ++i) {
        if (sliceEq(name, nameLen, kClasses[i].label))
            return kClasses[i].pred(c);
    }
    return false;
}

/// @brief Parse and test a `[:class:]` token inside a bracket expression.
/// @param p Cursor positioned at `[:`; advanced past `:]` on success.
/// @param c Candidate character.
/// @param icase True to ignore ASCII case.
/// @param matched Output updated to true when `c` matches the class.
/// @return True when a valid `[:class:]` was parsed, or false when unterminated.
inline bool matchBracketPosixClass(const char*& p, unsigned char c, bool icase, bool& matched) noexcept
{
    const char* clsStart = p + 2;
    const char* clsEnd   = clsStart;
    while ((*clsEnd != '\0') && !((clsEnd[0] == ':') && (clsEnd[1] == ']')))
        ++clsEnd;
    if ((clsEnd[0] != ':') || (clsEnd[1] != ']'))
        return false;
    const size_t clsLen        = static_cast<size_t>(clsEnd - clsStart);
    const unsigned char folded = static_cast<unsigned char>(toLowerAscii(static_cast<char>(c)));
    if (matchPosixClass(clsStart, clsLen, c) || (icase && matchPosixClass(clsStart, clsLen, folded)))
        matched = true;
    p = clsEnd + 2;
    return true;
}

/// @brief Test a single literal or `a-z` range element inside a bracket expression.
/// @param p Cursor positioned at the element; advanced past it.
/// @param c Candidate character.
/// @param icase True to ignore ASCII case.
/// @return True when `c` matches the element.
inline bool matchBracketElement(const char*& p, unsigned char c, bool icase) noexcept
{
    const char ch = *p++;
    if ((p[0] == '-') && (p[1] != '\0') && (p[1] != ']')) {
        ++p;
        const char hi           = *p++;
        const unsigned char uc  = icase ? static_cast<unsigned char>(toLowerAscii(static_cast<char>(c))) : c;
        const unsigned char uLo = icase ? static_cast<unsigned char>(toLowerAscii(ch)) : static_cast<unsigned char>(ch);
        const unsigned char uHi = icase ? static_cast<unsigned char>(toLowerAscii(hi)) : static_cast<unsigned char>(hi);
        return (uc >= uLo) && (uc <= uHi);
    }
    return charsEqual(static_cast<char>(c), ch, icase);
}

/// @brief Match a bracket expression `[...]` starting after `[`.
/// @param pat Pattern pointer right after `[`.
/// @param c Candidate character.
/// @param icase True to ignore ASCII case.
/// @param noEscape True to disable backslash escaping (unused inside brackets).
/// @param outEnd Output pointer set past closing `]`.
/// @return `1` on match, `0` on mismatch, or `-1` on unclosed bracket.
inline int matchBracket(
    const char* pat, unsigned char c, bool icase, [[maybe_unused]] bool noEscape, const char*& outEnd) noexcept
{
    const char* p = pat;
    bool negate   = false;
    if ((*p == '!') || (*p == '^')) {
        negate = true;
        ++p;
    }
    bool matched = false;
    bool first   = true;
    while (*p != '\0') {
        if ((*p == ']') && !first) {
            outEnd = p + 1;
            return (matched != negate) ? 1 : 0;
        }
        first = false;
        if ((p[0] == '[') && (p[1] == ':')) {
            if (!matchBracketPosixClass(p, c, icase, matched))
                return -1;
            continue;
        }
        if (matchBracketElement(p, c, icase))
            matched = true;
    }
    return -1;
}

/// @brief Unpacked boolean `FNM_*` matching flags.
struct FnmFlags {
    /// @brief Slash `/` matches only literal `/`.
    bool pathname { false };
    /// @brief Backslash is treated as an ordinary character.
    bool noEscape { false };
    /// @brief Leading period `.` requires an explicit `.` in the pattern.
    bool period { false };
    /// @brief Case-insensitive ASCII matching.
    bool icase { false };
};

/// @brief Test whether `s` contains any `/` byte.
/// @param s Null-terminated string.
/// @return True when `/` appears in `s`.
inline bool containsSlash(const char* s) noexcept
{
    for (const char* t = s; *t != '\0'; ++t) {
        if (*t == '/')
            return true;
    }
    return false;
}

/// @brief Test whether wildcard matching is blocked for `ch` by pathname or period rules.
/// @param ch Candidate character.
/// @param segStart True at string start or right after `/`.
/// @param f Unpacked `FNM_*` flags.
/// @return True when wildcards (`*`, `?`, `[...]`) must not match `ch`.
constexpr bool isWildcardBlocked(char ch, bool segStart, const FnmFlags& f) noexcept
{
    return (f.pathname && (ch == '/')) || (f.period && segStart && (ch == '.'));
}

/// @brief Match a bracket unit starting at `[` against `ch`.
/// @param p Pattern pointer at `[`.
/// @param ch Candidate character.
/// @param f Unpacked `FNM_*` flags.
/// @param nextP Output advanced pattern pointer on match.
/// @return True when matched.
inline bool fnMatchBracketUnit(const char* p, char ch, const FnmFlags& f, const char*& nextP) noexcept
{
    const char* afterBracket = nullptr;
    const int bRc            = matchBracket(p + 1, static_cast<unsigned char>(ch), f.icase, f.noEscape, afterBracket);
    if (bRc < 0) {
        nextP = p + 1;
        return charsEqual(ch, '[', f.icase);
    }
    if (bRc > 0) {
        nextP = afterBracket;
        return true;
    }
    return false;
}

/// @brief Match one non-wildcard pattern unit at `p` against character `ch`.
/// @param p Current pattern pointer.
/// @param ch Candidate character.
/// @param segStart True at string start or right after `/`.
/// @param f Unpacked `FNM_*` flags.
/// @param nextP Output advanced pattern pointer on match.
/// @return True when `ch` matched the unit.
inline bool fnMatchUnit(const char* p, char ch, bool segStart, const FnmFlags& f, const char*& nextP) noexcept
{
    if (*p == '?') {
        if (isWildcardBlocked(ch, segStart, f))
            return false;
        nextP = p + 1;
        return true;
    }
    if (*p == '[')
        return !isWildcardBlocked(ch, segStart, f) && fnMatchBracketUnit(p, ch, f, nextP);
    if (*p == '\0')
        return false;
    const bool escaped = !f.noEscape && (*p == '\\') && (p[1] != '\0');
    nextP              = escaped ? (p + 2) : (p + 1);
    return charsEqual(ch, escaped ? p[1] : *p, f.icase);
}

/// @brief Handle a `*` wildcard run in `fnMatchImpl`, updating `starPat`/`starStr`.
/// @param p Pattern cursor positioned at `*`; advanced past all consecutive `*`.
/// @param s Current string cursor.
/// @param segStart True at string start or right after `/`.
/// @param f Unpacked `FNM_*` flags.
/// @param outRc Output return value (`0` or `1`) when matching stops immediately.
/// @return True when matching stops immediately with `outRc`.
inline bool fnMatchHandleStar(const char*& p, const char* s, bool segStart, const FnmFlags& f, int& outRc) noexcept
{
    while (*p == '*')
        ++p;
    if (f.period && segStart && (*s == '.')) {
        outRc = 1;
        return true;
    }
    if (*p == '\0') {
        outRc = (f.pathname && containsSlash(s)) ? 1 : 0;
        return true;
    }
    return false;
}

/// @brief Test whether string cursor `s` is at the start of a path segment.
/// @param s Current string cursor.
/// @param str Start of input string.
/// @param atStart Initial segment-start flag for `str`.
/// @param pathname True when `FNM_PATHNAME` is active.
/// @return True when `s` is at a segment boundary.
constexpr bool fnMatchIsSegStart(const char* s, const char* str, bool atStart, bool pathname) noexcept
{
    return (s == str) ? atStart : (pathname && (s[-1] == '/'));
}

/// @brief Iterative `fnmatch` helper using two-pointer backtracking with `O(1)` stack.
/// @param pat Pattern string.
/// @param str Target string.
/// @param flags `FNM_*` option bitmask.
/// @param atSegmentStart True at string start or right after slash `/`.
/// @return Zero on match, or `1` on mismatch.
inline int fnMatchImpl(const char* pat, const char* str, int flags, bool atSegmentStart) noexcept
{
    const FnmFlags f {
        (static_cast<unsigned int>(flags) & static_cast<unsigned int>(kFnmPathname)) != 0,
        (static_cast<unsigned int>(flags) & static_cast<unsigned int>(kFnmNoEscape)) != 0,
        (static_cast<unsigned int>(flags) & static_cast<unsigned int>(kFnmPeriod)) != 0,
        (static_cast<unsigned int>(flags) & static_cast<unsigned int>(kFnmCaseFold)) != 0,
    };
    const char* p       = pat;
    const char* s       = str;
    const char* starPat = nullptr;
    const char* starStr = nullptr;

    while (*s != '\0') {
        const bool segStart = fnMatchIsSegStart(s, str, atSegmentStart, f.pathname);
        if (*p == '*') {
            int doneRc = 0;
            if (fnMatchHandleStar(p, s, segStart, f, doneRc))
                return doneRc;
            starPat = p;
            starStr = s;
            continue;
        }
        const char* nextP = p;
        if (fnMatchUnit(p, *s, segStart, f, nextP)) {
            if (f.pathname && (*s == '/'))
                starPat = nullptr;
            p = nextP;
            ++s;
            continue;
        }
        if ((starPat == nullptr) || (f.pathname && (*starStr == '/')))
            return 1;
        p = starPat;
        s = ++starStr;
    }
    while (*p == '*')
        ++p;
    return (*p == '\0') ? 0 : 1;
}

/// @brief Decode one hexadecimal, octal, or decimal digit for `parseIpv4Part`.
/// @param ch Input byte.
/// @param base Numeric base (`8`, `10`, or `16`).
/// @return Digit value in `[0, base)`, or `-1` when invalid.
constexpr int ipv4DigitValue(char ch, uint64_t base) noexcept
{
    int d = -1;
    if ((ch >= '0') && (ch <= '9'))
        d = ch - '0';
    else if ((ch >= 'a') && (ch <= 'f'))
        d = ch - 'a' + 10;
    else if ((ch >= 'A') && (ch <= 'F'))
        d = ch - 'A' + 10;
    return ((d >= 0) && (static_cast<uint64_t>(d) < base)) ? d : -1;
}

/// @brief Detect numeric base (`8`, `10`, or `16`) for an `IPv4` part and advance past `0x`.
/// @param p Cursor positioned at first digit.
/// @param outBase Output numeric base.
/// @return True when valid prefix was parsed.
inline bool parseIpv4Base(const char*& p, uint64_t& outBase) noexcept
{
    if ((*p < '0') || (*p > '9'))
        return false;
    if ((p[0] == '0') && ((p[1] == 'x') || (p[1] == 'X'))) {
        p += 2;
        if ((*p == '\0') || (*p == '.'))
            return false;
        outBase = 16ULL;
        return true;
    }
    // else: intentionally unhandled
    outBase = ((p[0] == '0') && (p[1] >= '0') && (p[1] <= '7')) ? 8ULL : 10ULL;
    return true;
}

/// @brief Parse one hexadecimal, octal, or decimal `IPv4` numeric part.
/// @param p Cursor advanced past the parsed part.
/// @param outPart Output 32-bit part value.
/// @return True when a valid part was parsed.
inline bool parseIpv4Part(const char*& p, uint32_t& outPart) noexcept
{
    uint64_t base = 10ULL;
    if (!parseIpv4Base(p, base))
        return false;
    uint64_t val = 0ULL;
    while ((*p != '\0') && (*p != '.')) {
        const int d = ipv4DigitValue(*p++, base);
        if (d < 0)
            return false;
        val = val * base + static_cast<uint64_t>(d);
        if (val > 0xFFFFFFFFULL)
            return false;
    }
    outPart = static_cast<uint32_t>(val);
    return true;
}

/// @brief Pack 1 to 4 parsed `IPv4` parts into a 32-bit host-order address.
/// @param parts Parsed numeric parts.
/// @param count Number of parts (`1..4`).
/// @param outHostOrder Output 32-bit host-order `IPv4` address.
/// @return True when every part fits within its allowed bit width.
inline bool packIpv4Parts(const uint32_t* parts, size_t count, uint32_t& outHostOrder) noexcept
{
    static constexpr uint32_t kTailLimits[4] = { 0xFFFFFFFFU, 0xFFFFFFU, 0xFFFFU, 0xFFU };
    for (size_t i = 0U; i + 1U < count; ++i) {
        if (parts[i] > 0xFFU)
            return false;
    }
    if (parts[count - 1U] > kTailLimits[count - 1U])
        return false;
    uint32_t addr = parts[count - 1U];
    for (size_t i = 0U; i + 1U < count; ++i)
        addr |= parts[i] << (24U - static_cast<unsigned>(i * 8U));
    outHostOrder = addr;
    return true;
}

} // namespace detail

/// @brief Match `str` against shell wildcard `pattern` with `flags`.
/// @param pattern Shell wildcard pattern string.
/// @param str Candidate string.
/// @param flags `FNM_*` option bitmask.
/// @return Zero on match, or `1` when `str` does not match.
inline int fnMatch(const char* pattern, const char* str, int flags) noexcept
{
    if ((pattern == nullptr) || (str == nullptr))
        return 1;
    return detail::fnMatchImpl(pattern, str, flags, true);
}

/// @brief Parse `IPv4` address string (`a.b.c.d` or 1/2/3-part form) into host byte order.
/// @param s Input string.
/// @param outHostOrder Output 32-bit host-order `IPv4` address.
/// @return True when `s` is a valid `IPv4` address.
inline bool parseIpv4(const char* s, uint32_t& outHostOrder) noexcept
{
    if ((s == nullptr) || (*s == '\0'))
        return false;
    uint32_t parts[4] { };
    size_t count  = 0U;
    const char* p = s;
    for (;;) {
        if ((count >= 4U) || !detail::parseIpv4Part(p, parts[count++]))
            return false;
        if (*p == '\0')
            break;
        if (*p != '.')
            return false;
        ++p;
        if (*p == '\0')
            return false;
    }
    return detail::packIpv4Parts(parts, count, outHostOrder);
}

/// @brief Format a 32-bit host-order `IPv4` address into dotted-quad `a.b.c.d`.
/// @param hostOrder Host-order 32-bit `IPv4` address.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return True when formatted string fits in `out`.
inline bool formatIpv4(uint32_t hostOrder, char* out, size_t cap) noexcept
{
    if ((out == nullptr) || (cap < 8U))
        return false;
    size_t pos = 0U;
    for (int i = 3; i >= 0; --i) {
        const uint32_t octet = (hostOrder >> static_cast<unsigned>(i * 8)) & 0xFFU;
        char digits[4] { };
        size_t dlen = 0U;
        uint32_t v  = octet;
        do {
            digits[dlen++] = static_cast<char>(static_cast<unsigned int>('0') + (v % 10U));
            v /= 10U;
        } while (v > 0U);
        if (pos + dlen + (i > 0 ? 2U : 1U) > cap)
            return false;
        while (dlen > 0U)
            out[pos++] = digits[--dlen];
        if (i > 0)
            out[pos++] = '.';
    }
    out[pos] = '\0';
    return true;
}

/// @brief Long option descriptor matching `struct option` in `<getopt.h>`.
struct GetoptOption {
    /// @brief Long option name string.
    const char* name;
    /// @brief Argument requirement (`0` none, `1` required, `2` optional).
    int hasArg;
    /// @brief Optional pointer receiving `val` when matched.
    int* flag;
    /// @brief Return value or stored value when matched.
    int val;
};

/// @brief Mutable state for `getoptStep` command-line parsing.
struct GetoptState {
    /// @brief Next `argv` index to inspect (starts at `1`).
    int optind { 1 };
    /// @brief Enable diagnostic output (`1` enabled, `0` silent).
    int opterr { 1 };
    /// @brief Unrecognized option character on error.
    int optopt { '?' };
    /// @brief Current option argument pointer.
    char* optarg { nullptr };
    /// @brief Intra-element cursor inside clustered short options.
    int nextCharOffset { 0 };
};

/// @brief Input parameters for one `getoptStep` command-line parse step.
struct GetoptRequest {
    /// @brief Argument count.
    int argc { 0 };
    /// @brief Argument vector.
    char* const* argv { nullptr };
    /// @brief Short option specification string.
    const char* optstring { nullptr };
    /// @brief Optional null-terminated `GetoptOption` array.
    const GetoptOption* longopts { nullptr };
    /// @brief Optional output pointer receiving matched long option index.
    int* longindex { nullptr };
};

/// @brief Internal `getopt` parsing helpers.
namespace detail {

/// @brief Resolve argument and return value for a matched long option `opt`.
/// @param req Command-line option request.
/// @param opt Matched option descriptor.
/// @param eq Pointer to `=` or terminating `\0` in `argv` token.
/// @param returnMissingColon True when missing arguments return `:`.
/// @param st Mutable parser state.
/// @return Option return code (`0`, `opt.val`, `?`, or `:`).
inline int getoptFinishLong(const GetoptRequest& req, const GetoptOption& opt,
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores non-const eq into st.optarg
    char* eq, bool returnMissingColon, GetoptState& st) noexcept
{
    if (*eq == '=') {
        if (opt.hasArg == 0) {
            st.optopt = opt.val;
            return '?';
        }
        st.optarg = eq + 1;
    } else if (opt.hasArg == 1) {
        if (st.optind >= req.argc) {
            st.optopt = opt.val;
            return returnMissingColon ? ':' : '?';
        }
        st.optarg = req.argv[st.optind++];
    }
    // else: intentionally unhandled
    if (opt.flag != nullptr) {
        *opt.flag = opt.val;
        return 0;
    }
    return opt.val;
}

/// @brief Parse a `--long[=arg]` option element from `cur`.
/// @param req Command-line option request.
/// @param cur Mutable `argv[optind]` string beginning with `"--"`.
/// @param returnMissingColon True when missing arguments return `:` instead of `?`.
/// @param st Mutable parser state.
/// @return Matched option value, `0` when `flag` is set, `?`, or `:`.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates cur through pointer, reference, or compound operator
inline int getoptMatchLong(const GetoptRequest& req, char* cur, bool returnMissingColon, GetoptState& st) noexcept
{
    char* name = cur + 2;
    char* eq   = name;
    while ((*eq != '\0') && (*eq != '='))
        ++eq;
    const size_t nameLen = static_cast<size_t>(eq - name);
    for (int i = 0; req.longopts[i].name != nullptr; ++i) {
        if ((strLen(req.longopts[i].name) != nameLen) || (strNcmp(req.longopts[i].name, name, nameLen) != 0))
            continue;
        if (req.longindex != nullptr)
            *req.longindex = i;
        ++st.optind;
        return getoptFinishLong(req, req.longopts[i], eq, returnMissingColon, st);
    }
    ++st.optind;
    st.optopt = 0;
    return '?';
}

/// @brief Strip leading `+`, `-`, and `:` modifiers from `optstring`.
/// @param optstring Raw option specification string.
/// @param returnMissingColon Output true when `:` mode is active.
/// @return Pointer to first option character in `optstring`.
inline const char* getoptStripPrefix(const char* optstring, bool& returnMissingColon) noexcept
{
    const char* spec = optstring;
    if ((*spec == '+') || (*spec == '-'))
        ++spec;
    returnMissingColon = (*spec == ':');
    if (returnMissingColon)
        ++spec;
    return spec;
}

/// @brief Parse one short option character from `req.argv[st.optind]`.
/// @param req Command-line option request.
/// @param spec Short option specification past leading `+`, `-`, and `:`.
/// @param returnMissingColon True when missing arguments return `:` instead of `?`.
/// @param st Mutable parser state.
/// @return Option character, `?`, or `:`.
inline int getoptMatchShort(
    const GetoptRequest& req, const char* spec, bool returnMissingColon, GetoptState& st) noexcept
{
    char* cur    = req.argv[st.optind];
    const char c = cur[st.nextCharOffset++];
    if (cur[st.nextCharOffset] == '\0') {
        ++st.optind;
        st.nextCharOffset = 0;
    }
    const char* found = nullptr;
    for (const char* s = spec; *s != '\0'; ++s) {
        if ((*s != ':') && (*s == c)) {
            found = s;
            break;
        }
    }
    if (found == nullptr) {
        st.optopt = static_cast<unsigned char>(c);
        return '?';
    }
    if (found[1] == ':') {
        const bool optionalArg = (found[2] == ':');
        if (st.nextCharOffset > 0) {
            st.optarg = cur + st.nextCharOffset;
            ++st.optind;
            st.nextCharOffset = 0;
        } else if (!optionalArg) {
            if (st.optind >= req.argc) {
                st.optopt = static_cast<unsigned char>(c);
                return returnMissingColon ? ':' : '?';
            }
            st.optarg = req.argv[st.optind++];
        }
        // else: intentionally unhandled
    }
    return static_cast<unsigned char>(c);
}

/// @brief Test whether `cur` begins a command-line option (`-x` or `--...`).
/// @param cur Candidate `argv` string.
/// @return True when `cur` is a non-empty option token.
constexpr bool getoptIsOptionToken(const char* cur) noexcept
{
    return (cur != nullptr) && (cur[0] == '-') && (cur[1] != '\0');
}

} // namespace detail

/// @brief Parse one short or long command-line option from `req`.
/// @param req Command-line arguments and option descriptors.
/// @param st Mutable parser state.
/// @return Option character, `0` when `flag` is set, `'?'`/`':'` on error, or `-1`.
inline int getoptStep(const GetoptRequest& req, GetoptState& st) noexcept
{
    st.optarg = nullptr;
    if (st.optind < 1)
        st.optind = 1;
    if ((req.argv == nullptr) || (req.optstring == nullptr) || (st.optind >= req.argc))
        return -1;

    bool returnMissingColon = false;
    const char* spec        = detail::getoptStripPrefix(req.optstring, returnMissingColon);

    if (st.nextCharOffset <= 0) {
        char* cur = req.argv[st.optind];
        if (!detail::getoptIsOptionToken(cur))
            return -1;
        if ((cur[1] == '-') && (cur[2] == '\0')) {
            ++st.optind;
            return -1;
        }
        if ((req.longopts != nullptr) && (cur[1] == '-'))
            return detail::getoptMatchLong(req, cur, returnMissingColon, st);
        st.nextCharOffset = 1;
    }
    return detail::getoptMatchShort(req, spec, returnMissingColon, st);
}

/// @brief Regex match offset pair matching `regmatch_t`.
struct RegexMatch {
    /// @brief Inclusive start byte offset, or `-1`.
    int64_t rmSo { -1 };
    /// @brief Exclusive end byte offset, or `-1`.
    int64_t rmEo { -1 };
};

/// @brief AST node opcodes for `RegexProgram`.
enum class RegexOp : uint8_t {
    /// @brief Literal character match.
    Literal = 0,
    /// @brief Wildcard dot match.
    Any = 1,
    /// @brief Start-of-line anchor (`^`).
    Bol = 2,
    /// @brief End-of-line anchor (`$`).
    Eol = 3,
    /// @brief Bracket character class match.
    Class = 4,
    /// @brief Concatenation sequence (`left` then `right`).
    Concat = 5,
    /// @brief Alternation (`left` or `right`).
    Alt = 6,
    /// @brief Bounded or unbounded repetition (`min` to `max`).
    Repeat = 7,
    /// @brief Capturing group wrapper (`groupIdx`).
    Group = 8,
    /// @brief Empty epsilon match.
    Empty = 9
};

/// @brief Compiled AST node inside `RegexProgram`.
struct RegexNode {
    /// @brief Node operation kind.
    RegexOp op { RegexOp::Empty };
    /// @brief Literal character or class index.
    uint8_t data { 0U };
    /// @brief Left child index or `-1`.
    int16_t left { static_cast<short>(-1) };
    /// @brief Right child index or `-1`.
    int16_t right { static_cast<short>(-1) };
    /// @brief Minimum repeat count or group index.
    int16_t minCount { 0 };
    /// @brief Maximum repeat count (`-1` for unbounded).
    int16_t maxCount { 0 };
};

/// @brief 256-bit character class bitmap for bracket expressions.
struct RegexCharClass {
    /// @brief Bitmask covering all 256 byte values.
    uint64_t bits[4] { };
    /// @brief True when class is negated (`[^...]`).
    bool negate { false };

    /// @brief Mark byte `c` inside this bitmap.
    /// @param c Byte value (`0..255`).
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    constexpr void set(unsigned char c) noexcept
    {
        bits[static_cast<unsigned int>(c) >> 6U] |= (1ULL << (c & 63U));
    }

    /// @brief Test whether byte `c` matches this character class.
    /// @param c Candidate byte value.
    /// @return True when `c` matches after negation.
    constexpr bool test(unsigned char c) const noexcept
    {
        const bool inSet = (bits[static_cast<unsigned int>(c) >> 6U] & (1ULL << (c & 63U))) != 0ULL;
        return negate ? !inSet : inSet;
    }
};

/// @brief Compiled `POSIX` `BRE` or `ERE` regular expression program.
struct RegexProgram {
    /// @brief AST node storage.
    RegexNode nodes[kMaxRegexNodes] { };
    /// @brief Number of allocated AST nodes.
    size_t nodeCount { 0U };
    /// @brief Character class storage.
    RegexCharClass classes[kMaxRegexClasses] { };
    /// @brief Number of allocated character classes.
    size_t classCount { 0U };
    /// @brief Root AST node index, or `-1`.
    int16_t root { static_cast<short>(-1) };
    /// @brief Total capturing subexpressions (`1..kMaxRegexGroups-1`).
    size_t subCount { 0U };
    /// @brief Compilation flags (`kReg*`).
    int cflags { 0 };
};

namespace detail {

/// @brief Set byte `ch` in `cls`, adding both ASCII case forms when `icase`.
/// @param cls Target character class.
/// @param ch Byte value to set.
/// @param icase True to add the opposite case form as well.
inline constexpr void setWithCase(RegexCharClass& cls, unsigned char ch, bool icase) noexcept
{
    cls.set(ch);
    if (icase) {
        cls.set(static_cast<unsigned char>(toLowerAscii(static_cast<char>(ch))));
        cls.set(static_cast<unsigned char>(toUpperAscii(static_cast<char>(ch))));
    }
}

/// @brief Recursive-descent parser state for `compileRegex`.
struct RegexParser {
    /// @brief Target `RegexProgram`.
    RegexProgram& prog;
    /// @brief Current pattern cursor.
    const char* p { nullptr };
    /// @brief True for `REG_EXTENDED` (`ERE`), false for `BRE`.
    bool ere { false };
    /// @brief True for `REG_ICASE`.
    bool icase { false };
    /// @brief True when the active locale is `UTF-8` (multibyte patterns).
    bool utf8 { false };
    /// @brief Remaining `UTF-8` continuation bytes to consume verbatim.
    int utf8Skip { 0 };
    /// @brief Set on syntax or capacity error.
    bool error { false };
    /// @brief Current parenthesized group nesting depth.
    size_t depth { 0U };

    /// @brief Allocate a new node index in `prog`.
    /// @param op Node opcode.
    /// @return Node index, or `-1` on capacity overflow.
    int16_t allocNode(RegexOp op) noexcept
    {
        if (prog.nodeCount >= kMaxRegexNodes) {
            error = true;
            return static_cast<short>(-1);
        }
        const int16_t idx = static_cast<int16_t>(prog.nodeCount++);
        prog.nodes[idx]   = RegexNode { op, 0U, -1, -1, 0, 0 };
        return idx;
    }

    /// @brief Parse a `[:class:]` element inside a regex bracket expression.
    /// @param cls Target character class bitmap.
    /// @return True when a POSIX class was consumed.
    bool parseBracketPosixClass(RegexCharClass& cls) noexcept
    {
        if ((p[0] != '[') || (p[1] != ':'))
            return false;
        const char* s = p + 2;
        const char* e = s;
        while ((*e != '\0') && !((e[0] == ':') && (e[1] == ']')))
            ++e;
        if ((e[0] != ':') || (e[1] != ']'))
            return false;
        const size_t len = static_cast<size_t>(e - s);
        for (unsigned int ch = 0U; ch < 256U; ++ch) {
            const unsigned char uc = static_cast<unsigned char>(ch);
            if (matchPosixClass(s, len, uc))
                setWithCase(cls, uc, icase);
        }
        p = e + 2;
        return true;
    }

    /// @brief Parse bracket expression `[...]` into a `RegexOp::Class` node.
    /// @return Node index, or `-1` on syntax error.
    int16_t parseBracket() noexcept
    {
        if (prog.classCount >= kMaxRegexClasses) {
            error = true;
            return static_cast<short>(-1);
        }
        RegexCharClass cls { };
        if (*p == '^') {
            cls.negate = true;
            ++p;
        }
        bool first = true;
        while (*p != '\0') {
            if ((*p == ']') && !first) {
                ++p;
                const uint8_t clsIdx = static_cast<uint8_t>(prog.classCount++);
                prog.classes[clsIdx] = cls;
                const int16_t n      = allocNode(RegexOp::Class);
                if (n >= 0)
                    prog.nodes[n].data = clsIdx;
                return n;
            }
            first = false;
            if (parseBracketPosixClass(cls))
                continue;
            const unsigned char lo = static_cast<unsigned char>(*p++);
            if ((p[0] == '-') && (p[1] != '\0') && (p[1] != ']')) {
                ++p;
                const unsigned char hi = static_cast<unsigned char>(*p++);
                for (unsigned int ch = lo; ch <= hi; ++ch)
                    setWithCase(cls, static_cast<unsigned char>(ch), icase);
            } else {
                setWithCase(cls, lo, icase);
            }
        }
        error = true;
        return static_cast<short>(-1);
    }

    /// @brief Parse one bounded decimal repeat count up to `kRegDupMax`.
    /// @param outVal Output parsed integer.
    /// @return True when valid digits were parsed within bounds.
    bool parseIntervalCount(int32_t& outVal) noexcept
    {
        if ((*p < '0') || (*p > '9'))
            return false;
        int32_t v = 0;
        while ((*p >= '0') && (*p <= '9')) {
            v = v * 10 + (*p - '0');
            if (v > kRegDupMax) {
                error = true;
                return false;
            }
            ++p;
        }
        outVal = v;
        return true;
    }

    /// @brief Test whether the cursor is at the closing `}` or `\}` of an interval.
    /// @param escaped True for `BRE` `\}`.
    /// @return True when at closing delimiter.
    bool atIntervalClose(bool escaped) const noexcept
    {
        return escaped ? ((p[0] == '\\') && (p[1] == '}')) : (*p == '}');
    }

    /// @brief Parse `{m,n}` quantifier after `{` or `\{`.
    /// @param escaped True when parsing `BRE` `\{m,n\}`.
    /// @param minOut Output minimum repeat count.
    /// @param maxOut Output maximum repeat count (`-1` unbounded).
    /// @return True when quantifier parsed cleanly.
    bool parseInterval(bool escaped, int16_t& minOut, int16_t& maxOut) noexcept
    {
        int32_t m = 0;
        if (!parseIntervalCount(m))
            return false;
        int32_t n = m;
        if (*p == ',') {
            ++p;
            if (atIntervalClose(escaped))
                n = -1;
            else if (!parseIntervalCount(n))
                return false;
        }
        if (!atIntervalClose(escaped))
            return false;
        p += escaped ? 2 : 1;
        if ((n >= 0) && (m > n)) {
            error = true;
            return false;
        }
        minOut = static_cast<int16_t>(m);
        maxOut = static_cast<int16_t>(n);
        return true;
    }

    /// @brief Parse a single literal byte, validating UTF-8 lead sequences when enabled.
    /// @return AST node index, or `-1` on invalid UTF-8.
    int16_t parseLiteralAtom() noexcept
    {
        if (utf8Skip > 0) {
            --utf8Skip;
            const int16_t node = allocNode(RegexOp::Literal);
            if (node >= 0)
                prog.nodes[node].data = static_cast<uint8_t>(*p++);
            return node;
        }
        const int seqLen = utf8 ? utf8ValidLen(p) : 1;
        if (seqLen == 0) {
            error = true;
            return static_cast<short>(-1);
        }
        const int16_t node = allocNode(RegexOp::Literal);
        if (node >= 0)
            prog.nodes[node].data = static_cast<uint8_t>(*p++);
        if (seqLen > 1)
            utf8Skip = seqLen - 1;
        return node;
    }

    /// @brief Parse a parenthesised capture group `(...)` or `\(...\)`.
    /// @return AST group node index, or `-1` on error.
    int16_t parseGroupAtom() noexcept
    {
        if (!canEnterRegexGroup(depth, prog.subCount)) {
            error = true;
            return static_cast<short>(-1);
        }
        p += ere ? 1 : 2;
        const size_t gid = ++prog.subCount;
        ++depth;
        const int16_t inner = parseAlt();
        --depth;
        if ((ere && (*p != ')')) || (!ere && !((p[0] == '\\') && (p[1] == ')')))) {
            error = true;
            return static_cast<short>(-1);
        }
        p += ere ? 1 : 2;
        const int16_t node = allocNode(RegexOp::Group);
        if (node >= 0) {
            prog.nodes[node].left     = inner;
            prog.nodes[node].minCount = static_cast<int16_t>(gid);
        }
        return node;
    }

    /// @brief Wrap `node` in a `RegexOp::Repeat` node with bounds `[minC, maxC]`.
    /// @param node Child AST node.
    /// @param minC Minimum repeat count.
    /// @param maxC Maximum repeat count (`-1` unbounded).
    /// @return Allocated repeat node index, or `-1`.
    int16_t wrapRepeat(int16_t node, int16_t minC, int16_t maxC) noexcept
    {
        const int16_t rep = allocNode(RegexOp::Repeat);
        if (rep >= 0) {
            prog.nodes[rep].left     = node;
            prog.nodes[rep].minCount = minC;
            prog.nodes[rep].maxCount = maxC;
        }
        return rep;
    }

    /// @brief Match an `ERE` operator `ch` or `BRE` escaped `\ch` and advance `p`.
    /// @param ch Operator character (`+`, `?`, `{`, `(`).
    /// @return True when the operator matches.
    bool matchOp(char ch) noexcept
    {
        if (ere && (*p == ch)) {
            ++p;
            return true;
        }
        if (!ere && (p[0] == '\\') && (p[1] == ch)) {
            p += 2;
            return true;
        }
        return false;
    }

    /// @brief Try to consume one postfix quantifier and wrap `node`.
    /// @param node Active atom AST node; updated when a quantifier is consumed.
    /// @return True when a quantifier was applied.
    bool tryApplyQuantifier(int16_t& node) noexcept
    {
        if (*p == '*') {
            ++p;
            node = wrapRepeat(node, 0, static_cast<short>(-1));
            return true;
        }
        if (matchOp('+')) {
            node = wrapRepeat(node, 1, static_cast<short>(-1));
            return true;
        }
        if (matchOp('?')) {
            node = wrapRepeat(node, 0, 1);
            return true;
        }
        const char* saved = p;
        if (matchOp('{')) {
            int16_t minC = 0;
            int16_t maxC = 0;
            if (!parseInterval(!ere, minC, maxC)) {
                p = saved;
                return false;
            }
            // else: intentionally unhandled
            node = wrapRepeat(node, minC, maxC);
            return true;
        }
        return false;
    }

    /// @brief Apply zero or more postfix quantifiers (`*`, `+`, `?`, `{m,n}`) to `node`.
    /// @param node Base atom AST node.
    /// @return Quantified AST node, or `-1` on syntax error.
    int16_t parseQuantifiers(int16_t node) noexcept
    {
        while (tryApplyQuantifier(node)) { }
        return static_cast<short>(error ? -1 : node);
    }

    /// @brief Test whether the cursor starts a group (`(` in `ERE`, `\(` in `BRE`).
    /// @return True when a group opening delimiter is at `p`.
    bool atGroupOpen() const noexcept
    {
        return (ere && (*p == '(')) || (!ere && (p[0] == '\\') && (p[1] == '('));
    }

    /// @brief Parse one regex atom without trailing quantifiers.
    /// @return AST node index, or `-1`.
    int16_t parsePrimaryAtom() noexcept
    {
        if ((*p == '^') || (*p == '$') || (*p == '.')) {
            const char ch = *p++;
            return allocNode(ch == '^' ? RegexOp::Bol : (ch == '$' ? RegexOp::Eol : RegexOp::Any));
        }
        if (*p == '[') {
            ++p;
            return parseBracket();
        }
        if (atGroupOpen())
            return parseGroupAtom();
        if ((*p == '\\') && (p[1] != '\0'))
            ++p;
        return parseLiteralAtom();
    }

    /// @brief Parse one regex atom plus optional postfix quantifier.
    /// @return AST node index, or `-1`.
    int16_t parseAtom() noexcept
    {
        const int16_t node = parsePrimaryAtom();
        if (error)
            return static_cast<short>(-1);
        return parseQuantifiers(node);
    }

    /// @brief Test whether the parser cursor sits at a sequence boundary (`|`, `)`, or `NUL`).
    /// @return True when `parseSeq` stops.
    bool atSeqEnd() const noexcept
    {
        if (*p == '\0')
            return true;
        if (ere)
            return (*p == '|') || (*p == ')');
        return (p[0] == '\\') && ((p[1] == '|') || (p[1] == ')'));
    }

    /// @brief Parse a concatenated sequence of atoms.
    /// @return AST node index, or `-1`.
    int16_t parseSeq() noexcept
    {
        int16_t head = static_cast<short>(-1);
        while (!atSeqEnd()) {
            const int16_t atom = parseAtom();
            if (error)
                return static_cast<short>(-1);
            if (head < 0) {
                head = atom;
            } else {
                const int16_t cat = allocNode(RegexOp::Concat);
                if (cat >= 0) {
                    prog.nodes[cat].left  = head;
                    prog.nodes[cat].right = atom;
                }
                head = cat;
            }
        }
        return head >= 0 ? head : allocNode(RegexOp::Empty);
    }

    /// @brief Parse alternation branches separated by `|` or `\|`.
    /// @return AST node index, or `-1`.
    int16_t parseAlt() noexcept
    {
        int16_t head = parseSeq();
        while (!error && ((ere && (*p == '|')) || (!ere && (p[0] == '\\') && (p[1] == '|')))) {
            p += ere ? 1 : 2;
            const int16_t rhs = parseSeq();
            const int16_t alt = allocNode(RegexOp::Alt);
            if (alt >= 0) {
                prog.nodes[alt].left  = head;
                prog.nodes[alt].right = rhs;
            }
            head = alt;
        }
        return head;
    }
};

/// @brief Maximum instructions in a compiled iterative `NFA` program.
inline constexpr size_t kMaxNfaInsts = 512U;
/// @brief Maximum 64-bit words required for a `kMaxNfaInsts` bitset.
inline constexpr size_t kNfaBitWords = (kMaxNfaInsts + 63U) / 64U;
/// @brief Maximum active threads retained by the bounded iterative Pike `VM`.
inline constexpr size_t kMaxPikeThreads = 16U;

/// @brief Instruction opcodes for the iterative `NFA` engine.
enum class NfaOp : uint8_t {
    /// @brief Accepting match state.
    Match = 0U,
    /// @brief Epsilon branch splitting to `out1` (preferred) then `out2`.
    Split = 1U,
    /// @brief Unconditional epsilon jump to `out1`.
    Jmp = 2U,
    /// @brief Beginning-of-line anchor (`^`).
    Bol = 3U,
    /// @brief End-of-line anchor (`$`).
    Eol = 4U,
    /// @brief Wildcard single-byte transition (`.`).
    Any = 5U,
    /// @brief Single literal byte transition.
    Literal = 6U,
    /// @brief Character-class bitmap transition.
    Class = 7U,
    /// @brief Record current input offset into capture slot `data`.
    Save = 8U
};

/// @brief Compact bytecode instruction for the iterative `NFA` engine.
struct NfaInst {
    /// @brief Instruction opcode.
    NfaOp op { NfaOp::Match };
    /// @brief Literal byte, class index, or capture slot index.
    uint8_t data { 0U };
    /// @brief Primary successor instruction index.
    int16_t out1 { static_cast<short>(-1) };
    /// @brief Secondary successor instruction index (`Split` only).
    int16_t out2 { static_cast<short>(-1) };
};

/// @brief Compiled iterative `NFA` instruction array.
struct NfaProgram {
    /// @brief Instruction storage.
    NfaInst insts[kMaxNfaInsts] { };
    /// @brief Number of emitted instructions.
    size_t count { 0U };
    /// @brief Entry instruction index.
    int16_t startPc { 0 };

    /// @brief Append one instruction to the program.
    /// @param op Opcode.
    /// @param data Literal byte, class index, or capture slot.
    /// @param out1 Primary successor program counter (`PC`).
    /// @param out2 Secondary successor program counter.
    /// @return Emitted instruction index, or `-1` on capacity overflow.
    int16_t emit(NfaOp op, uint8_t data, int16_t out1, int16_t out2 = static_cast<short>(-1)) noexcept
    {
        if (count >= kMaxNfaInsts)
            return static_cast<short>(-1);
        const int16_t pc = static_cast<int16_t>(count++);
        insts[pc]        = NfaInst { op, data, out1, out2 };
        return pc;
    }
};

/// @brief Iterative `AST`-to-`NFA` lowering compiler state.
struct NfaCompiler {
    /// @brief Continuation frame driving iterative AST lowering into bytecode.
    struct Frame {
        /// @brief AST node being compiled.
        int16_t node { static_cast<short>(-1) };
        /// @brief Continuation program counter reached after `node` finishes.
        int16_t exitPc { static_cast<short>(-1) };
        /// @brief Result slot index inside `results[]` receiving entry program counter.
        int16_t outSlot { static_cast<short>(-1) };
        /// @brief Compilation phase (`0` enter, `1..3` patch/continue).
        uint8_t phase { 0U };
        /// @brief Auxiliary program counter saved across phases.
        int16_t auxPc { static_cast<short>(-1) };
        /// @brief Auxiliary slot index saved across phases.
        int16_t auxSlot { static_cast<short>(-1) };
        /// @brief Remaining mandatory repeat copies.
        int16_t remMin { 0 };
        /// @brief Remaining optional repeat copies (`-1` unbounded).
        int16_t remOpt { 0 };
    };

    /// @brief Source AST program.
    const RegexProgram& prog;
    /// @brief Output `NFA` program.
    NfaProgram& out;
    /// @brief Continuation frame stack.
    Frame stack[192] { };
    /// @brief Slot array storing compiled entry PCs.
    int16_t results[192] { };
    /// @brief Active stack depth.
    size_t sp { 0U };
    /// @brief Allocated result slot count.
    size_t rp { 0U };

    /// @brief Push one lowering frame onto `stack`.
    /// @param f Frame to push.
    /// @return True when space remained.
    bool pushFrame(const Frame& f) noexcept
    {
        if (sp >= 192U)
            return false;
        stack[sp++] = f;
        return true;
    }

    /// @brief Allocate one result slot index in `results`.
    /// @return Slot index, or `-1` on overflow.
    int16_t allocResult() noexcept
    {
        if (rp >= 192U)
            return static_cast<short>(-1);
        const int16_t idx = static_cast<int16_t>(rp++);
        results[idx]      = static_cast<short>(-1);
        return idx;
    }

    /// @brief Emit one leaf `NFA` instruction for anchors, wildcards, literals, or classes.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepLeaf(Frame& f, const RegexNode& n) noexcept
    {
        const NfaOp op   = (n.op == RegexOp::Bol) ? NfaOp::Bol
            : (n.op == RegexOp::Eol)              ? NfaOp::Eol
            : (n.op == RegexOp::Any)              ? NfaOp::Any
            : (n.op == RegexOp::Literal)          ? NfaOp::Literal
                                                  : NfaOp::Class;
        const int16_t pc = out.emit(op, n.data, f.exitPc, static_cast<short>(-1));
        if (pc < 0)
            return false;
        results[f.outSlot] = pc;
        --sp;
        return true;
    }

    /// @brief Lower a `RegexOp::Concat` node.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepConcat(Frame& f, const RegexNode& n) noexcept
    {
        if (f.phase == 0U) {
            const int16_t rSlot = allocResult();
            if (rSlot < 0)
                return false;
            f.phase   = 1U;
            f.auxSlot = rSlot;
            return pushFrame(Frame { n.right, f.exitPc, rSlot, 0U, -1, -1, 0, 0 });
        }
        const int16_t rEntry  = results[f.auxSlot];
        const int16_t outSlot = f.outSlot;
        --sp;
        return pushFrame(Frame { n.left, rEntry, outSlot, 0U, -1, -1, 0, 0 });
    }

    /// @brief Lower a `RegexOp::Alt` node.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepAlt(Frame& f, const RegexNode& n) noexcept
    {
        if (f.phase == 0U) {
            const int16_t splitPc = out.emit(NfaOp::Split, 0U, static_cast<short>(-1), static_cast<short>(-1));
            const int16_t lSlot   = allocResult();
            const int16_t rSlot   = allocResult();
            if ((splitPc < 0) || (lSlot < 0) || (rSlot < 0))
                return false;
            f.phase   = 1U;
            f.auxPc   = splitPc;
            f.auxSlot = lSlot;
            f.remMin  = rSlot;
            return pushFrame(Frame { n.left, f.exitPc, lSlot, 0U, -1, -1, 0, 0 })
                && pushFrame(Frame { n.right, f.exitPc, rSlot, 0U, -1, -1, 0, 0 });
        }
        out.insts[f.auxPc].out1 = results[f.auxSlot];
        out.insts[f.auxPc].out2 = results[f.remMin];
        results[f.outSlot]      = f.auxPc;
        --sp;
        return true;
    }

    /// @brief Lower a `RegexOp::Group` node with optional `Save` markers.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepGroup(Frame& f, const RegexNode& n) noexcept
    {
        const size_t gid = static_cast<size_t>(n.minCount);
        if (f.phase == 0U) {
            int16_t closePc = f.exitPc;
            if (gid < kMaxRegexGroups) {
                closePc = out.emit(NfaOp::Save, static_cast<uint8_t>(gid * 2U + 1U), f.exitPc, static_cast<short>(-1));
                if (closePc < 0)
                    return false;
            }
            const int16_t inSlot = allocResult();
            if (inSlot < 0)
                return false;
            f.phase   = 1U;
            f.auxSlot = inSlot;
            return pushFrame(Frame { n.left, closePc, inSlot, 0U, -1, -1, 0, 0 });
        }
        int16_t entryPc = results[f.auxSlot];
        if (gid < kMaxRegexGroups) {
            entryPc = out.emit(NfaOp::Save, static_cast<uint8_t>(gid * 2U), entryPc, static_cast<short>(-1));
            if (entryPc < 0)
                return false;
        }
        results[f.outSlot] = entryPc;
        --sp;
        return true;
    }

    /// @brief Lower one phase of a `RegexOp::Repeat` node.
    /// @param f Active frame.
    /// @param n Source AST node.
    /// @return True on success.
    bool stepRepeat(Frame& f, const RegexNode& n) noexcept
    {
        if (f.phase == 0U) {
            f.remMin = n.minCount;
            f.remOpt = static_cast<short>((n.maxCount < 0) ? -1 : static_cast<int16_t>(n.maxCount - n.minCount));
            f.auxPc  = f.exitPc;
            f.phase  = 1U;
        }
        if (f.phase == 2U) {
            out.insts[f.auxPc].out1 = results[f.auxSlot];
            f.phase                 = 1U;
            return true;
        }
        if (f.phase == 3U) {
            f.auxPc = results[f.auxSlot];
            f.phase = 1U;
            return true;
        }
        if (f.remOpt != 0) {
            const int16_t splitPc = out.emit(NfaOp::Split, 0U, static_cast<short>(-1), f.auxPc);
            const int16_t inSlot  = allocResult();
            if ((splitPc < 0) || (inSlot < 0))
                return false;
            const int16_t childExit = (f.remOpt < 0) ? splitPc : f.auxPc;
            f.remOpt                = static_cast<short>((f.remOpt < 0) ? 0 : static_cast<int16_t>(f.remOpt - 1));
            f.auxSlot               = inSlot;
            f.auxPc                 = splitPc;
            f.phase                 = 2U;
            return pushFrame(Frame { n.left, childExit, inSlot, 0U, -1, -1, 0, 0 });
        }
        if (f.remMin > 0) {
            const int16_t inSlot = allocResult();
            if (inSlot < 0)
                return false;
            --f.remMin;
            f.auxSlot = inSlot;
            f.phase   = 3U;
            return pushFrame(Frame { n.left, f.auxPc, inSlot, 0U, -1, -1, 0, 0 });
        }
        results[f.outSlot] = f.auxPc;
        --sp;
        return true;
    }

    /// @brief Dispatch the top frame on `stack`.
    /// @return True on success.
    bool stepTop() noexcept
    {
        Frame& f = stack[sp - 1U];
        if (f.node < 0) {
            results[f.outSlot] = f.exitPc;
            --sp;
            return true;
        }
        const RegexNode& n = prog.nodes[f.node];
        if (n.op == RegexOp::Empty) {
            results[f.outSlot] = f.exitPc;
            --sp;
            return true;
        }
        if (n.op == RegexOp::Concat)
            return stepConcat(f, n);
        if (n.op == RegexOp::Alt)
            return stepAlt(f, n);
        if (n.op == RegexOp::Group)
            return stepGroup(f, n);
        if (n.op == RegexOp::Repeat)
            return stepRepeat(f, n);
        return stepLeaf(f, n);
    }
};

/// @brief Compile `RegexProgram` AST into an iterative Non-Deterministic Finite Automaton (`NFA`) program.
/// @param prog Source compiled AST program.
/// @param out Output `NfaProgram`.
/// @return True when compilation succeeded within `kMaxNfaInsts`.
inline bool compileNfa(const RegexProgram& prog, NfaProgram& out) noexcept
{
    out.count = 0U;
    if (prog.root < 0)
        return false;
    const int16_t matchPc = out.emit(NfaOp::Match, 0U, static_cast<short>(-1), static_cast<short>(-1));
    if (matchPc < 0)
        return false;
    NfaCompiler compiler { prog, out };
    const int16_t rootSlot = compiler.allocResult();
    if ((rootSlot < 0) || !compiler.pushFrame(NfaCompiler::Frame { prog.root, matchPc, rootSlot, 0U, -1, -1, 0, 0 }))
        return false;
    while (compiler.sp > 0U) {
        if (!compiler.stepTop())
            return false;
    }
    out.startPc = compiler.results[rootSlot];
    return out.startPc >= 0;
}

/// @brief Shared immutable context for NFA execution engines.
struct NfaExecCtx {
    /// @brief Compiled AST holding character classes and flags.
    const RegexProgram& prog;
    /// @brief Compiled NFA bytecode.
    const NfaProgram& nfa;
    /// @brief Input text buffer.
    const char* text { nullptr };
    /// @brief Input text byte length.
    size_t len { 0U };
    /// @brief Execution flags (`kRegNot*`).
    int eflags { 0 };
};

/// @brief Test whether a single input byte matches a consuming `NFA` instruction.
/// @param prog Compiled AST holding character classes and flags.
/// @param inst Consuming `NFA` instruction.
/// @param ch Input byte value.
/// @return True when `ch` satisfies `inst`.
inline bool nfaByteMatches(const RegexProgram& prog, const NfaInst& inst, unsigned char ch) noexcept
{
    const bool icase = (static_cast<unsigned int>(prog.cflags) & static_cast<unsigned int>(kRegIcase)) != 0;
    const bool nl    = (static_cast<unsigned int>(prog.cflags) & static_cast<unsigned int>(kRegNewline)) != 0;
    switch (inst.op) {
    case NfaOp::Any:
        return !nl || (ch != '\n');
    case NfaOp::Literal:
        return charsEqual(static_cast<char>(ch), static_cast<char>(inst.data), icase);
    case NfaOp::Class: {
        if (nl && (ch == '\n'))
            return false;
        if (inst.data >= kMaxRegexClasses)
            return false;
        const unsigned char testCh = icase ? static_cast<unsigned char>(toLowerAscii(static_cast<char>(ch))) : ch;
        return prog.classes[inst.data].test(ch) || (icase && prog.classes[inst.data].test(testCh));
    }
    default:
        return false;
    }
}

/// @brief Check whether a `Bol` or `Eol` anchor matches at byte offset `pos`.
/// @param op Anchor opcode (`Bol` or `Eol`).
/// @param ctx Immutable NFA execution context.
/// @param pos Current byte offset.
/// @return True when the anchor condition holds.
inline bool nfaAnchorMatches(NfaOp op, const NfaExecCtx& ctx, size_t pos) noexcept
{
    const bool nl = (static_cast<unsigned int>(ctx.prog.cflags) & static_cast<unsigned int>(kRegNewline)) != 0;
    if (op == NfaOp::Bol)
        return ((pos == 0U) && ((static_cast<unsigned int>(ctx.eflags) & static_cast<unsigned int>(kRegNotBol)) == 0))
            || (nl && (pos > 0U) && (ctx.text[pos - 1U] == '\n'));
    return ((pos == ctx.len) && ((static_cast<unsigned int>(ctx.eflags) & static_cast<unsigned int>(kRegNotEol)) == 0))
        || (nl && (pos < ctx.len) && (ctx.text[pos] == '\n'));
}

/// @brief Push one valid PC onto a bounded work stack.
/// @param stack Work stack array.
/// @param sp Active stack depth; incremented when pushed.
/// @param cap Capacity of `stack`.
/// @param pc Candidate program counter.
inline void pushWorkPc(int16_t* stack, size_t& sp, size_t cap, int16_t pc) noexcept
{
    if ((pc >= 0) && (sp < cap))
        stack[sp++] = pc;
}

/// @brief Expand epsilon closure from `seedPc` into bitset `set` at offset `pos`.
/// @param ctx Immutable NFA execution context.
/// @param set Target bitset of `kNfaBitWords` words.
/// @param seedPc Entry PC to expand.
/// @param pos Current byte offset for anchor evaluation.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates set through pointer, reference, or compound operator
inline void thompsonAddClosure(const NfaExecCtx& ctx, uint64_t* set, int16_t seedPc, size_t pos) noexcept
{
    int16_t work[64] { };
    size_t wsp = 0U;
    if ((seedPc >= 0) && (static_cast<size_t>(seedPc) < ctx.nfa.count))
        work[wsp++] = seedPc;
    while (wsp > 0U) {
        const int16_t pc   = work[--wsp];
        const size_t word  = static_cast<size_t>(pc) >> 6U;
        const uint64_t bit = 1ULL << (static_cast<size_t>(pc) & 63U);
        if ((set[word] & bit) != 0ULL)
            continue;
        set[word] |= bit;
        const NfaInst& inst = ctx.nfa.insts[pc];
        if (inst.op == NfaOp::Split) {
            pushWorkPc(work, wsp, 64U, inst.out2);
            pushWorkPc(work, wsp, 64U, inst.out1);
        } else if ((inst.op == NfaOp::Jmp) || (inst.op == NfaOp::Save)) {
            pushWorkPc(work, wsp, 64U, inst.out1);
        } else if (((inst.op == NfaOp::Bol) || (inst.op == NfaOp::Eol)) && nfaAnchorMatches(inst.op, ctx, pos)) {
            pushWorkPc(work, wsp, 64U, inst.out1);
        }
        // else: intentionally unhandled
    }
}

/// @brief Advance Thompson active bitset `cur` by one byte `ch` into `nxt`.
/// @param ctx Immutable NFA execution context.
/// @param cur Active state bitset.
/// @param nxt Output next state bitset.
/// @param pos Current byte offset.
/// @return True when at least one state transitioned.
inline bool thompsonStepByte(const NfaExecCtx& ctx, const uint64_t* cur, uint64_t* nxt, size_t pos) noexcept
{
    for (size_t w = 0U; w < kNfaBitWords; ++w)
        nxt[w] = 0ULL;
    const unsigned char ch = static_cast<unsigned char>(ctx.text[pos]);
    bool anyActive         = false;
    for (size_t w = 0U; w < kNfaBitWords; ++w) {
        uint64_t bits = cur[w];
        while (bits != 0ULL) {
            const unsigned b = static_cast<unsigned>(__builtin_ctzll(bits));
            bits &= bits - 1ULL;
            const size_t pc = (w << 6U) + b;
            if ((pc < ctx.nfa.count) && nfaByteMatches(ctx.prog, ctx.nfa.insts[pc], ch)) {
                thompsonAddClosure(ctx, nxt, ctx.nfa.insts[pc].out1, pos + 1U);
                anyActive = true;
            }
        }
    }
    return anyActive;
}

/// @brief Execute linear-time bitset Thompson `NFA` starting at `startPos`.
/// @param ctx Immutable NFA execution context.
/// @param startPos Starting offset.
/// @param outEnd Output longest match end offset.
/// @return True when a match starting at `startPos` exists.
inline bool execThompsonAt(const NfaExecCtx& ctx, size_t startPos, size_t& outEnd) noexcept
{
    uint64_t cur[kNfaBitWords] { };
    uint64_t nxt[kNfaBitWords] { };
    bool matched = false;
    thompsonAddClosure(ctx, cur, ctx.nfa.startPc, startPos);
    for (size_t pos = startPos; pos <= ctx.len; ++pos) {
        if ((cur[0] & 1ULL) != 0ULL) {
            matched = true;
            outEnd  = pos;
        }
        if ((pos == ctx.len) || !thompsonStepByte(ctx, cur, nxt, pos))
            break;
        for (size_t w = 0U; w < kNfaBitWords; ++w)
            cur[w] = nxt[w];
    }
    return matched;
}

/// @brief Active thread state for the bounded iterative Pike `VM`.
struct PikeThread {
    /// @brief Current instruction program counter.
    int16_t pc { 0 };
    /// @brief Captured start and end offsets for each subexpression.
    int32_t sub[kMaxRegexGroups * 2U] { };
};

/// @brief Bounded list of active Pike `VM` threads.
struct PikeList {
    /// @brief Thread storage array.
    PikeThread items[kMaxPikeThreads] { };
    /// @brief Active thread count.
    size_t len { 0U };
};

/// @brief Scratch state for epsilon traversal in `pikeAddThread`.
struct PikeWorkState {
    /// @brief Pending PC stack.
    int16_t pcStack[32] { };
    /// @brief Active PC stack depth.
    size_t wsp { 0U };
    /// @brief Active capture slot snapshot.
    int32_t subSnap[kMaxRegexGroups * 2U] { };
};

/// @brief Advance one epsilon instruction in `pikeAddThread`, returning true when non-epsilon.
/// @param ctx Immutable NFA execution context.
/// @param inst Current NFA instruction.
/// @param ws Mutable epsilon work state.
/// @param pos Current byte offset.
/// @return True when `inst` is a consuming or match instruction to enqueue.
inline bool pikeStepEpsilon(const NfaExecCtx& ctx, const NfaInst& inst, PikeWorkState& ws, size_t pos) noexcept
{
    if (inst.op == NfaOp::Split) {
        pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out2);
        pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out1);
        return false;
    }
    if (inst.op == NfaOp::Jmp) {
        pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out1);
        return false;
    }
    if ((inst.op == NfaOp::Bol) || (inst.op == NfaOp::Eol)) {
        if (nfaAnchorMatches(inst.op, ctx, pos))
            pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out1);
        return false;
    }
    if (inst.op == NfaOp::Save) {
        if (inst.data < kMaxRegexGroups * 2U)
            ws.subSnap[inst.data] = static_cast<int32_t>(pos);
        pushWorkPc(ws.pcStack, ws.wsp, 32U, inst.out1);
        return false;
    }
    return true;
}

/// @brief Expand epsilon transitions from `seed` into `list` at offset `pos`.
/// @param ctx Immutable NFA execution context.
/// @param list Destination thread list.
/// @param visited Per-step visited PC bitset.
/// @param seed Initial thread state.
/// @param pos Current byte offset.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - updates visited bitset via helper
inline void pikeAddThread(
    const NfaExecCtx& ctx, PikeList& list, uint64_t* visited, const PikeThread& seed, size_t pos) noexcept
{
    PikeWorkState ws { };
    for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
        ws.subSnap[i] = seed.sub[i];
    if ((seed.pc >= 0) && (static_cast<size_t>(seed.pc) < ctx.nfa.count))
        ws.pcStack[ws.wsp++] = seed.pc;
    while ((ws.wsp > 0U) && (list.len < kMaxPikeThreads)) {
        const int16_t pc   = ws.pcStack[--ws.wsp];
        const size_t word  = static_cast<size_t>(pc) >> 6U;
        const uint64_t bit = 1ULL << (static_cast<size_t>(pc) & 63U);
        if ((visited[word] & bit) != 0ULL)
            continue;
        visited[word] |= bit;
        if (pikeStepEpsilon(ctx, ctx.nfa.insts[pc], ws, pos)) {
            PikeThread& dst = list.items[list.len++];
            dst.pc          = pc;
            for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
                dst.sub[i] = ws.subSnap[i];
        }
    }
}

/// @brief Execute bounded iterative Pike `VM` preserving capture offsets.
/// @param ctx Immutable NFA execution context.
/// @param startPos Starting offset.
/// @param outEnd Output end offset.
/// @param outCaps Output capture slots (`kMaxRegexGroups`).
/// @return True when a match starting at `startPos` exists.
inline bool execPikeAt(
    const NfaExecCtx& ctx, size_t startPos, size_t& outEnd, RegexMatch outCaps[kMaxRegexGroups]) noexcept
{
    PikeList cur { };
    PikeList nxt { };
    uint64_t visited[kNfaBitWords] { };
    PikeThread init { };
    init.pc = ctx.nfa.startPc;
    for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
        init.sub[i] = -1;
    pikeAddThread(ctx, cur, visited, init, startPos);

    bool matched = false;
    for (size_t pos = startPos; (pos <= ctx.len) && (cur.len > 0U); ++pos) {
        nxt.len = 0U;
        for (size_t w = 0U; w < kNfaBitWords; ++w)
            visited[w] = 0ULL;
        const unsigned char ch
            = static_cast<unsigned char>((pos < ctx.len) ? static_cast<unsigned char>(ctx.text[pos]) : 0U);
        for (size_t t = 0U; t < cur.len; ++t) {
            const NfaInst& inst = ctx.nfa.insts[cur.items[t].pc];
            if (inst.op == NfaOp::Match) {
                matched = true;
                outEnd  = pos;
                for (size_t g = 0U; g < kMaxRegexGroups; ++g) {
                    outCaps[g].rmSo = cur.items[t].sub[g * 2U];
                    outCaps[g].rmEo = cur.items[t].sub[g * 2U + 1U];
                }
                break;
            }
            if ((pos < ctx.len) && nfaByteMatches(ctx.prog, inst, ch)) {
                PikeThread nextSeed = cur.items[t];
                nextSeed.pc         = inst.out1;
                pikeAddThread(ctx, nxt, visited, nextSeed, pos + 1U);
            }
        }
        if (pos == ctx.len)
            break;
        cur = nxt;
    }
    return matched;
}

/// @brief Populate caller `pmatch` array from matched offsets and capture slots.
/// @param start Match start offset.
/// @param endPos Match end offset.
/// @param caps Captured subexpression array.
/// @param nmatch Number of entries in `pmatch`.
/// @param pmatch Caller match array.
inline void fillRegexMatches(
    size_t start, size_t endPos, const RegexMatch* caps, size_t nmatch, RegexMatch* pmatch) noexcept
{
    if ((pmatch == nullptr) || (nmatch == 0U))
        return;
    pmatch[0].rmSo = static_cast<int64_t>(start);
    pmatch[0].rmEo = static_cast<int64_t>(endPos);
    for (size_t i = 1U; i < nmatch; ++i)
        pmatch[i] = (i < kMaxRegexGroups) ? caps[i] : RegexMatch { -1, -1 };
}

} // namespace detail

/// @brief Compile `POSIX` `BRE` or `ERE` `pattern` into `prog`.
/// @param prog Output compiled `RegexProgram`.
/// @param pattern Null-terminated regular expression string.
/// @param cflags Compilation flags (`kReg*`).
/// @param utf8 True when the active locale is `UTF-8`; invalid byte sequences fail.
/// @return Zero on success, or `kRegBadPat` on error.
inline int compileRegex(RegexProgram& prog, const char* pattern, int cflags, bool utf8 = false) noexcept
{
    if (pattern == nullptr)
        return kRegBadPat;
    prog.nodeCount  = 0U;
    prog.classCount = 0U;
    prog.root       = static_cast<short>(-1);
    prog.subCount   = 0U;
    prog.cflags     = cflags;
    detail::RegexParser parser { prog, pattern,
        (static_cast<unsigned int>(cflags) & static_cast<unsigned int>(kRegExtended)) != 0,
        (static_cast<unsigned int>(cflags) & static_cast<unsigned int>(kRegIcase)) != 0, utf8, 0, false };
    prog.root = parser.parseAlt();
    if (parser.error || (*parser.p != '\0'))
        return kRegBadPat;
    detail::NfaProgram nfa { };
    if (!detail::compileNfa(prog, nfa))
        return kRegBadPat;
    return 0;
}

/// @brief Execute compiled `prog` against `text` and fill `pmatch` offsets.
/// @param prog Compiled `RegexProgram`.
/// @param text Null-terminated input string.
/// @param nmatch Number of entries in `pmatch`.
/// @param pmatch Optional array receiving match offsets.
/// @param eflags Execution flags (`kRegNot*`).
/// @return Zero on match, or `kRegNoMatch` when absent.
inline int execRegex(const RegexProgram& prog, const char* text, size_t nmatch, RegexMatch* pmatch, int eflags) noexcept
{
    if ((text == nullptr) || (prog.root < 0))
        return kRegNoMatch;
    detail::NfaProgram nfa { };
    if (!detail::compileNfa(prog, nfa))
        return kRegNoMatch;
    const size_t textLen = strLen(text);
    const detail::NfaExecCtx ctx { prog, nfa, text, textLen, eflags };
    const bool needCaps = ((static_cast<unsigned int>(prog.cflags) & static_cast<unsigned int>(kRegNosub)) == 0)
        && (pmatch != nullptr) && (nmatch > 1U) && (prog.subCount > 0U);
    for (size_t start = 0U; start <= textLen; ++start) {
        size_t endPos = start;
        RegexMatch caps[kMaxRegexGroups] { };
        const bool hit
            = needCaps ? detail::execPikeAt(ctx, start, endPos, caps) : detail::execThompsonAt(ctx, start, endPos);
        if (hit) {
            if ((static_cast<unsigned int>(prog.cflags) & static_cast<unsigned int>(kRegNosub)) == 0)
                detail::fillRegexMatches(start, endPos, caps, nmatch, pmatch);
            return 0;
        }
    }
    return kRegNoMatch;
}

} // namespace victorios::libc
