#pragma once

#include "victorios/libc/PathNormOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure `strftime` formatting and POSIX calendar helpers.
namespace victorios::libc {

/// @brief Internal formatting helpers for `formatStrftime`.
namespace detail {

/// @brief Parsed `strftime` conversion specification flags and specifier character.
/// @satisfies POSIX-2024-STR-001-07
struct StrftimeSpec {
    /// @brief True when `+` flag was present.
    bool plusFlag { false };
    /// @brief True when `0` flag was present.
    bool zeroFlag { false };
    /// @brief True when an explicit field width was supplied.
    bool hasWidth { false };
    /// @brief Explicit minimum width when `hasWidth` is true.
    int width { 0 };
    /// @brief Conversion specifier character, or `'\0'` at end of format string.
    char spec { '\0' };
};

/// @brief Short English weekday abbreviations indexed by `tm.wday`.
inline constexpr const char* kShortDays[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
/// @brief Full English weekday names indexed by `tm.wday`.
inline constexpr const char* kLongDays[7]
    = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
/// @brief Short English month abbreviations indexed by `tm.mon`.
inline constexpr const char* kShortMonths[12]
    = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
/// @brief Full English month names indexed by `tm.mon`.
inline constexpr const char* kLongMonths[12] = { "January", "February", "March", "April", "May", "June", "July",
    "August", "September", "October", "November", "December" };

/// @brief Append null-terminated string `s` to `buf`.
/// @param buf Target bounded buffer.
/// @param s Null-terminated source string.
/// @return True when all characters fit before `buf.cap`.
/// @satisfies POSIX-2024-STR-001-07
inline bool appendStr(StrftimeBuf& buf, const char* s) noexcept
{
    while (*s != '\0') {
        if (!appendChar(buf, *s++))
            return false;
    }
    return true;
}

/// @brief Append a decimal integer padded to `width` with `padChar`.
/// @param buf Target bounded buffer.
/// @param val Signed integer value.
/// @param width Minimum digit width.
/// @param padChar Padding character (`0` or space).
/// @return True when all characters fit before `buf.cap`.
/// @satisfies POSIX-2024-STR-001-07
inline bool appendDec(StrftimeBuf& buf, int64_t val, int width, char padChar) noexcept
{
    char tmp[24] {};
    int len        = 0;
    const bool neg = val < 0LL;
    uint64_t mag   = neg ? (0ULL - static_cast<uint64_t>(val)) : static_cast<uint64_t>(val);
    if (mag == 0ULL) {
        tmp[len++] = '0';
    } else {
        while ((mag > 0ULL) && (len < 24)) {
            tmp[len++] = static_cast<char>(static_cast<unsigned long long>('0') + (mag % 10ULL));
            mag /= 10ULL;
        }
    }
    for (int i = len + (neg ? 1 : 0); i < width; ++i) {
        if (!appendChar(buf, padChar))
            return false;
    }
    if (neg && !appendChar(buf, '-'))
        return false;
    for (int i = len - 1; i >= 0; --i) {
        if (!appendChar(buf, tmp[i]))
            return false;
    }
    return true;
}

/// @brief Parse optional `strftime` flags, width, and `E`/`O` modifier after `%`.
/// @param fmt Format cursor positioned after `%`; advanced past specifier when non-null.
/// @param out Output parsed specification.
/// @satisfies POSIX-2024-STR-001-07
inline void parseStrftimeSpec(const char*& fmt, StrftimeSpec& out) noexcept
{
    out = StrftimeSpec {};
    for (;;) {
        if (*fmt == '+')
            out.plusFlag = true;
        else if (*fmt == '0')
            out.zeroFlag = true;
        else if (*fmt != '-')
            break;
        ++fmt;
    }
    while ((*fmt >= '0') && (*fmt <= '9')) {
        out.width    = out.width * 10 + (*fmt - '0');
        out.hasWidth = true;
        ++fmt;
    }
    if ((*fmt == 'E') || (*fmt == 'O'))
        ++fmt;
    out.spec = *fmt;
    if (*fmt != '\0')
        ++fmt;
}

/// @brief Count decimal digits in non-negative integer `mag`.
/// @param mag Non-negative integer value.
/// @return Digit count (`>= 1`).
/// @satisfies POSIX-2024-STR-001-07
constexpr int countDecDigits(int64_t mag) noexcept
{
    int digits = mag == 0LL ? 1 : 0;
    for (int64_t t = mag; t > 0LL; t /= 10LL)
        ++digits;
    return digits;
}

/// @brief Test whether `strftimeFmtNum` emits a sign prefix.
/// @param sp Parsed conversion flags and width.
/// @param val Signed value to format.
/// @param digits Digit count of `|val|`.
/// @param effW Effective minimum field width.
/// @return True when `+` or `-` appears before digits.
/// @satisfies POSIX-2024-STR-001-07
constexpr bool shouldEmitNumSign(const StrftimeSpec& sp, int64_t val, int digits, int effW) noexcept
{
    const bool wantSign = (val < 0LL) || (sp.plusFlag && !sp.zeroFlag) || (!sp.hasWidth && (val > 9999LL));
    return wantSign && ((digits + 1 <= effW) || !sp.hasWidth);
}

/// @brief Format a signed integer with `strftime` width and `+` flag rules.
/// @param buf Target bounded buffer.
/// @param sp Parsed conversion flags and width.
/// @param val Signed integer value.
/// @param minW Default minimum field width.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-07
inline bool strftimeFmtNum(StrftimeBuf& buf, const StrftimeSpec& sp, int64_t val, int minW) noexcept
{
    const bool neg    = val < 0LL;
    const int64_t mag = neg ? -val : val;
    const int digits  = countDecDigits(mag);
    const int effW    = sp.hasWidth ? sp.width : minW;
    const bool doSign = shouldEmitNumSign(sp, val, digits, effW);
    if (doSign && !appendChar(buf, neg ? '-' : '+'))
        return false;
    for (int i = digits + (doSign ? 1 : 0); i < effW; ++i) {
        if (!appendChar(buf, '0'))
            return false;
    }
    return appendDec(buf, mag, 0, '0');
}

/// @brief Compute ISO-8601 weekday (`1` = Monday .. `7` = Sunday) from epoch days.
/// @param epochDays Days since `1970-01-01`.
/// @return ISO weekday in `[1, 7]`.
/// @satisfies POSIX-2024-STR-001-07
constexpr int isoWeekdayFromDays(int64_t epochDays) noexcept
{
    int wd = static_cast<int>((epochDays + 4LL) % 7LL);
    if (wd < 0)
        wd += 7;
    return wd == 0 ? 7 : wd;
}

/// @brief Format ISO-8601 week-based fields (`%G`, `%g`, `%V`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-07
inline bool strftimeIsoWeek(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    CalendarTime tmc           = tm;
    const int64_t epochDays    = calendarToEpoch(tmc) / 86400LL;
    const int64_t thursdayDays = epochDays + (4 - isoWeekdayFromDays(epochDays));
    CalendarTime thu {};
    epochToCalendar(thursdayDays * 86400LL, thu);
    const int isoYear = static_cast<int>(thu.year) + 1900;
    CalendarTime jan1 {};
    jan1.year         = static_cast<int32_t>(isoYear - 1900);
    jan1.mday         = 1;
    const int isoWeek = static_cast<int>((thursdayDays * 86400LL - calendarToEpoch(jan1)) / (7LL * 86400LL)) + 1;
    if (sp.spec == 'V')
        return strftimeFmtNum(buf, sp, isoWeek, 2);
    return strftimeFmtNum(buf, sp, sp.spec == 'G' ? isoYear : (isoYear % 100), sp.spec == 'G' ? 4 : 2);
}

/// @brief Format Sunday- or Monday-based week numbers (`%U`, `%W`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-07
inline bool strftimeYearWeek(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    CalendarTime jan1 {};
    jan1.year        = tm.year;
    jan1.mday        = 1;
    const int jan1Wd = isoWeekdayFromDays(calendarToEpoch(jan1) / 86400LL);
    const int offset = (sp.spec == 'W') ? (jan1Wd - 1) : ((jan1Wd == 7) ? 0 : jan1Wd);
    return strftimeFmtNum(buf, sp, (tm.yday + offset) / 7, 2);
}

/// @brief Append `HH:MM:SS` formatted time into `buf`.
/// @param buf Target bounded buffer.
/// @param hour Hour field.
/// @param min Minute field.
/// @param sec Second field.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-47
inline bool appendTimeHms(StrftimeBuf& buf, int hour, int min, int sec) noexcept
{
    if (!appendDec(buf, hour, 2, '0') || !appendChar(buf, ':'))
        return false;
    if (!appendDec(buf, min, 2, '0') || !appendChar(buf, ':'))
        return false;
    return appendDec(buf, sec, 2, '0');
}

/// @brief Append `Www Mmm DD ` date prefix for `%c` and `%+`.
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-47
inline bool appendDatePrefix(StrftimeBuf& buf, const CalendarTime& tm) noexcept
{
    const int wday = ((tm.wday >= 0) && (tm.wday < 7)) ? tm.wday : 0;
    const int mon  = ((tm.mon >= 0) && (tm.mon < 12)) ? tm.mon : 0;
    if (!appendStr(buf, kShortDays[wday]) || !appendChar(buf, ' '))
        return false;
    if (!appendStr(buf, kShortMonths[mon]) || !appendChar(buf, ' '))
        return false;
    return appendDec(buf, tm.mday, 2, ' ') && appendChar(buf, ' ');
}

/// @brief Format full date-time strings (`%c` and `%+`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @param withZone True to include the zone abbreviation before the year.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-47
inline bool strftimeFullDateTime(
    StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp, bool withZone) noexcept
{
    if (!appendDatePrefix(buf, tm))
        return false;
    if (!appendTimeHms(buf, tm.hour, tm.min, tm.sec) || !appendChar(buf, ' '))
        return false;
    if (withZone) {
        const char* z = tm.zone[0] != '\0' ? tm.zone : "UTC";
        if (!appendStr(buf, z) || !appendChar(buf, ' '))
            return false;
    }
    return strftimeFmtNum(buf, sp, static_cast<int64_t>(tm.year) + 1900LL, 4);
}

/// @brief Format ISO-8601 `%F` date (`YYYY-MM-DD`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-47
inline bool strftimeIsoDate(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    const int64_t fullYear = static_cast<int64_t>(tm.year) + 1900LL;
    const int mon          = ((tm.mon >= 0) && (tm.mon < 12)) ? tm.mon : 0;
    StrftimeSpec ysp       = sp;
    ysp.width              = sp.hasWidth ? (sp.width - 6 > 1 ? sp.width - 6 : 1) : 0;
    StrftimeSpec plain {};
    if (!strftimeFmtNum(buf, ysp, fullYear, 4) || !appendChar(buf, '-'))
        return false;
    if (!strftimeFmtNum(buf, plain, mon + 1, 2) || !appendChar(buf, '-'))
        return false;
    return strftimeFmtNum(buf, plain, tm.mday, 2);
}

/// @brief Format 12-hour clock `%r` (`HH:MM:SS AM/PM`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-47
inline bool strftimeTime12(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    const int hour12 = (tm.hour % 12 == 0) ? 12 : (tm.hour % 12);
    if (!strftimeFmtNum(buf, sp, hour12, 2) || !appendChar(buf, ':'))
        return false;
    if (!strftimeFmtNum(buf, sp, tm.min, 2) || !appendChar(buf, ':'))
        return false;
    if (!strftimeFmtNum(buf, sp, tm.sec, 2) || !appendChar(buf, ' '))
        return false;
    return appendStr(buf, tm.hour >= 12 ? "PM" : "AM");
}

/// @brief Format `%D`/`%x` slash date (`MM/DD/YY`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-47
inline bool strftimeUsDate(StrftimeBuf& buf, const CalendarTime& tm) noexcept
{
    const int64_t fullYear = static_cast<int64_t>(tm.year) + 1900LL;
    const int mon          = ((tm.mon >= 0) && (tm.mon < 12)) ? tm.mon : 0;
    StrftimeSpec plain {};
    if (!strftimeFmtNum(buf, plain, mon + 1, 2) || !appendChar(buf, '/'))
        return false;
    if (!strftimeFmtNum(buf, plain, tm.mday, 2) || !appendChar(buf, '/'))
        return false;
    return strftimeFmtNum(buf, plain, fullYear % 100LL, 2);
}

/// @brief Format composite date and time specifiers (`%F`, `%T`, `%X`, `%R`, `%r`, `%D`, `%x`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-47
inline bool strftimeComposite(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    if (sp.spec == 'F')
        return strftimeIsoDate(buf, tm, sp);
    if ((sp.spec == 'T') || (sp.spec == 'X'))
        return appendTimeHms(buf, tm.hour, tm.min, tm.sec);
    if (sp.spec == 'R')
        return appendDec(buf, tm.hour, 2, '0') && appendChar(buf, ':') && appendDec(buf, tm.min, 2, '0');
    if (sp.spec == 'r')
        return strftimeTime12(buf, tm, sp);
    return strftimeUsDate(buf, tm);
}

/// @brief Format simple numeric `strftime` fields (`Y`, `y`, `C`, `m`, `d`, `e`, `H`, `I`, `M`, `S`, `j`, `w`, `u`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @param handled Output true when `sp.spec` was matched.
/// @return True when output fit or specifier was unhandled.
/// @satisfies POSIX-2024-STR-001-47
inline bool strftimeNumericField(
    StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp, bool& handled) noexcept
{
    const int64_t fullYear = static_cast<int64_t>(tm.year) + 1900LL;
    const int wday         = ((tm.wday >= 0) && (tm.wday < 7)) ? tm.wday : 0;
    const int mon          = ((tm.mon >= 0) && (tm.mon < 12)) ? tm.mon : 0;
    const int hour12       = (tm.hour % 12 == 0) ? 12 : (tm.hour % 12);
    struct Entry {
        char spec;
        int64_t val;
        int minW;
    };
    const Entry kFields[]
        = { { 'Y', fullYear, 4 }, { 'y', fullYear % 100LL, 2 }, { 'C', fullYear / 100LL, 2 }, { 'm', mon + 1, 2 },
              // else: intentionally unhandled
              { 'd', tm.mday, 2 }, { 'e', tm.mday, 2 }, { 'H', tm.hour, 2 }, { 'I', hour12, 2 }, { 'M', tm.min, 2 },
              { 'S', tm.sec, 2 }, { 'j', tm.yday + 1, 3 }, { 'w', wday, 1 }, { 'u', wday == 0 ? 7 : wday, 1 } };
    for (size_t i = 0U; i < sizeof(kFields) / sizeof(kFields[0]); ++i) {
        if (kFields[i].spec == sp.spec) {
            handled = true;
            return strftimeFmtNum(buf, sp, kFields[i].val, kFields[i].minW);
        }
    }
    return true;
}

/// @brief Format textual `strftime` fields (`%`, `n`, `t`, `p`, `a`, `A`, `b`, `h`, `B`, `Z`).
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @param handled Output true when `sp.spec` was matched.
/// @return True when output fit or specifier was unhandled.
/// @satisfies POSIX-2024-STR-001-47
inline bool strftimeTextField(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp, bool& handled) noexcept
{
    const int wday = ((tm.wday >= 0) && (tm.wday < 7)) ? tm.wday : 0;
    const int mon  = ((tm.mon >= 0) && (tm.mon < 12)) ? tm.mon : 0;
    struct TextEntry {
        char spec;
        const char* text;
    };
    const TextEntry kEntries[] = {
        { '%', "%" },
        { 'n', "\n" },
        { 't', "\t" },
        { 'p', tm.hour >= 12 ? "PM" : "AM" },
        { 'a', kShortDays[wday] },
        { 'A', kLongDays[wday] },
        { 'b', kShortMonths[mon] },
        { 'h', kShortMonths[mon] },
        { 'B', kLongMonths[mon] },
        { 'Z', tm.zone[0] != '\0' ? tm.zone : "UTC" },
    };
    for (size_t i = 0U; i < sizeof(kEntries) / sizeof(kEntries[0]); ++i) {
        if (kEntries[i].spec == sp.spec) {
            handled = true;
            return appendStr(buf, kEntries[i].text);
        }
    }
    return true;
}

/// @brief Test whether `spec` is one of the composite date/time specifiers.
/// @param spec Conversion specifier character.
/// @return True for `F`, `T`, `X`, `R`, `r`, `D`, or `x`.
/// @satisfies POSIX-2024-STR-001-47
constexpr bool isCompositeSpec(char spec) noexcept
{
    constexpr const char* kSpecs = "FTXRrDx";
    for (size_t i = 0U; kSpecs[i] != '\0'; ++i) {
        if (kSpecs[i] == spec)
            return true;
    }
    return false;
}

/// @brief Format `%z` numeric `UTC` offset (`+HHMM` or `-HHMM`).
/// @param buf Target bounded buffer.
/// @param gmtoff Signed seconds east of `UTC`.
/// @return True when all characters fit.
/// @satisfies POSIX-2024-STR-001-48
inline bool strftimeZoneOffset(StrftimeBuf& buf, long gmtoff) noexcept
{
    const uint64_t mag = gmtoff < 0L ? static_cast<uint64_t>(-gmtoff) : static_cast<uint64_t>(gmtoff);
    if (!appendChar(buf, gmtoff < 0L ? '-' : '+'))
        return false;
    if (!appendDec(buf, static_cast<int64_t>(mag / 3600ULL), 2, '0'))
        return false;
    return appendDec(buf, static_cast<int64_t>((mag % 3600ULL) / 60ULL), 2, '0');
}

/// @brief Dispatch extended `strftime` specifiers not handled by numeric or text tables.
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @return True when output fit.
/// @satisfies POSIX-2024-STR-001-48
inline bool strftimeDispatchExtended(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    if ((sp.spec == 'G') || (sp.spec == 'g') || (sp.spec == 'V'))
        return strftimeIsoWeek(buf, tm, sp);
    if ((sp.spec == 'W') || (sp.spec == 'U'))
        return strftimeYearWeek(buf, tm, sp);
    if (isCompositeSpec(sp.spec))
        return strftimeComposite(buf, tm, sp);
    if ((sp.spec == 'c') || (sp.spec == '+'))
        return strftimeFullDateTime(buf, tm, sp, sp.spec == '+');
    if (sp.spec == 's') {
        CalendarTime copy = tm;
        return appendDec(buf, calendarToEpoch(copy), 1, '0');
    }
    if (sp.spec == 'z')
        return strftimeZoneOffset(buf, tm.gmtoff);
    return appendChar(buf, '%') && appendChar(buf, sp.spec);
}

/// @brief Dispatch one parsed `strftime` conversion specifier.
/// @param buf Target bounded buffer.
/// @param tm Input calendar time.
/// @param sp Parsed conversion specification.
/// @return True when output fit.
/// @satisfies POSIX-2024-STR-001-48
inline bool strftimeDispatch(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    bool handled = false;
    if (!strftimeNumericField(buf, tm, sp, handled))
        return false;
    if (handled)
        return true;
    if (!strftimeTextField(buf, tm, sp, handled))
        return false;
    if (handled)
        return true;
    return strftimeDispatchExtended(buf, tm, sp);
}

} // namespace detail

/// @brief Format `tm` according to `fmt` into `dst` (up to `cap` bytes).
/// @param dst Destination buffer.
/// @param cap Byte capacity of `dst`.
/// @param fmt Null-terminated `strftime` format string.
/// @param tm Input `CalendarTime` values.
/// @return Bytes written excluding null terminator, or `0` on overflow.
/// @satisfies POSIX-2024-STR-001-48
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates dst through pointer, reference, or compound operator
inline size_t formatStrftime(char* dst, size_t cap, const char* fmt, const CalendarTime& tm) noexcept
{
    if ((dst == nullptr) || (cap == 0U) || (fmt == nullptr))
        return 0U;
    detail::StrftimeBuf buf { dst, cap, 0U };
    while (*fmt != '\0') {
        if (*fmt != '%') {
            if (!detail::appendChar(buf, *fmt++))
                return 0U;
            continue;
        }
        ++fmt;
        detail::StrftimeSpec sp {};
        detail::parseStrftimeSpec(fmt, sp);
        if (sp.spec == '\0') {
            if (!sp.plusFlag)
                break;
            if ((buf.pos + 40U >= buf.cap) || !detail::strftimeFullDateTime(buf, tm, detail::StrftimeSpec {}, true))
                return 0U;
            break;
        }
        if (!detail::strftimeDispatch(buf, tm, sp))
            return 0U;
    }
    buf.dst[buf.pos] = '\0';
    return buf.pos;
}

} // namespace victorios::libc
