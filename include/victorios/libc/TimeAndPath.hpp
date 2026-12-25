#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure calendar, path normalisation, and signal-mask helpers for POSIX `libc`.
namespace victorios::libc {

/// @brief Broken-down calendar time structure matching `struct tm` fields.
struct CalendarTime {
    /// @brief Seconds after the minute (`0..60`).
    int sec { 0 };
    /// @brief Minutes after the hour (`0..59`).
    int min { 0 };
    /// @brief Hours since midnight (`0..23`).
    int hour { 0 };
    /// @brief Day of the month (`1..31`).
    int mday { 1 };
    /// @brief Months since January (`0..11`).
    int mon { 0 };
    /// @brief Years since `1900`.
    int year { 70 };
    /// @brief Days since Sunday (`0..6`).
    int wday { 4 };
    /// @brief Days since January 1 (`0..365`).
    int yday { 0 };
    /// @brief Daylight saving flag (`0` for `UTC`).
    int isdst { 0 };
    /// @brief Seconds east of `UTC` for the zone in effect (`tm_gmtoff`).
    long gmtoff { 0L };
    /// @brief Zone abbreviation for the time in effect (`tm_zone`).
    char zone[16] { 'U', 'T', 'C', '\0' };
};

/// @brief Test whether Gregorian `year` is a leap year.
/// @param year Full calendar year (for example `2026`).
/// @return True when `year` has `366` days.
constexpr bool isLeapYear(int64_t year) noexcept
{
    return ((year % 4LL == 0LL) && (year % 100LL != 0LL)) || (year % 400LL == 0LL);
}

/// @brief Return the number of days in month `mon` (`0..11`) of `year`.
/// @param year Full calendar year.
/// @param mon Zero-based month index (`0..11`).
/// @return Day count (`28..31`).
constexpr int daysInMonth(int64_t year, int mon) noexcept
{
    constexpr int kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if ((mon < 0) || (mon > 11))
        return 30;
    if ((mon == 1) && isLeapYear(year))
        return 29;
    return kDays[mon];
}

/// @brief Days from `1970-01-01` to civil date `y`-`m`-`d` (Hinnant's algorithm).
/// @param y Full calendar year.
/// @param m Month (`1..12`).
/// @param d Day of month.
/// @return Signed day count since the epoch day.
constexpr int64_t daysFromCivil(int64_t y, unsigned m, unsigned d) noexcept
{
    y -= m <= 2U;
    const int64_t era  = (y >= 0LL ? y : y - 399LL) / 400LL;
    const unsigned yoe = static_cast<unsigned>(y - era * 400LL);
    const unsigned doy = (153U * (m + (m > 2U ? -3U : 9U)) + 2U) / 5U + d - 1U;
    const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
    return era * 146097LL + static_cast<int64_t>(doe) - 719468LL;
}

/// @brief Civil date from days since `1970-01-01` (Hinnant's algorithm).
/// @param z Signed day count since the epoch day.
/// @param y Output full calendar year.
/// @param m Output month (`1..12`).
/// @param d Output day of month (`1..31`).
constexpr void civilFromDays(int64_t z, int64_t& y, unsigned& m, unsigned& d) noexcept
{
    z += 719468LL;
    const int64_t era  = (z >= 0LL ? z : z - 146096LL) / 146097LL;
    const unsigned doe = static_cast<unsigned>(z - era * 146097LL);
    const unsigned yoe = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
    y                  = static_cast<int64_t>(yoe) + era * 400LL;
    const unsigned doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);
    const unsigned mp  = (5U * doy + 2U) / 153U;
    d                  = doy - (153U * mp + 2U) / 5U + 1U;
    m                  = mp + (mp < 10U ? 3U : -9U);
    y += (m <= 2U);
}

/// @brief Convert Unix epoch seconds to `UTC` `CalendarTime`.
/// @param epochSec Signed seconds since `1970-01-01T00:00:00Z`.
/// @param out Output calendar time structure.
inline void epochToCalendar(int64_t epochSec, CalendarTime& out) noexcept
{
    int64_t days = epochSec / 86400LL;
    int64_t rem  = epochSec % 86400LL;
    if (rem < 0LL) {
        rem += 86400LL;
        --days;
    }

    out.hour = static_cast<int>(rem / 3600LL);
    rem %= 3600LL;
    out.min = static_cast<int>(rem / 60LL);
    out.sec = static_cast<int>(rem % 60LL);

    int64_t wday = (days + 4LL) % 7LL;
    if (wday < 0LL)
        wday += 7LL;
    out.wday = static_cast<int>(wday);

    int64_t year  = 1970LL;
    unsigned mon  = 1U;
    unsigned mday = 1U;
    civilFromDays(days, year, mon, mday);
    out.year  = static_cast<int>(year - 1900LL);
    out.yday  = static_cast<int>(days - daysFromCivil(year, 1U, 1U));
    out.mon   = static_cast<int>(mon - 1U);
    out.mday  = static_cast<int>(mday);
    out.isdst = 0;
}

/// @brief Normalise `tm` fields and convert `UTC` `CalendarTime` to Unix epoch seconds.
/// @param tm Calendar time structure updated with normalised fields.
/// @return Signed seconds since `1970-01-01T00:00:00Z`.
inline int64_t calendarToEpoch(CalendarTime& tm) noexcept
{
    int64_t sec  = tm.sec;
    int64_t min  = tm.min;
    int64_t hour = tm.hour;
    int64_t mday = tm.mday;
    int64_t mon  = tm.mon;
    int64_t year = static_cast<int64_t>(tm.year) + 1900LL;

    if ((mon < 0LL) || (mon >= 12LL)) {
        int64_t yAdj = mon / 12LL;
        mon %= 12LL;
        if (mon < 0LL) {
            mon += 12LL;
            --yAdj;
        }
        year += yAdj;
    }

    const int64_t days     = daysFromCivil(year, static_cast<unsigned>(mon) + 1U, static_cast<unsigned>(mday));
    const int64_t totalSec = days * 86400LL + hour * 3600LL + min * 60LL + sec;
    epochToCalendar(totalSec, tm);
    return totalSec;
}

/// @brief Internal formatting helpers for `formatStrftime`.
namespace detail {

/// @brief Mutable bounded output cursor for `strftime`.
struct StrftimeBuf {
    /// @brief Output buffer base pointer.
    char* dst { nullptr };
    /// @brief Capacity of `dst` in bytes.
    size_t cap { 0U };
    /// @brief Current write index.
    size_t pos { 0U };
};

/// @brief Parsed `strftime` conversion specification flags and specifier character.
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

/// @brief Append a single byte to `buf`.
/// @param buf Target bounded buffer.
/// @param ch Byte to append.
/// @return True when space remained for `ch` and null terminator.
inline bool appendChar(StrftimeBuf& buf, char ch) noexcept
{
    if (buf.pos + 1U >= buf.cap)
        return false;
    buf.dst[buf.pos++] = ch;
    return true;
}

/// @brief Append null-terminated string `s` to `buf`.
/// @param buf Target bounded buffer.
/// @param s Null-terminated source string.
/// @return True when all characters fit before `buf.cap`.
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
inline bool appendDec(StrftimeBuf& buf, int64_t val, int width, char padChar) noexcept
{
    char tmp[24] { };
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
inline void parseStrftimeSpec(const char*& fmt, StrftimeSpec& out) noexcept
{
    out = StrftimeSpec { };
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
inline bool strftimeIsoWeek(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    CalendarTime tmc           = tm;
    const int64_t epochDays    = calendarToEpoch(tmc) / 86400LL;
    const int64_t thursdayDays = epochDays + (4 - isoWeekdayFromDays(epochDays));
    CalendarTime thu { };
    epochToCalendar(thursdayDays * 86400LL, thu);
    const int isoYear = static_cast<int>(thu.year) + 1900;
    CalendarTime jan1 { };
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
inline bool strftimeYearWeek(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    CalendarTime jan1 { };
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
inline bool strftimeIsoDate(StrftimeBuf& buf, const CalendarTime& tm, const StrftimeSpec& sp) noexcept
{
    const int64_t fullYear = static_cast<int64_t>(tm.year) + 1900LL;
    const int mon          = ((tm.mon >= 0) && (tm.mon < 12)) ? tm.mon : 0;
    StrftimeSpec ysp       = sp;
    ysp.width              = sp.hasWidth ? (sp.width - 6 > 1 ? sp.width - 6 : 1) : 0;
    StrftimeSpec plain { };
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
inline bool strftimeUsDate(StrftimeBuf& buf, const CalendarTime& tm) noexcept
{
    const int64_t fullYear = static_cast<int64_t>(tm.year) + 1900LL;
    const int mon          = ((tm.mon >= 0) && (tm.mon < 12)) ? tm.mon : 0;
    StrftimeSpec plain { };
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

/// @brief Copy a path string into `out` starting at `pos` with bounds checking.
/// @param out Destination buffer.
/// @param outCap Capacity of `out`.
/// @param pos Current write index; updated on success.
/// @param src Null-terminated source string.
/// @return True when all bytes fit before `outCap`.
inline bool appendPathStr(char* out, size_t outCap, size_t& pos, const char* src) noexcept
{
    for (size_t i = 0U; src[i] != '\0'; ++i) {
        if (pos + 1U >= outCap)
            return false;
        out[pos++] = src[i];
    }
    return true;
}

/// @brief Append one path segment into `out` and record its start offset in `compStarts`.
/// @param buf Target bounded output buffer.
/// @param seg Segment start pointer.
/// @param len Segment byte length.
/// @param compStarts Stack of previous component positions.
/// @param compCount Current depth in `compStarts`.
/// @return True on success, or false on stack or buffer overflow.
inline bool pushPathComponent(
    StrftimeBuf& buf, const char* seg, size_t len, size_t* compStarts, size_t& compCount) noexcept
{
    if (compCount >= 64U)
        return false;
    if ((buf.pos > 1U) && !appendChar(buf, '/'))
        return false;
    compStarts[compCount++] = (buf.pos > 1U) ? (buf.pos - 1U) : 1U;
    if (buf.pos + len >= buf.cap)
        return false;
    for (size_t k = 0U; k < len; ++k)
        buf.dst[buf.pos++] = seg[k];
    return true;
}

/// @brief Process one path segment (`.`, `..`, or normal component) during normalisation.
/// @param buf Target bounded output buffer.
/// @param seg Segment start pointer.
/// @param len Segment byte length.
/// @param compStarts Stack of previous component positions.
/// @param compCount Current depth in `compStarts`.
/// @return True on success, or false on overflow.
inline bool applyPathSegment(
    StrftimeBuf& buf, const char* seg, size_t len, size_t* compStarts, size_t& compCount) noexcept
{
    if ((len == 1U) && (seg[0] == '.'))
        return true;
    if ((len == 2U) && (seg[0] == '.') && (seg[1] == '.')) {
        if (compCount > 0U)
            buf.pos = compStarts[--compCount] == 0U ? 1U : compStarts[compCount];
        return true;
    }
    return pushPathComponent(buf, seg, len, compStarts, compCount);
}

} // namespace detail

/// @brief Format `tm` according to `fmt` into `dst` (up to `cap` bytes).
/// @param dst Destination buffer.
/// @param cap Byte capacity of `dst`.
/// @param fmt Null-terminated `strftime` format string.
/// @param tm Input `CalendarTime` values.
/// @return Bytes written excluding null terminator, or `0` on overflow.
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
        detail::StrftimeSpec sp { };
        detail::parseStrftimeSpec(fmt, sp);
        if (sp.spec == '\0') {
            if (!sp.plusFlag)
                break;
            if ((buf.pos + 40U >= buf.cap) || !detail::strftimeFullDateTime(buf, tm, detail::StrftimeSpec { }, true))
                return 0U;
            break;
        }
        if (!detail::strftimeDispatch(buf, tm, sp))
            return 0U;
    }
    buf.dst[buf.pos] = '\0';
    return buf.pos;
}

/// @brief Join base directory `dirPath` and relative path `relPath` into `out`.
/// @param dirPath Null-terminated base directory path.
/// @param relPath Null-terminated relative path.
/// @param out Destination buffer.
/// @param outCap Byte capacity of `out`.
/// @return True on success, or false on invalid input or buffer overflow.
inline bool joinDirAndRelative(const char* dirPath, const char* relPath, char* out, size_t outCap) noexcept
{
    if ((dirPath == nullptr) || (relPath == nullptr) || (out == nullptr) || (outCap < 2U) || (dirPath[0] == '\0'))
        return false;
    size_t pos = 0U;
    if (!detail::appendPathStr(out, outCap, pos, dirPath))
        return false;
    if (relPath[0] != '\0') {
        if ((pos > 0U) && (out[pos - 1U] != '/')) {
            if (pos + 1U >= outCap)
                return false;
            out[pos++] = '/';
        }
        if (!detail::appendPathStr(out, outCap, pos, relPath))
            return false;
    }
    out[pos] = '\0';
    return true;
}

/// @brief Resolve `inputPath` against `cwd` into `combined`.
/// @param inputPath Non-empty input path.
/// @param cwd Optional current working directory.
/// @param combined Destination scratch buffer.
/// @param cap Byte capacity of `combined`.
/// @return True when combined path fits in `combined`.
inline bool combineInputPath(const char* inputPath, const char* cwd, char* combined, size_t cap) noexcept
{
    if (inputPath[0] == '/') {
        if (strLen(inputPath) >= cap)
            return false;
        (void)strCpy(combined, inputPath);
        return true;
    }
    const char* base = ((cwd != nullptr) && (cwd[0] != '\0')) ? cwd : "/";
    return joinDirAndRelative(base, inputPath, combined, cap);
}

/// @brief Normalise `inputPath` (resolving `.` and `..` against `cwd`) into `out`.
/// @param inputPath Input absolute or relative path.
/// @param cwd Current working directory used for relative paths.
/// @param out Destination buffer.
/// @param outCap Byte capacity of `out`.
/// @return True on success, or false on invalid input or buffer overflow.
inline bool normalizePath(const char* inputPath, const char* cwd, char* out, size_t outCap) noexcept
{
    if ((inputPath == nullptr) || (inputPath[0] == '\0') || (out == nullptr) || (outCap < 2U))
        return false;
    char combined[512] { };
    if (!combineInputPath(inputPath, cwd, combined, sizeof(combined)))
        return false;

    size_t compStarts[64] { };
    size_t compCount = 0U;
    detail::StrftimeBuf buf { out, outCap, 1U };
    out[0] = '/';

    size_t i = 0U;
    while (combined[i] != '\0') {
        while (combined[i] == '/')
            ++i;
        if (combined[i] == '\0')
            break;
        const size_t start = i;
        while ((combined[i] != '\0') && (combined[i] != '/'))
            ++i;
        if (!detail::applyPathSegment(buf, combined + start, i - start, compStarts, compCount))
            return false;
    }
    buf.dst[buf.pos] = '\0';
    return true;
}

/// @brief Compute the 64-bit signal bitmask bit for signal number `sig`.
/// @param sig POSIX signal number (`1..64`).
/// @return Bitmask with bit `sig - 1` set, or `0` when out of range.
constexpr uint64_t sigMaskBit(int sig) noexcept
{
    if ((sig < 1) || (sig > 64))
        return 0ULL;
    return 1ULL << static_cast<unsigned int>(sig - 1);
}

/// @brief Maximum byte length of a zone abbreviation inside a parsed `TZ` rule.
inline constexpr size_t kTzNameMax = 16U;

/// @brief Parsed `POSIX` `TZ` environment string (`std offset [dst [offset][,start[/time],end[/time]]]`).
struct TzRule {
    /// @brief Standard zone abbreviation.
    char stdName[kTzNameMax] { };
    /// @brief Daylight zone abbreviation (equals stdName when no daylight rule).
    char dstName[kTzNameMax] { };
    /// @brief Standard offset in seconds west of `UTC` (the `POSIX` offset sign).
    int64_t stdWestSec { 0LL };
    /// @brief Daylight offset in seconds west of `UTC`.
    int64_t dstWestSec { 0LL };
    /// @brief True when a daylight zone was specified.
    bool hasDst { false };
    /// @brief True when the `TZ` string parsed cleanly.
    bool valid { false };
    /// @brief Start rule kind (`0` = `Jn`, `1` = `n`, `2` = `Mm.w.d`).
    int startKind { 2 };
    /// @brief Start rule first field (day, or month).
    int startA { 3 };
    /// @brief Start rule second field (week).
    int startB { 2 };
    /// @brief Start rule third field (weekday).
    int startC { 0 };
    /// @brief Start transition local time in seconds after midnight.
    int64_t startTimeSec { 7200LL };
    /// @brief End rule kind (`0` = `Jn`, `1` = `n`, `2` = `Mm.w.d`).
    int endKind { 2 };
    /// @brief End rule first field (day, or month).
    int endA { 11 };
    /// @brief End rule second field (week).
    int endB { 1 };
    /// @brief End rule third field (weekday).
    int endC { 0 };
    /// @brief End transition local time in seconds after midnight.
    int64_t endTimeSec { 7200LL };
};

/// @brief Test whether `c` is a `POSIX` `TZ` zone-name letter.
/// @param c Character to classify.
/// @return True when `c` is an ASCII letter.
constexpr bool tzIsAlpha(char c) noexcept
{
    return ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z'));
}

/// @brief Test whether `c` is allowed inside a quoted `<...>` zone name.
/// @param c Character to classify.
/// @return True when `c` is a letter, digit, `+`, or `-`.
constexpr bool tzIsQuotedChar(char c) noexcept
{
    return tzIsAlpha(c) || ((c >= '0') && (c <= '9')) || (c == '+') || (c == '-');
}

/// @brief Parsed daylight transition rule (`Jn`, `n`, or `Mm.w.d`) and time.
struct TzTransitionRule {
    /// @brief Rule kind (`0` = `Jn`, `1` = `n`, `2` = `Mm.w.d`).
    int kind { 2 };
    /// @brief First field (day or month).
    int a { 0 };
    /// @brief Second field (week).
    int b { 0 };
    /// @brief Third field (weekday).
    int c { 0 };
    /// @brief Local transition time in seconds after midnight.
    int64_t timeSec { 7200LL };
};

/// @brief Internal `TZ` parsing helpers for `TimeAndPath.hpp`.
namespace detail {

/// @brief Parse up to `maxDigits` ASCII decimal digits into `outVal`.
/// @param p Cursor advanced past consumed digits.
/// @param maxDigits Maximum digit count to consume (`0` for unbounded).
/// @param outVal Output accumulated integer.
/// @return True when at least one digit was parsed.
constexpr bool parseTzDigits(const char*& p, int maxDigits, int64_t& outVal) noexcept
{
    if ((*p < '0') || (*p > '9'))
        return false;
    int64_t v = 0LL;
    int count = 0;
    while ((*p >= '0') && (*p <= '9') && ((maxDigits == 0) || (count < maxDigits))) {
        v = v * 10LL + (*p++ - '0');
        ++count;
    }
    outVal = v;
    return true;
}

/// @brief Parse an `Mm.w.d` daylight transition rule after `M`.
/// @param p Cursor positioned after `M`.
/// @param out Output transition rule fields.
/// @return True when valid.
constexpr bool parseTzMonthRule(const char*& p, TzTransitionRule& out) noexcept
{
    int64_t m = 0LL;
    int64_t w = 0LL;
    int64_t d = 0LL;
    if (!parseTzDigits(p, 0, m) || (*p != '.') || (m < 1LL) || (m > 12LL))
        return false;
    ++p;
    if (!parseTzDigits(p, 0, w) || (*p != '.') || (w < 1LL) || (w > 5LL))
        return false;
    ++p;
    if (!parseTzDigits(p, 0, d) || (d > 6LL))
        return false;
    out.kind = 2;
    out.a    = static_cast<int>(m);
    out.b    = static_cast<int>(w);
    out.c    = static_cast<int>(d);
    return true;
}

/// @brief Convert a 1-based day of year into zero-based month and 1-based day.
/// @param year Full calendar year.
/// @param dayOneBased Day of year starting at `1`.
/// @param mon Output zero-based month.
/// @param mday Output 1-based day of month.
inline void dayOfYearToMonthDay(int64_t year, int64_t dayOneBased, int& mon, int& mday) noexcept
{
    int m = 0;
    while ((m < 11) && (dayOneBased > daysInMonth(year, m))) {
        dayOneBased -= daysInMonth(year, m);
        ++m;
    }
    mon  = m;
    mday = static_cast<int>(dayOneBased);
}

} // namespace detail

/// @brief Parse a quoted `<...>` `TZ` zone name starting at `<`.
/// @param p Cursor positioned at `<`; advanced past `>` on success.
/// @param out Destination abbreviation buffer.
/// @param cap Byte capacity of `out`.
/// @return True when valid.
constexpr bool parseQuotedTzName(const char*& p, char* out, size_t cap) noexcept
{
    ++p;
    size_t n = 0U;
    while ((*p != '\0') && (*p != '>') && (n + 1U < cap)) {
        if (!tzIsQuotedChar(*p))
            return false;
        out[n++] = *p++;
    }
    if ((*p != '>') || (n < 3U))
        return false;
    ++p;
    out[n] = '\0';
    return true;
}

/// @brief Parse one `TZ` zone name (bare alphabetic or quoted `<...>`).
/// @param p Cursor advanced past the parsed name.
/// @param out Destination abbreviation buffer.
/// @param cap Byte capacity of out.
/// @return True when a valid name of at least three characters was parsed.
constexpr bool parseTzName(const char*& p, char* out, size_t cap) noexcept
{
    if ((out == nullptr) || (cap < 4U))
        return false;
    if (*p == '<')
        return parseQuotedTzName(p, out, cap);
    size_t n = 0U;
    while (tzIsAlpha(*p) && (n + 1U < cap))
        out[n++] = *p++;
    if (n < 3U)
        return false;
    out[n] = '\0';
    return true;
}

/// @brief Parse one `TZ` offset or time value `[+|-]hh[:mm[:ss]]`.
/// @param p Cursor advanced past the parsed value.
/// @param westSec Output seconds with the `POSIX` sign convention applied by the caller.
/// @param maxHour Maximum absolute hour value accepted.
/// @return True when a valid value was parsed.
constexpr bool parseTzOffset(const char*& p, int64_t& westSec, int maxHour) noexcept
{
    int64_t sign = 1LL;
    if ((*p == '+') || (*p == '-')) {
        sign = (*p == '-') ? -1LL : 1LL;
        ++p;
    }
    int64_t hh = 0LL;
    if (!detail::parseTzDigits(p, 3, hh) || (hh > maxHour))
        return false;
    int64_t mm = 0LL;
    int64_t ss = 0LL;
    if (*p == ':') {
        ++p;
        if (!detail::parseTzDigits(p, 3, mm) || (mm > 59LL))
            return false;
        if (*p == ':') {
            ++p;
            if (!detail::parseTzDigits(p, 3, ss) || (ss > 59LL))
                return false;
        }
    }
    westSec = sign * (hh * 3600LL + mm * 60LL + ss);
    return true;
}

/// @brief Parse one `TZ` daylight rule (`Jn`, `n`, or `Mm.w.d`) with optional `/time`.
/// @param p Cursor advanced past the parsed rule.
/// @param out Output transition rule.
/// @return True when a valid rule was parsed.
constexpr bool parseTzRule(const char*& p, TzTransitionRule& out) noexcept
{
    out = TzTransitionRule { };
    if (*p == 'J') {
        ++p;
        int64_t v = 0LL;
        if (!detail::parseTzDigits(p, 0, v) || (v < 1LL) || (v > 365LL))
            return false;
        out.kind = 0;
        out.a    = static_cast<int>(v);
    } else if (*p == 'M') {
        ++p;
        if (!detail::parseTzMonthRule(p, out))
            return false;
    } else {
        int64_t v = 0LL;
        if (!detail::parseTzDigits(p, 0, v) || (v > 365LL))
            return false;
        out.kind = 1;
        out.a    = static_cast<int>(v);
    }
    if (*p == '/') {
        ++p;
        if (!parseTzOffset(p, out.timeSec, 167))
            return false;
    }
    return true;
}

/// @brief Parse optional daylight zone name, offset, and transition rules for `parseTzSpec`.
/// @param p Cursor positioned after standard offset.
/// @param out Destination `TzRule` structure.
/// @return True when valid.
inline bool parseTzDstSpec(const char*& p, TzRule& out) noexcept
{
    if (!parseTzName(p, out.dstName, sizeof(out.dstName)))
        return false;
    out.hasDst     = true;
    out.dstWestSec = out.stdWestSec - 3600LL;
    if ((*p != '\0') && (*p != ',') && !parseTzOffset(p, out.dstWestSec, 24))
        return false;
    if (*p == ',') {
        ++p;
        TzTransitionRule startRule { };
        TzTransitionRule endRule { };
        if (!parseTzRule(p, startRule) || (*p != ','))
            return false;
        ++p;
        if (!parseTzRule(p, endRule))
            return false;
        out.startKind    = startRule.kind;
        out.startA       = startRule.a;
        out.startB       = startRule.b;
        out.startC       = startRule.c;
        out.startTimeSec = startRule.timeSec;
        out.endKind      = endRule.kind;
        out.endA         = endRule.a;
        out.endB         = endRule.b;
        out.endC         = endRule.c;
        out.endTimeSec   = endRule.timeSec;
    }
    return *p == '\0';
}

/// @brief Parse a full `POSIX` `TZ` string into a rule set.
/// @param s Null-terminated `TZ` value (for example `EST5EDT,M3.2.0/2,M11.1.0/2`).
/// @param out Destination rule set.
/// @return True when the string parsed cleanly.
inline bool parseTzSpec(const char* s, TzRule& out) noexcept
{
    if (s == nullptr)
        return false;
    const char* p = s;
    out           = TzRule { };
    if (!parseTzName(p, out.stdName, sizeof(out.stdName)) || !parseTzOffset(p, out.stdWestSec, 24))
        return false;
    if (*p == '\0') {
        out.hasDst = false;
        out.valid  = true;
        (void)strCpy(out.dstName, out.stdName);
        out.dstWestSec = out.stdWestSec;
        return true;
    }
    if (!parseTzDstSpec(p, out))
        return false;
    out.valid = true;
    return true;
}

/// @brief Convert one `TZ` daylight rule into a month and day of month for `year`.
/// @param year Full calendar year.
/// @param rule Transition rule fields.
/// @param mon Output zero-based month.
/// @param mday Output day of month.
inline void tzRuleDate(int64_t year, const TzTransitionRule& rule, int& mon, int& mday) noexcept
{
    if (rule.kind == 0) {
        int64_t d = rule.a;
        if (isLeapYear(year) && (d >= 60LL))
            ++d;
        detail::dayOfYearToMonthDay(year, d, mon, mday);
        return;
    }
    if (rule.kind == 1) {
        detail::dayOfYearToMonthDay(year, static_cast<int64_t>(rule.a) + 1LL, mon, mday);
        return;
    }
    const int monIdx = rule.a - 1;
    CalendarTime first { };
    first.year = static_cast<int>(year - 1900LL);
    first.mon  = monIdx;
    first.mday = 1;
    CalendarTime back { };
    epochToCalendar(calendarToEpoch(first), back);
    int day = 1 + (((rule.c - back.wday) % 7) + 7) % 7 + (rule.b - 1) * 7;
    if (day > daysInMonth(year, monIdx))
        day -= 7;
    mon  = monIdx;
    mday = day;
}

/// @brief Compute the `UTC` epoch of one daylight transition for a calendar year.
/// @param tz Parsed `TZ` rule set.
/// @param year Full calendar year.
/// @param start True for the start transition, false for the end transition.
/// @return Transition instant in seconds since the `POSIX` epoch.
inline int64_t tzTransitionUtc(const TzRule& tz, int64_t year, bool start) noexcept
{
    int mon                     = 0;
    int mday                    = 1;
    const TzTransitionRule rule = start
        ? TzTransitionRule { tz.startKind, tz.startA, tz.startB, tz.startC, tz.startTimeSec }
        : TzTransitionRule { tz.endKind, tz.endA, tz.endB, tz.endC, tz.endTimeSec };
    tzRuleDate(year, rule, mon, mday);
    CalendarTime cal { };
    cal.year           = static_cast<int>(year - 1900LL);
    cal.mon            = mon;
    cal.mday           = mday;
    const int64_t base = calendarToEpoch(cal);
    const int64_t west = start ? tz.stdWestSec : tz.dstWestSec;
    return base + rule.timeSec + west;
}

/// @brief Determine the local offset and zone for one `UTC` instant under a `TZ` rule.
/// @param tz Parsed `TZ` rule set.
/// @param utc Seconds since the `POSIX` epoch.
/// @param eastOffsetSec Output seconds east of `UTC` to add to `utc` for local time.
/// @param zone Output zone abbreviation pointer.
/// @return True when daylight saving time is in effect.
inline bool tzLocalInfo(const TzRule& tz, int64_t utc, int64_t& eastOffsetSec, const char*& zone) noexcept
{
    CalendarTime cal { };
    epochToCalendar(utc, cal);
    const int64_t year     = static_cast<int64_t>(cal.year) + 1900LL;
    const int64_t startUtc = tz.hasDst ? tzTransitionUtc(tz, year, true) : 0LL;
    const int64_t endUtc   = tz.hasDst ? tzTransitionUtc(tz, year, false) : 0LL;
    bool dst               = false;
    if (tz.hasDst) {
        if (startUtc <= endUtc)
            dst = ((utc >= startUtc) && (utc < endUtc));
        else
            dst = ((utc >= startUtc) || (utc < endUtc));
    }
    if (dst) {
        eastOffsetSec = -tz.dstWestSec;
        zone          = tz.dstName;
    } else {
        eastOffsetSec = -tz.stdWestSec;
        zone          = tz.stdName;
    }
    return dst;
}

/// @brief Convert local broken-down time to `UTC` epoch under a `TZ` rule.
/// @param tz Parsed `TZ` rule set.
/// @param local Local calendar fields (isdst < 0 auto-detects).
/// @param eastOffsetSec Output seconds east of `UTC` that were applied.
/// @return Seconds since the `POSIX` epoch.
inline int64_t tzLocalToUtc(const TzRule& tz, CalendarTime& local, int64_t& eastOffsetSec) noexcept
{
    const int wantDst = local.isdst;
    int64_t off       = 0LL;
    const char* zone  = tz.stdName;
    bool dst          = false;
    if (wantDst < 0) {
        int64_t guess = calendarToEpoch(local) + tz.stdWestSec;
        dst           = tz.hasDst && tzLocalInfo(tz, guess, off, zone);
        if (dst)
            guess = calendarToEpoch(local) + tz.dstWestSec;
        eastOffsetSec = dst ? -tz.dstWestSec : -tz.stdWestSec;
        local.isdst   = dst ? 1 : 0;
        return guess;
    }
    dst           = wantDst > 0;
    eastOffsetSec = dst && tz.hasDst ? -tz.dstWestSec : -tz.stdWestSec;
    local.isdst   = dst && tz.hasDst ? 1 : 0;
    return calendarToEpoch(local) + (dst && tz.hasDst ? tz.dstWestSec : tz.stdWestSec);
}

} // namespace victorios::libc
