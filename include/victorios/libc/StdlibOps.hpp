#pragma once

#include "victorios/libc/StringOps.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding standard library conversions, sorting, pseudo-random, and environment helpers.
namespace victorios::libc {

/// @brief Positive `EINVAL` error code.
inline constexpr int kErrInvalPositive = 22;

/// @brief Positive `ENOMEM` error code.
inline constexpr int kErrNomemPositive = 12;

/// @brief Positive `ERANGE` error code.
inline constexpr int kErrRangePositive = 34;

/// @brief Maximum `int64_t` value.
inline constexpr int64_t kInt64MaxVal = 9223372036854775807LL;

/// @brief Minimum `int64_t` value.
inline constexpr int64_t kInt64MinVal = (-9223372036854775807LL - 1LL);

/// @brief Maximum `uint64_t` value.
inline constexpr uint64_t kUint64MaxVal = 18446744073709551615ULL;

/// @brief Convert ASCII character `ch` to a numeric digit in `base`, or `-1` when invalid.
/// @param ch Input character.
/// @param base Numeric radix (`2..36`).
/// @return Digit value (`0..base-1`), or `-1`.
constexpr int digitValue(char ch, int base) noexcept
{
    int v = -1;
    if (ch >= '0' && ch <= '9')
        v = ch - '0';
    else if (ch >= 'a' && ch <= 'z')
        v = (ch - 'a') + 10;
    else if (ch >= 'A' && ch <= 'Z')
        v = (ch - 'A') + 10;
    return (v >= 0 && v < base) ? v : -1;
}

/// @brief Parse an unsigned 64-bit integer from `nptr` using `base`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @param outErrno Output error status (`EINVAL` or `ERANGE` on error).
/// @return Parsed unsigned value, or `kUint64MaxVal` on overflow.
inline uint64_t strToULL(const char* nptr, char** endptr, int base, int& outErrno) noexcept
{
    if (nptr == nullptr || (base != 0 && (base < 2 || base > 36))) {
        outErrno = kErrInvalPositive;
        if (endptr != nullptr)
            *endptr = const_cast<char*>(nptr);
        return 0ULL;
    }

    const char* p = nptr;
    while (isSpace(static_cast<uint8_t>(*p)))
        ++p;

    bool negative = false;
    if (*p == '-') {
        negative = true;
        ++p;
    } else if (*p == '+') {
        ++p;
    }

    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')
        && digitValue(p[2], 16) >= 0) {
        base = 16;
        p += 2;
    } else if (base == 0) {
        base = (p[0] == '0') ? 8 : 10;
    }

    const uint64_t cutoff = kUint64MaxVal / static_cast<uint64_t>(base);
    const uint64_t cutlim = kUint64MaxVal % static_cast<uint64_t>(base);
    uint64_t acc = 0ULL;
    bool any = false;
    bool overflow = false;

    for (;; ++p) {
        const int d = digitValue(*p, base);
        if (d < 0)
            break;
        any = true;
        const uint64_t ud = static_cast<uint64_t>(d);
        if (acc > cutoff || (acc == cutoff && ud > cutlim))
            overflow = true;
        else
            acc = acc * static_cast<uint64_t>(base) + ud;
    }

    if (!any) {
        if (endptr != nullptr)
            *endptr = const_cast<char*>(nptr);
        return 0ULL;
    }

    if (endptr != nullptr)
        *endptr = const_cast<char*>(p);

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
inline int64_t strToLL(const char* nptr, char** endptr, int base, int& outErrno) noexcept
{
    if (nptr == nullptr || (base != 0 && (base < 2 || base > 36))) {
        outErrno = kErrInvalPositive;
        if (endptr != nullptr)
            *endptr = const_cast<char*>(nptr);
        return 0LL;
    }

    const char* p = nptr;
    while (isSpace(static_cast<uint8_t>(*p)))
        ++p;

    bool negative = false;
    if (*p == '-') {
        negative = true;
        ++p;
    } else if (*p == '+') {
        ++p;
    }

    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')
        && digitValue(p[2], 16) >= 0) {
        base = 16;
        p += 2;
    } else if (base == 0) {
        base = (p[0] == '0') ? 8 : 10;
    }

    const uint64_t limit = negative ? (static_cast<uint64_t>(kInt64MaxVal) + 1ULL)
                                    : static_cast<uint64_t>(kInt64MaxVal);
    const uint64_t cutoff = limit / static_cast<uint64_t>(base);
    const uint64_t cutlim = limit % static_cast<uint64_t>(base);

    uint64_t acc = 0ULL;
    bool any = false;
    bool overflow = false;

    for (;; ++p) {
        const int d = digitValue(*p, base);
        if (d < 0)
            break;
        any = true;
        const uint64_t ud = static_cast<uint64_t>(d);
        if (acc > cutoff || (acc == cutoff && ud > cutlim))
            overflow = true;
        else
            acc = acc * static_cast<uint64_t>(base) + ud;
    }

    if (!any) {
        if (endptr != nullptr)
            *endptr = const_cast<char*>(nptr);
        return 0LL;
    }

    if (endptr != nullptr)
        *endptr = const_cast<char*>(p);

    if (overflow) {
        outErrno = kErrRangePositive;
        return negative ? kInt64MinVal : kInt64MaxVal;
    }
    if (negative) {
        if (acc == static_cast<uint64_t>(kInt64MaxVal) + 1ULL)
            return kInt64MinVal;
        return -static_cast<int64_t>(acc);
    }
    return static_cast<int64_t>(acc);
}

/// @brief Parse a double-precision floating-point number from `nptr`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow or underflow).
/// @return Parsed `double` value.
/// @brief Limb count of the fixed big-integer used by float parsing (22400 bits).
inline constexpr size_t kBigLimbs = 700U;

/// @brief Fixed-size little-endian big unsigned integer for exact float parsing.
struct BigInt {
    /// @brief 32-bit limbs, least significant first.
    uint32_t limb[kBigLimbs] { };
    /// @brief Count of significant limbs (`0` means the value is zero).
    size_t len { 0U };
};

/// @brief Test whether a big integer is zero.
/// @param a Big integer to test.
/// @return True when all limbs are zero.
constexpr bool bigIsZero(const BigInt& a) noexcept
{
    return a.len == 0U;
}

/// @brief Multiply a big integer by a small factor and add a digit, in place.
/// @param a Big integer accumulator.
/// @param mul Small multiplier (for example 10 or 16).
/// @param add Small addend (a single digit).
constexpr void bigMulAdd(BigInt& a, uint32_t mul, uint32_t add) noexcept
{
    uint64_t carry = add;
    for (size_t i = 0U; i < a.len; ++i) {
        const uint64_t cur = static_cast<uint64_t>(a.limb[i]) * mul + carry;
        a.limb[i] = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
        carry = cur >> 32U;
    }
    while (carry != 0ULL) {
        a.limb[a.len++] = static_cast<uint32_t>(carry & 0xFFFFFFFFULL);
        carry >>= 32U;
    }
}

/// @brief Count significant bits of a big integer.
/// @param a Big integer.
/// @return Bit length (`0` when zero).
constexpr size_t bigBitLen(const BigInt& a) noexcept
{
    if (a.len == 0U)
        return 0U;
    uint32_t top = a.limb[a.len - 1U];
    size_t bits = 32U;
    while ((top & 0x80000000U) == 0U) {
        top <<= 1U;
        --bits;
    }
    return (a.len - 1U) * 32U + bits;
}

/// @brief Compare two big integers.
/// @param a First big integer.
/// @param b Second big integer.
/// @return Negative, zero, or positive like `a - b`.
constexpr int bigCmp(const BigInt& a, const BigInt& b) noexcept
{
    if (a.len != b.len)
        return a.len < b.len ? -1 : 1;
    for (size_t i = a.len; i-- > 0U;) {
        if (a.limb[i] != b.limb[i])
            return a.limb[i] < b.limb[i] ? -1 : 1;
    }
    return 0;
}

/// @brief Subtract `b` from `a` in place; requires `a >= b`.
/// @param a Minuend (modified).
/// @param b Subtrahend.
constexpr void bigSub(BigInt& a, const BigInt& b) noexcept
{
    uint64_t borrow = 0ULL;
    for (size_t i = 0U; i < a.len; ++i) {
        const uint64_t cur = static_cast<uint64_t>(a.limb[i])
            - (i < b.len ? static_cast<uint64_t>(b.limb[i]) : 0ULL) - borrow;
        a.limb[i] = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
        borrow = (cur >> 32U) & 1ULL;
    }
    while (a.len > 0U && a.limb[a.len - 1U] == 0U)
        --a.len;
}

/// @brief Schoolbook big-integer multiplication: `out = a * b`.
/// @param out Product (must not alias inputs).
/// @param a First factor.
/// @param b Second factor.
constexpr void bigMul(BigInt& out, const BigInt& a, const BigInt& b) noexcept
{
    out = BigInt { };
    if (bigIsZero(a) || bigIsZero(b))
        return;
    for (size_t i = 0U; i < a.len; ++i) {
        uint64_t carry = 0ULL;
        for (size_t j = 0U; j < b.len; ++j) {
            const size_t k = i + j;
            if (k >= kBigLimbs)
                break;
            const uint64_t cur = static_cast<uint64_t>(a.limb[i]) * b.limb[j]
                + out.limb[k] + carry;
            out.limb[k] = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
            carry = cur >> 32U;
        }
        size_t k = i + b.len;
        while (carry != 0ULL && k < kBigLimbs) {
            const uint64_t cur = static_cast<uint64_t>(out.limb[k]) + carry;
            out.limb[k] = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
            carry = cur >> 32U;
            ++k;
        }
    }
    out.len = a.len + b.len;
    while (out.len > 0U && out.limb[out.len - 1U] == 0U)
        --out.len;
    if (out.len > kBigLimbs)
        out.len = kBigLimbs;
}

/// @brief Compute `10^e` as a big integer for `e >= 0`.
/// @param e Non-negative decimal exponent.
/// @return `10^e`.
constexpr BigInt bigPow10(int e) noexcept
{
    BigInt result { };
    result.limb[0] = 1U;
    result.len = 1U;
    BigInt base { };
    base.limb[0] = 10U;
    base.len = 1U;
    while (e > 0) {
        if ((e & 1) != 0) {
            BigInt tmp { };
            bigMul(tmp, result, base);
            result = tmp;
        }
        e >>= 1;
        if (e > 0) {
            BigInt tmp { };
            bigMul(tmp, base, base);
            base = tmp;
        }
    }
    return result;
}

/// @brief Divide `a` by `b`, producing quotient and remainder (bit-by-bit long division).
/// @param a Dividend.
/// @param b Divisor (must be non-zero).
/// @param quot Output quotient.
/// @param rem Output remainder.
constexpr void bigDivMod(const BigInt& a, const BigInt& b, BigInt& quot, BigInt& rem) noexcept
{
    quot = BigInt { };
    rem = BigInt { };
    const size_t bits = bigBitLen(a);
    for (size_t i = bits; i-- > 0U;) {
        // rem = rem * 2 + bit_i(a)
        uint32_t carry = (a.limb[i / 32U] >> (i % 32U)) & 1U;
        for (size_t j = 0U; j < rem.len; ++j) {
            const uint32_t next = rem.limb[j] >> 31U;
            rem.limb[j] = (rem.limb[j] << 1U) | carry;
            carry = next;
        }
        if (carry != 0U)
            rem.limb[rem.len++] = carry;
        if (bigCmp(rem, b) >= 0) {
            bigSub(rem, b);
            const size_t qi = i / 32U;
            if (qi >= quot.len) {
                for (size_t z = quot.len; z < qi; ++z)
                    quot.limb[z] = 0U;
                quot.len = qi + 1U;
            }
            quot.limb[qi] |= (1U << (i % 32U));
        }
    }
    while (quot.len > 0U && quot.limb[quot.len - 1U] == 0U)
        --quot.len;
}

/// @brief Shift a big integer left by `s` bits, in place (truncating on overflow).
/// @param a Big integer to shift.
/// @param s Number of bits to shift.
constexpr void bigShl(BigInt& a, size_t s) noexcept
{
    if (a.len == 0U)
        return;
    const size_t limbShift = s / 32U;
    const unsigned bitShift = static_cast<unsigned>(s % 32U);
    if (limbShift >= kBigLimbs) {
        a = BigInt { };
        return;
    }
    const size_t oldLen = a.len;
    for (size_t i = oldLen; i-- > 0U;) {
        const uint32_t v = a.limb[i];
        a.limb[i] = 0U;
        const size_t dst = i + limbShift;
        if (bitShift == 0U) {
            if (dst < kBigLimbs)
                a.limb[dst] = v;
        } else {
            if (dst < kBigLimbs)
                a.limb[dst] |= v << bitShift;
            if (dst + 1U < kBigLimbs)
                a.limb[dst + 1U] |= v >> (32U - bitShift);
        }
    }
    size_t newLen = oldLen + limbShift + ((bitShift != 0U) ? 1U : 0U);
    if (newLen > kBigLimbs)
        newLen = kBigLimbs;
    a.len = newLen;
    while (a.len > 0U && a.limb[a.len - 1U] == 0U)
        --a.len;
}

/// @brief Divide a big integer by a small divisor in place; returns the remainder.
/// @param a Dividend (becomes the quotient).
/// @param d Divisor (must be non-zero).
/// @return Remainder of the division.
constexpr uint64_t bigDivSmall(BigInt& a, uint64_t d) noexcept
{
    uint64_t rem = 0ULL;
    for (size_t i = a.len; i-- > 0U;) {
        const uint64_t cur = (rem << 32U) | a.limb[i];
        a.limb[i] = static_cast<uint32_t>(cur / d);
        rem = cur % d;
    }
    while (a.len > 0U && a.limb[a.len - 1U] == 0U)
        --a.len;
    return rem;
}

/// @brief Add a small value to a big integer, in place.
/// @param a Big integer accumulator.
/// @param add Small addend.
constexpr void bigAddSmall(BigInt& a, uint64_t add) noexcept
{
    uint64_t carry = add;
    for (size_t i = 0U; i < a.len && carry != 0ULL; ++i) {
        const uint64_t cur = static_cast<uint64_t>(a.limb[i]) + carry;
        a.limb[i] = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
        carry = cur >> 32U;
    }
    while (carry != 0ULL && a.len < kBigLimbs) {
        a.limb[a.len++] = static_cast<uint32_t>(carry & 0xFFFFFFFFULL);
        carry >>= 32U;
    }
}

/// @brief Round `num / den` to the nearest integer, ties to even.
/// @param num Numerator (non-negative).
/// @param den Denominator (positive).
/// @param out Output quotient, rounded.
constexpr void bigRoundDiv(const BigInt& num, const BigInt& den, BigInt& out) noexcept
{
    BigInt rem { };
    bigDivMod(num, den, out, rem);
    BigInt rem2 { };
    rem2 = rem;
    bigShl(rem2, 1U);
    const int cmp = bigCmp(rem2, den);
    if (cmp > 0 || (cmp == 0 && (out.len > 0U) && (out.limb[0] & 1U) != 0U))
        bigAddSmall(out, 1ULL);
}

/// @brief Set a big integer from a 64-bit value.
/// @param a Output big integer.
/// @param v 64-bit value.
constexpr void bigFromU64(BigInt& a, uint64_t v) noexcept
{
    a = BigInt { };
    if (v == 0ULL)
        return;
    a.limb[0] = static_cast<uint32_t>(v & 0xFFFFFFFFULL);
    a.limb[1] = static_cast<uint32_t>(v >> 32U);
    a.len = (a.limb[1] != 0U) ? 2U : 1U;
}

/// @brief Decompose a finite `double` into `m * 2^e` with integer `m`.
/// @param v Finite `double` value.
/// @param m Output integer mantissa.
/// @param e Output binary exponent.
constexpr void decomposeDouble(double v, uint64_t& m, int& e) noexcept
{
    uint64_t bits = 0ULL;
    __builtin_memcpy(&bits, &v, sizeof(bits));
    const int be = static_cast<int>((bits >> 52U) & 0x7FFULL);
    const uint64_t frac = bits & 0xFFFFFFFFFFFFFULL;
    if (be == 0) {
        m = frac;
        e = -1074;
    } else {
        m = frac | (1ULL << 52U);
        e = be - 1075;
    }
}

/// @brief Compute `round(val * 10^shift10)` as a big integer (val finite, non-negative).
/// @param val Finite non-negative `double`.
/// @param shift10 Power of ten to scale by; negative means divide.
/// @param out Output rounded big integer.
constexpr void bigDoubleScaled(double val, int shift10, BigInt& out) noexcept
{
    uint64_t m = 0ULL;
    int e = 0;
    decomposeDouble(val, m, e);
    BigInt num { };
    bigFromU64(num, m);
    BigInt den { };
    bigFromU64(den, 1ULL);
    if (e >= 0)
        bigShl(num, static_cast<size_t>(e));
    else
        bigShl(den, static_cast<size_t>(-e));
    if (shift10 >= 0) {
        const BigInt p10 = bigPow10(shift10);
        BigInt t { };
        bigMul(t, num, p10);
        num = t;
    } else {
        const BigInt p10 = bigPow10(-shift10);
        BigInt t { };
        bigMul(t, den, p10);
        den = t;
    }
    bigRoundDiv(num, den, out);
}

/// @brief Exact decimal exponent (`floor(log10(val))`) of a positive finite `double`.
/// @param val Positive finite `double`.
/// @return Decimal exponent such that `10^e <= val < 10^(e+1)`.
constexpr int decExpOfDouble(double val) noexcept
{
    uint64_t m = 0ULL;
    int e = 0;
    decomposeDouble(val, m, e);
    // Estimate from the binary exponent, then adjust exactly.
    int est = static_cast<int>((static_cast<double>(e + 53)) * 0.30102999566398120);
    auto geqPow10 = [&](int k) -> bool {
        // val >= 10^k ?
        BigInt num { };
        bigFromU64(num, m);
        BigInt p10 { };
        if (k >= 0)
            p10 = bigPow10(k);
        else
            p10 = bigPow10(0);
        if (e >= 0) {
            bigShl(num, static_cast<size_t>(e));
            if (k < 0) {
                BigInt den { };
                bigFromU64(den, 1ULL);
                bigShl(den, static_cast<size_t>(-k));
                // num/den >= 1 ?
                return bigCmp(num, den) >= 0;
            }
            return bigCmp(num, p10) >= 0;
        }
        // val = num / 2^-e ; compare num vs p10 * 2^-e
        BigInt rhs { };
        rhs = p10;
        bigShl(rhs, static_cast<size_t>(-e));
        if (k < 0) {
            // val >= 10^k with k<0: num * 10^-k >= 2^-e
            BigInt lhs { };
            lhs = num;
            const BigInt p = bigPow10(-k);
            BigInt t { };
            bigMul(t, lhs, p);
            lhs = t;
            BigInt r2 { };
            bigFromU64(r2, 1ULL);
            bigShl(r2, static_cast<size_t>(-e));
            return bigCmp(lhs, r2) >= 0;
        }
        return bigCmp(num, rhs) >= 0;
    };
    while (geqPow10(est + 1))
        ++est;
    while (!geqPow10(est))
        --est;
    return est;
}

/// @brief Write the decimal digits of a big integer, most significant first.
/// @param a Big integer.
/// @param buf Output buffer (at least 19 digits per 64 bits of input).
/// @return Number of digits written (`0` for zero, writes nothing).
constexpr int bigToDecStr(const BigInt& a, char* buf) noexcept
{
    if (bigIsZero(a))
        return 0;
    BigInt t { };
    t = a;
    char tmp[3600];
    int n = 0;
    while (!bigIsZero(t)) {
        const uint64_t r = bigDivSmall(t, 10ULL);
        tmp[n++] = static_cast<char>('0' + r);
    }
    // tmp holds the digits least significant first; reverse into buf.
    for (int i = 0; i < n; ++i)
        buf[i] = tmp[n - 1 - i];
    return n;
}

/// @brief Extract the top 64 bits of a big integer plus guard and sticky bits.
/// @param a Big integer (non-zero).
/// @param outMant Output mantissa with the top bit set (bit 63).
/// @param outExp2 Output binary exponent of the mantissa's least significant bit.
/// @param outGuard Output first dropped bit (round bit).
/// @param outSticky Output sticky bit: set when any bit below the guard is non-zero.
constexpr void bigExtract64(const BigInt& a, uint64_t& outMant, int& outExp2, bool& outGuard,
    bool& outSticky) noexcept
{
    const size_t bits = bigBitLen(a);
    outGuard = false;
    outSticky = false;
    if (bits <= 64U) {
        uint64_t m = 0ULL;
        for (size_t i = 0U; i < a.len; ++i)
            m |= static_cast<uint64_t>(a.limb[i]) << (32U * i);
        // Normalize so the top bit is bit 63.
        outMant = m << (64U - bits);
        outExp2 = static_cast<int>(bits) - 64;
        return;
    }
    const size_t drop = bits - 64U;
    uint64_t m = 0ULL;
    for (size_t i = 0U; i < a.len; ++i) {
        const uint64_t v = a.limb[i];
        if (v == 0U)
            continue;
        const size_t srcBit = 32U * i;
        if (srcBit + 32U <= drop)
            continue; // Entire limb below the kept window.
        if (srcBit >= drop + 64U)
            continue; // Entire limb above the kept window.
        // Overlap of limb [srcBit, srcBit+32) with window [drop, drop+64).
        const size_t lo = srcBit > drop ? srcBit : drop;
        const size_t hi = (srcBit + 32U < drop + 64U) ? srcBit + 32U : drop + 64U;
        const unsigned inLo = static_cast<unsigned>(lo - srcBit);
        const unsigned width = static_cast<unsigned>(hi - lo);
        const uint64_t mask = (width >= 32U) ? 0xFFFFFFFFULL : ((1ULL << width) - 1ULL);
        m |= ((v >> inLo) & mask) << (lo - drop);
    }
    // Guard bit: position drop-1. Sticky: any set bit below drop-1.
    const size_t gLimb = (drop - 1U) / 32U;
    const unsigned gBit = static_cast<unsigned>((drop - 1U) % 32U);
    const bool guard = ((a.limb[gLimb] >> gBit) & 1U) != 0U;
    bool sticky = false;
    for (size_t i = 0U; i < a.len && !sticky; ++i) {
        const size_t srcBit = 32U * i;
        if (srcBit >= drop - 1U)
            break;
        const unsigned n = (drop - 1U - srcBit < 32U) ? static_cast<unsigned>(drop - 1U - srcBit)
                                                      : 32U;
        const uint32_t mask = (n >= 32U) ? 0xFFFFFFFFU : ((1U << n) - 1U);
        if ((a.limb[i] & mask) != 0U)
            sticky = true;
    }
    outMant = m;
    outExp2 = static_cast<int>(drop);
    outGuard = guard;
    outSticky = sticky;
}

/// @brief Round a 64-bit mantissa (top bit set) with guard/sticky to `keepBits` bits.
/// @param m Mantissa (bit 63 set).
/// @param exp2 Binary exponent of the least significant bit.
/// @param guard Round bit.
/// @param sticky Sticky bit for bits below the guard.
/// @param keepBits Number of bits to keep.
/// @param outMant Rounded mantissa.
/// @param outExp2 Adjusted exponent.
constexpr void bigRound(uint64_t m, int exp2, bool guard, bool sticky, int keepBits,
    uint64_t& outMant, int& outExp2) noexcept
{
    if (keepBits >= 64) {
        // Round to 64 bits using guard/sticky.
        uint64_t r = m;
        if (guard && (sticky || (r & 1ULL) != 0ULL)) {
            ++r;
            if (r == 0ULL) {
                r = 1ULL << 63;
                ++exp2;
            }
        }
        outMant = r;
        outExp2 = exp2;
        return;
    }
    const int drop = 64 - keepBits;
    const uint64_t kept = m >> drop;
    const uint64_t dropped = m & ((1ULL << drop) - 1ULL);
    const uint64_t half = 1ULL << (drop - 1);
    // Round to nearest, ties to even. The dropped fraction is
    // `dropped + guard/2 + sticky`; compare it against half an ulp.
    uint64_t result = kept;
    if (dropped > half || (dropped == half && (guard || sticky || (kept & 1ULL) != 0ULL)))
        ++result;
    if (result == (1ULL << keepBits)) {
        outMant = 1ULL << (keepBits - 1);
        outExp2 = exp2 + drop + 1;
        return;
    }
    outMant = result;
    outExp2 = exp2 + drop;
}

/// @brief Build a `double` from a 64-bit mantissa with guard/sticky, correctly rounded.
/// @param m Mantissa with bit 63 set (value is `(m + dropped) * 2^exp2`).
/// @param exp2 Binary exponent of the mantissa's least significant bit.
/// @param guard Round bit below the mantissa.
/// @param sticky Sticky bit: set when any bit below the guard is non-zero.
/// @param outErrno Output error status (`ERANGE` on overflow/underflow).
/// @return The `double` value (0 or infinity at the extremes).
constexpr double bigToDouble(uint64_t m, int exp2, bool guard, bool sticky, int& outErrno) noexcept
{
    if (m == 0ULL)
        return 0.0;
    const int e = exp2 + 63; // Exponent of the top bit.
    if (e >= 1024) {
        outErrno = kErrRangePositive;
        return __builtin_huge_val();
    }
    uint64_t frac;
    int be;
    if (e >= -1022) {
        // Normal: round directly to 53 significant bits.
        uint64_t rm;
        int re2;
        bigRound(m, exp2, guard, sticky, 53, rm, re2);
        be = re2 + 52 + 1023;
        frac = rm & 0xFFFFFFFFFFFFFULL;
    } else {
        // Subnormal: ulp is 2^-1074; frac = round(m * 2^(exp2+1074)).
        const int sh = -1074 - exp2;
        if (sh > 64) {
            frac = 0ULL; // Below half of the smallest subnormal.
        } else if (sh == 64) {
            frac = (m > (1ULL << 63) || (m == (1ULL << 63) && (guard || sticky))) ? 1ULL : 0ULL;
        } else {
            const uint64_t kept = m >> sh;
            const uint64_t dropped = m & ((1ULL << sh) - 1ULL);
            const uint64_t half = 1ULL << (sh - 1);
            frac = kept;
            if (dropped > half || (dropped == half && (guard || sticky || (kept & 1ULL) != 0ULL)))
                ++frac;
        }
        if (frac >= (1ULL << 52)) {
            be = 1;
            frac = 0;
        } else {
            be = 0;
            if (frac == 0ULL)
                outErrno = kErrRangePositive; // Underflow to zero.
        }
    }
    const uint64_t bits = (static_cast<uint64_t>(be) << 52U) | frac;
    double out;
    __builtin_memcpy(&out, &bits, sizeof(out));
    return out;
}

/// @brief Build a `float` from a 64-bit mantissa with guard/sticky, correctly rounded.
/// @param m Mantissa with bit 63 set.
/// @param exp2 Binary exponent of the mantissa's least significant bit.
/// @param guard Round bit below the mantissa.
/// @param sticky Sticky bit: set when any bit below the guard is non-zero.
/// @param outErrno Output error status (`ERANGE` on overflow/underflow).
/// @return The `float` value (0 or infinity at the extremes).
constexpr float bigToFloat(uint64_t m, int exp2, bool guard, bool sticky, int& outErrno) noexcept
{
    if (m == 0ULL)
        return 0.0F;
    const int e = exp2 + 63;
    if (e >= 128) {
        outErrno = kErrRangePositive;
        return __builtin_huge_valf();
    }
    uint32_t frac;
    int be;
    if (e >= -126) {
        // Normal: round directly to 24 significant bits.
        uint64_t rm;
        int re2;
        bigRound(m, exp2, guard, sticky, 24, rm, re2);
        be = re2 + 23 + 127;
        frac = static_cast<uint32_t>(rm & 0x7FFFFFULL);
    } else {
        const int sh = -149 - exp2; // ulp is 2^-149
        uint64_t f;
        if (sh > 64) {
            f = 0ULL; // Below half of the smallest subnormal.
        } else if (sh == 64) {
            f = (m > (1ULL << 63) || (m == (1ULL << 63) && (guard || sticky))) ? 1ULL : 0ULL;
        } else {
            const uint64_t kept = m >> sh;
            const uint64_t dropped = m & ((1ULL << sh) - 1ULL);
            const uint64_t half = 1ULL << (sh - 1);
            f = kept;
            if (dropped > half || (dropped == half && (guard || sticky || (kept & 1ULL) != 0ULL)))
                ++f;
        }
        if (f >= (1ULL << 23)) {
            be = 1;
            frac = 0;
        } else {
            be = 0;
            frac = static_cast<uint32_t>(f);
            if (frac == 0U)
                outErrno = kErrRangePositive;
        }
    }
    const uint32_t bits = (static_cast<uint32_t>(be) << 23U) | frac;
    float out;
    __builtin_memcpy(&out, &bits, sizeof(out));
    return out;
}

/// @brief Build a `long double` (x86 80-bit) from a 64-bit mantissa with guard/sticky.
/// @param m Mantissa with bit 63 set.
/// @param exp2 Binary exponent of the mantissa's least significant bit.
/// @param guard Round bit below the mantissa.
/// @param sticky Sticky bit: set when any bit below the guard is non-zero.
/// @param outErrno Output error status (`ERANGE` on overflow/underflow).
/// @return The `long double` value.
constexpr long double bigToLongDouble(uint64_t m, int exp2, bool guard, bool sticky,
    int& outErrno) noexcept
{
    if (m == 0ULL)
        return 0.0L;
    int e = exp2 + 63;
    if (e >= 16384) {
        outErrno = kErrRangePositive;
        return __builtin_huge_val() * 1.0L;
    }
    int be = e + 16383;
    if (be > 0) {
        // Normal: round to 64 significant bits using guard/sticky.
        if (guard && (sticky || (m & 1ULL) != 0ULL)) {
            ++m;
            if (m == 0ULL) {
                m = 1ULL << 63;
                ++e;
                be = e + 16383;
            }
        }
    } else {
        // Subnormal: ulp is 2^-16445; round to the subnormal grid.
        const int sh = -16445 - exp2;
        if (sh > 64) {
            m = 0ULL;
            be = 0;
            outErrno = kErrRangePositive;
        } else if (sh == 64) {
            m = (m > (1ULL << 63) || (m == (1ULL << 63) && (guard || sticky))) ? 1ULL : 0ULL;
            if (m == 0ULL)
                outErrno = kErrRangePositive;
            be = 0;
        } else {
            const uint64_t kept = m >> sh;
            const uint64_t dropped = m & ((1ULL << sh) - 1ULL);
            const uint64_t half = 1ULL << (sh - 1);
            m = kept;
            if (dropped > half || (dropped == half && (guard || sticky || (kept & 1ULL) != 0ULL)))
                ++m;
            if (m == 0ULL)
                outErrno = kErrRangePositive;
            be = 0;
        }
    }
    struct {
        uint64_t mantissa;
        uint16_t se;
        uint16_t pad;
    } rep { };
    rep.mantissa = m;
    rep.se = static_cast<uint16_t>(be);
    long double out;
    __builtin_memcpy(&out, &rep, sizeof(out));
    return out;
}

/// @brief Parse a floating-point string exactly, rounded to the precision of `T`.
/// @tparam T Result type (`double`, `float`, or `long double`).
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow/underflow).
/// @return Parsed value, correctly rounded.
template <typename T>
inline T strToFloatImpl(const char* nptr, char** endptr, int& outErrno) noexcept
{
    if (nptr == nullptr) {
        if (endptr != nullptr)
            *endptr = nullptr;
        return static_cast<T>(0);
    }

    const char* p = nptr;
    while (isSpace(static_cast<uint8_t>(*p)))
        ++p;

    bool negative = false;
    if (*p == '-') {
        negative = true;
        ++p;
    } else if (*p == '+') {
        ++p;
    }

    if (strNcaseCmp(p, "inf", 3U) == 0) {
        p += 3;
        if (strNcaseCmp(p, "inity", 5U) == 0)
            p += 5;
        if (endptr != nullptr)
            *endptr = const_cast<char*>(p);
        const T v = negative ? -static_cast<T>(__builtin_huge_val())
                             : static_cast<T>(__builtin_huge_val());
        return v;
    }
    if (strNcaseCmp(p, "nan", 3U) == 0) {
        p += 3;
        if (*p == '(') {
            const char* scan = p + 1;
            while (isAlnum(static_cast<uint8_t>(*scan)) || *scan == '_')
                ++scan;
            if (*scan == ')')
                p = scan + 1;
        }
        if (endptr != nullptr)
            *endptr = const_cast<char*>(p);
        const T v = negative ? -static_cast<T>(__builtin_nan("")) : static_cast<T>(__builtin_nan(""));
        return v;
    }

    // Finalize a 64-bit mantissa/exponent/guard/sticky into the result type.
    auto finish = [&](uint64_t m64, int exp2, bool guard, bool sticky) -> T {
        if constexpr (sizeof(T) == 4) {
            const float out = bigToFloat(m64, exp2, guard, sticky, outErrno);
            return static_cast<T>(negative ? -out : out);
        } else if constexpr (sizeof(T) == 16) {
            const long double out = bigToLongDouble(m64, exp2, guard, sticky, outErrno);
            return static_cast<T>(negative ? -out : out);
        } else {
            const double out = bigToDouble(m64, exp2, guard, sticky, outErrno);
            return static_cast<T>(negative ? -out : out);
        }
    };

    // Hexadecimal float: 0x<hdigits>[.<hdigits>][p<exp>]
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        const char* hexStart = p + 2;
        const char* q = hexStart;
        BigInt mant { };
        int fracHex = 0;
        bool any = false;
        bool tailSticky = false;
        while (isXdigit(static_cast<uint8_t>(*q))) {
            const int d = digitValue(*q, 16);
            if (bigBitLen(mant) < 3600U)
                bigMulAdd(mant, 16U, static_cast<uint32_t>(d));
            else if (d != 0)
                tailSticky = true;
            ++q;
            any = true;
        }
        if (*q == '.') {
            ++q;
            while (isXdigit(static_cast<uint8_t>(*q))) {
                const int d = digitValue(*q, 16);
                if (bigBitLen(mant) < 3600U) {
                    bigMulAdd(mant, 16U, static_cast<uint32_t>(d));
                    ++fracHex;
                } else if (d != 0) {
                    tailSticky = true;
                }
                ++q;
                any = true;
            }
        }
        if (!any) {
            // Not a hex float; parse as decimal "0" with endptr after '0'.
            if (endptr != nullptr)
                *endptr = const_cast<char*>(p + 1);
            return static_cast<T>(negative ? -0.0 : 0.0);
        }
        int pexp = 0;
        if (*q == 'p' || *q == 'P') {
            const char* expStart = q++;
            bool expNeg = false;
            if (*q == '-') {
                expNeg = true;
                ++q;
            } else if (*q == '+') {
                ++q;
            }
            if (isDigit(static_cast<uint8_t>(*q))) {
                while (isDigit(static_cast<uint8_t>(*q))) {
                    if (pexp < 100000)
                        pexp = pexp * 10 + (*q - '0');
                    ++q;
                }
                if (expNeg)
                    pexp = -pexp;
            } else {
                q = expStart;
            }
        }
        if (endptr != nullptr)
            *endptr = const_cast<char*>(q);
        if (bigIsZero(mant))
            return static_cast<T>(negative ? -0.0 : 0.0);
        uint64_t m64;
        int exp2;
        bool guard;
        bool sticky;
        bigExtract64(mant, m64, exp2, guard, sticky);
        sticky = sticky || tailSticky;
        // value = m64 * 2^(exp2 + pexp - 4*fracHex)
        exp2 += pexp - 4 * fracHex;
        return finish(m64, exp2, guard, sticky);
    }

    // Decimal: digits [. digits] [e exp]
    BigInt mant { };
    int fracDigits = 0;
    bool any = false;
    bool tailSticky = false;
    while (isDigit(static_cast<uint8_t>(*p))) {
        const int d = *p - '0';
        if (bigBitLen(mant) < 3600U)
            bigMulAdd(mant, 10U, static_cast<uint32_t>(d));
        else if (d != 0)
            tailSticky = true;
        ++p;
        any = true;
    }
    if (*p == '.') {
        ++p;
        while (isDigit(static_cast<uint8_t>(*p))) {
            const int d = *p - '0';
            if (bigBitLen(mant) < 3600U) {
                bigMulAdd(mant, 10U, static_cast<uint32_t>(d));
                ++fracDigits;
            } else if (d != 0) {
                // Dropped tail digits only affect the sticky bit.
                tailSticky = true;
            }
            ++p;
            any = true;
        }
    }
    if (!any) {
        if (endptr != nullptr)
            *endptr = const_cast<char*>(nptr);
        return static_cast<T>(0);
    }

    int expVal = 0;
    if (*p == 'e' || *p == 'E') {
        const char* expStart = p++;
        bool expNeg = false;
        if (*p == '-') {
            expNeg = true;
            ++p;
        } else if (*p == '+') {
            ++p;
        }
        if (isDigit(static_cast<uint8_t>(*p))) {
            while (isDigit(static_cast<uint8_t>(*p))) {
                if (expVal < 100000)
                    expVal = expVal * 10 + (*p - '0');
                ++p;
            }
            if (expNeg)
                expVal = -expVal;
        } else {
            p = expStart;
        }
    }
    if (endptr != nullptr)
        *endptr = const_cast<char*>(p);

    if (bigIsZero(mant))
        return static_cast<T>(negative ? -0.0 : 0.0);

    const int decExp = expVal - fracDigits;
    // Clamp extreme exponents before pow10 to keep the BigInt bounded.
    // 10^5200 overflows every supported type; 10^-5000 underflows to zero.
    if (decExp > 5200) {
        outErrno = kErrRangePositive;
        return static_cast<T>(negative ? -__builtin_huge_val() : __builtin_huge_val());
    }
    const size_t mantBits0 = bigBitLen(mant);
    if (decExp < -5000 - static_cast<int>(mantBits0)) {
        outErrno = kErrRangePositive;
        return static_cast<T>(negative ? -0.0 : 0.0);
    }
    if (decExp >= 0) {
        BigInt scaled { };
        const BigInt p10 = bigPow10(decExp);
        bigMul(scaled, mant, p10);
        uint64_t m64;
        int exp2;
        bool guard;
        bool sticky;
        bigExtract64(scaled, m64, exp2, guard, sticky);
        sticky = sticky || tailSticky;
        return finish(m64, exp2, guard, sticky);
    }

    // decExp < 0: value = mant / 10^k. Pre-scale mant by 2^s so the quotient
    // still carries a full 64-bit mantissa; the remainder becomes sticky.
    const int k = -decExp;
    const BigInt p10 = bigPow10(k);
    const size_t mbits = bigBitLen(mant);
    int s = 64 + 4 * k - static_cast<int>(mbits); // 10^k < 2^(4k)
    if (s < 0)
        s = 0;
    BigInt scaled { };
    scaled = mant;
    bigShl(scaled, static_cast<size_t>(s));
    BigInt quot { };
    BigInt rem { };
    bigDivMod(scaled, p10, quot, rem);
    if (bigIsZero(quot)) {
        // Deep underflow: value rounds to zero.
        outErrno = kErrRangePositive;
        return static_cast<T>(negative ? -0.0 : 0.0);
    }
    uint64_t m64;
    int exp2;
    bool guard;
    bool st2;
    const size_t qbits = bigBitLen(quot);
    bigExtract64(quot, m64, exp2, guard, st2);
    exp2 -= s;
    bool sticky = st2 || tailSticky;
    if (qbits <= 64U) {
        // The quotient fills the whole 64-bit window, so the remainder
        // supplies the guard bit (and possibly the sticky bit).
        BigInt rem2 { };
        rem2 = rem;
        bigShl(rem2, 1U);
        const int cmp = bigCmp(rem2, p10);
        guard = cmp >= 0;
        sticky = sticky || cmp > 0;
    } else {
        sticky = sticky || !bigIsZero(rem);
    }
    return finish(m64, exp2, guard, sticky);
}
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow or underflow).
/// @return Parsed `double` value, correctly rounded.
inline double strToDouble(const char* nptr, char** endptr, int& outErrno) noexcept
{
    return strToFloatImpl<double>(nptr, endptr, outErrno);
}

/// @brief Parse a `long double` floating-point number from `nptr` at 80-bit precision.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow or underflow).
/// @return Parsed `long double` value, correctly rounded.
inline long double strToLongDouble(const char* nptr, char** endptr, int& outErrno) noexcept
{
    return strToFloatImpl<long double>(nptr, endptr, outErrno);
}

/// @brief Parse a single-precision floating-point number from `nptr`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow or underflow).
/// @return Parsed `float` value, correctly rounded.
inline float strToFloat(const char* nptr, char** endptr, int& outErrno) noexcept
{
    return strToFloatImpl<float>(nptr, endptr, outErrno);
}

/// @brief Swap `elemSize` bytes between buffers `a` and `b`.
/// @param a First element pointer.
/// @param b Second element pointer.
/// @param elemSize Byte size of each element.
inline void swapBytes(uint8_t* a, uint8_t* b, size_t elemSize) noexcept
{
    if (a == b)
        return;
    for (size_t i = 0U; i < elemSize; ++i) {
        const uint8_t tmp = a[i];
        a[i] = b[i];
        b[i] = tmp;
    }
}

/// @brief Restore max-heap property rooted at `root` for `count` elements.
/// @param base Array base pointer.
/// @param root Root index.
/// @param count Heap element count.
/// @param elemSize Element byte size.
/// @param compar Comparison callback.
inline void siftDown(uint8_t* base, size_t root, size_t count, size_t elemSize,
    int (*compar)(const void*, const void*)) noexcept
{
    for (;;) {
        size_t child = root * 2U + 1U;
        if (child >= count)
            break;
        if (child + 1U < count && compar(base + child * elemSize, base + (child + 1U) * elemSize) < 0)
            ++child;
        if (compar(base + root * elemSize, base + child * elemSize) >= 0)
            break;
        swapBytes(base + root * elemSize, base + child * elemSize, elemSize);
        root = child;
    }
}

/// @brief Sort `nmemb` elements of `elemSize` bytes in-place using heapsort.
/// @param base Array base pointer.
/// @param nmemb Element count.
/// @param elemSize Element byte size.
/// @param compar Three-way comparison function.
inline void quickSort(
    void* base, size_t nmemb, size_t elemSize, int (*compar)(const void*, const void*)) noexcept
{
    if (base == nullptr || compar == nullptr || nmemb < 2U || elemSize == 0U)
        return;
    auto* bytes = static_cast<uint8_t*>(base);
    for (size_t start = nmemb / 2U; start > 0U; --start)
        siftDown(bytes, start - 1U, nmemb, elemSize, compar);
    for (size_t end = nmemb - 1U; end > 0U; --end) {
        swapBytes(bytes, bytes + end * elemSize, elemSize);
        siftDown(bytes, 0U, end, elemSize, compar);
    }
}

/// @brief Search a sorted array of `nmemb` elements for `key`.
/// @param key Key pointer passed as first argument to `compar`.
/// @param base Sorted array base pointer.
/// @param nmemb Element count.
/// @param elemSize Element byte size.
/// @param compar Three-way comparison function.
/// @return Matching element pointer, or `nullptr` when absent.
inline void* binarySearch(const void* key, const void* base, size_t nmemb, size_t elemSize,
    int (*compar)(const void*, const void*)) noexcept
{
    if (key == nullptr || base == nullptr || compar == nullptr || elemSize == 0U)
        return nullptr;
    const auto* bytes = static_cast<const uint8_t*>(base);
    size_t lo = 0U;
    size_t hi = nmemb;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2U;
        const uint8_t* elem = bytes + mid * elemSize;
        const int cmp = compar(key, elem);
        if (cmp == 0)
            return const_cast<uint8_t*>(elem);
        if (cmp < 0)
            hi = mid;
        else
            lo = mid + 1U;
    }
    return nullptr;
}

/// @brief Deterministic 64-bit linear congruential pseudo-random generator.
class PrngState {
public:
    /// @brief Reset the generator seed.
    /// @param s New seed value.
    void seed(unsigned int s) noexcept
    {
        state_ = (s == 0U) ? 1ULL : static_cast<uint64_t>(s);
    }

    /// @brief Generate the next non-negative 31-bit pseudo-random integer.
    /// @return Value in `[0, 2147483647]`.
    int next() noexcept
    {
        state_ = state_ * 6364136223846793005ULL + 1ULL;
        return static_cast<int>((state_ >> 33U) & 0x7FFFFFFFULL);
    }

private:
    /// @brief Internal 64-bit generator state.
    uint64_t state_ { 1ULL };
};

/// @brief Concept defining heap allocation operations for `EnvironmentTable`.
/// @tparam T Allocator wrapper type.
template <typename T>
concept EnvAllocator = requires(T alloc, void* ptr, size_t bytes) {
    { alloc.allocate(bytes) } -> victorios::types::SameAs<void*>;
    { alloc.deallocate(ptr) } -> victorios::types::SameAs<void>;
};

/// @brief Dynamic `NAME=VALUE` process environment table synchronized with `environ`.
/// @tparam Alloc Allocator satisfying `EnvAllocator`.
template <EnvAllocator Alloc>
class EnvironmentTable {
public:
    /// @brief Construct an `EnvironmentTable` using `alloc`.
    /// @param alloc Heap allocator backend.
    explicit EnvironmentTable(Alloc& alloc) noexcept
        : alloc_(alloc)
    {
    }

    /// @brief Import entries from an initial startup `envp` vector once.
    /// @param initialEnv Null-terminated startup environment array, or `nullptr`.
    void importInitial(char** initialEnv) noexcept
    {
        if (initialized_)
            return;
        initialized_ = true;
        if (!ensureCapacity(8U))
            return;
        entries_[0] = nullptr;
        count_ = 0U;
        if (initialEnv == nullptr)
            return;
        for (size_t i = 0U; initialEnv[i] != nullptr; ++i) {
            if (!ensureCapacity(count_ + 2U))
                return;
            entries_[count_] = initialEnv[i];
            owned_[count_] = false;
            ++count_;
            entries_[count_] = nullptr;
        }
    }

    /// @brief Look up environment variable `name`.
    /// @param name Variable name without `'='`.
    /// @return Value substring after `'='`, or `nullptr` when missing.
    const char* get(const char* name) const noexcept
    {
        if (name == nullptr || *name == '\0' || strChr(name, '=') != nullptr)
            return nullptr;
        const size_t nlen = strLen(name);
        for (size_t i = 0U; i < count_; ++i) {
            if (entries_[i] != nullptr && strNcmp(entries_[i], name, nlen) == 0 && entries_[i][nlen] == '=')
                return entries_[i] + nlen + 1U;
        }
        return nullptr;
    }

    /// @brief Insert or update `name=value` in the environment table.
    /// @param name Variable name without `'='`.
    /// @param value Variable value string.
    /// @param overwrite Non-zero to replace existing entries.
    /// @param outErrno Positive `errno` output on invalid input or `ENOMEM`.
    /// @return Zero on success, or `-1` on failure.
    int set(const char* name, const char* value, int overwrite, int& outErrno) noexcept
    {
        if (name == nullptr || *name == '\0' || strChr(name, '=') != nullptr || value == nullptr) {
            outErrno = kErrInvalPositive;
            return -1;
        }
        const size_t idx = findIndex(name);
        if (idx < count_ && overwrite == 0)
            return 0;

        const size_t nlen = strLen(name);
        const size_t vlen = strLen(value);
        auto* pair = static_cast<char*>(alloc_.allocate(nlen + 1U + vlen + 1U));
        if (pair == nullptr) {
            outErrno = kErrNomemPositive;
            return -1;
        }
        (void)memCpy(pair, name, nlen);
        pair[nlen] = '=';
        (void)memCpy(pair + nlen + 1U, value, vlen + 1U);

        if (idx < count_) {
            if (owned_[idx])
                alloc_.deallocate(entries_[idx]);
            entries_[idx] = pair;
            owned_[idx] = true;
            return 0;
        }
        if (!ensureCapacity(count_ + 2U)) {
            alloc_.deallocate(pair);
            outErrno = kErrNomemPositive;
            return -1;
        }
        entries_[count_] = pair;
        owned_[count_] = true;
        ++count_;
        entries_[count_] = nullptr;
        return 0;
    }

    /// @brief Remove all entries matching `name`.
    /// @param name Variable name without `'='`.
    /// @param outErrno Positive `errno` output on invalid name.
    /// @return Zero on success, or `-1` on failure.
    int unset(const char* name, int& outErrno) noexcept
    {
        if (name == nullptr || *name == '\0' || strChr(name, '=') != nullptr) {
            outErrno = kErrInvalPositive;
            return -1;
        }
        const size_t nlen = strLen(name);
        size_t i = 0U;
        while (i < count_) {
            if (entries_[i] != nullptr && strNcmp(entries_[i], name, nlen) == 0 && entries_[i][nlen] == '=') {
                if (owned_[i])
                    alloc_.deallocate(entries_[i]);
                for (size_t j = i; j + 1U < count_; ++j) {
                    entries_[j] = entries_[j + 1U];
                    owned_[j] = owned_[j + 1U];
                }
                --count_;
                entries_[count_] = nullptr;
            } else {
                ++i;
            }
        }
        return 0;
    }

    /// @brief Install caller-owned `NAME=VALUE` string directly or unset when `'='` is absent.
    /// @param entry Caller string pointer.
    /// @param outErrno Positive `errno` output on error.
    /// @return Zero on success, or `-1` on error.
    int put(char* entry, int& outErrno) noexcept
    {
        if (entry == nullptr) {
            outErrno = kErrInvalPositive;
            return -1;
        }
        const char* eq = strChr(entry, '=');
        if (eq == nullptr)
            return unset(entry, outErrno);
        const size_t nlen = static_cast<size_t>(eq - entry);
        size_t idx = count_;
        for (size_t i = 0U; i < count_; ++i) {
            if (entries_[i] != nullptr && strNcmp(entries_[i], entry, nlen) == 0 && entries_[i][nlen] == '=') {
                idx = i;
                break;
            }
        }
        if (idx < count_) {
            if (owned_[idx])
                alloc_.deallocate(entries_[idx]);
            entries_[idx] = entry;
            owned_[idx] = false;
            return 0;
        }
        if (!ensureCapacity(count_ + 2U)) {
            outErrno = kErrNomemPositive;
            return -1;
        }
        entries_[count_] = entry;
        owned_[count_] = false;
        ++count_;
        entries_[count_] = nullptr;
        return 0;
    }

    /// @brief Remove all environment entries and keep a valid null-terminated empty array.
    /// @return Zero on success, or `-1` on allocation failure.
    int clear() noexcept
    {
        initialized_ = true;
        for (size_t i = 0U; i < count_; ++i) {
            if (owned_[i])
                alloc_.deallocate(entries_[i]);
            entries_[i] = nullptr;
            owned_[i] = false;
        }
        count_ = 0U;
        if (!ensureCapacity(2U))
            return -1;
        entries_[0] = nullptr;
        return 0;
    }

    /// @brief Return the null-terminated `environ` vector pointer.
    /// @return Array pointer, never null once initialized.
    char** data() noexcept
    {
        return entries_;
    }

private:
    /// @brief Locate the zero-based index of `name`, or return `count_`.
    /// @param name Environment variable name without `'='`.
    /// @return Matching slot index, or `count_` when absent.
    size_t findIndex(const char* name) const noexcept
    {
        const size_t nlen = strLen(name);
        for (size_t i = 0U; i < count_; ++i) {
            if (entries_[i] != nullptr && strNcmp(entries_[i], name, nlen) == 0 && entries_[i][nlen] == '=')
                return i;
        }
        return count_;
    }

    /// @brief Grow `entries_` and `owned_` to hold at least `needed` slots.
    /// @param needed Minimum slot capacity required.
    /// @return True when capacity meets `needed`.
    bool ensureCapacity(size_t needed) noexcept
    {
        if (needed <= cap_)
            return true;
        const size_t newCap = cap_ == 0U ? 16U : (cap_ * 2U < needed ? needed : cap_ * 2U);
        auto* nextEntries = static_cast<char**>(alloc_.allocate(newCap * sizeof(char*)));
        auto* nextOwned = static_cast<bool*>(alloc_.allocate(newCap * sizeof(bool)));
        if (nextEntries == nullptr || nextOwned == nullptr) {
            if (nextEntries != nullptr)
                alloc_.deallocate(nextEntries);
            if (nextOwned != nullptr)
                alloc_.deallocate(nextOwned);
            return false;
        }
        for (size_t i = 0U; i < count_; ++i) {
            nextEntries[i] = entries_[i];
            nextOwned[i] = owned_[i];
        }
        nextEntries[count_] = nullptr;
        if (entries_ != nullptr)
            alloc_.deallocate(entries_);
        if (owned_ != nullptr)
            alloc_.deallocate(owned_);
        entries_ = nextEntries;
        owned_ = nextOwned;
        cap_ = newCap;
        return true;
    }

    /// @brief Allocator backend for table vectors and copied strings.
    Alloc& alloc_;
    /// @brief Null-terminated vector of `NAME=VALUE` entries.
    char** entries_ { nullptr };
    /// @brief Ownership flags matching `entries_`.
    bool* owned_ { nullptr };
    /// @brief Active entry count excluding the trailing null sentinel.
    size_t count_ { 0U };
    /// @brief Allocated slot capacity of `entries_` and `owned_`.
    size_t cap_ { 0U };
    /// @brief True once `importInitial` or `clear` initialized the table.
    bool initialized_ { false };
};

/// @brief Compute `nmemb * size` without unsigned overflow.
/// @param nmemb Element count.
/// @param size Byte size per element.
/// @param out Output receiving the product when valid.
/// @return True on success, or false when multiplication overflows `size_t`.
constexpr bool checkedMulSize(size_t nmemb, size_t size, size_t& out) noexcept
{
    if (size != 0U && nmemb > SIZE_MAX / size)
        return false;
    out = nmemb * size;
    return true;
}

/// @brief Re-entrant in-place sort passing caller context `arg` to `compar`.
/// @param base Pointer to contiguous array storage.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @param compar Comparison callback returning negative, zero, or positive.
/// @param arg Opaque caller context pointer forwarded to `compar`.
inline void quickSortWithArg(void* base, size_t nmemb, size_t size,
    int (*compar)(const void*, const void*, void*), void* arg) noexcept
{
    if (base == nullptr || compar == nullptr || nmemb < 2U || size == 0U)
        return;
    auto* bytes = static_cast<uint8_t*>(base);
    auto swapElem = [size](uint8_t* a, uint8_t* b) noexcept {
        if (a == b)
            return;
        for (size_t i = 0U; i < size; ++i) {
            const uint8_t tmp = a[i];
            a[i] = b[i];
            b[i] = tmp;
        }
    };
    for (size_t i = 1U; i < nmemb; ++i) {
        size_t j = i;
        while (j > 0U && compar(bytes + (j - 1U) * size, bytes + j * size, arg) > 0) {
            swapElem(bytes + (j - 1U) * size, bytes + j * size);
            --j;
        }
    }
}

} // namespace victorios::libc
