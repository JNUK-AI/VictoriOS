#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding `IEEE` 754 floating-point math helpers for `libm`.
namespace victorios::libc {

/// @brief Mathematical constant pi (`3.14159265358979323846`).
inline constexpr double kPi = 3.14159265358979323846;
/// @brief Mathematical constant pi divided by two.
inline constexpr double kPiOver2 = 1.57079632679489661923;
/// @brief Natural logarithm of two.
inline constexpr double kLn2 = 0.69314718055994530942;
/// @brief Base-10 logarithm of `e`.
inline constexpr double kLog10E = 0.43429448190325182765;
/// @brief Base-2 logarithm of `e`.
inline constexpr double kLog2E = 1.44269504088896340736;
/// @brief Square root of two.
inline constexpr double kSqrt2 = 1.41421356237309504880;

/// @brief Reinterpret `double` bits as an unsigned 64-bit integer.
/// @param x Input floating-point value.
/// @return Raw `IEEE` 754 bit representation.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr uint64_t doubleToBits(double x) noexcept
{
    return __builtin_bit_cast(uint64_t, x);
}

/// @brief Reinterpret an unsigned 64-bit integer as `double`.
/// @param bits Raw `IEEE` 754 bit representation.
/// @return Resulting `double` value.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr double bitsToDouble(uint64_t bits) noexcept
{
    return __builtin_bit_cast(double, bits);
}

/// @brief Reinterpret `float` bits as an unsigned 32-bit integer.
/// @param x Input single-precision floating-point value.
/// @return Raw `IEEE` 754 bit representation.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr uint32_t floatToBits(float x) noexcept
{
    return __builtin_bit_cast(uint32_t, x);
}

/// @brief Reinterpret an unsigned 32-bit integer as `float`.
/// @param bits Raw `IEEE` 754 bit representation.
/// @return Resulting `float` value.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr float bitsToFloat(uint32_t bits) noexcept
{
    return __builtin_bit_cast(float, bits);
}

/// @brief Test whether `x` is Not-a-Number (`NaN`).
/// @param x Input `double` value.
/// @return True when `x` is `NaN`.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr bool isNan(double x) noexcept
{
    const uint64_t b = doubleToBits(x) & 0x7FFFFFFFFFFFFFFFULL;
    return b > 0x7FF0000000000000ULL;
}

/// @brief Test whether `x` is positive or negative zero.
/// @param x Input `double` value.
/// @return True when `x` equals zero.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr bool isZero(double x) noexcept
{
    return (doubleToBits(x) & 0x7FFFFFFFFFFFFFFFULL) == 0ULL;
}

/// @brief Test whether two finite `double` values are numerically equal.
/// @param a First `double` value.
/// @param b Second `double` value.
/// @return True when `a` and `b` represent the same value.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr bool doubleEq(double a, double b) noexcept
{
    return !isNan(a) && !isNan(b) && !(a < b) && !(b < a);
}

/// @brief Test whether `x` is positive or negative infinity.
/// @param x Input `double` value.
/// @return True when `x` is infinite.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr bool isInf(double x) noexcept
{
    const uint64_t b = doubleToBits(x) & 0x7FFFFFFFFFFFFFFFULL;
    return b == 0x7FF0000000000000ULL;
}

/// @brief Test whether `x` is finite (neither `NaN` nor infinite).
/// @param x Input `double` value.
/// @return True when `x` is finite.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr bool isFinite(double x) noexcept
{
    const uint64_t b = doubleToBits(x) & 0x7FFFFFFFFFFFFFFFULL;
    return b < 0x7FF0000000000000ULL;
}

/// @brief Return sign bit of `x` (`true` when negative).
/// @param x Input `double` value.
/// @return True when the sign bit is set.
/// @satisfies POSIX-2024-C17-001-103
inline constexpr bool signBit(double x) noexcept
{
    return (doubleToBits(x) >> 63U) != 0ULL;
}

/// @brief Return a value with magnitude of `x` and sign of `y`.
/// @param x Magnitude source value.
/// @param y Sign source value.
/// @return Combined `double` value.
/// @satisfies POSIX-2024-C17-001-122
inline constexpr double copySign(double x, double y) noexcept
{
    const uint64_t mag  = doubleToBits(x) & 0x7FFFFFFFFFFFFFFFULL;
    const uint64_t sign = doubleToBits(y) & 0x8000000000000000ULL;
    return bitsToDouble(mag | sign);
}

/// @brief Compute absolute value of `x`.
/// @param x Input `double` value.
/// @return Non-negative magnitude of `x`.
/// @satisfies POSIX-2024-C17-001-122
inline constexpr double fAbs(double x) noexcept
{
    return bitsToDouble(doubleToBits(x) & 0x7FFFFFFFFFFFFFFFULL);
}

/// @brief Truncate `x` toward zero to an integral `double`.
/// @param x Input `double` value.
/// @return Integral part of `x`.
/// @satisfies POSIX-2024-C17-001-122
inline double fTrunc(double x) noexcept
{
    if (!isFinite(x))
        return x;
    const uint64_t bits = doubleToBits(x);
    const int exp       = static_cast<int>((bits >> 52U) & 0x7FFULL) - 1023;
    if (exp < 0)
        return copySign(0.0, x);
    if (exp >= 52)
        return x;
    const uint64_t fracMask = (1ULL << static_cast<unsigned>(52 - exp)) - 1ULL;
    return bitsToDouble(bits & ~fracMask);
}

/// @brief Compute largest integral value not greater than `x`.
/// @param x Input `double` value.
/// @return Floor of `x`.
/// @satisfies POSIX-2024-C17-001-122
inline double fFloor(double x) noexcept
{
    if (!isFinite(x))
        return x;
    const double t = fTrunc(x);
    if ((x < 0.0) && !doubleEq(t, x))
        return t - 1.0;
    return t;
}

/// @brief Compute smallest integral value not less than `x`.
/// @param x Input `double` value.
/// @return Ceiling of `x`.
/// @satisfies POSIX-2024-C17-001-122
inline double fCeil(double x) noexcept
{
    if (!isFinite(x))
        return x;
    const double t = fTrunc(x);
    if ((x > 0.0) && !doubleEq(t, x))
        return t + 1.0;
    return t;
}

/// @brief Round `x` to nearest integer, rounding halfway cases away from zero.
/// @param x Input `double` value.
/// @return Rounded integral value.
/// @satisfies POSIX-2024-C17-001-122
inline double fRound(double x) noexcept
{
    if (!isFinite(x))
        return x;
    return x >= 0.0 ? fFloor(x + 0.5) : fCeil(x - 0.5);
}

/// @brief Compute floating-point remainder of `x / y`.
/// @param x Dividend value.
/// @param y Divisor value.
/// @return Remainder with sign of `x`, or `NaN` on domain error.
/// @satisfies POSIX-2024-C17-001-122
inline double fMod(double x, double y) noexcept
{
    if (isNan(x) || isNan(y) || isInf(x) || isZero(y))
        return bitsToDouble(0x7FF8000000000000ULL);
    if (isInf(y))
        return x;
    const double q = fTrunc(x / y);
    const double r = x - q * y;
    return isZero(r) ? copySign(0.0, x) : r;
}

/// @brief Multiply `x` by two raised to integer power `exp`.
/// @param x Significand value.
/// @param exp Binary exponent adjustment.
/// @return Scaled floating-point value.
/// @satisfies POSIX-2024-C17-001-122
inline double fLdexp(double x, int exp) noexcept
{
    if (!isFinite(x) || isZero(x) || (exp == 0))
        return x;
    double factor    = exp > 0 ? 2.0 : 0.5;
    unsigned int rem = static_cast<unsigned int>(exp > 0 ? exp : -exp);
    double res       = x;
    while (rem > 0U) {
        if ((rem & 1U) != 0U)
            res *= factor;
        rem >>= 1U;
        if (rem > 0U)
            factor *= factor;
    }
    return res;
}

/// @brief Split `x` into normalised mantissa in `[0.5, 1)` and binary exponent.
/// @param x Input `double` value.
/// @param expOut Output binary exponent pointer.
/// @return Normalised significand, or `x` when zero or non-finite.
/// @satisfies POSIX-2024-C17-001-122
inline double fFrexp(double x, int* expOut) noexcept
{
    if (!isFinite(x) || isZero(x)) {
        if (expOut != nullptr)
            *expOut = 0;
        return x;
    }
    uint64_t bits = doubleToBits(x);
    int exp       = static_cast<int>((bits >> 52U) & 0x7FFULL) - 1022;
    if ((bits & 0x7FF0000000000000ULL) == 0ULL) {
        double scaled = x * bitsToDouble(0x4350000000000000ULL);
        bits          = doubleToBits(scaled);
        exp           = static_cast<int>((bits >> 52U) & 0x7FFULL) - 1022 - 54;
    }
    if (expOut != nullptr)
        *expOut = exp;
    bits = (bits & 0x800FFFFFFFFFFFFFULL) | (1022ULL << 52U);
    return bitsToDouble(bits);
}

/// @brief Compute square root of `x`.
/// @param x Non-negative input value.
/// @return Square root of `x`, or `NaN` for negative inputs.
/// @satisfies POSIX-2024-C17-001-122
inline double fSqrt(double x) noexcept
{
    if (isNan(x) || (x < 0.0))
        return bitsToDouble(0x7FF8000000000000ULL);
    if (isZero(x) || isInf(x))
        return x;
    int e    = 0;
    double m = fFrexp(x, &e);
    if ((static_cast<unsigned int>(e) & 1U) != 0) {
        m *= 2.0;
        --e;
    }
    double g = 0.5 + 0.5 * m;
    for (int i = 0; i < 6; ++i)
        g = 0.5 * (g + m / g);
    return fLdexp(g, e / 2);
}

/// @brief Compute base-`e` exponential `e^x`.
/// @param x Exponent value.
/// @return Exponential of `x`.
/// @satisfies POSIX-2024-C17-001-123
inline double fExp(double x) noexcept
{
    if (isNan(x))
        return x;
    if (x > 709.782712893384)
        return bitsToDouble(0x7FF0000000000000ULL);
    if (x < -745.133219101941)
        return 0.0;
    const double kReal = fRound(x * kLog2E);
    const int k        = static_cast<int>(kReal);
    const double r     = x - kReal * kLn2;
    double term        = 1.0;
    double sum         = 1.0;
    for (int i = 1; i <= 18; ++i) {
        term *= r / static_cast<double>(i);
        sum += term;
    }
    return fLdexp(sum, k);
}

/// @brief Compute natural logarithm `ln(x)`.
/// @param x Positive input value.
/// @return Natural logarithm, `-Inf` at zero, or `NaN` when negative.
/// @satisfies POSIX-2024-C17-001-123
inline double fLog(double x) noexcept
{
    if (isNan(x) || (x < 0.0))
        return bitsToDouble(0x7FF8000000000000ULL);
    if (isZero(x))
        return bitsToDouble(0xFFF0000000000000ULL);
    if (isInf(x))
        return x;
    int e    = 0;
    double m = fFrexp(x, &e);
    if (m < kSqrt2 * 0.5) {
        m *= 2.0;
        --e;
    }
    const double t  = (m - 1.0) / (m + 1.0);
    const double t2 = t * t;
    double p        = t;
    double sum      = 0.0;
    for (int i = 1; i <= 25; i += 2) {
        sum += p / static_cast<double>(i);
        p *= t2;
    }
    return 2.0 * sum + static_cast<double>(e) * kLn2;
}

/// @brief Compute base-10 logarithm of `x`.
/// @param x Positive input value.
/// @return Base-10 logarithm of `x`.
/// @satisfies POSIX-2024-C17-001-123
inline double fLog10(double x) noexcept
{
    return fLog(x) * kLog10E;
}

/// @brief Compute base-2 logarithm of `x`.
/// @param x Positive input value.
/// @return Base-2 logarithm of `x`.
/// @satisfies POSIX-2024-C17-001-123
inline double fLog2(double x) noexcept
{
    return fLog(x) * kLog2E;
}

/// @brief Compute zero raised to power `expVal` following `IEEE` 754 sign rules.
/// @param base Signed zero base value.
/// @param expVal Exponent floating-point value.
/// @param isOddInt True when `expVal` is an odd integer.
/// @return Signed zero or infinity result.
/// @satisfies POSIX-2024-C17-001-123
inline double fPowZeroBase(double base, double expVal, bool isOddInt) noexcept
{
    if (expVal < 0.0) {
        const double inf = bitsToDouble(0x7FF0000000000000ULL);
        return isOddInt ? copySign(inf, base) : inf;
    }
    return isOddInt ? copySign(0.0, base) : 0.0;
}

/// @brief Compute `base` raised to power `expVal`.
/// @param base Base floating-point value.
/// @param expVal Exponent floating-point value.
/// @return Power result following `IEEE` 754 special cases.
/// @satisfies POSIX-2024-C17-001-123
inline double fPow(double base, double expVal) noexcept
{
    if (isZero(expVal) || doubleEq(base, 1.0))
        return 1.0;
    if (isNan(base) || isNan(expVal))
        return bitsToDouble(0x7FF8000000000000ULL);
    if (doubleEq(base, -1.0) && isInf(expVal))
        return 1.0;
    const double expInt = fTrunc(expVal);
    const bool isInt    = doubleEq(expVal, expInt);
    const bool isOddInt = isInt && doubleEq(fMod(fAbs(expInt), 2.0), 1.0);
    if (isZero(base))
        return fPowZeroBase(base, expVal, isOddInt);
    if (base < 0.0) {
        if (!isInt)
            return bitsToDouble(0x7FF8000000000000ULL);
        const double mag = fExp(expVal * fLog(-base));
        return isOddInt ? -mag : mag;
    }
    return fExp(expVal * fLog(base));
}

/// @brief Compute sine of `x` in radians.
/// @param x Angle in radians.
/// @return Sine in `[-1, 1]`, or `NaN` for non-finite inputs.
/// @satisfies POSIX-2024-C17-001-123
inline double fSin(double x) noexcept
{
    if (!isFinite(x))
        return bitsToDouble(0x7FF8000000000000ULL);
    const double qReal = fRound(x / kPiOver2);
    const long q       = static_cast<long>(qReal);
    const double r     = x - qReal * kPiOver2;
    const double r2    = r * r;
    const int quad     = static_cast<int>(static_cast<unsigned long>(q) & 3LU);
    if ((static_cast<unsigned int>(quad) & 1U) == 0) {
        double term = r;
        double sum  = r;
        for (int i = 1; i <= 8; ++i) {
            term *= -r2 / static_cast<double>((2 * i) * (2 * i + 1));
            sum += term;
        }
        return (quad == 2) ? -sum : sum;
    }
    double term = 1.0;
    double sum  = 1.0;
    for (int i = 1; i <= 8; ++i) {
        term *= -r2 / static_cast<double>((2 * i - 1) * (2 * i));
        sum += term;
    }
    return (quad == 3) ? -sum : sum;
}

/// @brief Compute cosine of `x` in radians.
/// @param x Angle in radians.
/// @return Cosine in `[-1, 1]`, or `NaN` for non-finite inputs.
/// @satisfies POSIX-2024-C17-001-123
inline double fCos(double x) noexcept
{
    if (!isFinite(x))
        return bitsToDouble(0x7FF8000000000000ULL);
    return fSin(x + kPiOver2);
}

/// @brief Compute tangent of `x` in radians.
/// @param x Angle in radians.
/// @return Tangent `sin(x) / cos(x)`.
/// @satisfies POSIX-2024-C17-001-123
inline double fTan(double x) noexcept
{
    return fSin(x) / fCos(x);
}

/// @brief Compute principal arc tangent of `x` in `[-pi/2, pi/2]`.
/// @param x Input value.
/// @return Angle in radians.
/// @satisfies POSIX-2024-C17-001-123
inline double fAtan(double x) noexcept
{
    if (isNan(x))
        return x;
    if (isInf(x))
        return copySign(kPiOver2, x);
    const bool neg = x < 0.0;
    double a       = neg ? -x : x;
    bool inv       = false;
    if (a > 1.0) {
        a   = 1.0 / a;
        inv = true;
    }
    bool reduced                  = false;
    constexpr double kTanPiOver12 = 0.26794919243112270647;
    constexpr double kSqrt3       = 1.73205080756887729353;
    constexpr double kPiOver6     = 0.52359877559829887308;
    if (a > kTanPiOver12) {
        a       = (a * kSqrt3 - 1.0) / (kSqrt3 + a);
        reduced = true;
    }
    const double a2 = a * a;
    double p        = a;
    double sum      = 0.0;
    double sign     = 1.0;
    for (int i = 1; i <= 19; i += 2) {
        sum += sign * p / static_cast<double>(i);
        p *= a2;
        sign = -sign;
    }
    if (reduced)
        sum += kPiOver6;
    if (inv)
        sum = kPiOver2 - sum;
    return neg ? -sum : sum;
}

/// @brief Compute full-quadrant arc tangent of `y / x` in `[-pi, pi]`.
/// @param y Vertical coordinate.
/// @param x Horizontal coordinate.
/// @return Angle in radians.
/// @satisfies POSIX-2024-C17-001-124
inline double fAtan2(double y, double x) noexcept
{
    if (isNan(x) || isNan(y))
        return bitsToDouble(0x7FF8000000000000ULL);
    if (x > 0.0)
        return fAtan(y / x);
    if (x < 0.0)
        return (y >= 0.0) ? (fAtan(y / x) + kPi) : (fAtan(y / x) - kPi);
    if (y > 0.0)
        return kPiOver2;
    if (y < 0.0)
        return -kPiOver2;
    return 0.0;
}

} // namespace victorios::libc
