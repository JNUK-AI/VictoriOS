#pragma once

#include "victorios/libc/FloatParseOps.hpp"
#include "victorios/libc/SortSearchOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding integer, floating-point, sort, search, and environment helpers.
namespace victorios::libc {

/// @brief Internal integer parser helpers.
namespace detail {

/// @brief Skip leading whitespace, parse optional sign, and resolve base prefix.
/// @param p Cursor into the input string; advanced to the first digit.
/// @param base Input/output numeric base (`0` resolved to `8`, `10`, or `16`).
/// @param negative Output true when a leading `-` sign was parsed.
/// @satisfies POSIX-2024-C17-002-01
inline void parseIntPrefix(const char*& p, int& base, bool& negative) noexcept
{
    while ((isSpace(static_cast<uint8_t>(*p)) != 0))
        ++p;
    negative = false;
    if (*p == '-') {
        negative = true;
        ++p;
    } else if (*p == '+') {
        ++p;
    }
    // else: intentionally unhandled
    if (((base == 0) || (base == 16)) && (p[0] == '0') && ((p[1] == 'x') || (p[1] == 'X'))
        && (digitValue(p[2], 16) >= 0)) {
        base = 16;
        p += 2;
    } else if (base == 0) {
        base = (p[0] == '0') ? 8 : 10;
    }
    // else: intentionally unhandled
}

/// @brief Accumulate digits in `base` with overflow detection against `limit`.
/// @param p Cursor into the input string; advanced past consumed digits.
/// @param base Numeric radix in `[2, 36]`.
/// @param limit Maximum representable unsigned magnitude.
/// @param any Output true when at least one digit was parsed.
/// @param overflow Output true when the magnitude exceeded `limit`.
/// @return Accumulated unsigned magnitude (unspecified on overflow).
/// @satisfies POSIX-2024-C17-002-01
inline uint64_t parseIntDigits(const char*& p, int base, uint64_t limit, bool& any, bool& overflow) noexcept
{
    const uint64_t ubase  = static_cast<uint64_t>(base);
    const uint64_t cutoff = limit / ubase;
    const uint64_t cutlim = limit % ubase;
    uint64_t acc          = 0ULL;
    any                   = false;
    overflow              = false;
    for (;; ++p) {
        const int d = digitValue(*p, base);
        if (d < 0)
            break;
        any               = true;
        const uint64_t ud = static_cast<uint64_t>(d);
        if ((acc > cutoff) || ((acc == cutoff) && (ud > cutlim)))
            overflow = true;
        else
            acc = acc * ubase + ud;
    }
    return acc;
}

} // namespace detail

/// @brief Parse an unsigned 64-bit integer from `nptr` using `base`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @param outErrno Output error status (`EINVAL` or `ERANGE` on error).
/// @return Parsed unsigned value, or `kUint64MaxVal` on overflow.
/// @satisfies POSIX-2024-C17-002-01
inline uint64_t strToULL(const char* nptr, char** endptr, int base, int& outErrno) noexcept
{
    if ((nptr == nullptr) || ((base != 0) && ((base < 2) || (base > 36)))) {
        outErrno = kErrInvalPositive;
        detail::setEndPtr(endptr, nptr);
        return 0ULL;
    }
    const char* p = nptr;
    bool negative = false;
    detail::parseIntPrefix(p, base, negative);
    bool any           = false;
    bool overflow      = false;
    const uint64_t acc = detail::parseIntDigits(p, base, kUint64MaxVal, any, overflow);
    if (!any) {
        detail::setEndPtr(endptr, nptr);
        return 0ULL;
    }
    detail::setEndPtr(endptr, p);
    if (overflow) {
        outErrno = kErrRangePositive;
        return kUint64MaxVal;
    }
    return negative ? (0ULL - acc) : acc;
}

/// @brief Parse a signed 64-bit integer from `nptr` using `base`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @param outErrno Output error status (`EINVAL` or `ERANGE` on error).
/// @return Parsed signed value, clamped on overflow.
/// @satisfies POSIX-2024-C17-002-01
inline int64_t strToLL(const char* nptr, char** endptr, int base, int& outErrno) noexcept
{
    if ((nptr == nullptr) || ((base != 0) && ((base < 2) || (base > 36)))) {
        outErrno = kErrInvalPositive;
        detail::setEndPtr(endptr, nptr);
        return 0LL;
    }
    const char* p = nptr;
    bool negative = false;
    detail::parseIntPrefix(p, base, negative);
    const uint64_t limit
        = negative ? (static_cast<uint64_t>(kInt64MaxVal) + 1ULL) : static_cast<uint64_t>(kInt64MaxVal);
    bool any           = false;
    bool overflow      = false;
    const uint64_t acc = detail::parseIntDigits(p, base, limit, any, overflow);
    if (!any) {
        detail::setEndPtr(endptr, nptr);
        return 0LL;
    }
    detail::setEndPtr(endptr, p);
    if (overflow) {
        outErrno = kErrRangePositive;
        return negative ? kInt64MinVal : kInt64MaxVal;
    }
    if (negative)
        return acc == static_cast<uint64_t>(kInt64MaxVal) + 1ULL ? kInt64MinVal : -static_cast<int64_t>(acc);
    return static_cast<int64_t>(acc);
}

} // namespace victorios::libc
