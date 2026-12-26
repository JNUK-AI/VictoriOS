#pragma once

#include "victorios/libc/SortSearchOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding exact decimal and hexadecimal floating-point parsers.
namespace victorios::libc {

/// @brief Divide a big integer by a small divisor in place; returns the remainder.
/// @param a Dividend (becomes the quotient).
/// @param d Divisor (must be non-zero).
/// @return Remainder of the division. @satisfies POSIX-2024-C17-002-04
constexpr uint64_t bigDivSmall(BigInt& a, uint64_t d) noexcept
{
    uint64_t rem = 0ULL;
    for (size_t i = a.len; i > 0U; --i) {
        const size_t idx   = i - 1U;
        const uint64_t cur = (rem << 32U) | a.limb[idx];
        a.limb[idx]        = static_cast<uint32_t>(cur / d);
        rem                = cur % d;
    }
    while ((a.len > 0U) && (a.limb[a.len - 1U] == 0U))
        --a.len;
    return rem;
}

/// @brief Add a small value to a big integer, in place.
/// @param a Big integer accumulator.
/// @param add Small addend. @satisfies POSIX-2024-C17-002-04
constexpr void bigAddSmall(BigInt& a, uint64_t add) noexcept
{
    uint64_t carry = add;
    for (size_t i = 0U; (i < a.len) && (carry != 0ULL); ++i) {
        const uint64_t cur = static_cast<uint64_t>(a.limb[i]) + carry;
        a.limb[i]          = static_cast<uint32_t>(cur & 0xFFFFFFFFULL);
        carry              = cur >> 32U;
    }
    while ((carry != 0ULL) && (a.len < kBigLimbs)) {
        a.limb[a.len++] = static_cast<uint32_t>(carry & 0xFFFFFFFFULL);
        carry >>= 32U;
    }
}

/// @brief Round `num / den` to the nearest integer, ties to even.
/// @param num Numerator (non-negative).
/// @param den Denominator (positive).
/// @param out Output quotient, rounded. @satisfies POSIX-2024-C17-002-04
constexpr void bigRoundDiv(const BigInt& num, const BigInt& den, BigInt& out) noexcept
{
    BigInt rem {};
    bigDivMod(num, den, out, rem);
    BigInt rem2 {};
    rem2 = rem;
    bigShl(rem2, 1U);
    const int cmp = bigCmp(rem2, den);
    if ((cmp > 0) || ((cmp == 0) && (out.len > 0U) && ((out.limb[0] & 1U) != 0U)))
        bigAddSmall(out, 1ULL);
}

/// @brief Set a big integer from a 64-bit value.
/// @param a Output big integer.
/// @param v 64-bit value. @satisfies POSIX-2024-C17-002-04
constexpr void bigFromU64(BigInt& a, uint64_t v) noexcept
{
    a = BigInt {};
    if (v == 0ULL)
        return;
    a.limb[0] = static_cast<uint32_t>(v & 0xFFFFFFFFULL);
    a.limb[1] = static_cast<uint32_t>(v >> 32U);
    a.len     = (a.limb[1] != 0U) ? 2U : 1U;
}

/// @brief Decompose a finite `double` into `m * 2^e` with integer `m`.
/// @param v Finite `double` value.
/// @param m Output integer mantissa.
/// @param e Output binary exponent. @satisfies POSIX-2024-C17-002-04
constexpr void decomposeDouble(double v, uint64_t& m, int& e) noexcept
{
    uint64_t bits = 0ULL;
    __builtin_memcpy(&bits, &v, sizeof(bits));
    const int be        = static_cast<int>((bits >> 52U) & 0x7FFULL);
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
/// @param out Output rounded big integer. @satisfies POSIX-2024-C17-002-04
constexpr void bigDoubleScaled(double val, int shift10, BigInt& out) noexcept
{
    uint64_t m = 0ULL;
    int e      = 0;
    decomposeDouble(val, m, e);
    BigInt num {};
    bigFromU64(num, m);
    BigInt den {};
    bigFromU64(den, 1ULL);
    if (e >= 0)
        bigShl(num, static_cast<size_t>(e));
    else
        bigShl(den, static_cast<size_t>(-e));
    if (shift10 >= 0) {
        const BigInt p10 = bigPow10(shift10);
        BigInt t {};
        bigMul(t, num, p10);
        num = t;
    } else {
        const BigInt p10 = bigPow10(-shift10);
        BigInt t {};
        bigMul(t, den, p10);
        den = t;
    }
    bigRoundDiv(num, den, out);
}

/// @brief Normalised 64-bit mantissa with binary exponent, guard, and sticky bits. @satisfies POSIX-2024-C17-002-04
struct BigFloat64 {
    /// @brief 64-bit mantissa with bit 63 set when non-zero.
    uint64_t mant { 0ULL };
    /// @brief Binary exponent of the least significant bit of `mant`.
    int exp2 { 0 };
    /// @brief Round bit immediately below bit 0 of `mant`.
    bool guard { false };
    /// @brief Sticky bit indicating any non-zero bit below `guard`.
    bool sticky { false };
};

/// @brief Internal exact big-float rounding and parsing helpers for `StdlibOps.hpp`.
namespace detail {

/// @brief Test whether `m * 2^e >= 10^k` using exact `BigInt` arithmetic.
/// @param m Positive binary mantissa.
/// @param e Binary exponent.
/// @param k Decimal exponent to compare against.
/// @return True when `m * 2^e >= 10^k`. @satisfies POSIX-2024-C17-002-04
constexpr bool doubleGeqPow10(uint64_t m, int e, int k) noexcept
{
    BigInt num {};
    bigFromU64(num, m);
    const BigInt p10 = k >= 0 ? bigPow10(k) : bigPow10(0);
    if (e >= 0) {
        bigShl(num, static_cast<size_t>(e));
        if (k < 0) {
            BigInt den {};
            bigFromU64(den, 1ULL);
            bigShl(den, static_cast<size_t>(-k));
            return bigCmp(num, den) >= 0;
        }
        return bigCmp(num, p10) >= 0;
    }
    if (k < 0) {
        BigInt lhs {};
        bigMul(lhs, num, bigPow10(-k));
        BigInt rhs {};
        bigFromU64(rhs, 1ULL);
        bigShl(rhs, static_cast<size_t>(-e));
        return bigCmp(lhs, rhs) >= 0;
    }
    BigInt rhs = p10;
    bigShl(rhs, static_cast<size_t>(-e));
    return bigCmp(num, rhs) >= 0;
}

/// @brief Extract the 64-bit window `[drop, drop + 64)` from `a`.
/// @param a Source big integer.
/// @param drop Lowest bit index to keep.
/// @return Extracted 64-bit mantissa. @satisfies POSIX-2024-C17-002-04
constexpr uint64_t bigExtractWindow64(const BigInt& a, size_t drop) noexcept
{
    uint64_t m = 0ULL;
    for (size_t i = 0U; i < a.len; ++i) {
        const uint64_t v    = a.limb[i];
        const size_t srcBit = 32U * i;
        if ((v == 0U) || (srcBit + 32U <= drop) || (srcBit >= drop + 64U))
            continue;
        const size_t lo      = srcBit > drop ? srcBit : drop;
        const size_t hi      = (srcBit + 32U < drop + 64U) ? srcBit + 32U : drop + 64U;
        const unsigned inLo  = static_cast<unsigned>(lo - srcBit);
        const unsigned width = static_cast<unsigned>(hi - lo);
        const uint64_t mask  = (width >= 32U) ? 0xFFFFFFFFULL : ((1ULL << width) - 1ULL);
        m |= ((v >> inLo) & mask) << (lo - drop);
    }
    return m;
}

/// @brief Test whether any bit strictly below `belowBit` is set in `a`.
/// @param a Source big integer.
/// @param belowBit Exclusive upper bit bound.
/// @return True when any lower bit is non-zero. @satisfies POSIX-2024-C17-002-04
constexpr bool bigHasStickyBits(const BigInt& a, size_t belowBit) noexcept
{
    for (size_t i = 0U; i < a.len; ++i) {
        const size_t srcBit = 32U * i;
        if (srcBit >= belowBit)
            break;
        const unsigned n    = (belowBit - srcBit < 32U) ? static_cast<unsigned>(belowBit - srcBit) : 32U;
        const uint32_t mask = (n >= 32U) ? 0xFFFFFFFFU : ((1U << n) - 1U);
        if ((a.limb[i] & mask) != 0U)
            return true;
    }
    return false;
}

/// @brief Shift a 64-bit mantissa right by `sh` bits and round to nearest-even.
/// @param bf Input big-float with bit 63 set.
/// @param sh Positive right-shift count.
/// @return Rounded subnormal significand. @satisfies POSIX-2024-C17-002-06
constexpr uint64_t roundSubnormalShift(const BigFloat64& bf, int sh) noexcept
{
    if (sh > 64)
        return 0ULL;
    if (sh == 64)
        return ((bf.mant > (1ULL << 63U)) || ((bf.mant == (1ULL << 63U)) && (bf.guard || bf.sticky))) ? 1ULL : 0ULL;
    const uint64_t kept    = bf.mant >> static_cast<unsigned int>(sh);
    const uint64_t dropped = bf.mant & ((1ULL << static_cast<unsigned int>(sh)) - 1ULL);
    const uint64_t half    = 1ULL << static_cast<unsigned int>((sh - 1));

    const bool roundUp = (dropped > half) || ((dropped == half) && (bf.guard || bf.sticky || ((kept & 1ULL) != 0ULL)));
    return kept + (roundUp ? 1ULL : 0ULL);
}

/// @brief Parse an optional signed decimal exponent after `markerLower`/`markerUpper`.
/// @param p Cursor into input string; advanced only when valid digits follow.
/// @param markerLower Lowercase exponent marker (`e` or `p`).
/// @param markerUpper Uppercase exponent marker (`E` or `P`).
/// @return Parsed signed exponent, or `0` when absent. @satisfies POSIX-2024-C17-002-06
inline int parseFloatExponent(const char*& p, char markerLower, char markerUpper) noexcept
{
    if ((*p != markerLower) && (*p != markerUpper))
        return 0;
    const char* expStart = p++;
    bool expNeg          = false;
    if (*p == '-') {
        expNeg = true;
        ++p;
    } else if (*p == '+') {
        ++p;
    }
    // else: intentionally unhandled
    if (!(isDigit(static_cast<uint8_t>(*p)) != 0)) {
        p = expStart;
        return 0;
    }
    int expVal = 0;
    while ((isDigit(static_cast<uint8_t>(*p)) != 0)) {
        if (expVal < 100000)
            expVal = expVal * 10 + (*p - '0');
        ++p;
    }
    return expNeg ? -expVal : expVal;
}

/// @brief Parse optional `inf`, `infinity`, or `nan(...)` floating-point token.
/// @tparam T Result floating-point type.
/// @param p Cursor positioned after optional sign.
/// @param negative True when a leading `-` sign was seen.
/// @param endptr Optional end-pointer output.
/// @param out Output value when matched.
/// @return True when a special token was parsed. @satisfies POSIX-2024-C17-002-06
template <typename T> inline bool parseFloatSpecial(const char*& p, bool negative, char** endptr, T& out) noexcept
{
    if (strNcaseCmp(p, "inf", 3U) == 0) {
        p += 3;
        if (strNcaseCmp(p, "inity", 5U) == 0)
            p += 5;
        setEndPtr(endptr, p);
        out = negative ? -static_cast<T>(__builtin_huge_val()) : static_cast<T>(__builtin_huge_val());
        return true;
    }
    if (strNcaseCmp(p, "nan", 3U) == 0) {
        p += 3;
        if (*p == '(') {
            const char* scan = p + 1;
            while ((isAlnum(static_cast<uint8_t>(*scan)) != 0) || (*scan == '_'))
                ++scan;
            if (*scan == ')')
                p = scan + 1;
        }
        setEndPtr(endptr, p);
        out = negative ? -static_cast<T>(__builtin_nan("")) : static_cast<T>(__builtin_nan(""));
        return true;
    }
    return false;
}

/// @brief Parse integer and fractional hexadecimal digits into `mant`.
/// @param q Cursor positioned after `0x`.
/// @param mant Output big-integer mantissa.
/// @param fracHex Output count of kept fractional hex digits.
/// @param tailSticky Output true when any dropped tail digit was non-zero.
/// @return True when at least one hex digit was parsed. @satisfies POSIX-2024-C17-002-06
inline bool parseHexFloatMantissa(const char*& q, BigInt& mant, int& fracHex, bool& tailSticky) noexcept
{
    bool any = false;
    while ((isXdigit(static_cast<uint8_t>(*q)) != 0)) {
        const int d = digitValue(*q++, 16);
        if (bigBitLen(mant) < 3600U)
            bigMulAdd(mant, 16U, static_cast<uint32_t>(d));
        else if (d != 0)
            tailSticky = true;
        any = true;
    }
    if (*q == '.') {
        ++q;
        while ((isXdigit(static_cast<uint8_t>(*q)) != 0)) {
            const int d = digitValue(*q++, 16);
            if (bigBitLen(mant) < 3600U) {
                bigMulAdd(mant, 16U, static_cast<uint32_t>(d));
                ++fracHex;
            } else if (d != 0) {
                tailSticky = true;
            }
            // else: intentionally unhandled
            any = true;
        }
    }
    return any;
}

/// @brief Parse integer and fractional decimal digits into `mant`.
/// @param p Cursor positioned at first digit or `.`.
/// @param mant Output big-integer mantissa.
/// @param fracDigits Output count of kept fractional digits.
/// @param tailSticky Output true when any dropped tail digit was non-zero.
/// @return True when at least one decimal digit was parsed. @satisfies POSIX-2024-C17-002-06
inline bool parseDecFloatMantissa(const char*& p, BigInt& mant, int& fracDigits, bool& tailSticky) noexcept
{
    bool any = false;
    while ((isDigit(static_cast<uint8_t>(*p)) != 0)) {
        const int d = *p++ - '0';
        if (bigBitLen(mant) < 3600U)
            bigMulAdd(mant, 10U, static_cast<uint32_t>(d));
        else if (d != 0)
            tailSticky = true;
        any = true;
    }
    if (*p == '.') {
        ++p;
        while ((isDigit(static_cast<uint8_t>(*p)) != 0)) {
            const int d = *p++ - '0';
            if (bigBitLen(mant) < 3600U) {
                bigMulAdd(mant, 10U, static_cast<uint32_t>(d));
                ++fracDigits;
            } else if (d != 0) {
                tailSticky = true;
            }
            // else: intentionally unhandled
            any = true;
        }
    }
    return any;
}

} // namespace detail

/// @brief Exact decimal exponent (`floor(log10(val))`) of a positive finite `double`.
/// @param val Positive finite `double`.
/// @return Decimal exponent such that `10^e <= val < 10^(e+1)`. @satisfies POSIX-2024-C17-002-06
constexpr int decExpOfDouble(double val) noexcept
{
    uint64_t m = 0ULL;
    int e      = 0;
    decomposeDouble(val, m, e);
    int est = static_cast<int>((static_cast<double>(e + 53)) * 0.30102999566398120);
    while (detail::doubleGeqPow10(m, e, est + 1))
        ++est;
    while (!detail::doubleGeqPow10(m, e, est))
        --est;
    return est;
}

/// @brief Write the decimal digits of a big integer, most significant first.
/// @param a Big integer.
/// @param buf Output buffer (at least 19 digits per 64 bits of input).
/// @return Number of digits written (`0` for zero, writes nothing). @satisfies POSIX-2024-C17-002-06
constexpr int bigToDecStr(const BigInt& a, char* buf) noexcept
{
    if (bigIsZero(a))
        return 0;
    BigInt t {};
    t = a;
    char tmp[3600];
    int n = 0;
    while (!bigIsZero(t)) {
        const uint64_t r = bigDivSmall(t, 10ULL);
        tmp[n++]         = static_cast<char>(static_cast<unsigned long>('0') + r);
    }
    for (int i = 0; i < n; ++i)
        buf[i] = tmp[n - 1 - i];
    return n;
}

/// @brief Extract the top 64 bits of a big integer plus guard and sticky bits.
/// @param a Big integer (non-zero).
/// @return Populated `BigFloat64` with bit 63 set in `mant`. @satisfies POSIX-2024-C17-002-06
constexpr BigFloat64 bigExtract64(const BigInt& a) noexcept
{
    const size_t bits = bigBitLen(a);
    BigFloat64 bf {};
    if (bits <= 64U) {
        uint64_t m = 0ULL;
        for (size_t i = 0U; i < a.len; ++i)
            m |= static_cast<uint64_t>(a.limb[i]) << (32U * i);
        bf.mant = m << (64U - bits);
        bf.exp2 = static_cast<int>(bits) - 64;
        return bf;
    }
    const size_t drop   = bits - 64U;
    bf.mant             = detail::bigExtractWindow64(a, drop);
    bf.exp2             = static_cast<int>(drop);
    const size_t gLimb  = (drop - 1U) / 32U;
    const unsigned gBit = static_cast<unsigned>((drop - 1U) % 32U);
    bf.guard            = ((a.limb[gLimb] >> gBit) & 1U) != 0U;
    bf.sticky           = detail::bigHasStickyBits(a, drop - 1U);
    return bf;
}

/// @brief Round a 64-bit mantissa (top bit set) with guard/sticky to `keepBits` bits.
/// @param bf Input normalised big-float.
/// @param keepBits Number of bits to keep.
/// @param outMant Rounded mantissa.
/// @param outExp2 Adjusted exponent. @satisfies POSIX-2024-C17-002-06
constexpr void bigRound(const BigFloat64& bf, int keepBits, uint64_t& outMant, int& outExp2) noexcept
{
    if (keepBits >= 64) {
        uint64_t r = bf.mant;
        int exp2   = bf.exp2;
        if (bf.guard && (bf.sticky || ((r & 1ULL) != 0ULL))) {
            if (r == UINT64_MAX) {
                r = 1ULL << 63U;
                ++exp2;
            } else {
                ++r;
            }
        }
        outMant = r;
        outExp2 = exp2;
        return;
    }
    const int drop         = 64 - keepBits;
    const uint64_t kept    = bf.mant >> static_cast<unsigned int>(drop);
    const uint64_t dropped = bf.mant & ((1ULL << static_cast<unsigned int>(drop)) - 1ULL);
    const uint64_t half    = 1ULL << static_cast<unsigned int>((drop - 1));
    uint64_t result        = kept;
    if ((dropped > half) || ((dropped == half) && (bf.guard || bf.sticky || ((kept & 1ULL) != 0ULL))))
        ++result;
    if (result == (1ULL << static_cast<unsigned int>(keepBits))) {
        outMant = 1ULL << static_cast<unsigned int>((keepBits - 1));
        outExp2 = bf.exp2 + drop + 1;
        return;
    }
    outMant = result;
    outExp2 = bf.exp2 + drop;
}

/// @brief Build a `double` from a `BigFloat64`, correctly rounded.
/// @param bf Normalised 64-bit mantissa with guard and sticky bits.
/// @param outErrno Output error status (`ERANGE` on overflow/underflow).
/// @return The `double` value (0 or infinity at the extremes). @satisfies POSIX-2024-C17-002-06
constexpr double bigToDouble(const BigFloat64& bf, int& outErrno) noexcept
{
    if (bf.mant == 0ULL)
        return 0.0;
    const int e = bf.exp2 + 63;
    if (e >= 1024) {
        outErrno = kErrRangePositive;
        return __builtin_huge_val();
    }
    uint64_t frac = 0ULL;
    int be        = 0;
    if (e >= -1022) {
        uint64_t rm = 0ULL;
        int re2     = 0;
        bigRound(bf, 53, rm, re2);
        be   = re2 + 52 + 1023;
        frac = rm & 0xFFFFFFFFFFFFFULL;
    } else {
        frac = detail::roundSubnormalShift(bf, -1074 - bf.exp2);
        if (frac >= (1ULL << 52U)) {
            be   = 1;
            frac = 0ULL;
        } else if (frac == 0ULL) {
            outErrno = kErrRangePositive;
        }
        // else: intentionally unhandled
    }
    const uint64_t bits = (static_cast<uint64_t>(be) << 52U) | frac;
    double out          = 0.0;
    __builtin_memcpy(&out, &bits, sizeof(out));
    return out;
}

/// @brief Build a `float` from a `BigFloat64`, correctly rounded.
/// @param bf Normalised 64-bit mantissa with guard and sticky bits.
/// @param outErrno Output error status (`ERANGE` on overflow/underflow).
/// @return The `float` value (0 or infinity at the extremes). @satisfies POSIX-2024-C17-002-07
constexpr float bigToFloat(const BigFloat64& bf, int& outErrno) noexcept
{
    if (bf.mant == 0ULL)
        return 0.0F;
    const int e = bf.exp2 + 63;
    if (e >= 128) {
        outErrno = kErrRangePositive;
        return __builtin_huge_valf();
    }
    uint32_t frac = 0U;
    int be        = 0;
    if (e >= -126) {
        uint64_t rm = 0ULL;
        int re2     = 0;
        bigRound(bf, 24, rm, re2);
        be   = re2 + 23 + 127;
        frac = static_cast<uint32_t>(rm & 0x7FFFFFULL);
    } else {
        const uint64_t f = detail::roundSubnormalShift(bf, -149 - bf.exp2);
        if (f >= (1ULL << 23U)) {
            be = 1;
        } else {
            frac = static_cast<uint32_t>(f);
            if (frac == 0U)
                outErrno = kErrRangePositive;
        }
    }
    const uint32_t bits = (static_cast<uint32_t>(be) << 23U) | frac;
    float out           = 0.0F;
    __builtin_memcpy(&out, &bits, sizeof(out));
    return out;
}

/// @brief Build a `long double` (x86 80-bit) from a `BigFloat64`.
/// @param bf Normalised 64-bit mantissa with guard and sticky bits.
/// @param outErrno Output error status (`ERANGE` on overflow/underflow).
/// @return The `long double` value. @satisfies POSIX-2024-C17-002-07
constexpr long double bigToLongDouble(const BigFloat64& bf, int& outErrno) noexcept
{
    if (bf.mant == 0ULL)
        return 0.0L;
    int e = bf.exp2 + 63;
    if (e >= 16384) {
        outErrno = kErrRangePositive;
        return __builtin_huge_val() * 1.0L;
    }
    uint64_t m = bf.mant;
    int be     = e + 16383;
    if (be > 0) {
        uint64_t rm = 0ULL;
        int re2     = 0;
        bigRound(bf, 64, rm, re2);
        m  = rm;
        be = re2 + 63 + 16383;
    } else {
        m  = detail::roundSubnormalShift(bf, -16445 - bf.exp2);
        be = 0;
        if (m == 0ULL)
            outErrno = kErrRangePositive;
    }
    struct {
        uint64_t mantissa;
        uint16_t se;
        uint16_t pad;
    } rep {};
    rep.mantissa    = m;
    rep.se          = static_cast<uint16_t>(be);
    long double out = 0.0L;
    __builtin_memcpy(&out, &rep, sizeof(out));
    return out;
}

/// @brief Internal float-conversion finalisation helpers for `strToFloatImpl`.
namespace detail {

/// @brief Convert a `BigFloat64` with sign to the target floating-point type `T`.
/// @tparam T Target floating-point type (`float`, `double`, or `long double`).
/// @param bf Normalised big-float value.
/// @param negative True to negate the result.
/// @param outErrno Output error status on overflow/underflow.
/// @return Rounded floating-point value. @satisfies POSIX-2024-C17-002-07
template <typename T> inline T finishBigFloat(const BigFloat64& bf, bool negative, int& outErrno) noexcept
{
    if constexpr (sizeof(T) == 4) {
        const float out = bigToFloat(bf, outErrno);
        return static_cast<T>(negative ? -out : out);
    } else if constexpr (sizeof(T) == 16) {
        const long double out = bigToLongDouble(bf, outErrno);
        return static_cast<T>(negative ? -out : out);
    } else {
        const double out = bigToDouble(bf, outErrno);
        return static_cast<T>(negative ? -out : out);
    }
}

/// @brief Parse a hexadecimal floating-point literal starting at `0x`/`0X`.
/// @tparam T Target floating-point type.
/// @param p Cursor positioned at `0`.
/// @param negative True when a leading `-` sign was parsed.
/// @param endptr Optional end-pointer output.
/// @param outErrno Output error status on overflow/underflow.
/// @return Rounded floating-point value. @satisfies POSIX-2024-C17-002-07
template <typename T> inline T parseHexFloat(const char* p, bool negative, char** endptr, int& outErrno) noexcept
{
    const char* q = p + 2;
    BigInt mant {};
    int fracHex     = 0;
    bool tailSticky = false;
    if (!parseHexFloatMantissa(q, mant, fracHex, tailSticky)) {
        setEndPtr(endptr, p + 1);
        return static_cast<T>(negative ? -0.0 : 0.0);
    }
    const int pexp = parseFloatExponent(q, 'p', 'P');
    setEndPtr(endptr, q);
    if (bigIsZero(mant))
        return static_cast<T>(negative ? -0.0 : 0.0);
    BigFloat64 bf = bigExtract64(mant);
    bf.sticky     = bf.sticky || tailSticky;
    bf.exp2 += pexp - 4 * fracHex;
    return finishBigFloat<T>(bf, negative, outErrno);
}

/// @brief Scale `mant / 10^k` (`k > 0`) into a normalised `BigFloat64`.
/// @param mant Positive decimal mantissa.
/// @param k Positive power of ten divisor exponent.
/// @param tailSticky True when dropped decimal digits were non-zero.
/// @param outBf Output normalised big-float.
/// @return False on deep underflow to zero. @satisfies POSIX-2024-C17-002-07
inline bool scaleNegDecExp(const BigInt& mant, int k, bool tailSticky, BigFloat64& outBf) noexcept
{
    const BigInt p10 = bigPow10(k);
    int s            = 64 + 4 * k - static_cast<int>(bigBitLen(mant));
    if (s < 0)
        s = 0;
    BigInt scaled = mant;
    bigShl(scaled, static_cast<size_t>(s));
    BigInt quot {};
    BigInt rem {};
    bigDivMod(scaled, p10, quot, rem);
    if (bigIsZero(quot))
        return false;
    const size_t qbits = bigBitLen(quot);
    outBf              = bigExtract64(quot);
    outBf.exp2 -= s;
    outBf.sticky = outBf.sticky || tailSticky;
    if (qbits <= 64U) {
        BigInt rem2 = rem;
        bigShl(rem2, 1U);
        const int cmp = bigCmp(rem2, p10);
        outBf.guard   = cmp >= 0;
        outBf.sticky  = outBf.sticky || (cmp > 0);
    } else {
        outBf.sticky = outBf.sticky || !bigIsZero(rem);
    }
    return true;
}

/// @brief Scale decimal `mant * 10^decExp` and round to type `T`.
/// @tparam T Target floating-point type.
/// @param mant Positive decimal mantissa.
/// @param decExp Signed base-10 exponent.
/// @param tailSticky True when dropped decimal digits were non-zero.
/// @param negative True when a leading `-` sign was parsed.
/// @param outErrno Output error status on overflow/underflow.
/// @return Rounded floating-point value. @satisfies POSIX-2024-C17-002-07
template <typename T>
inline T finishDecimalFloat(const BigInt& mant, int decExp, bool tailSticky, bool negative, int& outErrno) noexcept
{
    if (decExp > 5200) {
        outErrno = kErrRangePositive;
        return static_cast<T>(negative ? -__builtin_huge_val() : __builtin_huge_val());
    }
    if (decExp < -5000 - static_cast<int>(bigBitLen(mant))) {
        outErrno = kErrRangePositive;
        return static_cast<T>(negative ? -0.0 : 0.0);
    }
    if (decExp >= 0) {
        BigInt scaled {};
        bigMul(scaled, mant, bigPow10(decExp));
        BigFloat64 bf = bigExtract64(scaled);
        bf.sticky     = bf.sticky || tailSticky;
        return finishBigFloat<T>(bf, negative, outErrno);
    }
    BigFloat64 bf {};
    if (!scaleNegDecExp(mant, -decExp, tailSticky, bf)) {
        outErrno = kErrRangePositive;
        return static_cast<T>(negative ? -0.0 : 0.0);
    }
    return finishBigFloat<T>(bf, negative, outErrno);
}

/// @brief Skip leading whitespace and parse an optional `+`/`-` sign.
/// @param p Cursor advanced past whitespace and sign.
/// @return True when a leading `-` sign was parsed. @satisfies POSIX-2024-C17-002-07
inline bool parseFloatSign(const char*& p) noexcept
{
    while ((isSpace(static_cast<uint8_t>(*p)) != 0))
        ++p;
    if (*p == '-') {
        ++p;
        return true;
    }
    if (*p == '+')
        ++p;
    return false;
}

} // namespace detail

/// @brief Parse a floating-point string exactly, rounded to the precision of `T`.
/// @tparam T Result type (`double`, `float`, or `long double`).
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow/underflow).
/// @return Parsed value, correctly rounded. @satisfies POSIX-2024-C17-002-07
template <typename T> inline T strToFloatImpl(const char* nptr, char** endptr, int& outErrno) noexcept
{
    if (nptr == nullptr) {
        if (endptr != nullptr)
            *endptr = nullptr;
        return static_cast<T>(0);
    }
    const char* p       = nptr;
    const bool negative = detail::parseFloatSign(p);
    T special {};
    if (detail::parseFloatSpecial<T>(p, negative, endptr, special))
        return special;
    if ((p[0] == '0') && ((p[1] == 'x') || (p[1] == 'X')))
        return detail::parseHexFloat<T>(p, negative, endptr, outErrno);

    BigInt mant {};
    int fracDigits  = 0;
    bool tailSticky = false;
    if (!detail::parseDecFloatMantissa(p, mant, fracDigits, tailSticky)) {
        detail::setEndPtr(endptr, nptr);
        return static_cast<T>(0);
    }
    const int expVal = detail::parseFloatExponent(p, 'e', 'E');
    detail::setEndPtr(endptr, p);
    if (bigIsZero(mant))
        return static_cast<T>(negative ? -0.0 : 0.0);
    return detail::finishDecimalFloat<T>(mant, expVal - fracDigits, tailSticky, negative, outErrno);
}
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow or underflow).
/// @return Parsed `double` value, correctly rounded. @satisfies POSIX-2024-C17-002-07
inline double strToDouble(const char* nptr, char** endptr, int& outErrno) noexcept
{
    return strToFloatImpl<double>(nptr, endptr, outErrno);
}

/// @brief Parse a `long double` floating-point number from `nptr` at 80-bit precision.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow or underflow).
/// @return Parsed `long double` value, correctly rounded. @satisfies POSIX-2024-C17-002-07
inline long double strToLongDouble(const char* nptr, char** endptr, int& outErrno) noexcept
{
    return strToFloatImpl<long double>(nptr, endptr, outErrno);
}

/// @brief Parse a single-precision floating-point number from `nptr`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param outErrno Output error status (`ERANGE` on overflow or underflow).
/// @return Parsed `float` value, correctly rounded. @satisfies POSIX-2024-C17-002-08
inline float strToFloat(const char* nptr, char** endptr, int& outErrno) noexcept
{
    return strToFloatImpl<float>(nptr, endptr, outErrno);
}

} // namespace victorios::libc
