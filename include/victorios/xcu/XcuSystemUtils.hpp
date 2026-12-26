#pragma once

#include <stddef.h>
#include <stdint.h>

/// Freestanding verifiable helpers for base POSIX.1-2024 system utilities.
namespace victorios::xcu {

/// Maximum bytes scanned by bounded string helpers.
constexpr size_t kMaxSysUtilScan = 256U;

/// Maximum count accepted by the ngettext decimal parser.
constexpr unsigned long kMaxNgettextCount = 999999999UL;

/// Maximum print copy count allowed by the lp utility.
constexpr int kMaxLpCopies = 1000;

/// Default syslog severity level (notice) for the logger utility.
constexpr int kDefaultLoggerSeverity = 5;

/// Classification of a getconf configuration variable.
/// @satisfies POSIX-2024-XCU-GETCONF-01
enum class GetconfKind : uint8_t {
    /// Variable name is unknown or requires a missing path argument.
    Unknown,
    /// Variable queries the sysconf interface.
    Sysconf,
    /// Variable queries the confstr interface.
    Confstr,
    /// Variable queries the pathconf interface with a path operand.
    Pathconf,
};

/// Recognised POSIX locale query keywords.
/// @satisfies POSIX-2024-XCU-GETCONF-01
enum class LocaleKeyword : uint8_t {
    /// Keyword name is not recognised.
    Unknown,
    /// Active character encoding name.
    Charmap,
    /// Decimal radix point string.
    DecimalPoint,
    /// Thousands grouping separator string.
    ThousandsSep,
    /// Affirmative response regular expression.
    YesExpr,
    /// Negative response regular expression.
    NoExpr,
    /// Standard date format string.
    DateFmt,
    /// Standard time format string.
    TimeFmt,
};

/// @brief Compare two C strings for equality within a fixed byte bound.
/// @param a First null-terminated string.
/// @param b Second null-terminated string.
/// @param maxLen Maximum number of bytes to compare.
/// @return True when both strings match within the bound.
/// @satisfies POSIX-2024-XCU-GETCONF-01
inline bool strEqualBounded(const char* a, const char* b, size_t maxLen)
{
    if ((a == nullptr) || (b == nullptr))
        return false;
    for (size_t i = 0U; i < maxLen; ++i) {
        if (a[i] != b[i])
            return false;
        if (a[i] == '\0')
            return true;
    }
    return false;
}

/// @brief Check whether text starts with prefix within a fixed byte bound.
/// @param text Input string to inspect.
/// @param prefix Prefix string to match.
/// @param maxLen Maximum number of bytes to inspect.
/// @return True when text begins with prefix within the bound.
/// @satisfies POSIX-2024-XCU-GETCONF-01
inline bool startsWithBounded(const char* text, const char* prefix, size_t maxLen)
{
    if ((text == nullptr) || (prefix == nullptr))
        return false;
    for (size_t i = 0U; i < maxLen; ++i) {
        if (prefix[i] == '\0')
            return true;
        if (text[i] != prefix[i])
            return false;
    }
    return false;
}

/// @brief Internal helper routines for bounded system utility parsers.
namespace detail {

/// @brief Match a candidate name against a bounded table of string literals.
/// @param name Null-terminated candidate string.
/// @param list Array of null-terminated literals.
/// @param count Number of entries in `list`.
/// @return True when `name` equals any entry in `list`.
/// @satisfies POSIX-2024-XCU-GETCONF-01
inline bool matchesAnySysName(const char* name, const char* const* list, size_t count) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        if (strEqualBounded(name, list[i], kMaxSysUtilScan))
            return true;
    }
    return false;
}

/// @brief Decode one single-character `gettext` escape code.
/// @param code Escaped character following a backslash.
/// @param outCh Decoded byte written on match.
/// @return True when `code` maps to a known escape sequence.
/// @satisfies POSIX-2024-XCU-GETCONF-01
inline bool decodeGettextEscape(char code, char& outCh) noexcept
{
    if (code == 'n') {
        outCh = '\n';
        return true;
    }
    if (code == 't') {
        outCh = '\t';
        return true;
    }
    if (code == 'r') {
        outCh = '\r';
        return true;
    }
    if (code == '\\') {
        outCh = '\\';
        return true;
    }
    return false;
}

} // namespace detail

/// @brief Classify a getconf variable name into its configuration query family.
/// @param name Variable name string.
/// @param hasPath True when the caller supplies a path operand.
/// @return Matching configuration query classification.
/// @satisfies POSIX-2024-XCU-GETCONF-01
inline GetconfKind classifyGetconfVar(const char* name, bool hasPath)
{
    if ((name == nullptr) || (name[0] == '\0'))
        return GetconfKind::Unknown;

    static constexpr const char* const kPathconfVars[] = { "PATH_MAX", "_PC_PATH_MAX", "NAME_MAX", "_PC_NAME_MAX",
        "LINK_MAX", "_PC_LINK_MAX", "PIPE_BUF", "_PC_PIPE_BUF" };
    if (hasPath) {
        return detail::matchesAnySysName(name, kPathconfVars, sizeof(kPathconfVars) / sizeof(kPathconfVars[0]))
            ? GetconfKind::Pathconf
            : GetconfKind::Unknown;
    }

    static constexpr const char* const kSysconfVars[] = { "_SC_PAGESIZE", "_SC_PAGE_SIZE", "PAGESIZE", "PAGE_SIZE",
        "_SC_VERSION", "_POSIX_VERSION", "_SC_XOPEN_VERSION", "_XOPEN_VERSION", "_SC_2_UPE", "_POSIX2_UPE",
        "_SC_OPEN_MAX", "OPEN_MAX", "_SC_CLK_TCK", "CLK_TCK", "_SC_ARG_MAX", "ARG_MAX" };
    if (detail::matchesAnySysName(name, kSysconfVars, sizeof(kSysconfVars) / sizeof(kSysconfVars[0])))
        return GetconfKind::Sysconf;

    static constexpr const char* const kConfstrVars[] = { "PATH", "_CS_PATH", "_CS_POSIX_VERSION", "_CS_V7_VERSION" };
    if (detail::matchesAnySysName(name, kConfstrVars, sizeof(kConfstrVars) / sizeof(kConfstrVars[0])))
        return GetconfKind::Confstr;

    return GetconfKind::Unknown;
}

/// @brief Expand backslash escape sequences for gettext into a bounded buffer.
/// @param src Input message string.
/// @param dst Output buffer that receives expanded bytes.
/// @param dstCap Capacity of the output buffer in bytes.
/// @return Number of bytes written excluding the null terminator.
/// @satisfies POSIX-2024-XCU-GETCONF-01
inline size_t expandGettextEscapes(const char* src, char* dst, size_t dstCap)
{
    if ((dst == nullptr) || (dstCap == 0U))
        return 0U;
    if (src == nullptr) {
        dst[0] = '\0';
        return 0U;
    }

    size_t out          = 0U;
    const size_t maxOut = dstCap - 1U;
    for (size_t i = 0U; (i < kMaxSysUtilScan) && (src[i] != '\0') && (out < maxOut); ++i) {
        if ((src[i] == '\\') && (src[i + 1U] != '\0')) {
            ++i;
            char decoded = '\0';
            if (detail::decodeGettextEscape(src[i], decoded)) {
                dst[out++] = decoded;
            } else {
                dst[out++] = '\\';
                if (out < maxOut)
                    dst[out++] = src[i];
            }
        } else {
            dst[out++] = src[i];
        }
    }
    dst[out] = '\0';
    return out;
}

/// @brief Parse a bounded non-negative decimal count for ngettext.
/// @param text Input decimal digit string.
/// @param outCount Output value populated on success.
/// @return True when the string holds a valid bounded count.
/// @satisfies POSIX-2024-XCU-GETCONF-01
inline bool parseNgettextCount(const char* text, unsigned long& outCount)
{
    outCount = 0UL;
    if ((text == nullptr) || (text[0] == '\0'))
        return false;

    unsigned long value = 0UL;
    for (size_t i = 0U; i < kMaxSysUtilScan; ++i) {
        const char ch = text[i];
        if (ch == '\0') {
            outCount = value;
            return true;
        }
        if ((ch < '0') || (ch > '9'))
            return false;
        const unsigned long digit = static_cast<unsigned long>(ch - '0');
        if (value > (kMaxNgettextCount - digit) / 10UL)
            return false;
        value = value * 10UL + digit;
    }
    return false;
}

/// @brief Check whether iconv supports the specified character encoding name.
/// @param name Character encoding name string.
/// @return True when the encoding name is supported.
/// @satisfies POSIX-2024-XCU-GETCONF-01
inline bool isSupportedIconvCodeset(const char* name)
{
    if ((name == nullptr) || (name[0] == '\0'))
        return false;
    return strEqualBounded(name, "ASCII", kMaxSysUtilScan) || strEqualBounded(name, "ISO-8859-1", kMaxSysUtilScan)
        || strEqualBounded(name, "LATIN1", kMaxSysUtilScan) || strEqualBounded(name, "UCS-2", kMaxSysUtilScan)
        || strEqualBounded(name, "UTF-8", kMaxSysUtilScan) || strEqualBounded(name, "UTF-16", kMaxSysUtilScan);
}

/// @brief Look up a supported POSIX locale keyword identifier.
/// @param name Keyword name string.
/// @return Matching locale keyword enumerator.
/// @satisfies POSIX-2024-XCU-GETTEXT-01
inline LocaleKeyword lookupLocaleKeyword(const char* name)
{
    if ((name == nullptr) || (name[0] == '\0'))
        return LocaleKeyword::Unknown;
    if (strEqualBounded(name, "charmap", kMaxSysUtilScan))
        return LocaleKeyword::Charmap;
    if (strEqualBounded(name, "decimal_point", kMaxSysUtilScan))
        return LocaleKeyword::DecimalPoint;
    if (strEqualBounded(name, "thousands_sep", kMaxSysUtilScan))
        return LocaleKeyword::ThousandsSep;
    if (strEqualBounded(name, "yesexpr", kMaxSysUtilScan))
        return LocaleKeyword::YesExpr;
    if (strEqualBounded(name, "noexpr", kMaxSysUtilScan))
        return LocaleKeyword::NoExpr;
    if (strEqualBounded(name, "d_fmt", kMaxSysUtilScan))
        return LocaleKeyword::DateFmt;
    if (strEqualBounded(name, "t_fmt", kMaxSysUtilScan))
        return LocaleKeyword::TimeFmt;
    return LocaleKeyword::Unknown;
}

/// @brief Check whether a line begins a recognised localedef section header.
/// @param line Input line text.
/// @return True when the line starts with a known section name.
/// @satisfies POSIX-2024-XCU-GETTEXT-01
inline bool isLocaledefSectionHeader(const char* line)
{
    if ((line == nullptr) || (line[0] == '\0'))
        return false;
    return startsWithBounded(line, "LC_CTYPE", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_NUMERIC", kMaxSysUtilScan) || startsWithBounded(line, "LC_TIME", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_COLLATE", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_MONETARY", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_MESSAGES", kMaxSysUtilScan);
}

/// @brief Parse a logger priority string and return a syslog severity level.
/// @param pri Optional facility and severity string.
/// @return Syslog severity value from 0 to 7.
/// @satisfies POSIX-2024-XCU-GETTEXT-01
inline int parseLoggerSeverity(const char* pri)
{
    if ((pri == nullptr) || (pri[0] == '\0'))
        return kDefaultLoggerSeverity;

    const char* level = pri;
    for (size_t i = 0U; (i < kMaxSysUtilScan) && (pri[i] != '\0'); ++i) {
        if (pri[i] == '.') {
            level = &pri[i + 1U];
            break;
        }
    }

    static constexpr const char* const kLevels[8]
        = { "emerg", "alert", "crit", "err", "warning", "notice", "info", "debug" };
    for (size_t i = 0U; i < 8U; ++i) {
        if (strEqualBounded(level, kLevels[i], kMaxSysUtilScan))
            return static_cast<int>(i);
    }
    return kDefaultLoggerSeverity;
}

/// @brief Clamp the lp copy count to the safe range from 1 to kMaxLpCopies.
/// @param copies Requested copy count.
/// @return Clamped copy count within the safe range.
/// @satisfies POSIX-2024-XCU-GETTEXT-01
inline int clampLpCopies(int copies)
{
    if (copies < 1)
        return 1;
    if (copies > kMaxLpCopies)
        return kMaxLpCopies;
    return copies;
}

/// @brief Format an lp spool job path into a bounded output buffer.
/// @param jobId Numeric print job identifier.
/// @param out Output buffer for the formatted path.
/// @param outCap Capacity of the output buffer in bytes.
/// @return True when the complete path fits in the output buffer.
/// @satisfies POSIX-2024-XCU-GETTEXT-01
inline bool formatLpJobPath(int jobId, char* out, size_t outCap)
{
    if ((out == nullptr) || (outCap == 0U))
        return false;

    static constexpr char kPrefix[] = "/var/spool/lp/job-";
    constexpr size_t kPrefixLen     = sizeof(kPrefix) - 1U;
    if (outCap <= kPrefixLen) {
        out[0] = '\0';
        return false;
    }

    for (size_t i = 0U; i < kPrefixLen; ++i)
        out[i] = kPrefix[i];

    const uint32_t safeId = jobId < 0 ? 0U : static_cast<uint32_t>(jobId);
    char digits[12] {};
    size_t digitCount = 0U;
    uint32_t value    = safeId;
    if (value == 0U) {
        digits[digitCount++] = '0';
    } else {
        while ((value > 0U) && (digitCount < sizeof(digits))) {
            digits[digitCount++] = static_cast<char>(static_cast<unsigned int>('0') + (value % 10U));
            value /= 10U;
        }
    }

    if (kPrefixLen + digitCount >= outCap) {
        out[kPrefixLen] = '\0';
        return false;
    }

    for (size_t i = 0U; i < digitCount; ++i)
        out[kPrefixLen + i] = digits[digitCount - 1U - i];
    out[kPrefixLen + digitCount] = '\0';
    return true;
}

} // namespace victorios::xcu
