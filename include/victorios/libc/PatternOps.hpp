#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding pattern matching, `IPv4` parsing, `getopt`, and `POSIX` regex helpers.
namespace victorios::libc {

/// @brief Match `FNM_PATHNAME` flag requiring slash to match slash explicitly.
inline constexpr int kFnmPathname = 1 << 0;
/// @brief Match `FNM_NOESCAPE` flag disabling backslash escaping.
inline constexpr int kFnmNoEscape = 1 << 1;
/// @brief Match `FNM_PERIOD` flag requiring explicit leading dot.
inline constexpr int kFnmPeriod = 1 << 2;
/// @brief Match `FNM_CASEFOLD` flag for case-insensitive matching.
inline constexpr int kFnmCaseFold = 1 << 4;

/// @brief Regex compile flag enabling `ERE` syntax (`REG_EXTENDED`).
inline constexpr int kRegExtended = 1 << 0;
/// @brief Regex compile flag enabling case-insensitive matching (`REG_ICASE`).
inline constexpr int kRegIcase = 1 << 1;
/// @brief Regex compile flag making anchors and dot newline-aware (`REG_NEWLINE`).
inline constexpr int kRegNewline = 1 << 2;
/// @brief Regex compile flag omitting capture offsets (`REG_NOSUB`).
inline constexpr int kRegNosub = 1 << 3;

/// @brief Regex execute flag disabling start-of-line match at index zero (`REG_NOTBOL`).
inline constexpr int kRegNotBol = 1 << 0;
/// @brief Regex execute flag disabling end-of-line match at end of string (`REG_NOTEOL`).
inline constexpr int kRegNotEol = 1 << 1;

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
    return depth < kMaxRegexDepth && subCount < kMaxRegexNodes;
}

/// @brief Internal pattern-matching helper functions.
namespace detail {

    /// @brief Convert ASCII character to lowercase.
    /// @param c Input byte character.
    /// @return Lowercase ASCII character.
    inline constexpr char toLowerAscii(char c) noexcept
    {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
    }

    /// @brief Convert ASCII character to uppercase.
    /// @param c Input byte character.
    /// @return Uppercase ASCII character.
    inline constexpr char toUpperAscii(char c) noexcept
    {
        return (c >= 'a' && c <= 'z') ? static_cast<char>(c - ('a' - 'A')) : c;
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
        const int len = utf8LeadLen(lead);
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
        if (second < lo || second > hi)
            return 0;
        for (int i = 2; i < len; ++i) {
            const unsigned char cont = static_cast<unsigned char>(p[i]);
            if (cont < 0x80U || cont > 0xBFU)
                return 0;
        }
        return len;
    }

    /// @brief Evaluate a named `POSIX` character class (`alpha`, `digit`, and others).
    /// @param name Class name slice without `[:` and `:]`.
    /// @param nameLen Byte length of `name`.
    /// @param c Candidate character.
    /// @return True when `c` belongs to the named class.
    inline bool matchPosixClass(const char* name, size_t nameLen, unsigned char c) noexcept
    {
        auto eq = [&](const char* lit) {
            size_t i = 0U;
            while (lit[i] != '\0' && i < nameLen) {
                if (name[i] != lit[i])
                    return false;
                ++i;
            }
            return lit[i] == '\0' && i == nameLen;
        };
        if (eq("digit"))
            return c >= '0' && c <= '9';
        if (eq("lower"))
            return c >= 'a' && c <= 'z';
        if (eq("upper"))
            return c >= 'A' && c <= 'Z';
        if (eq("alpha"))
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (eq("alnum"))
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (eq("xdigit"))
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (eq("space"))
            return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
        if (eq("blank"))
            return c == ' ' || c == '\t';
        if (eq("print"))
            return c >= 0x20U && c <= 0x7EU;
        if (eq("graph"))
            return c >= 0x21U && c <= 0x7EU;
        if (eq("cntrl"))
            return c < 0x20U || c == 0x7FU;
        if (eq("punct"))
            return (c >= 0x21U && c <= 0x7EU) && !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'));
        return false;
    }

    /// @brief Match a bracket expression `[...]` starting after `'['`.
    /// @param pat Pattern pointer right after `'['`.
    /// @param c Candidate character.
    /// @param icase True to ignore ASCII case.
    /// @param noEscape True to disable backslash escaping (unused inside brackets).
    /// @param outEnd Output pointer set past closing `']'`.
    /// @return `1` on match, `0` on mismatch, or `-1` on unclosed bracket.
    inline int matchBracket(
        const char* pat, unsigned char c, bool icase, [[maybe_unused]] bool noEscape,
        const char*& outEnd) noexcept
    {
        const char* p = pat;
        bool negate = false;
        if (*p == '!' || *p == '^') {
            negate = true;
            ++p;
        }
        bool matched = false;
        bool first = true;
        while (*p != '\0') {
            if (*p == ']' && !first) {
                outEnd = p + 1;
                return (matched != negate) ? 1 : 0;
            }
            first = false;
            if (p[0] == '[' && p[1] == ':') {
                const char* clsStart = p + 2;
                const char* clsEnd = clsStart;
                while (*clsEnd != '\0' && !(clsEnd[0] == ':' && clsEnd[1] == ']'))
                    ++clsEnd;
                if (clsEnd[0] == ':' && clsEnd[1] == ']') {
                    const size_t clsLen = static_cast<size_t>(clsEnd - clsStart);
                    if (matchPosixClass(clsStart, clsLen, c)
                        || (icase && matchPosixClass(clsStart, clsLen, static_cast<unsigned char>(toLowerAscii(static_cast<char>(c)))))) {
                        matched = true;
                    }
                    p = clsEnd + 2;
                    continue;
                }
                // Unterminated `[:` class: the bracket is invalid, so the
                // opening `'['` is a literal character instead.
                return -1;
            }
            // Inside a bracket expression a backslash is a literal
            // character (POSIX `RE` bracket rules), never an escape.
            char ch = *p++;
            if (p[0] == '-' && p[1] != '\0' && p[1] != ']') {
                ++p;
                char hi = *p++;
                const unsigned char uc = icase
                    ? static_cast<unsigned char>(toLowerAscii(static_cast<char>(c)))
                    : c;
                const unsigned char uLo = icase
                    ? static_cast<unsigned char>(toLowerAscii(ch))
                    : static_cast<unsigned char>(ch);
                const unsigned char uHi = icase
                    ? static_cast<unsigned char>(toLowerAscii(hi))
                    : static_cast<unsigned char>(hi);
                if (uc >= uLo && uc <= uHi)
                    matched = true;
            } else if (charsEqual(static_cast<char>(c), ch, icase)) {
                matched = true;
            }
        }
        return -1;
    }

    /// @brief Iterative `fnmatch` helper using two-pointer backtracking with `O(1)` stack.
    /// @param pat Pattern string.
    /// @param str Target string.
    /// @param flags `FNM_*` option bitmask.
    /// @param atSegmentStart True at string start or right after `'/'`.
    /// @return Zero on match, or `1` on mismatch.
    inline int fnMatchImpl(const char* pat, const char* str, int flags, bool atSegmentStart) noexcept
    {
        const bool pathname = (flags & kFnmPathname) != 0;
        const bool noEscape = (flags & kFnmNoEscape) != 0;
        const bool period = (flags & kFnmPeriod) != 0;
        const bool icase = (flags & kFnmCaseFold) != 0;

        const char* p = pat;
        const char* s = str;
        const char* starPat = nullptr;
        const char* starStr = nullptr;

        while (*s != '\0') {
            const bool segStart = (s == str) ? atSegmentStart : (pathname && s[-1] == '/');
            if (*p == '*') {
                while (*p == '*')
                    ++p;
                if (period && segStart && *s == '.')
                    return 1;
                if (*p == '\0') {
                    if (pathname) {
                        for (const char* t = s; *t != '\0'; ++t) {
                            if (*t == '/')
                                return 1;
                        }
                    }
                    return 0;
                }
                starPat = p;
                starStr = s;
                continue;
            }

            bool matched = false;
            const char* nextP = p;
            if (*p == '?') {
                if ((!pathname || *s != '/') && !(period && segStart && *s == '.')) {
                    matched = true;
                    nextP = p + 1;
                }
            } else if (*p == '[') {
                if ((!pathname || *s != '/') && !(period && segStart && *s == '.')) {
                    const char* afterBracket = nullptr;
                    const int bRc = matchBracket(
                        p + 1, static_cast<unsigned char>(*s), icase, noEscape, afterBracket);
                    if (bRc < 0) {
                        if (charsEqual(*s, '[', icase)) {
                            matched = true;
                            nextP = p + 1;
                        }
                    } else if (bRc > 0) {
                        matched = true;
                        nextP = afterBracket;
                    }
                }
            } else if (*p != '\0') {
                char expected = *p;
                if (!noEscape && expected == '\\' && p[1] != '\0') {
                    expected = p[1];
                    nextP = p + 2;
                } else {
                    nextP = p + 1;
                }
                matched = charsEqual(*s, expected, icase);
            }

            if (matched) {
                if (pathname && *s == '/') {
                    starPat = nullptr;
                    starStr = nullptr;
                }
                p = nextP;
                ++s;
                continue;
            }

            if (starPat != nullptr && (!pathname || *starStr != '/')) {
                p = starPat;
                ++starStr;
                s = starStr;
                continue;
            }
            return 1;
        }

        while (*p == '*')
            ++p;
        return (*p == '\0') ? 0 : 1;
    }

} // namespace detail

/// @brief Match `str` against shell wildcard `pattern` with `flags`.
/// @param pattern Shell wildcard pattern string.
/// @param str Candidate string.
/// @param flags `FNM_*` option bitmask.
/// @return Zero on match, or `1` when `str` does not match.
inline int fnMatch(const char* pattern, const char* str, int flags) noexcept
{
    if (pattern == nullptr || str == nullptr)
        return 1;
    return detail::fnMatchImpl(pattern, str, flags, true);
}

/// @brief Parse `IPv4` address string (`a.b.c.d` or 1/2/3-part form) into host byte order.
/// @param s Input string.
/// @param outHostOrder Output 32-bit host-order `IPv4` address.
/// @return True when `s` is a valid `IPv4` address.
inline bool parseIpv4(const char* s, uint32_t& outHostOrder) noexcept
{
    if (s == nullptr || *s == '\0')
        return false;
    uint32_t parts[4] { };
    size_t count = 0U;
    const char* p = s;
    for (;;) {
        if (count >= 4U || *p < '0' || *p > '9')
            return false;
        uint64_t val = 0ULL;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            p += 2;
            if (*p == '\0' || *p == '.')
                return false;
            while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F')) {
                const uint64_t d = (*p <= '9') ? static_cast<uint64_t>(*p - '0')
                                               : ((*p <= 'F') ? static_cast<uint64_t>(*p - 'A' + 10)
                                                              : static_cast<uint64_t>(*p - 'a' + 10));
                val = val * 16ULL + d;
                if (val > 0xFFFFFFFFULL)
                    return false;
                ++p;
            }
        } else if (p[0] == '0' && p[1] >= '0' && p[1] <= '7') {
            while (*p >= '0' && *p <= '7') {
                val = val * 8ULL + static_cast<uint64_t>(*p - '0');
                if (val > 0xFFFFFFFFULL)
                    return false;
                ++p;
            }
        } else {
            while (*p >= '0' && *p <= '9') {
                val = val * 10ULL + static_cast<uint64_t>(*p - '0');
                if (val > 0xFFFFFFFFULL)
                    return false;
                ++p;
            }
        }
        parts[count++] = static_cast<uint32_t>(val);
        if (*p == '\0')
            break;
        if (*p != '.')
            return false;
        ++p;
        if (*p == '\0')
            return false;
    }
    if (count == 1U) {
        outHostOrder = parts[0];
        return true;
    }
    if (count == 2U) {
        if (parts[0] > 0xFFU || parts[1] > 0xFFFFFFU)
            return false;
        outHostOrder = (parts[0] << 24U) | parts[1];
        return true;
    }
    if (count == 3U) {
        if (parts[0] > 0xFFU || parts[1] > 0xFFU || parts[2] > 0xFFFFU)
            return false;
        outHostOrder = (parts[0] << 24U) | (parts[1] << 16U) | parts[2];
        return true;
    }
    if (parts[0] > 0xFFU || parts[1] > 0xFFU || parts[2] > 0xFFU || parts[3] > 0xFFU)
        return false;
    outHostOrder = (parts[0] << 24U) | (parts[1] << 16U) | (parts[2] << 8U) | parts[3];
    return true;
}

/// @brief Format a 32-bit host-order `IPv4` address into dotted-quad `a.b.c.d`.
/// @param hostOrder Host-order 32-bit `IPv4` address.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return True when formatted string fits in `out`.
inline bool formatIpv4(uint32_t hostOrder, char* out, size_t cap) noexcept
{
    if (out == nullptr || cap < 8U)
        return false;
    size_t pos = 0U;
    for (int i = 3; i >= 0; --i) {
        const uint32_t octet = (hostOrder >> static_cast<unsigned>(i * 8)) & 0xFFU;
        char digits[4] { };
        size_t dlen = 0U;
        uint32_t v = octet;
        do {
            digits[dlen++] = static_cast<char>('0' + (v % 10U));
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

/// @brief Parse one short or long command-line option from `argv`.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @param optstring Short option specification string.
/// @param longopts Optional `NULL`-terminated `GetoptOption` array.
/// @param longindex Optional output pointer receiving matched long option index.
/// @param st Mutable parser state.
/// @return Option character, `0` when `flag` is set, `'?'`/`':'` on error, or `-1`.
inline int getoptStep(int argc, char* const argv[], const char* optstring,
    const GetoptOption* longopts, int* longindex, GetoptState& st) noexcept
{
    st.optarg = nullptr;
    if (st.optind < 1)
        st.optind = 1;
    if (argv == nullptr || optstring == nullptr || st.optind >= argc)
        return -1;

    const bool returnMissingColon = (optstring[0] == ':')
        || ((optstring[0] == '+' || optstring[0] == '-') && optstring[1] == ':');
    const char* spec = optstring;
    if (*spec == '+' || *spec == '-')
        ++spec;
    if (*spec == ':')
        ++spec;

    if (st.nextCharOffset <= 0) {
        if (st.optind >= argc)
            return -1;
        const char* cur = argv[st.optind];
        if (cur == nullptr || cur[0] != '-' || cur[1] == '\0')
            return -1;
        if (cur[1] == '-' && cur[2] == '\0') {
            ++st.optind;
            return -1;
        }
        if (longopts != nullptr && cur[1] == '-') {
            const char* name = cur + 2;
            const char* eq = name;
            while (*eq != '\0' && *eq != '=')
                ++eq;
            const size_t nameLen = static_cast<size_t>(eq - name);
            for (int i = 0; longopts[i].name != nullptr; ++i) {
                if (strLen(longopts[i].name) == nameLen
                    && strNcmp(longopts[i].name, name, nameLen) == 0) {
                    if (longindex != nullptr)
                        *longindex = i;
                    ++st.optind;
                    if (*eq == '=') {
                        if (longopts[i].hasArg == 0) {
                            st.optopt = longopts[i].val;
                            return '?';
                        }
                        st.optarg = const_cast<char*>(eq + 1);
                    } else if (longopts[i].hasArg == 1) {
                        if (st.optind >= argc) {
                            st.optopt = longopts[i].val;
                            return returnMissingColon ? ':' : '?';
                        }
                        st.optarg = argv[st.optind++];
                    }
                    if (longopts[i].flag != nullptr) {
                        *longopts[i].flag = longopts[i].val;
                        return 0;
                    }
                    return longopts[i].val;
                }
            }
            ++st.optind;
            st.optopt = 0;
            return '?';
        }
        st.nextCharOffset = 1;
    }

    const char* cur = argv[st.optind];
    const char c = cur[st.nextCharOffset++];
    if (cur[st.nextCharOffset] == '\0') {
        ++st.optind;
        st.nextCharOffset = 0;
    }
    const char* found = nullptr;
    for (const char* s = spec; *s != '\0'; ++s) {
        if (*s != ':' && *s == c) {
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
            st.optarg = const_cast<char*>(cur + st.nextCharOffset);
            ++st.optind;
            st.nextCharOffset = 0;
        } else if (!optionalArg) {
            if (st.optind >= argc) {
                st.optopt = static_cast<unsigned char>(c);
                return returnMissingColon ? ':' : '?';
            }
            st.optarg = argv[st.optind++];
        }
    }
    return static_cast<unsigned char>(c);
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
    int16_t left { -1 };
    /// @brief Right child index or `-1`.
    int16_t right { -1 };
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
    constexpr void set(unsigned char c) noexcept
    {
        bits[c >> 6U] |= (1ULL << (c & 63U));
    }

    /// @brief Test whether byte `c` matches this character class.
    /// @param c Candidate byte value.
    /// @return True when `c` matches after negation.
    constexpr bool test(unsigned char c) const noexcept
    {
        const bool inSet = (bits[c >> 6U] & (1ULL << (c & 63U))) != 0ULL;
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
    int16_t root { -1 };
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
                return -1;
            }
            const int16_t idx = static_cast<int16_t>(prog.nodeCount++);
            prog.nodes[idx] = RegexNode { op, 0U, -1, -1, 0, 0 };
            return idx;
        }

        /// @brief Parse bracket expression `[...]` into a `RegexOp::Class` node.
        /// @return Node index, or `-1` on syntax error.
        int16_t parseBracket() noexcept
        {
            if (prog.classCount >= kMaxRegexClasses) {
                error = true;
                return -1;
            }
            RegexCharClass cls { };
            if (*p == '^') {
                cls.negate = true;
                ++p;
            }
            bool first = true;
            while (*p != '\0') {
                if (*p == ']' && !first) {
                    ++p;
                    const uint8_t clsIdx = static_cast<uint8_t>(prog.classCount++);
                    prog.classes[clsIdx] = cls;
                    const int16_t n = allocNode(RegexOp::Class);
                    if (n >= 0)
                        prog.nodes[n].data = clsIdx;
                    return n;
                }
                first = false;
                if (p[0] == '[' && p[1] == ':') {
                    const char* s = p + 2;
                    const char* e = s;
                    while (*e != '\0' && !(e[0] == ':' && e[1] == ']'))
                        ++e;
                    if (e[0] == ':' && e[1] == ']') {
                        const size_t len = static_cast<size_t>(e - s);
                        for (unsigned int ch = 0U; ch < 256U; ++ch) {
                            const unsigned char uc = static_cast<unsigned char>(ch);
                            if (matchPosixClass(s, len, uc))
                                setWithCase(cls, uc, icase);
                        }
                        p = e + 2;
                        continue;
                    }
                }
                const unsigned char lo = static_cast<unsigned char>(*p++);
                if (p[0] == '-' && p[1] != '\0' && p[1] != ']') {
                    ++p;
                    const unsigned char hi = static_cast<unsigned char>(*p++);
                    for (unsigned int ch = lo; ch <= hi; ++ch)
                        setWithCase(cls, static_cast<unsigned char>(ch), icase);
                } else {
                    setWithCase(cls, lo, icase);
                }
            }
            error = true;
            return -1;
        }

        /// @brief Parse `{m,n}` quantifier after `{` or `\{`.
        /// @param escaped True when parsing `BRE` `\{m,n\}`.
        /// @param minOut Output minimum repeat count.
        /// @param maxOut Output maximum repeat count (`-1` unbounded).
        /// @return True when quantifier parsed cleanly.
        bool parseInterval(bool escaped, int16_t& minOut, int16_t& maxOut) noexcept
        {
            int32_t m = 0;
            if (*p < '0' || *p > '9')
                return false;
            while (*p >= '0' && *p <= '9') {
                m = m * 10 + (*p - '0');
                if (m > kRegDupMax) {
                    error = true;
                    return false;
                }
                ++p;
            }
            int32_t n = m;
            if (*p == ',') {
                ++p;
                if ((*p == '}' && !escaped) || (escaped && p[0] == '\\' && p[1] == '}')) {
                    n = -1;
                } else if (*p >= '0' && *p <= '9') {
                    n = 0;
                    while (*p >= '0' && *p <= '9') {
                        n = n * 10 + (*p - '0');
                        if (n > kRegDupMax) {
                            error = true;
                            return false;
                        }
                        ++p;
                    }
                } else {
                    return false;
                }
            }
            if (escaped) {
                if (p[0] != '\\' || p[1] != '}')
                    return false;
                p += 2;
            } else {
                if (*p != '}')
                    return false;
                ++p;
            }
            if (n >= 0 && m > n) {
                error = true;
                return false;
            }
            minOut = static_cast<int16_t>(m);
            maxOut = static_cast<int16_t>(n);
            return true;
        }

        /// @brief Parse one regex atom plus optional postfix quantifier.
        /// @return AST node index, or `-1`.
        int16_t parseAtom() noexcept
        {
            int16_t node = -1;
            if (*p == '^') {
                ++p;
                node = allocNode(RegexOp::Bol);
            } else if (*p == '$') {
                ++p;
                node = allocNode(RegexOp::Eol);
            } else if (*p == '.') {
                ++p;
                node = allocNode(RegexOp::Any);
            } else if (*p == '[') {
                ++p;
                node = parseBracket();
            } else if ((ere && *p == '(') || (!ere && p[0] == '\\' && p[1] == '(')) {
                if (!canEnterRegexGroup(depth, prog.subCount)) {
                    error = true;
                    return -1;
                }
                p += ere ? 1 : 2;
                const size_t gid = ++prog.subCount;
                ++depth;
                const int16_t inner = parseAlt();
                --depth;
                if ((ere && *p != ')') || (!ere && !(p[0] == '\\' && p[1] == ')'))) {
                    error = true;
                    return -1;
                }
                p += ere ? 1 : 2;
                node = allocNode(RegexOp::Group);
                if (node >= 0) {
                    prog.nodes[node].left = inner;
                    prog.nodes[node].minCount = static_cast<int16_t>(gid);
                }
            } else if (*p == '\\' && p[1] != '\0') {
                ++p;
                int seqLen = 1;
                if (utf8) {
                    seqLen = utf8ValidLen(p);
                    if (seqLen == 0) {
                        error = true;
                        return -1;
                    }
                }
                node = allocNode(RegexOp::Literal);
                if (node >= 0)
                    prog.nodes[node].data = static_cast<uint8_t>(*p++);
                if (seqLen > 1)
                    utf8Skip = seqLen - 1;
            } else if (utf8Skip > 0) {
                // Continuation byte of a validated multibyte literal.
                --utf8Skip;
                node = allocNode(RegexOp::Literal);
                if (node >= 0)
                    prog.nodes[node].data = static_cast<uint8_t>(*p++);
            } else {
                int seqLen = 1;
                if (utf8) {
                    seqLen = utf8ValidLen(p);
                    if (seqLen == 0) {
                        error = true;
                        return -1;
                    }
                }
                node = allocNode(RegexOp::Literal);
                if (node >= 0)
                    prog.nodes[node].data = static_cast<uint8_t>(*p++);
                if (seqLen > 1)
                    utf8Skip = seqLen - 1;
            }

            for (;;) {
                if (*p == '*') {
                    ++p;
                    const int16_t rep = allocNode(RegexOp::Repeat);
                    if (rep >= 0) {
                        prog.nodes[rep].left = node;
                        prog.nodes[rep].minCount = 0;
                        prog.nodes[rep].maxCount = -1;
                    }
                    node = rep;
                } else if ((ere && *p == '+') || (!ere && p[0] == '\\' && p[1] == '+')) {
                    p += ere ? 1 : 2;
                    const int16_t rep = allocNode(RegexOp::Repeat);
                    if (rep >= 0) {
                        prog.nodes[rep].left = node;
                        prog.nodes[rep].minCount = 1;
                        prog.nodes[rep].maxCount = -1;
                    }
                    node = rep;
                } else if ((ere && *p == '?') || (!ere && p[0] == '\\' && p[1] == '?')) {
                    p += ere ? 1 : 2;
                    const int16_t rep = allocNode(RegexOp::Repeat);
                    if (rep >= 0) {
                        prog.nodes[rep].left = node;
                        prog.nodes[rep].minCount = 0;
                        prog.nodes[rep].maxCount = 1;
                    }
                    node = rep;
                } else if ((ere && *p == '{') || (!ere && p[0] == '\\' && p[1] == '{')) {
                    const char* saved = p;
                    p += ere ? 1 : 2;
                    int16_t minC = 0;
                    int16_t maxC = 0;
                    if (!parseInterval(!ere, minC, maxC)) {
                        if (error)
                            return -1;
                        p = saved;
                        break;
                    }
                    const int16_t rep = allocNode(RegexOp::Repeat);
                    if (rep >= 0) {
                        prog.nodes[rep].left = node;
                        prog.nodes[rep].minCount = minC;
                        prog.nodes[rep].maxCount = maxC;
                    }
                    node = rep;
                } else {
                    break;
                }
            }
            return node;
        }

        /// @brief Parse a concatenated sequence of atoms.
        /// @return AST node index, or `-1`.
        int16_t parseSeq() noexcept
        {
            int16_t head = -1;
            while (*p != '\0') {
                if (ere && (*p == '|' || *p == ')'))
                    break;
                if (!ere && p[0] == '\\' && (p[1] == '|' || p[1] == ')'))
                    break;
                const int16_t atom = parseAtom();
                if (error)
                    return -1;
                if (head < 0) {
                    head = atom;
                } else {
                    const int16_t cat = allocNode(RegexOp::Concat);
                    if (cat >= 0) {
                        prog.nodes[cat].left = head;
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
            while (!error && ((ere && *p == '|') || (!ere && p[0] == '\\' && p[1] == '|'))) {
                p += ere ? 1 : 2;
                const int16_t rhs = parseSeq();
                const int16_t alt = allocNode(RegexOp::Alt);
                if (alt >= 0) {
                    prog.nodes[alt].left = head;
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
        int16_t out1 { -1 };
        /// @brief Secondary successor instruction index (`Split` only).
        int16_t out2 { -1 };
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
        int16_t emit(NfaOp op, uint8_t data, int16_t out1, int16_t out2 = -1) noexcept
        {
            if (count >= kMaxNfaInsts)
                return -1;
            const int16_t pc = static_cast<int16_t>(count++);
            insts[pc] = NfaInst { op, data, out1, out2 };
            return pc;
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
        const int16_t matchPc = out.emit(NfaOp::Match, 0U, -1, -1);
        if (matchPc < 0)
            return false;

        /// @brief Continuation frame driving iterative AST lowering into bytecode.
        struct Frame {
            /// @brief AST node being compiled.
            int16_t node { -1 };
            /// @brief Continuation program counter reached after `node` finishes.
            int16_t exitPc { -1 };
            /// @brief Result slot index inside `results[]` receiving entry program counter.
            int16_t outSlot { -1 };
            /// @brief Compilation phase (`0` enter, `1` patch/continue).
            uint8_t phase { 0U };
            /// @brief Auxiliary program counter saved across phases.
            int16_t auxPc { -1 };
            /// @brief Auxiliary slot index saved across phases.
            int16_t auxSlot { -1 };
            /// @brief Remaining mandatory repeat copies.
            int16_t remMin { 0 };
            /// @brief Remaining optional repeat copies (`-1` unbounded).
            int16_t remOpt { 0 };
        };

        Frame stack[192] { };
        int16_t results[192] { };
        size_t sp = 0U;
        size_t rp = 0U;
        auto pushFrame = [&](const Frame& f) -> bool {
            if (sp >= 192U)
                return false;
            stack[sp++] = f;
            return true;
        };
        auto allocResult = [&]() -> int16_t {
            if (rp >= 192U)
                return -1;
            const int16_t idx = static_cast<int16_t>(rp++);
            results[idx] = -1;
            return idx;
        };

        const int16_t rootSlot = allocResult();
        if (rootSlot < 0 || !pushFrame(Frame { prog.root, matchPc, rootSlot, 0U, -1, -1, 0, 0 }))
            return false;

        while (sp > 0U) {
            Frame& f = stack[sp - 1U];
            if (f.node < 0) {
                results[f.outSlot] = f.exitPc;
                --sp;
                continue;
            }
            const RegexNode& n = prog.nodes[f.node];
            switch (n.op) {
            case RegexOp::Empty:
                results[f.outSlot] = f.exitPc;
                --sp;
                break;
            case RegexOp::Bol:
            case RegexOp::Eol:
            case RegexOp::Any:
            case RegexOp::Literal:
            case RegexOp::Class: {
                const NfaOp op = (n.op == RegexOp::Bol) ? NfaOp::Bol
                    : (n.op == RegexOp::Eol)            ? NfaOp::Eol
                    : (n.op == RegexOp::Any)            ? NfaOp::Any
                    : (n.op == RegexOp::Literal)        ? NfaOp::Literal
                                                        : NfaOp::Class;
                const int16_t pc = out.emit(op, n.data, f.exitPc, -1);
                if (pc < 0)
                    return false;
                results[f.outSlot] = pc;
                --sp;
                break;
            }
            case RegexOp::Concat: {
                if (f.phase == 0U) {
                    const int16_t rSlot = allocResult();
                    if (rSlot < 0)
                        return false;
                    f.phase = 1U;
                    f.auxSlot = rSlot;
                    if (!pushFrame(Frame { n.right, f.exitPc, rSlot, 0U, -1, -1, 0, 0 }))
                        return false;
                } else {
                    const int16_t rEntry = results[f.auxSlot];
                    const int16_t leftNode = n.left;
                    const int16_t outSlot = f.outSlot;
                    --sp;
                    if (!pushFrame(Frame { leftNode, rEntry, outSlot, 0U, -1, -1, 0, 0 }))
                        return false;
                }
                break;
            }
            case RegexOp::Alt: {
                if (f.phase == 0U) {
                    const int16_t splitPc = out.emit(NfaOp::Split, 0U, -1, -1);
                    const int16_t lSlot = allocResult();
                    const int16_t rSlot = allocResult();
                    if (splitPc < 0 || lSlot < 0 || rSlot < 0)
                        return false;
                    f.phase = 1U;
                    f.auxPc = splitPc;
                    f.auxSlot = lSlot;
                    f.remMin = rSlot;
                    if (!pushFrame(Frame { n.left, f.exitPc, lSlot, 0U, -1, -1, 0, 0 })
                        || !pushFrame(Frame { n.right, f.exitPc, rSlot, 0U, -1, -1, 0, 0 }))
                        return false;
                } else {
                    out.insts[f.auxPc].out1 = results[f.auxSlot];
                    out.insts[f.auxPc].out2 = results[f.remMin];
                    results[f.outSlot] = f.auxPc;
                    --sp;
                }
                break;
            }
            case RegexOp::Group: {
                const size_t gid = static_cast<size_t>(n.minCount);
                if (f.phase == 0U) {
                    int16_t closePc = f.exitPc;
                    if (gid < kMaxRegexGroups) {
                        closePc = out.emit(NfaOp::Save, static_cast<uint8_t>(gid * 2U + 1U),
                            f.exitPc, -1);
                        if (closePc < 0)
                            return false;
                    }
                    const int16_t inSlot = allocResult();
                    if (inSlot < 0)
                        return false;
                    f.phase = 1U;
                    f.auxSlot = inSlot;
                    if (!pushFrame(Frame { n.left, closePc, inSlot, 0U, -1, -1, 0, 0 }))
                        return false;
                } else {
                    int16_t entryPc = results[f.auxSlot];
                    if (gid < kMaxRegexGroups) {
                        entryPc = out.emit(NfaOp::Save, static_cast<uint8_t>(gid * 2U),
                            entryPc, -1);
                        if (entryPc < 0)
                            return false;
                    }
                    results[f.outSlot] = entryPc;
                    --sp;
                }
                break;
            }
            case RegexOp::Repeat: {
                if (f.phase == 0U) {
                    f.remMin = n.minCount;
                    f.remOpt = (n.maxCount < 0) ? -1 : static_cast<int16_t>(n.maxCount - n.minCount);
                    f.auxPc = f.exitPc; // Tail PC accumulated right-to-left.
                    f.phase = 1U;
                }
                if (f.phase == 1U) {
                    if (f.remOpt < 0) {
                        const int16_t splitPc = out.emit(NfaOp::Split, 0U, -1, f.auxPc);
                        const int16_t inSlot = allocResult();
                        if (splitPc < 0 || inSlot < 0)
                            return false;
                        f.remOpt = 0;
                        f.auxSlot = inSlot;
                        f.auxPc = splitPc;
                        f.phase = 2U;
                        if (!pushFrame(Frame { n.left, splitPc, inSlot, 0U, -1, -1, 0, 0 }))
                            return false;
                        break;
                    }
                    if (f.remOpt > 0) {
                        const int16_t splitPc = out.emit(NfaOp::Split, 0U, -1, f.auxPc);
                        const int16_t inSlot = allocResult();
                        if (splitPc < 0 || inSlot < 0)
                            return false;
                        const int16_t nextTail = f.auxPc;
                        --f.remOpt;
                        f.auxSlot = inSlot;
                        f.auxPc = splitPc;
                        f.phase = 2U;
                        if (!pushFrame(Frame { n.left, nextTail, inSlot, 0U, -1, -1, 0, 0 }))
                            return false;
                        break;
                    }
                    if (f.remMin > 0) {
                        const int16_t inSlot = allocResult();
                        if (inSlot < 0)
                            return false;
                        --f.remMin;
                        f.auxSlot = inSlot;
                        f.phase = 3U;
                        if (!pushFrame(Frame { n.left, f.auxPc, inSlot, 0U, -1, -1, 0, 0 }))
                            return false;
                        break;
                    }
                    results[f.outSlot] = f.auxPc;
                    --sp;
                } else if (f.phase == 2U) {
                    out.insts[f.auxPc].out1 = results[f.auxSlot];
                    f.phase = 1U;
                } else {
                    f.auxPc = results[f.auxSlot];
                    f.phase = 1U;
                }
                break;
            }
            }
        }
        out.startPc = results[rootSlot];
        return out.startPc >= 0;
    }

    /// @brief Test whether a single input byte matches a consuming `NFA` instruction.
    /// @param prog Compiled AST holding character classes and flags.
    /// @param inst Consuming `NFA` instruction.
    /// @param ch Input byte value.
    /// @return True when `ch` satisfies `inst`.
    inline bool nfaByteMatches(const RegexProgram& prog, const NfaInst& inst, unsigned char ch) noexcept
    {
        const bool icase = (prog.cflags & kRegIcase) != 0;
        const bool nl = (prog.cflags & kRegNewline) != 0;
        switch (inst.op) {
        case NfaOp::Any:
            return !nl || ch != '\n';
        case NfaOp::Literal:
            return charsEqual(static_cast<char>(ch), static_cast<char>(inst.data), icase);
        case NfaOp::Class: {
            if (nl && ch == '\n')
                return false;
            if (inst.data >= kMaxRegexClasses)
                return false;
            const unsigned char testCh = icase
                ? static_cast<unsigned char>(toLowerAscii(static_cast<char>(ch)))
                : ch;
            return prog.classes[inst.data].test(ch)
                || (icase && prog.classes[inst.data].test(testCh));
        }
        default:
            return false;
        }
    }

    /// @brief Check whether a `Bol` or `Eol` anchor matches at byte offset `pos`.
    /// @param op Anchor opcode (`Bol` or `Eol`).
    /// @param prog Compiled AST holding flags.
    /// @param text Input string.
    /// @param len Input string length.
    /// @param eflags Execution flags (`kRegNot*`).
    /// @param pos Current byte offset.
    /// @return True when the anchor condition holds.
    inline bool nfaAnchorMatches(NfaOp op, const RegexProgram& prog, const char* text, size_t len,
        int eflags, size_t pos) noexcept
    {
        const bool nl = (prog.cflags & kRegNewline) != 0;
        if (op == NfaOp::Bol)
            return (pos == 0U && (eflags & kRegNotBol) == 0) || (nl && pos > 0U && text[pos - 1U] == '\n');
        return (pos == len && (eflags & kRegNotEol) == 0) || (nl && pos < len && text[pos] == '\n');
    }

    /// @brief Execute linear-time bitset Thompson `NFA` starting at `startPos`.
    /// @param prog Compiled AST.
    /// @param nfa Compiled `NFA` bytecode.
    /// @param text Input text.
    /// @param len Input text length.
    /// @param eflags Execution flags.
    /// @param startPos Starting offset.
    /// @param outEnd Output longest match end offset.
    /// @return True when a match starting at `startPos` exists.
    inline bool execThompsonAt(const RegexProgram& prog, const NfaProgram& nfa, const char* text,
        size_t len, int eflags, size_t startPos, size_t& outEnd) noexcept
    {
        uint64_t cur[kNfaBitWords] { };
        uint64_t nxt[kNfaBitWords] { };
        int16_t work[64] { };

        auto addClosure = [&](uint64_t* set, int16_t seedPc, size_t pos) {
            size_t wsp = 0U;
            if (seedPc >= 0 && static_cast<size_t>(seedPc) < nfa.count)
                work[wsp++] = seedPc;
            while (wsp > 0U) {
                const int16_t pc = work[--wsp];
                const size_t word = static_cast<size_t>(pc) >> 6U;
                const uint64_t bit = 1ULL << (static_cast<size_t>(pc) & 63U);
                if ((set[word] & bit) != 0ULL)
                    continue;
                set[word] |= bit;
                const NfaInst& inst = nfa.insts[pc];
                if (inst.op == NfaOp::Split) {
                    if (inst.out2 >= 0 && wsp < 64U)
                        work[wsp++] = inst.out2;
                    if (inst.out1 >= 0 && wsp < 64U)
                        work[wsp++] = inst.out1;
                } else if (inst.op == NfaOp::Jmp || inst.op == NfaOp::Save) {
                    if (inst.out1 >= 0 && wsp < 64U)
                        work[wsp++] = inst.out1;
                } else if (inst.op == NfaOp::Bol || inst.op == NfaOp::Eol) {
                    if (nfaAnchorMatches(inst.op, prog, text, len, eflags, pos) && inst.out1 >= 0
                        && wsp < 64U) {
                        work[wsp++] = inst.out1;
                    }
                }
            }
        };

        bool matched = false;
        addClosure(cur, nfa.startPc, startPos);
        for (size_t pos = startPos; pos <= len; ++pos) {
            if ((cur[0] & 1ULL) != 0ULL) {
                matched = true;
                outEnd = pos;
            }
            if (pos == len)
                break;
            for (size_t w = 0U; w < kNfaBitWords; ++w)
                nxt[w] = 0ULL;
            const unsigned char ch = static_cast<unsigned char>(text[pos]);
            bool anyActive = false;
            for (size_t w = 0U; w < kNfaBitWords; ++w) {
                uint64_t bits = cur[w];
                while (bits != 0ULL) {
                    const unsigned b = static_cast<unsigned>(__builtin_ctzll(bits));
                    bits &= bits - 1ULL;
                    const size_t pc = (w << 6U) + b;
                    if (pc >= nfa.count)
                        continue;
                    const NfaInst& inst = nfa.insts[pc];
                    if (nfaByteMatches(prog, inst, ch)) {
                        addClosure(nxt, inst.out1, pos + 1U);
                        anyActive = true;
                    }
                }
            }
            if (!anyActive)
                break;
            for (size_t w = 0U; w < kNfaBitWords; ++w)
                cur[w] = nxt[w];
        }
        return matched;
    }

    /// @brief Execute bounded iterative Pike `VM` preserving capture offsets.
    /// @param prog Compiled AST.
    /// @param nfa Compiled `NFA` bytecode.
    /// @param text Input text.
    /// @param len Input text length.
    /// @param eflags Execution flags.
    /// @param startPos Starting offset.
    /// @param outEnd Output end offset.
    /// @param outCaps Output capture slots (`kMaxRegexGroups`).
    /// @return True when a match starting at `startPos` exists.
    inline bool execPikeAt(const RegexProgram& prog, const NfaProgram& nfa, const char* text,
        size_t len, int eflags, size_t startPos, size_t& outEnd,
        RegexMatch outCaps[kMaxRegexGroups]) noexcept
    {
        struct Thread {
            int16_t pc { 0 };
            int32_t sub[kMaxRegexGroups * 2U] { };
        };
        Thread cur[kMaxPikeThreads] { };
        Thread nxt[kMaxPikeThreads] { };
        size_t curLen = 0U;
        uint64_t visited[kNfaBitWords] { };

        auto addThread = [&](Thread* list, size_t& listLen, const Thread& seed, size_t pos) {
            int16_t pcStack[32] { };
            int32_t subSnap[kMaxRegexGroups * 2U] { };
            for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
                subSnap[i] = seed.sub[i];
            size_t wsp = 0U;
            if (seed.pc >= 0 && static_cast<size_t>(seed.pc) < nfa.count)
                pcStack[wsp++] = seed.pc;
            while (wsp > 0U && listLen < kMaxPikeThreads) {
                const int16_t pc = pcStack[--wsp];
                const size_t word = static_cast<size_t>(pc) >> 6U;
                const uint64_t bit = 1ULL << (static_cast<size_t>(pc) & 63U);
                if ((visited[word] & bit) != 0ULL)
                    continue;
                visited[word] |= bit;
                const NfaInst& inst = nfa.insts[pc];
                if (inst.op == NfaOp::Split) {
                    if (inst.out2 >= 0 && wsp < 32U)
                        pcStack[wsp++] = inst.out2;
                    if (inst.out1 >= 0 && wsp < 32U)
                        pcStack[wsp++] = inst.out1;
                } else if (inst.op == NfaOp::Jmp) {
                    if (inst.out1 >= 0 && wsp < 32U)
                        pcStack[wsp++] = inst.out1;
                } else if (inst.op == NfaOp::Bol || inst.op == NfaOp::Eol) {
                    if (nfaAnchorMatches(inst.op, prog, text, len, eflags, pos) && inst.out1 >= 0
                        && wsp < 32U) {
                        pcStack[wsp++] = inst.out1;
                    }
                } else if (inst.op == NfaOp::Save) {
                    if (inst.data < kMaxRegexGroups * 2U)
                        subSnap[inst.data] = static_cast<int32_t>(pos);
                    if (inst.out1 >= 0 && wsp < 32U)
                        pcStack[wsp++] = inst.out1;
                } else {
                    Thread& dst = list[listLen++];
                    dst.pc = pc;
                    for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
                        dst.sub[i] = subSnap[i];
                }
            }
        };

        Thread init { };
        init.pc = nfa.startPc;
        for (size_t i = 0U; i < kMaxRegexGroups * 2U; ++i)
            init.sub[i] = -1;
        for (size_t w = 0U; w < kNfaBitWords; ++w)
            visited[w] = 0ULL;
        addThread(cur, curLen, init, startPos);

        bool matched = false;
        for (size_t pos = startPos; pos <= len && curLen > 0U; ++pos) {
            size_t nxtLen = 0U;
            for (size_t w = 0U; w < kNfaBitWords; ++w)
                visited[w] = 0ULL;
            const unsigned char ch = (pos < len) ? static_cast<unsigned char>(text[pos]) : 0U;
            for (size_t t = 0U; t < curLen; ++t) {
                const NfaInst& inst = nfa.insts[cur[t].pc];
                if (inst.op == NfaOp::Match) {
                    matched = true;
                    outEnd = pos;
                    for (size_t g = 0U; g < kMaxRegexGroups; ++g) {
                        outCaps[g].rmSo = cur[t].sub[g * 2U];
                        outCaps[g].rmEo = cur[t].sub[g * 2U + 1U];
                    }
                    break;
                }
                if (pos < len && nfaByteMatches(prog, inst, ch)) {
                    Thread nextSeed = cur[t];
                    nextSeed.pc = inst.out1;
                    addThread(nxt, nxtLen, nextSeed, pos + 1U);
                }
            }
            if (pos == len)
                break;
            curLen = nxtLen;
            for (size_t t = 0U; t < nxtLen; ++t)
                cur[t] = nxt[t];
        }
        return matched;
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
    prog.nodeCount = 0U;
    prog.classCount = 0U;
    prog.root = -1;
    prog.subCount = 0U;
    prog.cflags = cflags;
    detail::RegexParser parser { prog, pattern, (cflags & kRegExtended) != 0,
        (cflags & kRegIcase) != 0, utf8, 0, false };
    prog.root = parser.parseAlt();
    if (parser.error || *parser.p != '\0')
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
inline int execRegex(const RegexProgram& prog, const char* text, size_t nmatch, RegexMatch* pmatch,
    int eflags) noexcept
{
    if (text == nullptr || prog.root < 0)
        return kRegNoMatch;
    detail::NfaProgram nfa { };
    if (!detail::compileNfa(prog, nfa))
        return kRegNoMatch;
    const size_t textLen = strLen(text);
    const bool needCaps = (prog.cflags & kRegNosub) == 0 && pmatch != nullptr && nmatch > 1U
        && prog.subCount > 0U;
    for (size_t start = 0U; start <= textLen; ++start) {
        size_t endPos = start;
        RegexMatch caps[kMaxRegexGroups] { };
        const bool hit = needCaps
            ? detail::execPikeAt(prog, nfa, text, textLen, eflags, start, endPos, caps)
            : detail::execThompsonAt(prog, nfa, text, textLen, eflags, start, endPos);
        if (hit) {
            if ((prog.cflags & kRegNosub) == 0 && pmatch != nullptr && nmatch > 0U) {
                pmatch[0].rmSo = static_cast<int64_t>(start);
                pmatch[0].rmEo = static_cast<int64_t>(endPos);
                for (size_t i = 1U; i < nmatch; ++i)
                    pmatch[i] = (i < kMaxRegexGroups) ? caps[i] : RegexMatch { -1, -1 };
            }
            return 0;
        }
    }
    return kRegNoMatch;
}

} // namespace victorios::libc
