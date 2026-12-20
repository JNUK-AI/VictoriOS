#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure calendar, path normalization, and signal-mask helpers for POSIX `libc`.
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
    return (year % 4LL == 0LL && year % 100LL != 0LL) || (year % 400LL == 0LL);
}

/// @brief Return the number of days in month `mon` (`0..11`) of `year`.
/// @param year Full calendar year.
/// @param mon Zero-based month index (`0..11`).
/// @return Day count (`28..31`).
constexpr int daysInMonth(int64_t year, int mon) noexcept
{
    constexpr int kDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (mon < 0 || mon > 11)
        return 30;
    if (mon == 1 && isLeapYear(year))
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
    const int64_t era = (y >= 0LL ? y : y - 399LL) / 400LL;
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
    const int64_t era = (z >= 0LL ? z : z - 146096LL) / 146097LL;
    const unsigned doe = static_cast<unsigned>(z - era * 146097LL);
    const unsigned yoe = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
    y = static_cast<int64_t>(yoe) + era * 400LL;
    const unsigned doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);
    const unsigned mp = (5U * doy + 2U) / 153U;
    d = doy - (153U * mp + 2U) / 5U + 1U;
    m = mp + (mp < 10U ? 3U : -9U);
    y += (m <= 2U);
}

/// @brief Convert Unix epoch seconds to `UTC` `CalendarTime`.
/// @param epochSec Signed seconds since `1970-01-01T00:00:00Z`.
/// @param out Output calendar time structure.
inline void epochToCalendar(int64_t epochSec, CalendarTime& out) noexcept
{
    int64_t days = epochSec / 86400LL;
    int64_t rem = epochSec % 86400LL;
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

    int64_t year = 1970LL;
    unsigned mon = 1U;
    unsigned mday = 1U;
    civilFromDays(days, year, mon, mday);
    out.year = static_cast<int>(year - 1900LL);
    out.yday = static_cast<int>(days - daysFromCivil(year, 1U, 1U));
    out.mon = static_cast<int>(mon - 1U);
    out.mday = static_cast<int>(mday);
    out.isdst = 0;
}

/// @brief Normalize `tm` fields and convert `UTC` `CalendarTime` to Unix epoch seconds.
/// @param tm Calendar time structure updated with normalized fields.
/// @return Signed seconds since `1970-01-01T00:00:00Z`.
inline int64_t calendarToEpoch(CalendarTime& tm) noexcept
{
    int64_t sec = tm.sec;
    int64_t min = tm.min;
    int64_t hour = tm.hour;
    int64_t mday = tm.mday;
    int64_t mon = tm.mon;
    int64_t year = static_cast<int64_t>(tm.year) + 1900LL;

    if (mon < 0LL || mon >= 12LL) {
        int64_t yAdj = mon / 12LL;
        mon %= 12LL;
        if (mon < 0LL) {
            mon += 12LL;
            --yAdj;
        }
        year += yAdj;
    }

    const int64_t days = daysFromCivil(year, static_cast<unsigned>(mon) + 1U, static_cast<unsigned>(mday));
    const int64_t totalSec = days * 86400LL + hour * 3600LL + min * 60LL + sec;
    epochToCalendar(totalSec, tm);
    return totalSec;
}

/// @brief Internal formatting helpers for `formatStrftime`.
namespace detail {

    /// @brief Append a decimal integer padded to `width` with `padChar`.
    /// @param dst Destination buffer.
    /// @param cap Destination capacity.
    /// @param pos Current write index.
    /// @param val Non-negative integer value.
    /// @param width Minimum digit width.
    /// @param padChar Padding character (`'0'` or `' '`).
    /// @return True when all characters fit before `cap`.
    inline bool appendDec(
        char* dst, size_t cap, size_t& pos, int64_t val, int width, char padChar) noexcept
    {
        char tmp[24] { };
        int len = 0;
        const bool neg = val < 0LL;
        uint64_t mag = neg ? (0ULL - static_cast<uint64_t>(val)) : static_cast<uint64_t>(val);
        if (mag == 0ULL) {
            tmp[len++] = '0';
        } else {
            while (mag > 0ULL && len < 24) {
                tmp[len++] = static_cast<char>('0' + (mag % 10ULL));
                mag /= 10ULL;
            }
        }
        const int signLen = neg ? 1 : 0;
        for (int i = len + signLen; i < width; ++i) {
            if (pos + 1U >= cap)
                return false;
            dst[pos++] = padChar;
        }
        if (neg) {
            if (pos + 1U >= cap)
                return false;
            dst[pos++] = '-';
        }
        for (int i = len - 1; i >= 0; --i) {
            if (pos + 1U >= cap)
                return false;
            dst[pos++] = tmp[i];
        }
        return true;
    }

    /// @brief Append null-terminated string `s` to `dst`.
    /// @param dst Destination buffer.
    /// @param cap Destination capacity.
    /// @param pos Current write index.
    /// @param s Null-terminated source string.
    /// @return True when all characters fit before `cap`.
    inline bool appendStr(char* dst, size_t cap, size_t& pos, const char* s) noexcept
    {
        while (*s != '\0') {
            if (pos + 1U >= cap)
                return false;
            dst[pos++] = *s++;
        }
        return true;
    }

} // namespace detail

/// @brief Format `tm` according to `fmt` into `dst` (up to `cap` bytes).
/// @param dst Destination buffer.
/// @param cap Byte capacity of `dst`.
/// @param fmt Null-terminated `strftime` format string.
/// @param tm Input `CalendarTime` values.
/// @return Bytes written excluding null terminator, or `0` on overflow.
inline size_t formatStrftime(char* dst, size_t cap, const char* fmt, const CalendarTime& tm) noexcept
{
    if (dst == nullptr || cap == 0U || fmt == nullptr)
        return 0U;

    constexpr const char* kShortDays[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    constexpr const char* kLongDays[7]
        = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    constexpr const char* kShortMonths[12]
        = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    constexpr const char* kLongMonths[12] = { "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December" };

    size_t pos = 0U;
    const int64_t fullYear = static_cast<int64_t>(tm.year) + 1900LL;
    const int wday = (tm.wday >= 0 && tm.wday < 7) ? tm.wday : 0;
    const int mon = (tm.mon >= 0 && tm.mon < 12) ? tm.mon : 0;
    const int hour12 = (tm.hour % 12 == 0) ? 12 : (tm.hour % 12);
    while (*fmt != '\0') {
        if (*fmt != '%') {
            if (pos + 1U >= cap)
                return 0U;
            dst[pos++] = *fmt++;
            continue;
        }
        ++fmt;
        // Parse optional flags and field width.
        bool plusFlag = false;
        bool zeroFlag = false;
        int width = 0;
        bool hasWidth = false;
        for (;;) {
            if (*fmt == '+') {
                plusFlag = true;
                ++fmt;
            } else if (*fmt == '0') {
                zeroFlag = true;
                ++fmt;
            } else if (*fmt == '-') {
                ++fmt;
            } else
                break;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            ++fmt;
            hasWidth = true;
        }
        if (*fmt == 'E' || *fmt == 'O') {
            ++fmt;
        }
        const char spec = *fmt;
        bool ok = true;
        if (spec == '\0') {
            if (!plusFlag)
                break;
            // %+ at end of format: full date-time.
            if (pos + 40U >= cap)
                return 0U;
            ok = detail::appendStr(dst, cap, pos, kShortDays[wday]) && detail::appendStr(dst, cap, pos, " ")
                && detail::appendStr(dst, cap, pos, kShortMonths[mon]) && detail::appendStr(dst, cap, pos, " ")
                && detail::appendDec(dst, cap, pos, tm.mday, 2, ' ') && detail::appendStr(dst, cap, pos, " ")
                && detail::appendDec(dst, cap, pos, tm.hour, 2, '0') && detail::appendStr(dst, cap, pos, ":")
                && detail::appendDec(dst, cap, pos, tm.min, 2, '0') && detail::appendStr(dst, cap, pos, ":")
                && detail::appendDec(dst, cap, pos, tm.sec, 2, '0') && detail::appendStr(dst, cap, pos, " ")
                && detail::appendStr(dst, cap, pos, tm.zone[0] != '\0' ? tm.zone : "UTC")
                && detail::appendStr(dst, cap, pos, " ")
                && detail::appendDec(dst, cap, pos, fullYear, 4, '0');
            if (!ok)
                return 0U;
            dst[pos] = '\0';
            return pos;
        }
        ++fmt;

        // Helper: format a signed integer with optional width and + flag.
        auto fmtNum = [&](int64_t val, int minW) -> bool {
            const bool neg = val < 0;
            const int64_t mag = neg ? -val : val;
            int digits = mag == 0 ? 1 : 0;
            for (int64_t t = mag; t > 0; t /= 10)
                ++digits;
            const bool emitSign = neg || (plusFlag && !zeroFlag) || (!hasWidth && val > 9999);
            const int signLen = emitSign ? 1 : 0;
            const int effW = hasWidth ? width : minW;
            const bool doSign = emitSign && (signLen + digits <= effW || !hasWidth);
            if (doSign)
                if (!detail::appendStr(dst, cap, pos, neg ? "-" : "+"))
                    return false;
            const int total = digits + (doSign ? 1 : 0);
            for (int i = total; i < effW; ++i)
                if (!detail::appendStr(dst, cap, pos, "0"))
                    return false;
            return detail::appendDec(dst, cap, pos, mag, 0, '0');
        };

        switch (spec) {
        case '%':
            ok = detail::appendStr(dst, cap, pos, "%");
            break;
        case 'n':
            ok = detail::appendStr(dst, cap, pos, "\n");
            break;
        case 't':
            ok = detail::appendStr(dst, cap, pos, "\t");
            break;
        case 'Y':
            ok = fmtNum(fullYear, 4);
            break;
        case 'y':
            ok = fmtNum(fullYear % 100LL, 2);
            break;
        case 'C':
            ok = fmtNum(fullYear / 100LL, 2);
            break;
        case 'm':
            ok = fmtNum(mon + 1, 2);
            break;
        case 'd':
        case 'e':
            ok = fmtNum(tm.mday, 2);
            break;
        case 'H':
            ok = fmtNum(tm.hour, 2);
            break;
        case 'I':
            ok = fmtNum(hour12, 2);
            break;
        case 'M':
            ok = fmtNum(tm.min, 2);
            break;
        case 'S':
            ok = fmtNum(tm.sec, 2);
            break;
        case 'j':
            ok = fmtNum(tm.yday + 1, 3);
            break;
        case 'w':
            ok = fmtNum(wday, 1);
            break;
        case 'u':
            ok = fmtNum(wday == 0 ? 7 : wday, 1);
            break;
        case 'G':
        case 'g':
        case 'V': {
            auto dayOfWeek = [](int64_t epochDays) -> int {
                int wd = static_cast<int>((epochDays + 4LL) % 7LL);
                if (wd < 0)
                    wd += 7;
                return wd == 0 ? 7 : wd;
            };
            CalendarTime tmc = tm;
            int64_t epoch = calendarToEpoch(tmc);
            int64_t epochDays = epoch / 86400LL;
            int wd = dayOfWeek(epochDays);
            int64_t thursdayDays = epochDays + (4 - wd);
            CalendarTime thu { };
            epochToCalendar(thursdayDays * 86400LL, thu);
            int isoYear = static_cast<int>(thu.year) + 1900;
            CalendarTime jan1 { };
            jan1.year = static_cast<int32_t>(isoYear - 1900);
            jan1.mon = 0;
            jan1.mday = 1;
            jan1.hour = 0;
            jan1.min = 0;
            jan1.sec = 0;
            int64_t jan1Epoch = calendarToEpoch(jan1);
            int isoWeek = static_cast<int>((thursdayDays * 86400LL - jan1Epoch) / (7LL * 86400LL)) + 1;
            if (spec == 'V')
                ok = fmtNum(isoWeek, 2);
            else if (spec == 'G')
                ok = fmtNum(isoYear, 4);
            else
                ok = fmtNum(isoYear % 100, 2);
            break;
        }
        case 'W':
        case 'U': {
            CalendarTime tmc = tm;
            int64_t epoch = calendarToEpoch(tmc);
            int64_t epochDays = epoch / 86400LL;
            int wd = static_cast<int>((epochDays + 4LL) % 7LL);
            if (wd < 0)
                wd += 7;
            if (wd == 0)
                wd = 7;
            CalendarTime jan1 { };
            jan1.year = static_cast<int32_t>(tm.year);
            jan1.mon = 0;
            jan1.mday = 1;
            jan1.hour = 0;
            jan1.min = 0;
            jan1.sec = 0;
            int64_t jan1Epoch = calendarToEpoch(jan1);
            int jan1Wd = static_cast<int>(((jan1Epoch / 86400LL) + 4LL) % 7LL);
            if (jan1Wd < 0)
                jan1Wd += 7;
            if (jan1Wd == 0)
                jan1Wd = 7;
            int offset = (spec == 'W') ? (jan1Wd - 1) : ((jan1Wd == 7) ? 0 : jan1Wd);
            int weekNum = (tm.yday + offset) / 7;
            ok = fmtNum(weekNum, 2);
            break;
        }
        case 'p':
            ok = detail::appendStr(dst, cap, pos, tm.hour >= 12 ? "PM" : "AM");
            break;
        case 'a':
            ok = detail::appendStr(dst, cap, pos, kShortDays[wday]);
            break;
        case 'A':
            ok = detail::appendStr(dst, cap, pos, kLongDays[wday]);
            break;
        case 'b':
        case 'h':
            ok = detail::appendStr(dst, cap, pos, kShortMonths[mon]);
            break;
        case 'B':
            ok = detail::appendStr(dst, cap, pos, kLongMonths[mon]);
            break;
        case 'F':
        case 'T':
        case 'X':
        case 'R':
        case 'r':
        case 'D':
        case 'x': {
            const int savedWidth = width;
            const bool savedHasWidth = hasWidth;
            const bool savedPlus = plusFlag;
            if (spec == 'F') {
                if (savedHasWidth) {
                    width = savedWidth - 6 > 1 ? savedWidth - 6 : 1;
                    hasWidth = true;
                } else {
                    width = 0;
                    hasWidth = false;
                }
                ok = fmtNum(fullYear, 4) && detail::appendStr(dst, cap, pos, "-");
                width = 0;
                hasWidth = false;
                plusFlag = false;
                ok = ok && fmtNum(mon + 1, 2) && detail::appendStr(dst, cap, pos, "-")
                    && fmtNum(tm.mday, 2);
                plusFlag = savedPlus;
            } else if (spec == 'T' || spec == 'X') {
                width = 0;
                hasWidth = false;
                ok = fmtNum(tm.hour, 2) && detail::appendStr(dst, cap, pos, ":")
                    && fmtNum(tm.min, 2) && detail::appendStr(dst, cap, pos, ":")
                    && fmtNum(tm.sec, 2);
            } else if (spec == 'R') {
                width = 0;
                hasWidth = false;
                ok = fmtNum(tm.hour, 2) && detail::appendStr(dst, cap, pos, ":")
                    && fmtNum(tm.min, 2);
            } else if (spec == 'r') {
                ok = fmtNum(hour12, 2) && detail::appendStr(dst, cap, pos, ":")
                    && fmtNum(tm.min, 2) && detail::appendStr(dst, cap, pos, ":")
                    && fmtNum(tm.sec, 2) && detail::appendStr(dst, cap, pos, " ")
                    && detail::appendStr(dst, cap, pos, tm.hour >= 12 ? "PM" : "AM");
            } else {
                width = 0;
                hasWidth = false;
                const char sepStr[2] = { '/', '\0' };
                ok = fmtNum(mon + 1, 2) && detail::appendStr(dst, cap, pos, sepStr)
                    && fmtNum(tm.mday, 2) && detail::appendStr(dst, cap, pos, sepStr)
                    && fmtNum(fullYear % 100LL, 2);
            }
            width = savedWidth;
            hasWidth = savedHasWidth;
            plusFlag = savedPlus;
            break;
        }
        case 'c':
            ok = detail::appendStr(dst, cap, pos, kShortDays[wday]) && detail::appendStr(dst, cap, pos, " ")
                && detail::appendStr(dst, cap, pos, kShortMonths[mon]) && detail::appendStr(dst, cap, pos, " ")
                && detail::appendDec(dst, cap, pos, tm.mday, 2, ' ') && detail::appendStr(dst, cap, pos, " ")
                && detail::appendDec(dst, cap, pos, tm.hour, 2, '0') && detail::appendStr(dst, cap, pos, ":")
                && detail::appendDec(dst, cap, pos, tm.min, 2, '0') && detail::appendStr(dst, cap, pos, ":")
                && detail::appendDec(dst, cap, pos, tm.sec, 2, '0') && detail::appendStr(dst, cap, pos, " ")
                && fmtNum(fullYear, 4);
            break;
        case '+':
            ok = detail::appendStr(dst, cap, pos, kShortDays[wday]) && detail::appendStr(dst, cap, pos, " ")
                && detail::appendStr(dst, cap, pos, kShortMonths[mon]) && detail::appendStr(dst, cap, pos, " ")
                && detail::appendDec(dst, cap, pos, tm.mday, 2, ' ') && detail::appendStr(dst, cap, pos, " ")
                && detail::appendDec(dst, cap, pos, tm.hour, 2, '0') && detail::appendStr(dst, cap, pos, ":")
                && detail::appendDec(dst, cap, pos, tm.min, 2, '0') && detail::appendStr(dst, cap, pos, ":")
                && detail::appendDec(dst, cap, pos, tm.sec, 2, '0') && detail::appendStr(dst, cap, pos, " ")
                && detail::appendStr(dst, cap, pos, tm.zone[0] != '\0' ? tm.zone : "UTC")
                && detail::appendStr(dst, cap, pos, " ")
                && fmtNum(fullYear, 4);
            break;
        case 's': {
            CalendarTime copy = tm;
            ok = detail::appendDec(dst, cap, pos, calendarToEpoch(copy), 1, '0');
            break;
        }
        case 'Z':
            ok = detail::appendStr(dst, cap, pos, tm.zone[0] != '\0' ? tm.zone : "UTC");
            break;
        case 'z': {
            const long off = tm.gmtoff;
            const char sign = off < 0L ? '-' : '+';
            const uint64_t mag = off < 0L ? static_cast<uint64_t>(-off) : static_cast<uint64_t>(off);
            if (pos + 5U >= cap) {
                ok = false;
                break;
            }
            dst[pos++] = sign;
            ok = detail::appendDec(dst, cap, pos, static_cast<int64_t>(mag / 3600ULL), 2, '0')
                && detail::appendDec(
                    dst, cap, pos, static_cast<int64_t>((mag % 3600ULL) / 60ULL), 2, '0');
            break;
        }
        default:
            if (pos + 2U >= cap)
                return 0U;
            dst[pos++] = '%';
            dst[pos++] = spec;
            break;
        }
        if (!ok)
            return 0U;
    }

    dst[pos] = '\0';
    return pos;
}

/// @brief Join base directory `dirPath` and relative path `relPath` into `out`.
/// @param dirPath Null-terminated base directory path.
/// @param relPath Null-terminated relative path.
/// @param out Destination buffer.
/// @param outCap Byte capacity of `out`.
/// @return True on success, or false on invalid input or buffer overflow.
inline bool joinDirAndRelative(const char* dirPath, const char* relPath, char* out, size_t outCap) noexcept
{
    if (dirPath == nullptr || relPath == nullptr || out == nullptr || outCap < 2U)
        return false;
    const size_t dlen = strLen(dirPath);
    if (dlen == 0U || dlen >= outCap)
        return false;
    size_t pos = 0U;
    for (size_t i = 0U; i < dlen; ++i)
        out[pos++] = dirPath[i];
    if (relPath[0] != '\0') {
        if (pos > 0U && out[pos - 1U] != '/') {
            if (pos + 1U >= outCap)
                return false;
            out[pos++] = '/';
        }
        for (size_t i = 0U; relPath[i] != '\0'; ++i) {
            if (pos + 1U >= outCap)
                return false;
            out[pos++] = relPath[i];
        }
    }
    out[pos] = '\0';
    return true;
}

/// @brief Normalize `inputPath` (resolving `.` and `..` against `cwd`) into `out`.
/// @param inputPath Input absolute or relative path.
/// @param cwd Current working directory used for relative paths.
/// @param out Destination buffer.
/// @param outCap Byte capacity of `out`.
/// @return True on success, or false on invalid input or buffer overflow.
inline bool normalizePath(const char* inputPath, const char* cwd, char* out, size_t outCap) noexcept
{
    if (inputPath == nullptr || inputPath[0] == '\0' || out == nullptr || outCap < 2U)
        return false;

    char combined[512] { };
    if (inputPath[0] == '/') {
        const size_t ilen = strLen(inputPath);
        if (ilen >= sizeof(combined))
            return false;
        (void)strCpy(combined, inputPath);
    } else {
        const char* base = (cwd != nullptr && cwd[0] != '\0') ? cwd : "/";
        if (!joinDirAndRelative(base, inputPath, combined, sizeof(combined)))
            return false;
    }

    size_t compStarts[64] { };
    size_t compCount = 0U;
    size_t outPos = 1U;
    out[0] = '/';

    size_t i = 0U;
    while (combined[i] != '\0') {
        while (combined[i] == '/')
            ++i;
        if (combined[i] == '\0')
            break;
        const size_t start = i;
        while (combined[i] != '\0' && combined[i] != '/')
            ++i;
        const size_t len = i - start;
        if (len == 1U && combined[start] == '.')
            continue;
        if (len == 2U && combined[start] == '.' && combined[start + 1U] == '.') {
            if (compCount > 0U) {
                --compCount;
                outPos = compStarts[compCount];
                if (outPos == 0U)
                    outPos = 1U;
            }
            continue;
        }
        if (compCount >= 64U)
            return false;
        if (outPos > 1U) {
            if (outPos + 1U >= outCap)
                return false;
            out[outPos++] = '/';
        }
        compStarts[compCount++] = (outPos > 1U) ? (outPos - 1U) : 1U;
        if (outPos + len >= outCap)
            return false;
        for (size_t k = 0U; k < len; ++k)
            out[outPos++] = combined[start + k];
    }

    out[outPos] = '\0';
    return true;
}

/// @brief Compute the 64-bit signal bitmask bit for signal number `sig`.
/// @param sig POSIX signal number (`1..64`).
/// @return Bitmask with bit `sig - 1` set, or `0` when out of range.
constexpr uint64_t sigMaskBit(int sig) noexcept
{
    if (sig < 1 || sig > 64)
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
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

/// @brief Test whether `c` is allowed inside a quoted `<...>` zone name.
/// @param c Character to classify.
/// @return True when `c` is a letter, digit, `+`, or `-`.
constexpr bool tzIsQuotedChar(char c) noexcept
{
    return tzIsAlpha(c) || (c >= '0' && c <= '9') || c == '+' || c == '-';
}

/// @brief Parse one `TZ` zone name (bare alphabetic or quoted `<...>`).
/// @param p Cursor advanced past the parsed name.
/// @param out Destination abbreviation buffer.
/// @param cap Byte capacity of out.
/// @return True when a valid name of at least three characters was parsed.
constexpr bool parseTzName(const char*& p, char* out, size_t cap) noexcept
{
    if (out == nullptr || cap < 4U)
        return false;
    size_t n = 0U;
    if (*p == '<') {
        ++p;
        while (*p != '\0' && *p != '>' && n + 1U < cap) {
            if (!tzIsQuotedChar(*p))
                return false;
            out[n++] = *p++;
        }
        if (*p != '>' || n < 3U)
            return false;
        ++p;
    } else {
        while (tzIsAlpha(*p) && n + 1U < cap)
            out[n++] = *p++;
        if (n < 3U)
            return false;
    }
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
    if (*p == '+' || *p == '-') {
        if (*p == '-')
            sign = -1LL;
        ++p;
    }
    if (*p < '0' || *p > '9')
        return false;
    int64_t hh = 0LL;
    int digits = 0;
    while (*p >= '0' && *p <= '9' && digits < 3) {
        hh = hh * 10LL + (*p - '0');
        ++p;
        ++digits;
    }
    if (digits == 0 || hh > maxHour)
        return false;
    int64_t mm = 0LL;
    int64_t ss = 0LL;
    if (*p == ':') {
        ++p;
        if (*p < '0' || *p > '9')
            return false;
        while (*p >= '0' && *p <= '9' && digits < 6) {
            mm = mm * 10LL + (*p - '0');
            ++p;
            ++digits;
        }
        if (mm > 59LL)
            return false;
        if (*p == ':') {
            ++p;
            if (*p < '0' || *p > '9')
                return false;
            while (*p >= '0' && *p <= '9' && digits < 9) {
                ss = ss * 10LL + (*p - '0');
                ++p;
                ++digits;
            }
            if (ss > 59LL)
                return false;
        }
    }
    westSec = sign * (hh * 3600LL + mm * 60LL + ss);
    return true;
}

/// @brief Parse one `TZ` daylight rule (`Jn`, `n`, or `Mm.w.d`) with optional `/time`.
/// @param p Cursor advanced past the parsed rule.
/// @param kind Output rule kind (`0` = `Jn`, `1` = `n`, `2` = `Mm.w.d`).
/// @param a Output first field.
/// @param b Output second field.
/// @param c Output third field.
/// @param timeSec Output local transition time in seconds after midnight.
/// @return True when a valid rule was parsed.
constexpr bool parseTzRule(const char*& p, int& kind, int& a, int& b, int& c,
    int64_t& timeSec) noexcept
{
    kind = 2;
    a = 0;
    b = 0;
    c = 0;
    timeSec = 7200LL;
    if (*p == 'J' || *p == 'M' || (*p >= '0' && *p <= '9')) {
        if (*p == 'J') {
            kind = 0;
            ++p;
            if (*p < '0' || *p > '9')
                return false;
            int64_t v = 0LL;
            while (*p >= '0' && *p <= '9') {
                v = v * 10LL + (*p - '0');
                ++p;
            }
            if (v < 1LL || v > 365LL)
                return false;
            a = static_cast<int>(v);
        } else if (*p == 'M') {
            kind = 2;
            ++p;
            int64_t m = 0LL;
            int64_t w = 0LL;
            int64_t d = 0LL;
            if (*p < '0' || *p > '9')
                return false;
            while (*p >= '0' && *p <= '9')
                m = m * 10LL + (*p++ - '0');
            if (*p != '.' || m < 1LL || m > 12LL)
                return false;
            ++p;
            if (*p < '0' || *p > '9')
                return false;
            while (*p >= '0' && *p <= '9')
                w = w * 10LL + (*p++ - '0');
            if (*p != '.' || w < 1LL || w > 5LL)
                return false;
            ++p;
            if (*p < '0' || *p > '9')
                return false;
            while (*p >= '0' && *p <= '9')
                d = d * 10LL + (*p++ - '0');
            if (d > 6LL)
                return false;
            a = static_cast<int>(m);
            b = static_cast<int>(w);
            c = static_cast<int>(d);
        } else {
            kind = 1;
            int64_t v = 0LL;
            while (*p >= '0' && *p <= '9') {
                v = v * 10LL + (*p - '0');
                ++p;
            }
            if (v > 365LL)
                return false;
            a = static_cast<int>(v);
        }
    } else {
        return false;
    }
    if (*p == '/') {
        ++p;
        int64_t t = 0LL;
        if (!parseTzOffset(p, t, 167))
            return false;
        timeSec = t;
    }
    return true;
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
    out = TzRule { };
    if (!parseTzName(p, out.stdName, sizeof(out.stdName)))
        return false;
    if (!parseTzOffset(p, out.stdWestSec, 24))
        return false;
    if (*p == '\0') {
        out.hasDst = false;
        out.valid = true;
        (void)strCpy(out.dstName, out.stdName);
        out.dstWestSec = out.stdWestSec;
        return true;
    }
    if (!parseTzName(p, out.dstName, sizeof(out.dstName)))
        return false;
    out.hasDst = true;
    out.dstWestSec = out.stdWestSec - 3600LL;
    if (*p != '\0' && *p != ',') {
        if (!parseTzOffset(p, out.dstWestSec, 24))
            return false;
    }
    if (*p == ',') {
        ++p;
        if (!parseTzRule(p, out.startKind, out.startA, out.startB, out.startC, out.startTimeSec))
            return false;
        if (*p != ',')
            return false;
        ++p;
        if (!parseTzRule(p, out.endKind, out.endA, out.endB, out.endC, out.endTimeSec))
            return false;
    }
    if (*p != '\0')
        return false;
    out.valid = true;
    return true;
}

/// @brief Convert one `TZ` daylight rule into a month and day of month for `year`.
/// @param year Full calendar year.
/// @param kind Rule kind (`0` = `Jn`, `1` = `n`, `2` = `Mm.w.d`).
/// @param a First rule field.
/// @param b Second rule field.
/// @param c Third rule field.
/// @param mon Output zero-based month.
/// @param mday Output day of month.
inline void tzRuleDate(int64_t year, int kind, int a, int b, int c, int& mon, int& mday) noexcept
{
    if (kind == 0) {
        int64_t d = a;
        if (isLeapYear(year) && d >= 60LL)
            ++d;
        int m = 0;
        while (m < 11 && d > daysInMonth(year, m)) {
            d -= daysInMonth(year, m);
            ++m;
        }
        mon = m;
        mday = static_cast<int>(d);
        return;
    }
    if (kind == 1) {
        int64_t d = a;
        int m = 0;
        while (m < 11 && d >= daysInMonth(year, m)) {
            d -= daysInMonth(year, m);
            ++m;
        }
        mon = m;
        mday = static_cast<int>(d) + 1;
        return;
    }
    const int monIdx = a - 1;
    CalendarTime first { };
    first.year = static_cast<int>(year - 1900LL);
    first.mon = monIdx;
    first.mday = 1;
    CalendarTime norm = first;
    const int64_t epoch = calendarToEpoch(norm);
    CalendarTime back { };
    epochToCalendar(epoch, back);
    const int w0 = back.wday;
    int day = 1 + (((c - w0) % 7) + 7) % 7 + (b - 1) * 7;
    const int dim = daysInMonth(year, monIdx);
    if (day > dim)
        day -= 7;
    mon = monIdx;
    mday = day;
}

/// @brief Compute the `UTC` epoch of one daylight transition for a calendar year.
/// @param tz Parsed `TZ` rule set.
/// @param year Full calendar year.
/// @param start True for the start transition, false for the end transition.
/// @return Transition instant in seconds since the `POSIX` epoch.
inline int64_t tzTransitionUtc(const TzRule& tz, int64_t year, bool start) noexcept
{
    int mon = 0;
    int mday = 1;
    if (start)
        tzRuleDate(year, tz.startKind, tz.startA, tz.startB, tz.startC, mon, mday);
    else
        tzRuleDate(year, tz.endKind, tz.endA, tz.endB, tz.endC, mon, mday);
    CalendarTime cal { };
    cal.year = static_cast<int>(year - 1900LL);
    cal.mon = mon;
    cal.mday = mday;
    const int64_t base = calendarToEpoch(cal);
    const int64_t t = start ? tz.startTimeSec : tz.endTimeSec;
    const int64_t west = start ? tz.stdWestSec : tz.dstWestSec;
    return base + t + west;
}

/// @brief Determine the local offset and zone for one `UTC` instant under a `TZ` rule.
/// @param tz Parsed `TZ` rule set.
/// @param utc Seconds since the `POSIX` epoch.
/// @param eastOffsetSec Output seconds east of `UTC` to add to `utc` for local time.
/// @param zone Output zone abbreviation pointer.
/// @return True when daylight saving time is in effect.
inline bool tzLocalInfo(const TzRule& tz, int64_t utc, int64_t& eastOffsetSec,
    const char*& zone) noexcept
{
    CalendarTime cal { };
    epochToCalendar(utc, cal);
    const int64_t year = static_cast<int64_t>(cal.year) + 1900LL;
    const int64_t startUtc = tz.hasDst ? tzTransitionUtc(tz, year, true) : 0LL;
    const int64_t endUtc = tz.hasDst ? tzTransitionUtc(tz, year, false) : 0LL;
    bool dst = false;
    if (tz.hasDst) {
        if (startUtc <= endUtc)
            dst = (utc >= startUtc && utc < endUtc);
        else
            dst = (utc >= startUtc || utc < endUtc);
    }
    if (dst) {
        eastOffsetSec = -tz.dstWestSec;
        zone = tz.dstName;
    } else {
        eastOffsetSec = -tz.stdWestSec;
        zone = tz.stdName;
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
    int64_t off = 0LL;
    const char* zone = tz.stdName;
    bool dst = false;
    if (wantDst < 0) {
        int64_t guess = calendarToEpoch(local) + tz.stdWestSec;
        dst = tz.hasDst && tzLocalInfo(tz, guess, off, zone);
        if (dst)
            guess = calendarToEpoch(local) + tz.dstWestSec;
        eastOffsetSec = dst ? -tz.dstWestSec : -tz.stdWestSec;
        local.isdst = dst ? 1 : 0;
        return guess;
    }
    dst = wantDst > 0;
    eastOffsetSec = dst && tz.hasDst ? -tz.dstWestSec : -tz.stdWestSec;
    local.isdst = dst && tz.hasDst ? 1 : 0;
    return calendarToEpoch(local) + (dst && tz.hasDst ? tz.dstWestSec : tz.stdWestSec);
}

} // namespace victorios::libc
