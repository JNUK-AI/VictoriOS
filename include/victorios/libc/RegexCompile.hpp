#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding POSIX basic and extended regular expression compiler.
namespace victorios::libc {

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
/// @satisfies POSIX-2024-STR-001-18
inline constexpr bool canEnterRegexGroup(size_t depth, size_t subCount) noexcept
{
    return (depth < kMaxRegexDepth) && (subCount < kMaxRegexNodes);
}

/// @brief Internal pattern-matching helper functions.
namespace detail {

/// @brief Parse and test a `[:class:]` token inside a bracket expression.
/// @param p Cursor positioned at `[:`; advanced past `:]` on success.
/// @param c Candidate character.
/// @param icase True to ignore ASCII case.
/// @param matched Output updated to true when `c` matches the class.
/// @return True when a valid `[:class:]` was parsed, or false when unterminated.
/// @satisfies POSIX-2024-STR-001-18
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
/// @satisfies POSIX-2024-STR-001-18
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
/// @satisfies POSIX-2024-STR-001-18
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

} // namespace detail

/// @brief Regex match offset pair matching `regmatch_t`.
/// @satisfies POSIX-2024-STR-001-18
struct RegexMatch {
    /// @brief Inclusive start byte offset, or `-1`.
    int64_t rmSo { -1 };
    /// @brief Exclusive end byte offset, or `-1`.
    int64_t rmEo { -1 };
};

/// @brief AST node opcodes for `RegexProgram`.
/// @satisfies POSIX-2024-STR-001-18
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
/// @satisfies POSIX-2024-STR-001-18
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
/// @satisfies POSIX-2024-STR-001-18
struct RegexCharClass {
    /// @brief Bitmask covering all 256 byte values.
    uint64_t bits[4] {};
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
/// @satisfies POSIX-2024-STR-001-18
struct RegexProgram {
    /// @brief AST node storage.
    RegexNode nodes[kMaxRegexNodes] {};
    /// @brief Number of allocated AST nodes.
    size_t nodeCount { 0U };
    /// @brief Character class storage.
    RegexCharClass classes[kMaxRegexClasses] {};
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
/// @satisfies POSIX-2024-STR-001-18
inline constexpr void setWithCase(RegexCharClass& cls, unsigned char ch, bool icase) noexcept
{
    cls.set(ch);
    if (icase) {
        cls.set(static_cast<unsigned char>(toLowerAscii(static_cast<char>(ch))));
        cls.set(static_cast<unsigned char>(toUpperAscii(static_cast<char>(ch))));
    }
}

/// @brief Recursive-descent parser state for `compileRegex`.
/// @satisfies POSIX-2024-STR-001-37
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
        RegexCharClass cls {};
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
        while (tryApplyQuantifier(node)) {}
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

} // namespace detail

} // namespace victorios::libc
