#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Pure helpers for the POSIX `syslog` message format and priority mask.
namespace victorios::libc {

/// @brief Maximum byte length of a formatted syslog line buffer.
inline constexpr size_t kSyslogLineMax = 1024U;

/// @brief Guest-side append-only syslog sink path inside the victorios ramdisk.
#ifndef VICTORIOS_SYSLOG_SINK
#define VICTORIOS_SYSLOG_SINK "/var/log/messages"
#endif

/// @brief Check whether a `setlogmask` mask allows a priority level.
/// @param mask Priority bitmask from `setlogmask`.
/// @param priority Message priority (`LOG_*`); only the low three bits select the level.
/// @return True when the mask contains the priority bit.
constexpr bool syslogMaskAllows(int mask, int priority) noexcept
{
    const int pri = priority & 7;
    return (mask & (1 << pri)) != 0;
}

namespace detail {

    /// @brief Append one character to a bounded buffer.
    /// @param out Buffer base pointer.
    /// @param cap Buffer capacity in bytes.
    /// @param pos Current write position.
    /// @param ch Character to append.
    /// @return True when the character was appended.
    constexpr bool syslogPut(char* out, size_t cap, size_t& pos, char ch) noexcept
    {
        if (pos + 1U >= cap)
            return false;
        out[pos++] = ch;
        return true;
    }

    /// @brief Append a null-terminated string to a bounded buffer.
    /// @param out Buffer base pointer.
    /// @param cap Buffer capacity in bytes.
    /// @param pos Current write position.
    /// @param s String to append.
    /// @return True when the whole string was appended.
    constexpr bool syslogPutStr(char* out, size_t cap, size_t& pos, const char* s) noexcept
    {
        if (s == nullptr)
            return true;
        while (*s != '\0') {
            if (!syslogPut(out, cap, pos, *s))
                return false;
            ++s;
        }
        return true;
    }

    /// @brief Append a decimal integer to a bounded buffer.
    /// @param out Buffer base pointer.
    /// @param cap Buffer capacity in bytes.
    /// @param pos Current write position.
    /// @param value Unsigned value to append.
    /// @param width Minimum digit count, padded with `padChar`.
    /// @param padChar Padding character (`' '` for the day field, `'0'` for time fields).
    /// @return True when the number was appended.
    constexpr bool syslogPutNum(char* out, size_t cap, size_t& pos, uint64_t value, size_t width,
        char padChar = ' ') noexcept
    {
        char digits[20] { };
        size_t n = 0U;
        do {
            digits[n++] = static_cast<char>('0' + (value % 10ULL));
            value /= 10ULL;
        } while (value != 0ULL && n < sizeof(digits));
        for (size_t pad = n; pad < width; ++pad) {
            if (!syslogPut(out, cap, pos, padChar))
                return false;
        }
        while (n > 0U) {
            if (!syslogPut(out, cap, pos, digits[--n]))
                return false;
        }
        return true;
    }

    /// @brief Append one formatted line to the guest syslog sink file (defined in `libc/src/posix/Syslog.cpp`).
    /// @param line null-terminated line including its trailing newline.
    void appendSyslogLine(const char* line);

} // namespace detail

/// @brief Three-letter month abbreviation for a 1-based month.
/// @param mon Month number in `[1, 12]`.
/// @return Static month label, or `"???"` when out of range.
constexpr const char* syslogMonthLabel(int mon) noexcept
{
    switch (mon) {
    case 1:
        return "Jan";
    case 2:
        return "Feb";
    case 3:
        return "Mar";
    case 4:
        return "Apr";
    case 5:
        return "May";
    case 6:
        return "Jun";
    case 7:
        return "Jul";
    case 8:
        return "Aug";
    case 9:
        return "Sep";
    case 10:
        return "Oct";
    case 11:
        return "Nov";
    case 12:
        return "Dec";
    default:
        return "???";
    }
}

/// @brief Format one syslog-style syslog line.
/// @param out Output buffer.
/// @param cap Capacity of `out` in bytes.
/// @param pri Full priority value; the `<pri>` header uses `pri & 0xFF`.
/// @param mon Month in `[1, 12]`.
/// @param mday Day of month in `[1, 31]`.
/// @param hour Hour in `[0, 23]`.
/// @param min Minute in `[0, 59]`.
/// @param sec Second in `[0, 60]`.
/// @param ident Program identifier, or empty string.
/// @param pid Process id appended as `[pid]` when `withPid` is true.
/// @param withPid True to include the `[pid]` field (`LOG_PID`).
/// @param msg null-terminated message body.
/// @return Bytes written excluding the null terminator, or `0` on invalid input or overflow.
inline size_t formatSyslogLine(char* out, size_t cap, int pri, int mon, int mday, int hour, int min,
    int sec, const char* ident, uint64_t pid, bool withPid, const char* msg) noexcept
{
    if (out == nullptr || cap == 0U || msg == nullptr)
        return 0U;
    size_t pos = 0U;
    if (!detail::syslogPut(out, cap, pos, '<'))
        return 0U;
    if (!detail::syslogPutNum(out, cap, pos, static_cast<uint64_t>(pri & 0xFF), 1U))
        return 0U;
    if (!detail::syslogPut(out, cap, pos, '>'))
        return 0U;
    if (!detail::syslogPutStr(out, cap, pos, syslogMonthLabel(mon)))
        return 0U;
    if (!detail::syslogPut(out, cap, pos, ' '))
        return 0U;
    if (!detail::syslogPutNum(out, cap, pos, static_cast<uint64_t>(mday), 2U))
        return 0U;
    if (!detail::syslogPut(out, cap, pos, ' '))
        return 0U;
    if (!detail::syslogPutNum(out, cap, pos, static_cast<uint64_t>(hour), 2U, '0'))
        return 0U;
    if (!detail::syslogPut(out, cap, pos, ':'))
        return 0U;
    if (!detail::syslogPutNum(out, cap, pos, static_cast<uint64_t>(min), 2U, '0'))
        return 0U;
    if (!detail::syslogPut(out, cap, pos, ':'))
        return 0U;
    if (!detail::syslogPutNum(out, cap, pos, static_cast<uint64_t>(sec), 2U, '0'))
        return 0U;
    const bool hasTag = (ident != nullptr && ident[0] != '\0') || withPid;
    if (hasTag) {
        if (!detail::syslogPut(out, cap, pos, ' '))
            return 0U;
        if (ident != nullptr && ident[0] != '\0') {
            if (!detail::syslogPutStr(out, cap, pos, ident))
                return 0U;
        }
        if (withPid) {
            if (!detail::syslogPut(out, cap, pos, '['))
                return 0U;
            if (!detail::syslogPutNum(out, cap, pos, pid, 1U))
                return 0U;
            if (!detail::syslogPut(out, cap, pos, ']'))
                return 0U;
        }
    }
    if (!detail::syslogPut(out, cap, pos, ':'))
        return 0U;
    if (!detail::syslogPut(out, cap, pos, ' '))
        return 0U;
    if (!detail::syslogPutStr(out, cap, pos, msg))
        return 0U;
    out[pos] = '\0';
    return pos;
}

} // namespace victorios::libc
