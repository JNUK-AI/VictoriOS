#pragma once

#include "victorios/libc/RegexCompile.hpp"
#include "victorios/libc/RegexExec.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding `fnmatch`, `getopt`, IPv4 parsing, and regex APIs.
namespace victorios::libc {

/// @brief Match `FNM_PATHNAME` flag requiring slash to match slash explicitly.
inline constexpr int kFnmPathname = static_cast<int>(1U << 0U);
/// @brief Match `FNM_NOESCAPE` flag disabling backslash escaping.
inline constexpr int kFnmNoEscape = static_cast<int>(1U << 1U);
/// @brief Match `FNM_PERIOD` flag requiring explicit leading dot.
inline constexpr int kFnmPeriod = static_cast<int>(1U << 2U);
/// @brief Match `FNM_CASEFOLD` flag for case-insensitive matching.
inline constexpr int kFnmCaseFold = static_cast<int>(1U << 4U);

/// @brief Internal globbing and IPv4 parsing helpers.
namespace detail {

/// @brief Unpacked boolean `FNM_*` matching flags.
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-STR-001-04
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
/// @satisfies POSIX-2024-SH-001-02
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
/// @satisfies POSIX-2024-SH-001-02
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
/// @satisfies POSIX-2024-SH-001-02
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
/// @satisfies POSIX-2024-SH-001-02
inline bool parseIpv4(const char* s, uint32_t& outHostOrder) noexcept
{
    if ((s == nullptr) || (*s == '\0'))
        return false;
    uint32_t parts[4] {};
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
/// @satisfies POSIX-2024-SH-001-02
inline bool formatIpv4(uint32_t hostOrder, char* out, size_t cap) noexcept
{
    if ((out == nullptr) || (cap < 8U))
        return false;
    size_t pos = 0U;
    for (int i = 3; i >= 0; --i) {
        const uint32_t octet = (hostOrder >> static_cast<unsigned>(i * 8)) & 0xFFU;
        char digits[4] {};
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
/// @satisfies POSIX-2024-SH-001-02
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
/// @satisfies POSIX-2024-SH-001-02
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
/// @satisfies POSIX-2024-SH-001-02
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
/// @satisfies POSIX-2024-SH-001-02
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
/// @satisfies POSIX-2024-SH-001-02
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
/// @satisfies POSIX-2024-STR-001-36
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
/// @satisfies POSIX-2024-STR-001-36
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
/// @satisfies POSIX-2024-STR-001-36
constexpr bool getoptIsOptionToken(const char* cur) noexcept
{
    return (cur != nullptr) && (cur[0] == '-') && (cur[1] != '\0');
}

} // namespace detail

/// @brief Parse one short or long command-line option from `req`.
/// @param req Command-line arguments and option descriptors.
/// @param st Mutable parser state.
/// @return Option character, `0` when `flag` is set, `'?'`/`':'` on error, or `-1`.
/// @satisfies POSIX-2024-STR-001-36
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

} // namespace victorios::libc
