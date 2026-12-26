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
/// @satisfies POSIX-2024-STR-001-06
constexpr bool syslogMaskAllows(int mask, int priority) noexcept
{
    const int pri = static_cast<int>(static_cast<unsigned int>(priority) & 7U);
    return (static_cast<unsigned int>(mask) & (1U << static_cast<unsigned int>(pri))) != 0;
}

/// @brief Structured fields for one formatted syslog line.
/// @satisfies POSIX-2024-STR-001-06
struct SyslogRecord {
    /// @brief Full priority value; the `<pri>` header uses `priority & 0xFF`.
    int priority { 0 };
    /// @brief Month in `[1, 12]`.
    int month { 1 };
    /// @brief Day of month in `[1, 31]`.
    int day { 1 };
    /// @brief Hour in `[0, 23]`.
    int hour { 0 };
    /// @brief Minute in `[0, 59]`.
    int minute { 0 };
    /// @brief Second in `[0, 60]`.
    int second { 0 };
    /// @brief Program identifier, or empty string.
    const char* ident { nullptr };
    /// @brief Process identifier appended when `withPid` is true.
    uint64_t pid { 0ULL };
    /// @brief True to append `[pid]` after the tag.
    bool withPid { false };
    /// @brief Null-terminated message body.
    const char* message { nullptr };
};

/// @brief Three-letter month abbreviation for a 1-based month.
/// @param mon Month number in `[1, 12]`.
/// @return Static month label, or `"???"` when out of range.
/// @satisfies POSIX-2024-STR-001-06
constexpr const char* syslogMonthLabel(int mon) noexcept
{
    constexpr const char* kMonths[12]
        = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    if ((mon < 1) || (mon > 12))
        return "???";
    return kMonths[mon - 1];
}

/// @brief Internal formatting helpers for `SyslogOps.hpp`.
namespace detail {

/// @brief Mutable bounded output cursor for syslog formatting.
/// @satisfies POSIX-2024-STR-001-06
struct SyslogBuf {
    /// @brief Output buffer base pointer.
    char* out { nullptr };
    /// @brief Buffer capacity in bytes.
    size_t cap { 0U };
    /// @brief Current write position.
    size_t pos { 0U };
};

/// @brief Append a single character to a bounded buffer.
/// @param buf Target bounded buffer.
/// @param c Character to append.
/// @return True when space remained for `c` plus the trailing null byte.
/// @satisfies POSIX-2024-STR-001-06
constexpr bool syslogPut(SyslogBuf& buf, char c) noexcept
{
    if (buf.pos + 1U >= buf.cap)
        return false;
    buf.out[buf.pos++] = c;
    return true;
}

/// @brief Append a null-terminated string to a bounded buffer.
/// @param buf Target bounded buffer.
/// @param s String to append.
/// @return True when the whole string was appended.
/// @satisfies POSIX-2024-STR-001-06
constexpr bool syslogPutStr(SyslogBuf& buf, const char* s) noexcept
{
    if (s == nullptr)
        return true;
    while (*s != '\0') {
        if (!syslogPut(buf, *s))
            return false;
        ++s;
    }
    return true;
}

/// @brief Append a decimal integer to a bounded buffer.
/// @param buf Target bounded buffer.
/// @param value Unsigned value to append.
/// @param width Minimum digit count, padded with `padChar`.
/// @param padChar Padding character (`' '` for day, `'0'` for time fields).
/// @return True when the number was appended.
/// @satisfies POSIX-2024-STR-001-06
constexpr bool syslogPutNum(SyslogBuf& buf, uint64_t value, size_t width, char padChar = ' ') noexcept
{
    char digits[20] {};
    size_t n = 0U;
    do {
        digits[n++] = static_cast<char>(static_cast<unsigned long long>('0') + (value % 10ULL));
        value /= 10ULL;
    } while ((value != 0ULL) && (n < sizeof(digits)));
    for (size_t pad = n; pad < width; ++pad) {
        if (!syslogPut(buf, padChar))
            return false;
    }
    while (n > 0U) {
        if (!syslogPut(buf, digits[--n]))
            return false;
    }
    return true;
}

/// @brief Append the `<pri>Mon DD HH:MM:SS` syslog header.
/// @param buf Target bounded buffer.
/// @param rec Syslog record fields.
/// @return True when the full header fits.
/// @satisfies POSIX-2024-STR-001-06
inline bool syslogWriteHeader(SyslogBuf& buf, const SyslogRecord& rec) noexcept
{
    return syslogPut(buf, '<')
        && syslogPutNum(buf, static_cast<uint64_t>(static_cast<unsigned int>(rec.priority) & 0xFFU), 1U)
        && syslogPut(buf, '>') && syslogPutStr(buf, syslogMonthLabel(rec.month)) && syslogPut(buf, ' ')
        && syslogPutNum(buf, static_cast<uint64_t>(rec.day), 2U) && syslogPut(buf, ' ')
        && syslogPutNum(buf, static_cast<uint64_t>(rec.hour), 2U, '0') && syslogPut(buf, ':')
        && syslogPutNum(buf, static_cast<uint64_t>(rec.minute), 2U, '0') && syslogPut(buf, ':')
        && syslogPutNum(buf, static_cast<uint64_t>(rec.second), 2U, '0');
}

/// @brief Append the optional ` ident[pid]` syslog tag.
/// @param buf Target bounded buffer.
/// @param rec Syslog record fields.
/// @return True when the tag fits or is omitted.
/// @satisfies POSIX-2024-STR-001-06
inline bool syslogWriteTag(SyslogBuf& buf, const SyslogRecord& rec) noexcept
{
    const bool hasIdent = (rec.ident != nullptr) && (rec.ident[0] != '\0');
    if (!hasIdent && !rec.withPid)
        return true;
    if (!syslogPut(buf, ' '))
        return false;
    if (hasIdent && !syslogPutStr(buf, rec.ident))
        return false;
    if (rec.withPid)
        return syslogPut(buf, '[') && syslogPutNum(buf, rec.pid, 1U) && syslogPut(buf, ']');
    return true;
}

/// @brief Append one formatted line to the guest syslog sink file (defined in `libc/src/posix/Syslog.cpp`).
/// @param line Null-terminated line including its trailing newline.
void appendSyslogLine(const char* line);

} // namespace detail

/// @brief Format one syslog-style line into `out`.
/// @param out Output buffer.
/// @param cap Capacity of `out` in bytes.
/// @param rec Structured syslog line fields.
/// @return Bytes written excluding the null terminator, or `0` on invalid input or overflow.
/// @satisfies POSIX-2024-STR-001-06
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates out through pointer, reference, or compound operator
inline size_t formatSyslogLine(char* out, size_t cap, const SyslogRecord& rec) noexcept
{
    if ((out == nullptr) || (cap == 0U) || (rec.message == nullptr))
        return 0U;
    detail::SyslogBuf buf { out, cap, 0U };
    if (!detail::syslogWriteHeader(buf, rec))
        return 0U;
    if (!detail::syslogWriteTag(buf, rec))
        return 0U;
    if (!detail::syslogPut(buf, ':') || !detail::syslogPut(buf, ' ') || !detail::syslogPutStr(buf, rec.message))
        return 0U;
    buf.out[buf.pos] = '\0';
    return buf.pos;
}

} // namespace victorios::libc
