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

/// Recognized POSIX locale query keywords.
enum class LocaleKeyword : uint8_t {
    /// Keyword name is not recognized.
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
inline bool strEqualBounded(const char* a, const char* b, size_t maxLen)
{
    if (a == nullptr || b == nullptr)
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
inline bool startsWithBounded(const char* text, const char* prefix, size_t maxLen)
{
    if (text == nullptr || prefix == nullptr)
        return false;
    for (size_t i = 0U; i < maxLen; ++i) {
        if (prefix[i] == '\0')
            return true;
        if (text[i] != prefix[i])
            return false;
    }
    return false;
}

/// @brief Classify a getconf variable name into its configuration query family.
/// @param name Variable name string.
/// @param hasPath True when the caller supplies a path operand.
/// @return Matching configuration query classification.
inline GetconfKind classifyGetconfVar(const char* name, bool hasPath)
{
    if (name == nullptr || name[0] == '\0')
        return GetconfKind::Unknown;

    if (hasPath) {
        if (strEqualBounded(name, "PATH_MAX", kMaxSysUtilScan)
            || strEqualBounded(name, "_PC_PATH_MAX", kMaxSysUtilScan)
            || strEqualBounded(name, "NAME_MAX", kMaxSysUtilScan)
            || strEqualBounded(name, "_PC_NAME_MAX", kMaxSysUtilScan)
            || strEqualBounded(name, "LINK_MAX", kMaxSysUtilScan)
            || strEqualBounded(name, "_PC_LINK_MAX", kMaxSysUtilScan)
            || strEqualBounded(name, "PIPE_BUF", kMaxSysUtilScan)
            || strEqualBounded(name, "_PC_PIPE_BUF", kMaxSysUtilScan)) {
            return GetconfKind::Pathconf;
        }
        return GetconfKind::Unknown;
    }

    if (strEqualBounded(name, "_SC_PAGESIZE", kMaxSysUtilScan)
        || strEqualBounded(name, "_SC_PAGE_SIZE", kMaxSysUtilScan)
        || strEqualBounded(name, "PAGESIZE", kMaxSysUtilScan)
        || strEqualBounded(name, "PAGE_SIZE", kMaxSysUtilScan)
        || strEqualBounded(name, "_SC_VERSION", kMaxSysUtilScan)
        || strEqualBounded(name, "_POSIX_VERSION", kMaxSysUtilScan)
        || strEqualBounded(name, "_SC_XOPEN_VERSION", kMaxSysUtilScan)
        || strEqualBounded(name, "_XOPEN_VERSION", kMaxSysUtilScan)
        || strEqualBounded(name, "_SC_2_UPE", kMaxSysUtilScan)
        || strEqualBounded(name, "_POSIX2_UPE", kMaxSysUtilScan)
        || strEqualBounded(name, "_SC_OPEN_MAX", kMaxSysUtilScan)
        || strEqualBounded(name, "OPEN_MAX", kMaxSysUtilScan)
        || strEqualBounded(name, "_SC_CLK_TCK", kMaxSysUtilScan)
        || strEqualBounded(name, "CLK_TCK", kMaxSysUtilScan)
        || strEqualBounded(name, "_SC_ARG_MAX", kMaxSysUtilScan)
        || strEqualBounded(name, "ARG_MAX", kMaxSysUtilScan)) {
        return GetconfKind::Sysconf;
    }

    if (strEqualBounded(name, "PATH", kMaxSysUtilScan)
        || strEqualBounded(name, "_CS_PATH", kMaxSysUtilScan)
        || strEqualBounded(name, "_CS_POSIX_VERSION", kMaxSysUtilScan)
        || strEqualBounded(name, "_CS_V7_VERSION", kMaxSysUtilScan)) {
        return GetconfKind::Confstr;
    }

    return GetconfKind::Unknown;
}

/// @brief Expand backslash escape sequences for gettext into a bounded buffer.
/// @param src Input message string.
/// @param dst Output buffer that receives expanded bytes.
/// @param dstCap Capacity of the output buffer in bytes.
/// @return Number of bytes written excluding the null terminator.
inline size_t expandGettextEscapes(const char* src, char* dst, size_t dstCap)
{
    if (dst == nullptr || dstCap == 0U)
        return 0U;
    if (src == nullptr) {
        dst[0] = '\0';
        return 0U;
    }

    size_t out = 0U;
    const size_t maxOut = dstCap - 1U;
    for (size_t i = 0U; i < kMaxSysUtilScan && src[i] != '\0' && out < maxOut; ++i) {
        if (src[i] == '\\' && src[i + 1U] != '\0') {
            ++i;
            switch (src[i]) {
            case 'n':
                dst[out++] = '\n';
                break;
            case 't':
                dst[out++] = '\t';
                break;
            case 'r':
                dst[out++] = '\r';
                break;
            case '\\':
                dst[out++] = '\\';
                break;
            default:
                dst[out++] = '\\';
                if (out < maxOut)
                    dst[out++] = src[i];
                break;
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
inline bool parseNgettextCount(const char* text, unsigned long& outCount)
{
    outCount = 0UL;
    if (text == nullptr || text[0] == '\0')
        return false;

    unsigned long value = 0UL;
    for (size_t i = 0U; i < kMaxSysUtilScan; ++i) {
        const char ch = text[i];
        if (ch == '\0') {
            outCount = value;
            return true;
        }
        if (ch < '0' || ch > '9')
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
inline bool isSupportedIconvCodeset(const char* name)
{
    if (name == nullptr || name[0] == '\0')
        return false;
    return strEqualBounded(name, "ASCII", kMaxSysUtilScan)
        || strEqualBounded(name, "ISO-8859-1", kMaxSysUtilScan)
        || strEqualBounded(name, "LATIN1", kMaxSysUtilScan)
        || strEqualBounded(name, "UCS-2", kMaxSysUtilScan)
        || strEqualBounded(name, "UTF-8", kMaxSysUtilScan)
        || strEqualBounded(name, "UTF-16", kMaxSysUtilScan);
}

/// @brief Look up a supported POSIX locale keyword identifier.
/// @param name Keyword name string.
/// @return Matching locale keyword enumerator.
inline LocaleKeyword lookupLocaleKeyword(const char* name)
{
    if (name == nullptr || name[0] == '\0')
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

/// @brief Check whether a line begins a recognized localedef section header.
/// @param line Input line text.
/// @return True when the line starts with a known section name.
inline bool isLocaledefSectionHeader(const char* line)
{
    if (line == nullptr || line[0] == '\0')
        return false;
    return startsWithBounded(line, "LC_CTYPE", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_NUMERIC", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_TIME", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_COLLATE", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_MONETARY", kMaxSysUtilScan)
        || startsWithBounded(line, "LC_MESSAGES", kMaxSysUtilScan);
}

/// @brief Parse a logger priority string and return a syslog severity level.
/// @param pri Optional facility and severity string.
/// @return Syslog severity value from 0 to 7.
inline int parseLoggerSeverity(const char* pri)
{
    if (pri == nullptr || pri[0] == '\0')
        return kDefaultLoggerSeverity;

    const char* level = pri;
    for (size_t i = 0U; i < kMaxSysUtilScan && pri[i] != '\0'; ++i) {
        if (pri[i] == '.') {
            level = &pri[i + 1U];
            break;
        }
    }

    if (strEqualBounded(level, "emerg", kMaxSysUtilScan))
        return 0;
    if (strEqualBounded(level, "alert", kMaxSysUtilScan))
        return 1;
    if (strEqualBounded(level, "crit", kMaxSysUtilScan))
        return 2;
    if (strEqualBounded(level, "err", kMaxSysUtilScan))
        return 3;
    if (strEqualBounded(level, "warning", kMaxSysUtilScan))
        return 4;
    if (strEqualBounded(level, "notice", kMaxSysUtilScan))
        return 5;
    if (strEqualBounded(level, "info", kMaxSysUtilScan))
        return 6;
    if (strEqualBounded(level, "debug", kMaxSysUtilScan))
        return 7;
    return kDefaultLoggerSeverity;
}

/// @brief Clamp the lp copy count to the safe range from 1 to kMaxLpCopies.
/// @param copies Requested copy count.
/// @return Clamped copy count within the safe range.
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
inline bool formatLpJobPath(int jobId, char* out, size_t outCap)
{
    if (out == nullptr || outCap == 0U)
        return false;

    static constexpr char kPrefix[] = "/var/spool/lp/job-";
    constexpr size_t kPrefixLen = sizeof(kPrefix) - 1U;
    if (outCap <= kPrefixLen) {
        out[0] = '\0';
        return false;
    }

    for (size_t i = 0U; i < kPrefixLen; ++i)
        out[i] = kPrefix[i];

    const uint32_t safeId = jobId < 0 ? 0U : static_cast<uint32_t>(jobId);
    char digits[12] { };
    size_t digitCount = 0U;
    uint32_t value = safeId;
    if (value == 0U) {
        digits[digitCount++] = '0';
    } else {
        while (value > 0U && digitCount < sizeof(digits)) {
            digits[digitCount++] = static_cast<char>('0' + (value % 10U));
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
