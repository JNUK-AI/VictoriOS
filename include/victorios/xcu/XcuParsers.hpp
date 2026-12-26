#pragma once

#include "victorios/xcu/XcuArchiveMacroParsers.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Sovereign `gencat`, `join`, `pathchk`, `pr`, `m4`, and `pax` parsers.
namespace victorios::xcu {

/// @brief Classification of one parsed `gencat` source line.
/// @satisfies POSIX-2024-XCU-GENCAT-01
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
/// @satisfies POSIX-2024-XCU-GENCAT-01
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

/// @brief Internal `gencat`, `join`, and `pathchk` parser helpers.
namespace detail {

/// @brief Test whether `c` is in the POSIX portable filename character set.
/// @param c Byte value to classify.
/// @return True for `A-Z`, `a-z`, `0-9`, `.`, `_`, or `-`.
/// @satisfies POSIX-2024-XCU-GENCAT-01
inline constexpr bool isPortableFileChar(char c) noexcept
{
    return ((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')) || (c == '.')
        || (c == '_') || (c == '-');
}

/// @brief Check whether one non-slash pathname byte satisfies `pathchk` rules.
/// @param c Candidate byte inside a path component.
/// @param portable Enforce the POSIX portable filename character set.
/// @param extraChecks Reject a leading hyphen at component start.
/// @param compStart True when `c` is the first byte of a component.
/// @return True when `c` is permitted.
/// @satisfies POSIX-2024-XCU-GENCAT-01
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
/// @satisfies POSIX-2024-XCU-GENCAT-01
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
/// @satisfies POSIX-2024-XCU-GENCAT-01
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
/// @satisfies POSIX-2024-XCU-GENCAT-01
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
/// @satisfies POSIX-2024-XCU-GENCAT-01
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
/// @satisfies POSIX-2024-XCU-GENCAT-01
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
/// @satisfies POSIX-2024-XCU-GENCAT-01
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

} // namespace detail

/// @brief Validate a pathname for `pathchk` portability and length rules.
/// @param path Null-terminated candidate pathname.
/// @param portable Enforce portable filename character set and `14`/`256` limits.
/// @param extraChecks Reject empty path and components starting with hyphen `-`.
/// @param maxPath Maximum total pathname length.
/// @param maxName Maximum single component length.
/// @return True when `path` passes all requested checks.
/// @satisfies POSIX-2024-XCU-JOIN-01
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
/// @satisfies POSIX-2024-XCU-JOIN-01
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
/// @satisfies POSIX-2024-XCU-JOIN-01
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
/// @satisfies POSIX-2024-XCU-JOIN-01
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
/// @satisfies POSIX-2024-XCU-JOIN-01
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

} // namespace victorios::xcu
