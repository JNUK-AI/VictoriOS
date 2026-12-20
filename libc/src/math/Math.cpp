#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>

#pragma clang diagnostic ignored "-Wc99-extensions"
#pragma clang diagnostic ignored "-Wpedantic"
#pragma clang diagnostic ignored "-Wfloat-equal"

/// @file
/// @brief Freestanding `libm` built on the x87 floating-point unit.
///
/// Each function runs a kernel in `long double` (64-bit significand) with
/// round-to-nearest. The `float` and `double` entry points narrow the result
/// once in the caller rounding mode. Exception flags come from explicit
/// special-case handling plus the final narrowing step.

namespace {

/// @brief Extended-precision type used by every kernel.
using LD = long double;

/// @brief Exception flag: invalid operation.
constexpr uint32_t kInvalid = 0x01U;
/// @brief Exception flag: divide by zero.
constexpr uint32_t kDivZero = 0x04U;
/// @brief Exception flag: overflow.
constexpr uint32_t kOvf = 0x08U;
/// @brief Exception flag: underflow.
constexpr uint32_t kUnf = 0x10U;
/// @brief Exception flag: inexact result.
constexpr uint32_t kInx = 0x20U;
/// @brief Mask of all flags handled here.
constexpr uint32_t kAllFlags = 0x3DU;
/// @brief Private marker: the exact result equals the argument but the true value differs.
constexpr uint32_t kTinyId = 0x100U;

/// @brief Smallest positive normal `long double` value.
constexpr LD kLdMin = 3.36210314311209350626e-4932L;
/// @brief Largest finite `long double` value.
constexpr LD kLdMax = 1.18973149535723176502e+4932L;

#include "MathTables.inc"

/// @brief Bit layout of an x87 extended-precision value.
struct LdBits {
    /// @brief Significand with explicit integer bit.
    uint64_t mant;
    /// @brief Sign and biased exponent.
    uint16_t se;
};

/// @brief Read the raw bits of an extended-precision value.
/// @param x Input value.
/// @return Bit fields of `x`.
inline LdBits ldBits(LD x) noexcept
{
    LdBits b { };
    __builtin_memcpy(&b, &x, 10);
    return b;
}

/// @brief Build an extended-precision value from raw bits.
/// @param mant Significand with explicit integer bit.
/// @param se Sign and biased exponent.
/// @return Resulting value.
inline LD ldFromBits(uint64_t mant, uint16_t se) noexcept
{
    LD x = 0.0L;
    __builtin_memcpy(&x, &mant, 8);
    __builtin_memcpy(reinterpret_cast<char*>(&x) + 8, &se, 2);
    return x;
}

/// @brief Quiet `NaN` of extended precision.
/// @return A `NaN` value.
inline LD nanL() noexcept
{
    return __builtin_nanl("");
}

/// @brief Positive infinity of extended precision.
/// @return Infinity.
inline LD infL() noexcept
{
    return __builtin_infl();
}

/// @brief Test the sign bit of an extended-precision value.
/// @param x Input value.
/// @return True when the sign bit is set.
inline bool negL(LD x) noexcept
{
    return (ldBits(x).se & 0x8000U) != 0U;
}

/// @brief Absolute value of an extended-precision value.
/// @param x Input value.
/// @return Magnitude of `x`.
inline LD absL(LD x) noexcept
{
    LdBits b = ldBits(x);
    return ldFromBits(b.mant, static_cast<uint16_t>(b.se & 0x7FFFU));
}

/// @brief Copy the sign of `s` onto the magnitude of `x`.
/// @param x Magnitude source.
/// @param s Sign source.
/// @return Combined value.
inline LD copysignL(LD x, LD s) noexcept
{
    LdBits b = ldBits(x);
    return ldFromBits(b.mant, static_cast<uint16_t>((b.se & 0x7FFFU) | (ldBits(s).se & 0x8000U)));
}

/// @brief Test for a finite value.
/// @param x Input value.
/// @return True when `x` is neither infinite nor `NaN`.
inline bool finiteL(LD x) noexcept
{
    return (ldBits(x).se & 0x7FFFU) != 0x7FFFU;
}

/// @brief Test for `NaN`.
/// @param x Input value.
/// @return True when `x` is `NaN`.
inline bool nanTest(LD x) noexcept
{
    return x != x;
}

/// @brief Test for an infinite value.
/// @param x Input value.
/// @return True when `x` is infinite.
inline bool infTest(LD x) noexcept
{
    return (ldBits(x).se & 0x7FFFU) == 0x7FFFU && (ldBits(x).mant << 1U) == 0U;
}

/// @brief Read the combined exception flags of the x87 unit and `SSE`.
/// @return Bitmask of `FE_*` flags.
inline uint32_t getFlags() noexcept
{
    uint16_t sw = 0U;
    uint32_t mx = 0U;
    __asm__ volatile("fnstsw %0" : "=m"(sw));
    __asm__ volatile("stmxcsr %0" : "=m"(mx));
    return (sw | mx) & kAllFlags;
}

/// @brief Clear the exception flags of the x87 unit and `SSE`.
inline void clearFlags() noexcept
{
    uint32_t mx = 0U;
    __asm__ volatile("fnclex");
    __asm__ volatile("stmxcsr %0" : "=m"(mx));
    mx &= ~kAllFlags;
    __asm__ volatile("ldmxcsr %0" : : "m"(mx));
}

/// @brief Raise exception flags (without trapping).
/// @param f Bitmask of `FE_*` flags.
inline void raiseFlags(uint32_t f) noexcept
{
    uint32_t mx = 0U;
    __asm__ volatile("stmxcsr %0" : "=m"(mx));
    mx |= (f & kAllFlags);
    __asm__ volatile("ldmxcsr %0" : : "m"(mx));
}

/// @brief Guard that isolates kernel flags and forces round-to-nearest.
struct Scope {
    /// @brief Flags before the guard started.
    uint32_t saved;
    /// @brief x87 control word before the guard started.
    uint16_t cw;
    /// @brief True when the rounding mode was changed.
    bool forced;

    /// @brief Save state, clear flags and optionally force round-to-nearest.
    /// @param forceNearest True to force round-to-nearest in the x87 unit.
    explicit Scope(bool forceNearest = true) noexcept
        : saved(getFlags())
        , cw(0U)
        , forced(forceNearest)
    {
        __asm__ volatile("fnstcw %0" : "=m"(cw));
        clearFlags();
        if (forced) {
            const uint16_t ncw = static_cast<uint16_t>((cw & ~0x0C00U) | 0x0300U);
            __asm__ volatile("fldcw %0" : : "m"(ncw));
        }
    }

    /// @brief Restore the saved state and raise the given flags.
    /// @param fl Flags the kernel raised on purpose.
    void end(uint32_t fl) noexcept
    {
        clearFlags();
        if (forced)
            __asm__ volatile("fldcw %0" : : "m"(cw));
        raiseFlags(saved | fl);
    }
};

/// @brief Compute the square root with the x87 unit.
/// @param x Input value.
/// @return Square root of `x`.
inline LD x87Sqrt(LD x) noexcept
{
    LD r;
    __asm__("fsqrt" : "=t"(r) : "0"(x));
    return r;
}

/// @brief Compute the arc tangent of `y / x` with the x87 unit.
/// @param y Numerator.
/// @param x Denominator.
/// @return Angle in radians.
inline LD x87Atan2(LD y, LD x) noexcept
{
    LD r;
    __asm__("fpatan" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
    return r;
}

/// @brief Compute `2^x - 1` for `|x| <= 1`.
/// @param x Exponent.
/// @return `2^x - 1`.
inline LD x87F2xm1(LD x) noexcept
{
    LD r;
    __asm__("f2xm1" : "=t"(r) : "0"(x));
    return r;
}

/// @brief Compute `y * log2(x)`.
/// @param x Argument of the logarithm.
/// @param y Multiplier.
/// @return `y * log2(x)`.
inline LD x87Yl2x(LD x, LD y) noexcept
{
    LD r;
    __asm__("fyl2x" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
    return r;
}

/// @brief Compute `y * log2(x + 1)` for small `x`.
/// @param x Offset from one.
/// @param y Multiplier.
/// @return `y * log2(1 + x)`.
inline LD x87Yl2xp1(LD x, LD y) noexcept
{
    LD r;
    __asm__("fyl2xp1" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
    return r;
}

/// @brief Round to an integral value in the current rounding mode.
/// @param x Input value.
/// @return Rounded value.
inline LD x87Rint(LD x) noexcept
{
    LD r;
    __asm__("frndint" : "=t"(r) : "0"(x));
    return r;
}

/// @brief Truncating remainder loop (`fprem`).
/// @param x Dividend.
/// @param y Divisor.
/// @return `x` modulo `y` with the sign of `x`.
inline LD x87Prem(LD x, LD y) noexcept
{
    __asm__ volatile("1: fprem; fnstsw %%ax; testb $4, %%ah; jnz 1b" : "+t"(x) : "u"(y) : "ax", "cc");
    return x;
}

/// @brief Round-to-nearest remainder loop (`fprem1`).
/// @param x Dividend.
/// @param y Divisor.
/// @return round-to-nearest remainder of `x` by `y`.
inline LD x87Prem1(LD x, LD y) noexcept
{
    __asm__ volatile("1: fprem1; fnstsw %%ax; testb $4, %%ah; jnz 1b" : "+t"(x) : "u"(y) : "ax", "cc");
    return x;
}

/// @brief Convert to a 64-bit integer using the current rounding mode.
/// @param x Input value.
/// @return Rounded integer, or the integer-indefinite value when out of range.
inline long long x87Fistp(LD x) noexcept
{
    long long r = 0;
    __asm__ volatile("fistpll %0" : "=m"(r) : "t"(x) : "st");
    return r;
}

/// @brief Build the power of two `2^n` exactly.
/// @param n Exponent in `[-16382, 16383]`.
/// @return `2^n`.
inline LD pow2i(int n) noexcept
{
    return ldFromBits(0x8000000000000000ULL, static_cast<uint16_t>(0x3FFF + n));
}

/// @brief Multiply by `2^n` with correct overflow and underflow behaviour.
/// @param x Input value.
/// @param n Binary exponent adjustment.
/// @return `x * 2^n`.
LD scalbnL(LD x, long n) noexcept
{
    if (n > 40000L)
        n = 40000L;
    if (n < -40000L)
        n = -40000L;
    while (n > 8000L) {
        x *= pow2i(8000);
        n -= 8000L;
    }
    while (n < -8000L) {
        x *= pow2i(-8000);
        n += 8000L;
    }
    return x * pow2i(static_cast<int>(n));
}

/// @brief Result of an overflow in the active rounding mode.
/// @param negative True for a negative result.
/// @return Infinity or the largest finite value, per rounding mode.
LD ovfResult(bool negative) noexcept
{
    volatile LD big = kLdMax;
    LD r = big * 2.0L;
    return negative ? -r : r;
}

/// @brief Result of an underflow to zero in the active rounding mode.
/// @param negative True for a negative result.
/// @return Zero or the smallest subnormal, per rounding mode.
LD unfResult(bool negative) noexcept
{
    volatile LD tiny = 1.0e-4900L;
    LD r = tiny * tiny;
    return negative ? -r : r;
}

/// @brief Fix up overflow and underflow results after the guard ends.
/// @param r Kernel result.
/// @param fl Flags raised by the kernel.
/// @return Result adjusted to the caller rounding mode.
inline LD postFix(LD r, uint32_t fl) noexcept
{
    if ((fl & kOvf) != 0U && infTest(r))
        return ovfResult(negL(r));
    if ((fl & kUnf) != 0U && r == 0.0L)
        return unfResult(negL(r));
    return r;
}

/// @brief Smallest positive normal value of a floating-point type.
/// @tparam T Floating-point type.
/// @return Smallest normal value as an extended-precision number.
template <class T>
constexpr LD minNormal() noexcept
{
    if constexpr (sizeof(T) == 4U)
        return 1.17549435082228750797e-38L;
    else if constexpr (sizeof(T) == 8U)
        return 2.22507385850720138309e-308L;
    else
        return kLdMin;
}

/// @brief Raise the flags owed after returning a tiny argument unchanged.
/// @tparam T Result type.
/// @param t Narrowed result.
/// @param fl Kernel flags.
template <class T>
inline void tinyFlags(T t, uint32_t fl) noexcept
{
    if ((fl & kTinyId) == 0U)
        return;
    uint32_t f2 = kInx;
    if (absL(static_cast<LD>(t)) < minNormal<T>())
        f2 |= kUnf;
    raiseFlags(f2);
}

/// @brief Mark overflow or underflow of a finite result.
/// @param r Kernel result.
/// @param fl Flags to update.
inline void rangeFlags(LD r, uint32_t& fl) noexcept
{
    if (infTest(r))
        fl |= (kOvf | kInx);
    else if (r == 0.0L)
        fl |= (kUnf | kInx);
    else if (absL(r) < kLdMin)
        fl |= (kUnf | kInx);
}

/// @brief Kernel type with one argument.
using Kern1 = LD (*)(LD, uint32_t&);
/// @brief Kernel type with two arguments.
using Kern2 = LD (*)(LD, LD, uint32_t&);

/// @brief Run a one-argument kernel and narrow the result.
/// @tparam T Result type (`float`, `double` or `long double`).
/// @param k Kernel function.
/// @param x Argument.
/// @return Result in type `T`.
template <class T>
T call1(Kern1 k, T x) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r = k(static_cast<LD>(x), fl);
    s.end(fl);
    r = postFix(r, fl);
    const T t = static_cast<T>(r);
    tinyFlags<T>(t, fl);
    return t;
}

/// @brief Run a two-argument kernel and narrow the result.
/// @tparam T Result type (`float`, `double` or `long double`).
/// @param k Kernel function.
/// @param x First argument.
/// @param y Second argument.
/// @return Result in type `T`.
template <class T>
T call2(Kern2 k, T x, T y) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r = k(static_cast<LD>(x), static_cast<LD>(y), fl);
    s.end(fl);
    r = postFix(r, fl);
    const T t = static_cast<T>(r);
    tinyFlags<T>(t, fl);
    return t;
}

} // namespace

namespace {

/// @brief Base-2 logarithm of e as one value.
constexpr LD kLog2e = kLog2eP1 + kLog2eP2;
/// @brief Natural logarithm of two as one value.
constexpr LD kLn2 = kLn2P1 + kLn2P2;
/// @brief Base-10 logarithm of two as one value.
constexpr LD kLog10of2 = kLog10of2P1 + kLog10of2P2;
/// @brief Two divided by pi as one value.
constexpr LD kInvPiO2 = kInvPiO2P1 + kInvPiO2P2;
/// @brief Pi as one value.
constexpr LD kPiL = kPiP1 + kPiP2;
/// @brief Pi divided by two as one value.
constexpr LD kPiO2L = kPiL / 2.0L;
/// @brief Euler-Mascheroni constant as one value.
constexpr LD kEuler = kEulerP1 + kEulerP2;

/// @brief Return a quiet `NaN` and flag an invalid operation.
/// @param fl Flags to update.
/// @return A `NaN`.
inline LD invalidNan(uint32_t& fl) noexcept
{
    fl |= kInvalid;
    return nanL();
}

/// @brief Compute `2^t` for finite `t`.
/// @param t Exponent.
/// @return `2^t`; zero or infinity on deep underflow or overflow.
LD exp2Core(LD t) noexcept
{
    if (t >= 16384.0L)
        return infL();
    if (t < -16447.0L)
        return 0.0L;
    const LD n = x87Rint(t);
    const LD f = t - n;
    const LD r = x87F2xm1(f) + 1.0L;
    return scalbnL(r, static_cast<long>(n));
}

/// @brief Compute `e^x` for finite `x`.
/// @param x Exponent.
/// @return `e^x`.
LD expCore(LD x) noexcept
{
    if (x > 12000.0L)
        return infL();
    if (x < -12000.0L)
        return 0.0L;
    const LD k = x87Rint(x * kLog2e);
    LD r = x - k * kLn2P1;
    r -= k * kLn2P2;
    r -= k * kLn2P3;
    const LD f = x87F2xm1(r * kLog2e) + 1.0L;
    return scalbnL(f, static_cast<long>(k));
}

/// @brief Compute `e^x - 1` for finite `x`.
/// @param x Exponent.
/// @return `e^x - 1`.
LD expm1Core(LD x) noexcept
{
    if (absL(x) < 0.5L)
        return x87F2xm1(x * kLog2e);
    if (x > 12000.0L)
        return infL();
    if (x < -50.0L)
        return -1.0L;
    return expCore(x) - 1.0L;
}

/// @brief Compute the logarithm of `x` scaled by `scale` for `x > 0`.
/// @param x Positive finite argument.
/// @param scale Multiplier equal to the logarithm of two in the target base.
/// @return `scale * log2(x)`.
LD logCore(LD x, LD scale) noexcept
{
    if (x > 0.72L && x < 1.28L)
        return x87Yl2xp1(x - 1.0L, scale);
    return x87Yl2x(x, scale);
}

/// @brief Compute `ln(1 + x)` for `x > -1`.
/// @param x Argument.
/// @return `ln(1 + x)`.
LD log1pCore(LD x) noexcept
{
    if (absL(x) < 0.29L)
        return x87Yl2xp1(x, kLn2);
    return x87Yl2x(1.0L + x, kLn2);
}

/// @brief Kernel for `exp`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return `e^x`.
LD kExp(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return x > 0.0L ? x : 0.0L;
    const LD r = expCore(x);
    if (x != 0.0L)
        rangeFlags(r, fl);
    return r;
}

/// @brief Kernel for `exp2`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return `2^x`.
LD kExp2(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return x > 0.0L ? x : 0.0L;
    const LD r = exp2Core(x);
    if (infTest(r) || x != x87Rint(x) || x < -16445.0L)
        rangeFlags(r, fl);
    return r;
}

/// @brief Kernel for `exp10`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return `10^x`.
LD kExp10(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return x > 0.0L ? x : 0.0L;
    if (x == 0.0L)
        return 1.0L;
    if (x == x87Rint(x) && absL(x) <= 27.0L) {
        LD p = 1.0L;
        for (int i = 0; i < static_cast<int>(absL(x)); ++i)
            p *= 10.0L;
        return x < 0.0L ? 1.0L / p : p;
    }
    const LD l2 = kLog2of10P1 + kLog2of10P2;
    if (absL(x) > 5000.0L) {
        fl |= x > 0.0L ? (kOvf | kInx) : (kUnf | kInx);
        return x > 0.0L ? infL() : 0.0L;
    }
    const LD k = x87Rint(x * l2);
    LD rr = x - k * kLog10of2Q1;
    rr -= k * kLog10of2Q2;
    rr -= k * kLog10of2Q3;
    const LD r = scalbnL(x87F2xm1(rr * l2) + 1.0L, static_cast<long>(k));
    rangeFlags(r, fl);
    return r;
}

/// @brief Kernel for `expm1`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return `e^x - 1`.
LD kExpm1(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return x > 0.0L ? x : -1.0L;
    if (x == 0.0L)
        return x;
    const LD r = expm1Core(x);
    if (infTest(r))
        fl |= (kOvf | kInx);
    else
        fl |= kInx;
    return r;
}

/// @brief Kernel for `log`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Natural logarithm.
LD kLog(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (x < 0.0L)
        return invalidNan(fl);
    if (x == 0.0L) {
        fl |= kDivZero;
        return -infL();
    }
    if (infTest(x))
        return x;
    return logCore(x, kLn2);
}

/// @brief Kernel for `log2`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Base-2 logarithm.
LD kLog2(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (x < 0.0L)
        return invalidNan(fl);
    if (x == 0.0L) {
        fl |= kDivZero;
        return -infL();
    }
    if (infTest(x))
        return x;
    return logCore(x, 1.0L);
}

/// @brief Kernel for `log10`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Base-10 logarithm.
LD kLog10(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (x < 0.0L)
        return invalidNan(fl);
    if (x == 0.0L) {
        fl |= kDivZero;
        return -infL();
    }
    if (infTest(x))
        return x;
    return logCore(x, kLog10of2);
}

/// @brief Kernel for `log1p`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return `ln(1 + x)`.
LD kLog1p(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (x < -1.0L)
        return invalidNan(fl);
    if (x == -1.0L) {
        fl |= kDivZero;
        return -infL();
    }
    if (infTest(x) || x == 0.0L)
        return x;
    return log1pCore(x);
}

/// @brief Split an extended value into a 32-bit high part and a remainder.
/// @param a Input value.
/// @param hi Receives the high part.
/// @param lo Receives the low part.
void splitLD(LD a, LD& hi, LD& lo) noexcept
{
    const LdBits b = ldBits(a);
    hi = ldFromBits(b.mant & 0xFFFFFFFF00000000ULL, b.se);
    lo = a - hi;
}

/// @brief Unevaluated sum of two extended-precision numbers (about 128 bits).
struct DD {
    /// @brief High part.
    LD hi;
    /// @brief Low part, smaller than one unit in the last place of the high part.
    LD lo;
};

/// @brief Add two numbers when `|a| >= |b|` and keep the rounding error.
/// @param a Larger number.
/// @param b Smaller number.
/// @return Exact sum as a pair.
inline DD quickTwoSum(LD a, LD b) noexcept
{
    const LD sum = a + b;
    return DD { sum, b - (sum - a) };
}

/// @brief Add two numbers and keep the rounding error.
/// @param a First number.
/// @param b Second number.
/// @return Exact sum as a pair.
inline DD twoSum(LD a, LD b) noexcept
{
    const LD sum = a + b;
    const LD bb = sum - a;
    return DD { sum, (a - (sum - bb)) + (b - bb) };
}

/// @brief Multiply two numbers and keep the rounding error.
/// @param a First factor.
/// @param b Second factor.
/// @return Exact product as a pair.
DD twoProd(LD a, LD b) noexcept
{
    LD ah;
    LD al;
    LD bh;
    LD bl;
    splitLD(a, ah, al);
    splitLD(b, bh, bl);
    const LD p = a * b;
    return DD { p, ((ah * bh - p) + ah * bl + al * bh) + al * bl };
}

/// @brief Promote a number to a pair.
/// @param a Input value.
/// @return Pair with a zero low part.
inline DD ddFrom(LD a) noexcept
{
    return DD { a, 0.0L };
}

/// @brief Negate a pair.
/// @param a Input value.
/// @return `-a`.
inline DD ddNeg(DD a) noexcept
{
    return DD { -a.hi, -a.lo };
}

/// @brief Add two pairs.
/// @param a First addend.
/// @param b Second addend.
/// @return `a + b`.
DD ddAdd(DD a, DD b) noexcept
{
    DD s = twoSum(a.hi, b.hi);
    const DD t = twoSum(a.lo, b.lo);
    s.lo += t.hi;
    s = quickTwoSum(s.hi, s.lo);
    s.lo += t.lo;
    return quickTwoSum(s.hi, s.lo);
}

/// @brief Subtract two pairs.
/// @param a Minuend.
/// @param b Subtrahend.
/// @return `a - b`.
inline DD ddSub(DD a, DD b) noexcept
{
    return ddAdd(a, ddNeg(b));
}

/// @brief Multiply two pairs.
/// @param a First factor.
/// @param b Second factor.
/// @return `a * b`.
DD ddMul(DD a, DD b) noexcept
{
    DD p = twoProd(a.hi, b.hi);
    p.lo += a.hi * b.lo + a.lo * b.hi;
    return quickTwoSum(p.hi, p.lo);
}

/// @brief Multiply a pair by a number.
/// @param a First factor.
/// @param b Second factor.
/// @return `a * b`.
DD ddMulL(DD a, LD b) noexcept
{
    DD p = twoProd(a.hi, b);
    p.lo += a.lo * b;
    return quickTwoSum(p.hi, p.lo);
}

/// @brief Divide a pair by a number.
/// @param a Dividend.
/// @param b Divisor.
/// @return `a / b`.
DD ddDivL(DD a, LD b) noexcept
{
    const LD q1 = a.hi / b;
    const DD r1 = ddSub(a, twoProd(q1, b));
    const LD q2 = r1.hi / b;
    const DD r2 = ddSub(r1, twoProd(q2, b));
    const LD q3 = r2.hi / b;
    return ddAdd(quickTwoSum(q1, q2), ddFrom(q3));
}

/// @brief Divide two pairs.
/// @param a Dividend.
/// @param b Divisor.
/// @return `a / b`.
DD ddDiv(DD a, DD b) noexcept
{
    const LD q1 = a.hi / b.hi;
    const DD r1 = ddSub(a, ddMulL(b, q1));
    const LD q2 = r1.hi / b.hi;
    const DD r2 = ddSub(r1, ddMulL(b, q2));
    const LD q3 = r2.hi / b.hi;
    return ddAdd(quickTwoSum(q1, q2), ddFrom(q3));
}

/// @brief Round a pair to one number.
/// @param a Input value.
/// @return Nearest number.
inline LD ddRound(DD a) noexcept
{
    return a.hi + a.lo;
}

/// @brief Natural logarithm of two times an integer-valued number.
/// @param n Integer-valued factor with `|n| < 2^20`.
/// @return `n * ln(2)` to about 120 bits.
DD ddLn2Times(LD n) noexcept
{
    return ddAdd(ddAdd(twoProd(n, kLn2P1), twoProd(n, kLn2P2)), ddFrom(n * kLn2P3));
}

/// @brief Natural logarithm of a pair close to one.
/// @param m Argument in `[0.7, 1.42]`.
/// @return `ln(m)`.
DD ddLogMantissa(DD m) noexcept
{
    const DD z = ddDiv(ddSub(m, ddFrom(1.0L)), ddAdd(m, ddFrom(1.0L)));
    const DD z2 = ddMul(z, z);
    constexpr int kTerms = 30;
    DD acc = ddDiv(ddFrom(1.0L), ddFrom(static_cast<LD>(2 * kTerms + 1)));
    for (int k = kTerms - 1; k >= 0; --k)
        acc = ddAdd(ddMul(acc, z2), ddDiv(ddFrom(1.0L), ddFrom(static_cast<LD>(2 * k + 1))));
    return ddMulL(ddMul(z, acc), 2.0L);
}

/// @brief Natural logarithm of a positive pair.
/// @param x Positive finite argument.
/// @return `ln(x)` to about 120 bits.
DD ddLogPos(DD x) noexcept
{
    int e = static_cast<int>(ldBits(x.hi).se & 0x7FFFU) - 16383;
    int pre = 0;
    if (e == -16383) {
        pre = 256;
        e = static_cast<int>(ldBits(scalbnL(x.hi, pre)).se & 0x7FFFU) - 16383 - pre;
    }
    DD m { scalbnL(x.hi, -e), scalbnL(x.lo, -e) };
    if (m.hi > 1.41421356237309504880L) {
        m.hi *= 0.5L;
        m.lo *= 0.5L;
        e += 1;
    }
    return ddAdd(ddLn2Times(static_cast<LD>(e)), ddLogMantissa(m));
}

/// @brief Exponential of a small pair.
/// @param u Argument with `|u| <= 0.36`.
/// @return `e^u`.
DD ddExpSmall(DD u) noexcept
{
    DD acc = ddFrom(1.0L);
    for (int k = 32; k >= 1; --k)
        acc = ddAdd(ddFrom(1.0L), ddDivL(ddMul(u, acc), static_cast<LD>(k)));
    return acc;
}

/// @brief Scale a pair by a power of two.
/// @param a Input value.
/// @param n Binary exponent adjustment.
/// @return `a * 2^n`.
inline DD ddScale(DD a, long n) noexcept
{
    return DD { scalbnL(a.hi, n), scalbnL(a.lo, n) };
}

/// @brief Exponential of a pair.
/// @param u Argument with `|u| < 12000`.
/// @return `e^u` to about 120 bits.
DD ddExp(DD u) noexcept
{
    const LD n = x87Rint(u.hi * (kLog2eP1 + kLog2eP2));
    const DD r = ddSub(u, ddLn2Times(n));
    return ddScale(ddExpSmall(r), static_cast<long>(n));
}

/// @brief Compute `2^t` for a pair with `|t| < 16000`.
/// @param t Exponent.
/// @return `2^t` to about 120 bits.
DD ddExp2(DD t) noexcept
{
    const LD n = x87Rint(t.hi);
    const DD f = ddSub(t, ddFrom(n));
    const DD ln2 = ddAdd(ddAdd(ddFrom(kLn2P1), ddFrom(kLn2P2)), ddFrom(kLn2P3));
    return ddScale(ddExpSmall(ddMul(f, ln2)), static_cast<long>(n));
}

/// @brief Sine and cosine of a small pair by Taylor series.
/// @param r Angle with `|r| <= 0.8`.
/// @param s Receives the sine.
/// @param c Receives the cosine.
void ddSinCosSmall(DD r, DD& s, DD& c) noexcept
{
    constexpr int kMax = 36;
    DD invf[kMax + 1];
    invf[0] = ddFrom(1.0L);
    for (int i = 1; i <= kMax; ++i)
        invf[i] = ddDivL(invf[i - 1], static_cast<LD>(i));
    const DD r2 = ddMul(r, r);
    DD sa = ((17 & 1) != 0) ? ddNeg(invf[35]) : invf[35];
    for (int k = 16; k >= 0; --k) {
        const DD c0 = ((k & 1) != 0) ? ddNeg(invf[2 * k + 1]) : invf[2 * k + 1];
        sa = ddAdd(ddMul(sa, r2), c0);
    }
    s = ddMul(r, sa);
    DD ca = ((18 & 1) != 0) ? ddNeg(invf[36]) : invf[36];
    for (int k = 17; k >= 0; --k) {
        const DD c0 = ((k & 1) != 0) ? ddNeg(invf[2 * k]) : invf[2 * k];
        ca = ddAdd(ddMul(ca, r2), c0);
    }
    c = ca;
}

/// @brief Pi as a pair.
/// @return Pi to about 128 bits.
inline DD ddPi() noexcept
{
    return DD { kPiP1, kPiP2 };
}

/// @brief Test whether a finite value is an odd integer.
/// @param y Input value.
/// @return True when `y` is an odd integer.
bool isOddInteger(LD y) noexcept
{
    if (absL(y) >= 18446744073709551616.0L)
        return false;
    const LD t = x87Prem(absL(y), 2.0L);
    return t == 1.0L;
}

/// @brief Kernel for `pow`.
/// @param x Base.
/// @param y Exponent.
/// @param fl Flags to update.
/// @return `x` raised to `y`.
LD kPow(LD x, LD y, uint32_t& fl) noexcept
{
    if (y == 0.0L || x == 1.0L)
        return 1.0L;
    if (nanTest(x) || nanTest(y))
        return nanL();
    const bool yInf = infTest(y);
    const LD ax = absL(x);
    if (yInf) {
        if (ax == 1.0L)
            return 1.0L;
        if ((ax < 1.0L) == (y > 0.0L))
            return 0.0L;
        return infL();
    }
    const bool yInt = (y == x87Rint(y));
    const bool odd = yInt && isOddInteger(y);
    if (infTest(x)) {
        const bool neg = x < 0.0L && odd;
        if (y < 0.0L)
            return neg ? -0.0L : 0.0L;
        return neg ? -infL() : infL();
    }
    if (x == 0.0L) {
        const bool neg = negL(x) && odd;
        if (y < 0.0L) {
            fl |= kDivZero;
            return neg ? -infL() : infL();
        }
        return neg ? -0.0L : 0.0L;
    }
    bool neg = false;
    if (x < 0.0L) {
        if (!yInt)
            return invalidNan(fl);
        neg = odd;
    }
    int e = static_cast<int>(ldBits(ax).se & 0x7FFFU) - 16383;
    LD ms = ax;
    if (e == -16383) {
        ms = scalbnL(ax, 256);
        e = static_cast<int>(ldBits(ms).se & 0x7FFFU) - 16383 - 256;
    }
    LD m = ldFromBits(ldBits(ms).mant, 0x3FFFU);
    if (m > 1.41421356237309504880L) {
        m *= 0.5L;
        e += 1;
    }
    const DD lm = ddMul(ddLogMantissa(ddFrom(m)), DD { kLog2eP1, kLog2eP2 });
    const DD t = ddMulL(ddAdd(ddFrom(static_cast<LD>(e)), lm), y);
    LD r;
    if (t.hi >= 16384.0L) {
        r = infL();
    } else if (t.hi < -16447.0L) {
        r = 0.0L;
    } else {
        const DD d = ddExp2(t);
        r = ddRound(d);
        if (d.lo != 0.0L && r != 0.0L)
            fl |= kTinyId;
    }
    rangeFlags(r, fl);
    return neg ? -r : r;
}

/// @brief Kernel for `hypot`.
/// @param x First leg.
/// @param y Second leg.
/// @param fl Flags to update.
/// @return `sqrt(x * x + y * y)`.
LD kHypot(LD x, LD y, uint32_t& fl) noexcept
{
    if (infTest(x) || infTest(y))
        return infL();
    if (nanTest(x) || nanTest(y))
        return nanL();
    LD a = absL(x);
    LD b = absL(y);
    if (a < b) {
        const LD t = a;
        a = b;
        b = t;
    }
    if (b == 0.0L)
        return a;
    const int e = static_cast<int>(ldBits(a).se & 0x7FFFU) - 16383;
    LD sa = a;
    LD sb = b;
    int sh = 0;
    if (e > 8000 || e < -8000) {
        sh = e;
        sa = scalbnL(a, -sh);
        sb = scalbnL(b, -sh);
    }
    const LD r0 = x87Sqrt(sa * sa + sb * sb);
    const LD r = sh == 0 ? r0 : scalbnL(r0, sh);
    rangeFlags(r, fl);
    return r;
}

/// @brief Kernel for `cbrt`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Cube root of `x`.
LD kCbrt(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || infTest(x) || x == 0.0L)
        return x;
    LD ax = absL(x);
    int shift = 0;
    if (ax < 1.0e-4000L) {
        ax = scalbnL(ax, 3000);
        shift = -1000;
    }
    LD r = exp2Core(x87Yl2x(ax, 0.33333333333333333333L));
    for (int i = 0; i < 3; ++i)
        r = r - (r * r * r - ax) / (3.0L * r * r);
    if (shift != 0)
        r = scalbnL(r, shift);
    return negL(x) ? -r : r;
}

/// @brief Reduce a huge argument by pi/2 with the Payne-Hanek method.
/// @param ax Positive finite argument of at least `2^20`.
/// @param q Receives the quadrant (0 to 3).
/// @return Reduced argument in `[-pi/4, pi/4]`.
LD reduceHuge(LD ax, int& q) noexcept
{
    constexpr long kBitCount = 530L * 32L;
    auto bitAt = [](long p) -> uint64_t {
        if (p < 1 || p > kBitCount)
            return 0U;
        const long w = (p - 1) / 32;
        const int sh = 31 - static_cast<int>((p - 1) % 32);
        return (kTwoOverPiBits[w] >> sh) & 1U;
    };
    auto window = [&](long pos) -> uint64_t {
        uint64_t r = 0U;
        for (int i = 0; i < 64; ++i)
            r = (r << 1U) | bitAt(pos + i);
        return r;
    };
    const LdBits b = ldBits(ax);
    const uint64_t m = b.mant;
    const long e = static_cast<long>(b.se & 0x7FFFU) - 16383L - 63L;
    const uint64_t f0 = window(e + 1);
    const uint64_t f1 = window(e + 65);
    const uint64_t f2 = window(e + 129);
    const uint64_t ibits = (bitAt(e - 1) << 1U) | bitAt(e);
    using U128 = unsigned __int128;
    const U128 mask = ~static_cast<uint64_t>(0);
    const U128 t0 = static_cast<U128>(m) * f0;
    const U128 t1 = static_cast<U128>(m) * f1;
    const U128 t2 = static_cast<U128>(m) * f2;
    const U128 lo = (t1 & mask) + (t2 >> 64U);
    uint64_t fracLo = static_cast<uint64_t>(lo);
    const U128 hi = (t0 & mask) + (t1 >> 64U) + (lo >> 64U);
    uint64_t fracHi = static_cast<uint64_t>(hi);
    const uint64_t ip = static_cast<uint64_t>(t0 >> 64U) + static_cast<uint64_t>(hi >> 64U) + m * ibits;
    int quad = static_cast<int>(ip & 3U);
    bool neg = false;
    if ((fracHi >> 63U) != 0U) {
        U128 full = (static_cast<U128>(fracHi) << 64U) | fracLo;
        full = static_cast<U128>(0) - full;
        fracHi = static_cast<uint64_t>(full >> 64U);
        fracLo = static_cast<uint64_t>(full);
        neg = true;
        quad = (quad + 1) & 3;
    }
    LD fr = static_cast<LD>(fracLo) * 5.42101086242752217003726400434970855712890625e-20L;
    fr = static_cast<LD>(fracHi) + fr;
    fr *= 5.42101086242752217003726400434970855712890625e-20L;
    LD r = fr * kPiO2P5;
    r += fr * kPiO2P4;
    r += fr * kPiO2P3;
    r += fr * kPiO2P2;
    r += fr * kPiO2P1;
    q = quad;
    return neg ? -r : r;
}

/// @brief Reduce an angle to `[-pi/4, pi/4]` plus a quadrant.
/// @param x Finite angle in radians.
/// @param q Receives the quadrant (0 to 3).
/// @return Reduced angle.
LD reducePio2(LD x, int& q) noexcept
{
    const LD ax = absL(x);
    if (ax <= 0.78539816339744830962L) {
        q = 0;
        return x;
    }
    LD r;
    int quad;
    if (ax < 1.0e6L) {
        const LD k = x87Rint(ax * kInvPiO2);
        r = ax - k * kPiO2P1;
        r -= k * kPiO2P2;
        r -= k * kPiO2P3;
        r -= k * kPiO2P4;
        r -= k * kPiO2P5;
        quad = static_cast<int>(static_cast<long long>(k) & 3LL);
    } else {
        r = reduceHuge(ax, quad);
    }
    if (negL(x)) {
        r = -r;
        quad = (-quad) & 3;
    }
    q = quad;
    return r;
}

/// @brief Reciprocal factorials for the sine and cosine series.
struct InvFactorials {
    /// @brief Table of `1 / n!`.
    LD v[32];

    /// @brief Fill the table at compile time.
    constexpr InvFactorials() noexcept
        : v { }
    {
        v[0] = 1.0L;
        for (int i = 1; i < 32; ++i)
            v[i] = v[i - 1] / static_cast<LD>(i);
    }
};

/// @brief Reciprocal factorial table instance.
constexpr InvFactorials kInvFact { };

/// @brief Compute the sine for `|r| <= pi / 4` with a Taylor polynomial.
/// @param r Reduced angle.
/// @return Sine of `r`.
LD sinPoly(LD r) noexcept
{
    const LD r2 = r * r;
    LD s = 0.0L;
    for (int k = 13; k >= 1; --k)
        s = s * r2 + (((k & 1) != 0) ? -kInvFact.v[2 * k + 1] : kInvFact.v[2 * k + 1]);
    return r + r * r2 * s;
}

/// @brief Compute the cosine for `|r| <= pi / 4` with a Taylor polynomial.
/// @param r Reduced angle.
/// @return Cosine of `r`.
LD cosPoly(LD r) noexcept
{
    const LD r2 = r * r;
    LD s = 0.0L;
    for (int k = 13; k >= 2; --k)
        s = s * r2 + (((k & 1) != 0) ? -kInvFact.v[2 * k] : kInvFact.v[2 * k]);
    return 1.0L - r2 * (0.5L - r2 * s);
}

/// @brief Kernel for `sin`.
/// @param x Angle in radians.
/// @param fl Flags to update.
/// @return Sine of `x`.
LD kSin(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return invalidNan(fl);
    if (x == 0.0L)
        return x;
    int q = 0;
    const LD r = reducePio2(x, q);
    switch (q) {
    case 0:
        return sinPoly(r);
    case 1:
        return cosPoly(r);
    case 2:
        return -sinPoly(r);
    default:
        return -cosPoly(r);
    }
}

/// @brief Kernel for `cos`.
/// @param x Angle in radians.
/// @param fl Flags to update.
/// @return Cosine of `x`.
LD kCos(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return invalidNan(fl);
    int q = 0;
    const LD r = reducePio2(x, q);
    switch (q) {
    case 0:
        return cosPoly(r);
    case 1:
        return -sinPoly(r);
    case 2:
        return -cosPoly(r);
    default:
        return sinPoly(r);
    }
}

/// @brief Kernel for `tan`.
/// @param x Angle in radians.
/// @param fl Flags to update.
/// @return Tangent of `x`.
LD kTan(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return invalidNan(fl);
    if (x == 0.0L)
        return x;
    int q = 0;
    const LD r = reducePio2(x, q);
    DD sn;
    DD cs;
    ddSinCosSmall(ddFrom(r), sn, cs);
    if ((q & 1) == 0)
        return ddRound(ddDiv(sn, cs));
    return ddRound(ddDiv(ddNeg(cs), sn));
}

/// @brief Kernel for `atan`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Arc tangent of `x`.
LD kAtan(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || x == 0.0L)
        return x;
    return x87Atan2(x, 1.0L);
}

/// @brief Kernel for `atan2`.
/// @param y Numerator.
/// @param x Denominator.
/// @param fl Flags to update.
/// @return Angle of the point `(x, y)`.
LD kAtan2(LD y, LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || nanTest(y))
        return nanL();
    const LD r = x87Atan2(y, x);
    if (r != 0.0L && finiteL(x) && finiteL(y) && x != 0.0L && y != 0.0L && r == y / x)
        fl |= kTinyId;
    return r;
}

/// @brief Kernel for `asin`.
/// @param x Argument in `[-1, 1]`.
/// @param fl Flags to update.
/// @return Arc sine of `x`.
LD kAsin(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x) || x == 0.0L)
        return x;
    const LD ax = absL(x);
    if (ax > 1.0L)
        return invalidNan(fl);
    if (ax == 1.0L)
        return copysignL(kPiO2L, x);
    const LD t = x87Sqrt((1.0L - x) * (1.0L + x));
    return x87Atan2(x, t);
}

/// @brief Kernel for `acos`.
/// @param x Argument in `[-1, 1]`.
/// @param fl Flags to update.
/// @return Arc cosine of `x`.
LD kAcos(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    const LD ax = absL(x);
    if (ax > 1.0L)
        return invalidNan(fl);
    if (x == 1.0L)
        return 0.0L;
    const LD t = x87Sqrt((1.0L - x) * (1.0L + x));
    return x87Atan2(t, x);
}

/// @brief Kernel for `sinh`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Hyperbolic sine.
LD kSinh(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x) || infTest(x) || x == 0.0L)
        return x;
    const LD ax = absL(x);
    LD r;
    if (ax < 0.5L) {
        const LD e = expm1Core(ax);
        r = 0.5L * (e + e / (e + 1.0L));
    } else if (ax < 22.0L) {
        const LD e = expCore(ax);
        r = 0.5L * (e - 1.0L / e);
    } else if (ax < 11300.0L) {
        r = 0.5L * expCore(ax);
    } else {
        r = expCore(ax - kLn2);
    }
    rangeFlags(r, fl);
    return negL(x) ? -r : r;
}

/// @brief Kernel for `cosh`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Hyperbolic cosine.
LD kCosh(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return infL();
    const LD ax = absL(x);
    LD r;
    if (ax < 22.0L) {
        const LD e = expCore(ax);
        r = 0.5L * (e + 1.0L / e);
    } else if (ax < 11300.0L) {
        r = 0.5L * expCore(ax);
    } else {
        r = expCore(ax - kLn2);
    }
    rangeFlags(r, fl);
    return r;
}

/// @brief Kernel for `tanh`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Hyperbolic tangent.
LD kTanh(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || x == 0.0L)
        return x;
    if (infTest(x))
        return copysignL(1.0L, x);
    const LD ax = absL(x);
    LD r;
    if (ax >= 22.0L) {
        r = 1.0L;
    } else {
        const LD e = expm1Core(2.0L * ax);
        r = e / (e + 2.0L);
    }
    return negL(x) ? -r : r;
}

/// @brief Kernel for `asinh`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Inverse hyperbolic sine.
LD kAsinh(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || infTest(x) || x == 0.0L)
        return x;
    const LD ax = absL(x);
    LD r;
    if (ax > 1.0e9L)
        r = x87Yl2x(ax, kLn2) + kLn2;
    else
        r = log1pCore(ax + ax * ax / (1.0L + x87Sqrt(1.0L + ax * ax)));
    return negL(x) ? -r : r;
}

/// @brief Kernel for `acosh`.
/// @param x Argument at least one.
/// @param fl Flags to update.
/// @return Inverse hyperbolic cosine.
LD kAcosh(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (x < 1.0L)
        return invalidNan(fl);
    if (infTest(x))
        return x;
    if (x == 1.0L)
        return 0.0L;
    if (x > 1.0e9L)
        return x87Yl2x(x, kLn2) + kLn2;
    const LD t = x - 1.0L;
    return log1pCore(t + x87Sqrt(2.0L * t + t * t));
}

/// @brief Kernel for `atanh`.
/// @param x Argument in `[-1, 1]`.
/// @param fl Flags to update.
/// @return Inverse hyperbolic tangent.
LD kAtanh(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x) || x == 0.0L)
        return x;
    const LD ax = absL(x);
    if (ax > 1.0L)
        return invalidNan(fl);
    if (ax == 1.0L) {
        fl |= kDivZero;
        return copysignL(infL(), x);
    }
    const LD r = 0.5L * log1pCore(2.0L * ax / (1.0L - ax));
    return negL(x) ? -r : r;
}

} // namespace

namespace {

/// @brief Rounding operation selector for `roundInt`.
enum class RoundKind { Floor,
    Ceil,
    Trunc,
    Round };

/// @brief Round to an integral value without raising any flag.
/// @param x Input value.
/// @param kind Rounding operation.
/// @return Integral value.
LD roundInt(LD x, RoundKind kind) noexcept
{
    LdBits b = ldBits(x);
    const int e = static_cast<int>(b.se & 0x7FFFU);
    const bool neg = (b.se & 0x8000U) != 0U;
    if (e >= 0x3FFF + 63)
        return x;
    if (e < 0x3FFF) {
        if (x == 0.0L)
            return x;
        bool one = false;
        switch (kind) {
        case RoundKind::Floor:
            one = neg;
            break;
        case RoundKind::Ceil:
            one = !neg;
            break;
        case RoundKind::Trunc:
            one = false;
            break;
        default:
            one = (e == 0x3FFE);
            break;
        }
        const LD mag = one ? 1.0L : 0.0L;
        return neg ? -mag : mag;
    }
    const int sh = 63 - (e - 0x3FFF);
    const uint64_t fracMask = (1ULL << static_cast<unsigned>(sh)) - 1ULL;
    const uint64_t frac = b.mant & fracMask;
    if (frac == 0U)
        return x;
    uint64_t ip = b.mant & ~fracMask;
    bool incr = false;
    switch (kind) {
    case RoundKind::Floor:
        incr = neg;
        break;
    case RoundKind::Ceil:
        incr = !neg;
        break;
    case RoundKind::Trunc:
        incr = false;
        break;
    default:
        incr = frac >= (1ULL << static_cast<unsigned>(sh - 1));
        break;
    }
    uint16_t se = b.se;
    if (incr) {
        ip += (1ULL << static_cast<unsigned>(sh));
        if (ip == 0U) {
            ip = 0x8000000000000000ULL;
            se = static_cast<uint16_t>(se + 1U);
        }
    }
    return ldFromBits(ip, se);
}

/// @brief Round `x` to an integer with a given operation and narrow the result.
/// @tparam T Floating-point type.
/// @param x Input value.
/// @param kind Rounding operation.
/// @return Integral value in type `T`.
template <class T>
T roundT(T x, RoundKind kind) noexcept
{
    return static_cast<T>(roundInt(static_cast<LD>(x), kind));
}

/// @brief Round `x` using the current rounding mode and raise inexact.
/// @tparam T Floating-point type.
/// @param x Input value.
/// @return Integral value in type `T`.
template <class T>
T rintT(T x) noexcept
{
    return static_cast<T>(x87Rint(static_cast<LD>(x)));
}

/// @brief Round `x` using the current rounding mode without inexact.
/// @tparam T Floating-point type.
/// @param x Input value.
/// @return Integral value in type `T`.
template <class T>
T nearbyintT(T x) noexcept
{
    Scope s(false);
    const LD r = x87Rint(static_cast<LD>(x));
    s.end(0U);
    return static_cast<T>(r);
}

/// @brief Convert to a signed 64-bit integer using the current rounding mode.
/// @tparam T Floating-point type.
/// @param x Input value.
/// @return Rounded integer.
template <class T>
long long lrintT(T x) noexcept
{
    return x87Fistp(static_cast<LD>(x));
}

/// @brief Round half away from zero and convert to a 64-bit integer.
/// @tparam T Floating-point type.
/// @param x Input value.
/// @return Rounded integer, or the minimum value with an invalid flag.
template <class T>
long long lroundT(T x) noexcept
{
    const LD r = roundInt(static_cast<LD>(x), RoundKind::Round);
    if (!(r < 9223372036854775808.0L && r >= -9223372036854775808.0L)) {
        raiseFlags(kInvalid);
        return LLONG_MIN;
    }
    if (r != static_cast<LD>(x))
        raiseFlags(kInx);
    return static_cast<long long>(r);
}

/// @brief Kernel for the floating-point remainder `fmod`.
/// @param x Dividend.
/// @param y Divisor.
/// @param fl Flags to update.
/// @return Remainder with the sign of `x`.
LD kFmod(LD x, LD y, uint32_t& fl) noexcept
{
    if (nanTest(x) || nanTest(y))
        return nanL();
    if (infTest(x) || y == 0.0L)
        return invalidNan(fl);
    if (infTest(y) || x == 0.0L)
        return x;
    if (absL(x) < absL(y))
        return x;
    const LD r = x87Prem(x, y);
    return r == 0.0L ? copysignL(0.0L, x) : r;
}

/// @brief Kernel for the round-to-nearest remainder.
/// @param x Dividend.
/// @param y Divisor.
/// @param fl Flags to update.
/// @return Remainder of `x` by `y`.
LD kRemainder(LD x, LD y, uint32_t& fl) noexcept
{
    if (nanTest(x) || nanTest(y))
        return nanL();
    if (infTest(x) || y == 0.0L)
        return invalidNan(fl);
    if (infTest(y) || x == 0.0L)
        return x;
    const LD r = x87Prem1(x, y);
    return r == 0.0L ? copysignL(0.0L, x) : r;
}

/// @brief Compute `remquo` for any floating-point type.
/// @tparam T Floating-point type.
/// @param x Dividend.
/// @param y Divisor.
/// @param quo Receives the sign and low bits of the quotient.
/// @return Remainder of `x` by `y`.
template <class T>
T remquoT(T x, T y, int* quo) noexcept
{
    const LD lx = static_cast<LD>(x);
    const LD ly = static_cast<LD>(y);
    Scope s;
    uint32_t fl = 0U;
    LD r;
    int q = 0;
    if (nanTest(lx) || nanTest(ly)) {
        r = nanL();
    } else if (infTest(lx) || ly == 0.0L) {
        r = invalidNan(fl);
    } else if (infTest(ly) || lx == 0.0L) {
        r = lx;
    } else {
        const LD ax = absL(lx);
        const LD ay = absL(ly);
        const LD ra = x87Prem1(ax, ay);
        const LD t = x87Prem(ax, 8.0L * ay);
        q = static_cast<int>(static_cast<long long>(x87Rint((t - ra) / ay)) & 7LL);
        r = x87Prem1(lx, ly);
        if (r == 0.0L)
            r = copysignL(0.0L, lx);
    }
    s.end(fl);
    *quo = (negL(lx) != negL(ly)) ? -q : q;
    return static_cast<T>(r);
}

/// @brief Split into a fraction in `[0.5, 1)` and a power of two.
/// @param x Input value.
/// @param e Receives the exponent.
/// @return Fraction with the sign of `x`.
LD frexpL(LD x, int* e) noexcept
{
    *e = 0;
    if (!finiteL(x) || x == 0.0L)
        return x;
    LdBits b = ldBits(x);
    int ex = static_cast<int>(b.se & 0x7FFFU);
    int adj = 0;
    if (ex == 0) {
        x *= 18446744073709551616.0L;
        b = ldBits(x);
        ex = static_cast<int>(b.se & 0x7FFFU);
        adj = -64;
    }
    *e = ex - 0x3FFE + adj;
    return ldFromBits(b.mant, static_cast<uint16_t>((b.se & 0x8000U) | 0x3FFEU));
}

/// @brief Split into integral and fractional parts.
/// @param x Input value.
/// @param ip Receives the integral part.
/// @return Fractional part with the sign of `x`.
LD modfL(LD x, LD* ip) noexcept
{
    if (infTest(x)) {
        *ip = x;
        return copysignL(0.0L, x);
    }
    if (nanTest(x)) {
        *ip = x;
        return x;
    }
    const LD t = roundInt(x, RoundKind::Trunc);
    *ip = t;
    const LD f = x - t;
    return f == 0.0L ? copysignL(0.0L, x) : f;
}

/// @brief Kernel for `logb`.
/// @param x Input value.
/// @param fl Flags to update.
/// @return Unbiased exponent of `x` as a floating-point value.
LD kLogb(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return infL();
    if (x == 0.0L) {
        fl |= kDivZero;
        return -infL();
    }
    int e = 0;
    frexpL(x, &e);
    return static_cast<LD>(e - 1);
}

/// @brief Compute `ilogb` for any floating-point type.
/// @tparam T Floating-point type.
/// @param x Input value.
/// @return Unbiased exponent, or a special value with an invalid flag.
template <class T>
int ilogbT(T x) noexcept
{
    const LD lx = static_cast<LD>(x);
    if (nanTest(lx)) {
        raiseFlags(kInvalid);
        return FP_ILOGBNAN;
    }
    if (infTest(lx)) {
        raiseFlags(kInvalid);
        return INT_MAX;
    }
    if (lx == 0.0L) {
        raiseFlags(kInvalid);
        return FP_ILOGB0;
    }
    int e = 0;
    frexpL(lx, &e);
    return e - 1;
}

/// @brief Step to the next representable `float` or `double` value.
/// @tparam T Floating-point type.
/// @tparam U Unsigned integer type of the same width.
/// @param x Start value.
/// @param y Direction value.
/// @return Neighbour of `x` toward `y`.
template <class T, class U>
T nextafterT(T x, T y) noexcept
{
    if (x != x || y != y)
        return x + y;
    if (x == y)
        return y;
    constexpr U kSign = static_cast<U>(1) << (sizeof(U) * 8U - 1U);
    U ux;
    __builtin_memcpy(&ux, &x, sizeof(T));
    if (x == static_cast<T>(0.0)) {
        ux = static_cast<U>(1);
        if (y < x)
            ux |= kSign;
    } else if ((x < y) == ((ux & kSign) == 0U)) {
        ux += static_cast<U>(1);
    } else {
        ux -= static_cast<U>(1);
    }
    T r;
    __builtin_memcpy(&r, &ux, sizeof(T));
    const U expMask = sizeof(T) == 4U ? static_cast<U>(0x7F800000U) : static_cast<U>(0x7FF0000000000000ULL);
    const U ex = ux & expMask;
    if (ex == expMask)
        raiseFlags(kOvf | kInx);
    else if (ex == 0U)
        raiseFlags(kUnf | kInx);
    return r;
}

/// @brief Step to the next representable `long double` value.
/// @param x Start value.
/// @param y Direction value.
/// @return Neighbour of `x` toward `y`.
LD nextafterL(LD x, LD y) noexcept
{
    if (nanTest(x) || nanTest(y))
        return x + y;
    if (x == y)
        return y;
    if (x == 0.0L) {
        raiseFlags(kUnf | kInx);
        return ldFromBits(1ULL, static_cast<uint16_t>(y < 0.0L ? 0x8000U : 0U));
    }
    const LdBits b = ldBits(x);
    const uint16_t sign = static_cast<uint16_t>(b.se & 0x8000U);
    const bool up = (x < y) == (sign == 0U);
    int ex = static_cast<int>(b.se & 0x7FFFU);
    uint64_t m = b.mant;
    if (up) {
        if (m == ~0ULL) {
            m = 0x8000000000000000ULL;
            ++ex;
        } else {
            m += 1ULL;
            if (ex == 0 && (m >> 63U) != 0U)
                ex = 1;
        }
    } else if (m == 0x8000000000000000ULL && ex > 1) {
        m = ~0ULL;
        --ex;
    } else if (m == 0x8000000000000000ULL && ex == 1) {
        m = 0x7FFFFFFFFFFFFFFFULL;
        ex = 0;
    } else {
        m -= 1ULL;
    }
    const LD r = ldFromBits(m, static_cast<uint16_t>(sign | static_cast<uint16_t>(ex)));
    if (ex == 0x7FFF)
        raiseFlags(kOvf | kInx);
    else if (ex == 0)
        raiseFlags(kUnf | kInx);
    return r;
}

/// @brief Multiply by a power of two for float and double values.
/// @tparam T Floating-point type.
/// @param x Significand.
/// @param n Binary exponent adjustment.
/// @return `x * 2^n`.
template <class T>
T scalbnT(T x, long n) noexcept
{
    if (x != x || x == static_cast<T>(0.0))
        return x;
    const LD lx = static_cast<LD>(x);
    if (infTest(lx))
        return x;
    return static_cast<T>(scalbnL(lx, n));
}

/// @brief Compute the legacy `scalb` function.
/// @tparam T Floating-point type.
/// @param x Significand.
/// @param fn Exponent as a floating-point value.
/// @return `x * 2^fn`, or `NaN` when `fn` is not an integer.
template <class T>
T scalbT(T x, T fn) noexcept
{
    if (x != x || fn != fn)
        return x * fn;
    if (!__builtin_isfinite(fn)) {
        if (fn > static_cast<T>(0.0))
            return x * fn;
        return x / (-fn);
    }
    if (static_cast<T>(x87Rint(static_cast<LD>(fn))) != fn) {
        raiseFlags(kInvalid);
        return static_cast<T>(nanL());
    }
    if (fn > static_cast<T>(65000.0))
        return scalbnT(x, 65000L);
    if (fn < static_cast<T>(-65000.0))
        return scalbnT(x, -65000L);
    return scalbnT(x, static_cast<long>(fn));
}

/// @brief Compute `fmax` for any floating-point type.
/// @tparam T Floating-point type.
/// @param x First value.
/// @param y Second value.
/// @return Larger value; a number wins over `NaN`.
template <class T>
T fmaxT(T x, T y) noexcept
{
    if (x != x)
        return y;
    if (y != y)
        return x;
    if (x == y) {
        return __builtin_signbit(x) ? y : x;
    }
    return x > y ? x : y;
}

/// @brief Compute `fmin` for any floating-point type.
/// @tparam T Floating-point type.
/// @param x First value.
/// @param y Second value.
/// @return Smaller value; a number wins over `NaN`.
template <class T>
T fminT(T x, T y) noexcept
{
    if (x != x)
        return y;
    if (y != y)
        return x;
    if (x == y) {
        return __builtin_signbit(x) ? x : y;
    }
    return x < y ? x : y;
}

/// @brief Compute `fdim` for any floating-point type.
/// @tparam T Floating-point type.
/// @param x First value.
/// @param y Second value.
/// @return `x - y` when `x > y`, otherwise `+0`.
template <class T>
T fdimT(T x, T y) noexcept
{
    if (x != x || y != y)
        return x + y;
    if (x > y)
        return x - y;
    return static_cast<T>(0.0);
}

/// @brief Copy the sign of `y` onto `x` for float and double values.
/// @tparam T Floating-point type.
/// @param x Magnitude source.
/// @param y Sign source.
/// @return Combined value.
template <class T>
T copysignT(T x, T y) noexcept
{
    return static_cast<T>(copysignL(static_cast<LD>(x), static_cast<LD>(y)));
}

} // namespace

namespace {

/// @brief Compute sine and cosine together.
/// @param x Finite angle in radians.
/// @param s Receives the sine.
/// @param c Receives the cosine.
void sincosCore(LD x, LD& s, LD& c) noexcept
{
    int q = 0;
    const LD r = reducePio2(x, q);
    const LD sr = sinPoly(r);
    const LD cr = cosPoly(r);
    switch (q) {
    case 0:
        s = sr;
        c = cr;
        break;
    case 1:
        s = cr;
        c = -sr;
        break;
    case 2:
        s = -sr;
        c = -cr;
        break;
    default:
        s = -cr;
        c = sr;
        break;
    }
}

/// @brief Compute `exp(-x * x)` with extra precision for `x >= 0`.
/// @param x Non-negative argument.
/// @return `exp(-x * x)`.
LD expNegSquare(LD x) noexcept
{
    const LdBits b = ldBits(x);
    const LD xh = ldFromBits(b.mant & 0xFFFFFFFF00000000ULL, b.se);
    const LD xl = x - xh;
    return expCore(-xh * xh) * expCore(-(xl * (x + xh)));
}

/// @brief Compute `erf(x)` by the positive-term power series for `0 <= x < 6`.
/// @param x Non-negative argument below six.
/// @return Error function value.
LD erfSeries(LD x) noexcept
{
    const DD x2 = twoProd(x, x);
    const DD u2 = ddMulL(x2, 2.0L);
    DD term = ddFrom(x);
    DD sum = ddFrom(x);
    for (int n = 1; n < 700; ++n) {
        term = ddDivL(ddMul(term, u2), static_cast<LD>(2 * n + 1));
        sum = ddAdd(sum, term);
        if (term.hi < sum.hi * 1.0e-40L)
            break;
    }
    const DD e = ddExp(ddNeg(x2));
    return ddRound(ddMul(ddMul(DD { kTwoOverSqrtPiP1, kTwoOverSqrtPiP2 }, e), sum));
}

/// @brief Compute `erfc(x)` by a continued fraction for `x >= 2`.
/// @param x Argument of at least two.
/// @return Complementary error function value.
LD erfcFraction(LD x) noexcept
{
    const int depth = x < 5.0L ? 160 : 60;
    LD t = x;
    for (int k = depth; k >= 1; --k)
        t = x + (0.5L * static_cast<LD>(k)) / t;
    return expNegSquare(x) / (1.7724538509055160272981674833411451827975L * t);
}

/// @brief Kernel for `erf`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Error function value.
LD kErf(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || x == 0.0L)
        return x;
    const LD ax = absL(x);
    LD r = ax >= 6.0L ? 1.0L : erfSeries(ax);
    if (r > 1.0L)
        r = 1.0L;
    return negL(x) ? -r : r;
}

/// @brief Kernel for `erfc`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Complementary error function value.
LD kErfc(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (x == infL())
        return 0.0L;
    if (x == -infL())
        return 2.0L;
    LD r;
    if (x >= 2.0L) {
        r = erfcFraction(x);
        rangeFlags(r, fl);
    } else if (x <= -6.0L) {
        r = 2.0L;
    } else if (x < 0.0L) {
        r = 1.0L + erfSeries(-x);
    } else if (x < 2.0L) {
        r = 1.0L - erfSeries(x);
    } else {
        r = 1.0L;
    }
    return r;
}

/// @brief Evaluate the Taylor series of `lgamma(1 + e)` for small `e`.
/// @param e Offset with `|e| < 0.15`.
/// @return `lgamma(1 + e)`.
LD lgammaNearOne(LD e) noexcept
{
    LD sum = 0.0L;
    LD p = e * e;
    LD sign = 1.0L;
    for (int k = 0; k < 25; ++k) {
        sum += sign * kLgammaTaylor[k] * p;
        p *= e;
        sign = -sign;
    }
    return -kEuler * e + sum;
}

/// @brief Compute `lgamma(z)` for a positive pair with extra precision.
/// @param z0 Positive finite argument.
/// @return Natural logarithm of the gamma function to about 120 bits.
DD lgammaPositiveDD(DD z0) noexcept
{
    const LD x = z0.hi;
    if (x == 1.0L || x == 2.0L)
        return ddFrom(0.0L);
    if (absL(x - 1.0L) < 0.15L)
        return ddFrom(lgammaNearOne(x - 1.0L));
    if (absL(x - 2.0L) < 0.15L)
        return ddFrom(lgammaNearOne(x - 2.0L) + log1pCore(x - 2.0L));
    DD z = z0;
    DD prod = ddFrom(1.0L);
    while (z.hi < 12.0L) {
        prod = ddMul(prod, z);
        z = ddAdd(z, ddFrom(1.0L));
    }
    const DD lz = ddLogPos(z);
    DD r = ddAdd(ddSub(ddMul(ddSub(z, ddFrom(0.5L)), lz), z), DD { kHalfLn2PiP1, kHalfLn2PiP2 });
    LD sum = 0.0L;
    const LD zi = 1.0L / z.hi;
    const LD zi2 = zi * zi;
    LD p = zi;
    for (int k = 0; k < 16; ++k) {
        sum += kStirling[k] * p;
        p *= zi2;
    }
    r = ddAdd(r, ddFrom(sum));
    if (prod.hi != 1.0L)
        r = ddSub(r, ddLogPos(prod));
    return r;
}

/// @brief Compute `|sin(pi * r)|` for `|r| <= 0.5` as a pair.
/// @param r Reduced argument.
/// @return Magnitude of `sin(pi * r)`.
DD sinPiDD(LD r) noexcept
{
    DD sn;
    DD cs;
    if (absL(r) > 0.25L) {
        const LD c = copysignL(0.5L, r) - r;
        ddSinCosSmall(ddMulL(ddPi(), c), sn, cs);
        return cs.hi < 0.0L ? ddNeg(cs) : cs;
    }
    ddSinCosSmall(ddMulL(ddPi(), r), sn, cs);
    return sn.hi < 0.0L ? ddNeg(sn) : sn;
}

/// @brief Compute `ln|gamma(x)|` for a non-integer or positive argument as a pair.
/// @param x Finite argument that is not zero or a negative integer.
/// @return Natural logarithm of the absolute gamma value.
DD lgammaDD(LD x) noexcept
{
    if (x > 0.0L)
        return lgammaPositiveDD(ddFrom(x));
    const LD n = x87Rint(x);
    const DD s = sinPiDD(x - n);
    const DD lp = ddLogPos(ddDiv(ddPi(), s));
    return ddSub(lp, lgammaPositiveDD(twoSum(1.0L, -x)));
}

/// @brief Compute `lgamma` for any finite argument.
/// @param x Argument.
/// @param sign Receives the sign of the gamma function.
/// @param fl Flags to update.
/// @return Natural logarithm of the absolute gamma value.
LD lgammaCore(LD x, int* sign, uint32_t& fl) noexcept
{
    *sign = 1;
    if (nanTest(x))
        return x;
    if (infTest(x))
        return infL();
    if (x == 0.0L) {
        fl |= kDivZero;
        if (negL(x))
            *sign = -1;
        return infL();
    }
    if (x > 0.0L) {
        if (x > 1.0e4900L) {
            fl |= (kOvf | kInx);
            return infL();
        }
        return ddRound(lgammaDD(x));
    }
    const LD n = x87Rint(x);
    if (n == x) {
        fl |= kDivZero;
        return infL();
    }
    const LD fl2 = roundInt(x, RoundKind::Floor);
    *sign = (x87Prem(fl2, 2.0L) == 0.0L) ? 1 : -1;
    return ddRound(lgammaDD(x));
}

/// @brief Kernel for `tgamma`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Gamma function value.
LD kTgamma(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (x == infL())
        return x;
    if (x == -infL())
        return invalidNan(fl);
    if (x == 0.0L) {
        fl |= kDivZero;
        return copysignL(infL(), x);
    }
    if (x > 0.0L) {
        if (x > 1800.0L) {
            fl |= (kOvf | kInx);
            return infL();
        }
        if (x == x87Rint(x) && x <= 25.0L) {
            LD p = 1.0L;
            for (LD k = 2.0L; k < x; k += 1.0L)
                p *= k;
            return p;
        }
        const DD u = lgammaDD(x);
        LD g = ddRound(ddExp(u));
        rangeFlags(g, fl);
        return g;
    }
    const LD n = x87Rint(x);
    if (n == x)
        return invalidNan(fl);
    const LD fl2 = roundInt(x, RoundKind::Floor);
    const bool evenFloor = (x87Prem(fl2, 2.0L) == 0.0L);
    if (x < -1800.0L) {
        fl |= (kUnf | kInx);
        return evenFloor ? 0.0L : -0.0L;
    }
    const DD u = lgammaDD(x);
    const LD r = ddRound(ddExp(u));
    LD res = r;
    rangeFlags(res, fl);
    return evenFloor ? res : -res;
}

} // namespace

namespace {

/// @brief Result of the Bessel function setup for one argument.
struct BesselSet {
    /// @brief Bessel function of the first kind, order zero.
    LD j0;
    /// @brief Bessel function of the first kind, order one.
    LD j1;
    /// @brief Bessel function of the second kind, order zero.
    LD y0;
    /// @brief Bessel function of the second kind, order one.
    LD y1;
    /// @brief Bessel function of the first kind of the requested order.
    LD jn;
};

/// @brief Evaluate `J(n, x)` by its power series for small `x`.
/// @param n Order, zero or more.
/// @param x Argument with `0 < x < 1`.
/// @return Bessel function value.
LD besselSeries(int n, LD x) noexcept
{
    const LD h = 0.5L * x;
    LD term = 1.0L;
    for (int i = 1; i <= n; ++i)
        term *= h / static_cast<LD>(i);
    LD sum = term;
    const LD q = -h * h;
    for (int k = 1; k < 60; ++k) {
        term *= q / (static_cast<LD>(k) * static_cast<LD>(n + k));
        sum += term;
        if (absL(term) < 1.0e-24L * absL(sum))
            break;
    }
    return sum;
}

/// @brief Compute `J0`, `J1`, `Y0`, `Y1` and `J(n)` for `0 < x < 25` or large `n`.
/// @param x Positive argument.
/// @param n Requested extra order, zero or more.
/// @return Bessel function values.
BesselSet besselMiller(LD x, int n) noexcept
{
    BesselSet out { };
    if (x < 1.0L) {
        LD jv[64];
        for (int k = 0; k < 64; ++k)
            jv[k] = besselSeries(k, x);
        out.j0 = jv[0];
        out.j1 = jv[1];
        out.jn = n < 64 ? jv[n] : besselSeries(n, x);
        LD a = 0.0L;
        LD d = 0.0L;
        for (int k = 1; 2 * k + 1 < 64; ++k) {
            const LD sg = (k & 1) != 0 ? 1.0L : -1.0L;
            a += sg * jv[2 * k] / static_cast<LD>(k);
            d += sg * (jv[2 * k - 1] - jv[2 * k + 1]) / static_cast<LD>(k);
        }
        const LD lg = x87Yl2x(0.5L * x, kLn2) + kEuler;
        const LD twoOverPi = 2.0L / kPiL;
        out.y0 = twoOverPi * (lg * jv[0] + 2.0L * a);
        out.y1 = -twoOverPi * (jv[0] / x - lg * jv[1] + d);
        return out;
    }
    int top = n > static_cast<int>(x) ? n : static_cast<int>(x);
    int m = top + 60;
    if ((m & 1) != 0)
        ++m;
    LD jp = 0.0L;
    LD jc = 1.0e-200L;
    LD sum = 0.0L;
    LD a = 0.0L;
    LD d = 0.0L;
    LD jn = 0.0L;
    LD jOne = 0.0L;
    const LD inv = 2.0L / x;
    for (int k = m; k >= 1; --k) {
        // jc holds J(k), jp holds J(k + 1), jm holds J(k - 1).
        const LD jm = inv * static_cast<LD>(k) * jc - jp;
        if (k == n)
            jn = jc;
        if (k == 1)
            jOne = jc;
        if ((k & 1) == 0) {
            const int h = k / 2;
            const LD sg = (h & 1) != 0 ? 1.0L : -1.0L;
            sum += 2.0L * jc;
            a += sg * jc / static_cast<LD>(h);
            d += sg * (jm - jp) / static_cast<LD>(h);
        }
        jp = jc;
        jc = jm;
        if (absL(jc) > 1.0e1000L) {
            const LD sc = 1.0e-1000L;
            jc *= sc;
            jp *= sc;
            sum *= sc;
            a *= sc;
            d *= sc;
            jn *= sc;
            jOne *= sc;
        }
    }
    // jc now holds J(0).
    if (n == 0)
        jn = jc;
    sum += jc;
    const LD j0 = jc / sum;
    const LD j1 = jOne / sum;
    out.j0 = j0;
    out.j1 = j1;
    out.jn = jn / sum;
    const LD lg = x87Yl2x(0.5L * x, kLn2) + kEuler;
    const LD twoOverPi = 2.0L / kPiL;
    out.y0 = twoOverPi * (lg * j0 + 2.0L * a / sum);
    out.y1 = -twoOverPi * (j0 / x - lg * j1 + d / sum);
    return out;
}

/// @brief Compute order zero or one Bessel functions with the Hankel expansion.
/// @param nu Order, zero or one.
/// @param x Argument of at least 25.
/// @param jv Receives `J(nu, x)`.
/// @param yv Receives `Y(nu, x)`.
void besselHankel(int nu, LD x, LD& jv, LD& yv) noexcept
{
    const LD mu = 4.0L * static_cast<LD>(nu * nu);
    LD p = 1.0L;
    LD q = 0.0L;
    LD term = 1.0L;
    LD prev = 1.0e30L;
    for (int k = 1; k < 80; ++k) {
        const LD odd = static_cast<LD>(2 * k - 1);
        term *= (mu - odd * odd) / (static_cast<LD>(k) * 8.0L * x);
        if (absL(term) > prev)
            break;
        prev = absL(term);
        const bool even = (k & 1) == 0;
        const int half = even ? k / 2 : (k - 1) / 2;
        const LD sg = (half & 1) != 0 ? -1.0L : 1.0L;
        if (even)
            p += sg * term;
        else
            q += sg * term;
        if (prev < 1.0e-22L)
            break;
    }
    LD s;
    LD c;
    sincosCore(x, s, c);
    const LD r2 = 0.70710678118654752440084436210484903928L;
    LD cc;
    LD ss;
    if (nu == 0) {
        cc = (c + s) * r2;
        ss = (s - c) * r2;
    } else {
        cc = (s - c) * r2;
        ss = -(s + c) * r2;
    }
    const LD sc = x87Sqrt(2.0L / (kPiL * x));
    jv = sc * (p * cc - q * ss);
    yv = sc * (p * ss + q * cc);
}

/// @brief Compute all required Bessel values for a positive finite argument.
/// @param x Positive finite argument.
/// @param n Extra order (zero or more) for `J(n, x)`.
/// @return Bessel function values.
BesselSet besselAll(LD x, int n) noexcept
{
    if (x < 25.0L || static_cast<LD>(n) >= x)
        return besselMiller(x, n);
    BesselSet out { };
    besselHankel(0, x, out.j0, out.y0);
    besselHankel(1, x, out.j1, out.y1);
    LD a = out.j0;
    LD b = out.j1;
    if (n == 0)
        out.jn = a;
    else if (n == 1)
        out.jn = b;
    for (int k = 1; k < n; ++k) {
        const LD c = (2.0L * static_cast<LD>(k) / x) * b - a;
        a = b;
        b = c;
        if (k + 1 == n)
            out.jn = c;
    }
    return out;
}

/// @brief Kernel for `j0`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Bessel function of the first kind, order zero.
LD kJ0(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x))
        return x;
    if (infTest(x))
        return 0.0L;
    const LD ax = absL(x);
    if (ax < 1.0e-12L)
        return 1.0L;
    return besselAll(ax, 0).j0;
}

/// @brief Kernel for `j1`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Bessel function of the first kind, order one.
LD kJ1(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || x == 0.0L)
        return x;
    if (infTest(x))
        return 0.0L;
    const LD ax = absL(x);
    const LD r = ax < 1.0e-12L ? 0.5L * ax : besselAll(ax, 1).j1;
    return negL(x) ? -r : r;
}

/// @brief Check the argument domain of a second-kind Bessel function.
/// @param x Argument.
/// @param fl Flags to update.
/// @param out Receives a result when the argument is special.
/// @return True when `out` holds the final result.
bool yDomain(LD x, uint32_t& fl, LD& out) noexcept
{
    if (nanTest(x)) {
        out = x;
        return true;
    }
    if (x < 0.0L) {
        out = invalidNan(fl);
        return true;
    }
    if (x == 0.0L) {
        fl |= kDivZero;
        out = -infL();
        return true;
    }
    if (infTest(x)) {
        out = 0.0L;
        return true;
    }
    return false;
}

/// @brief Kernel for `y0`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Bessel function of the second kind, order zero.
LD kY0(LD x, uint32_t& fl) noexcept
{
    LD out;
    if (yDomain(x, fl, out))
        return out;
    return besselAll(x, 0).y0;
}

/// @brief Kernel for `y1`.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Bessel function of the second kind, order one.
LD kY1(LD x, uint32_t& fl) noexcept
{
    LD out;
    if (yDomain(x, fl, out))
        return out;
    const LD r = besselAll(x, 1).y1;
    rangeFlags(r, fl);
    return r;
}

/// @brief Compute `jn` for an integer order and any argument.
/// @param n Order.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Bessel function of the first kind.
LD jnCore(int n, LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x))
        return x;
    bool neg = false;
    if (n < 0) {
        n = -n;
        neg = (n & 1) != 0;
    }
    if (negL(x)) {
        x = -x;
        neg = neg != ((n & 1) != 0);
    }
    if (infTest(x))
        return 0.0L;
    if (x == 0.0L && n == 0)
        return 1.0L;
    if (x == 0.0L)
        return neg ? -0.0L : 0.0L;
    const LD r = besselAll(x, n).jn;
    return neg ? -r : r;
}

/// @brief Compute `yn` for an integer order and positive argument.
/// @param n Order.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Bessel function of the second kind.
LD ynCore(int n, LD x, uint32_t& fl) noexcept
{
    bool neg = false;
    if (n < 0) {
        n = -n;
        neg = (n & 1) != 0;
    }
    LD out;
    if (yDomain(x, fl, out))
        return (neg && infTest(out)) ? -out : out;
    const BesselSet b = besselAll(x, 0);
    LD r;
    if (n == 0) {
        r = b.y0;
    } else if (n == 1) {
        r = b.y1;
    } else {
        LD a = b.y0;
        LD c = b.y1;
        for (int k = 1; k < n; ++k) {
            const LD t = (2.0L * static_cast<LD>(k) / x) * c - a;
            a = c;
            c = t;
            if (infTest(c))
                break;
        }
        r = c;
    }
    rangeFlags(r, fl);
    return neg ? -r : r;
}

} // namespace

namespace {

/// @brief Format parameters for the generic fused multiply-add.
/// @tparam T Floating-point type.
template <class T>
struct FmaTraits;

/// @brief Format parameters for `float`.
template <>
struct FmaTraits<float> {
    /// @brief Significand width in bits.
    static constexpr int kBits = 24;
    /// @brief Exponent of the smallest normal number.
    static constexpr int kEmin = -126;
    /// @brief Exponent of the largest finite number.
    static constexpr int kEmax = 127;
};

/// @brief Format parameters for `double`.
template <>
struct FmaTraits<double> {
    /// @brief Significand width in bits.
    static constexpr int kBits = 53;
    /// @brief Exponent of the smallest normal number.
    static constexpr int kEmin = -1022;
    /// @brief Exponent of the largest finite number.
    static constexpr int kEmax = 1023;
};

/// @brief Format parameters for `long double`.
template <>
struct FmaTraits<long double> {
    /// @brief Significand width in bits.
    static constexpr int kBits = 64;
    /// @brief Exponent of the smallest normal number.
    static constexpr int kEmin = -16382;
    /// @brief Exponent of the largest finite number.
    static constexpr int kEmax = 16383;
};

/// @brief Biased exponent of an extended value with subnormals counted as one.
/// @param se Sign and biased exponent field.
/// @return Effective biased exponent.
inline int effectiveExp(uint16_t se) noexcept
{
    const int e = static_cast<int>(se & 0x7FFFU);
    return e == 0 ? 1 : e;
}

/// @brief Unsigned 128-bit integer used for exact intermediate sums.
using U128 = unsigned __int128;

/// @brief Find the position of the highest set bit.
/// @param v Non-zero value.
/// @return Zero-based bit index.
int topBit(U128 v) noexcept
{
    const uint64_t hi = static_cast<uint64_t>(v >> 64U);
    if (hi != 0U)
        return 127 - __builtin_clzll(hi);
    return 63 - __builtin_clzll(static_cast<uint64_t>(v));
}

/// @brief Read the rounding mode from `MXCSR`.
/// @return Rounding code (0 nearest, 1 down, 2 up, 3 toward zero).
int currentRound() noexcept
{
    uint32_t mx = 0U;
    __asm__ volatile("stmxcsr %0" : "=m"(mx));
    return static_cast<int>((mx >> 13U) & 3U);
}

/// @brief Compute a fused multiply-add with a single rounding.
/// @tparam T Floating-point type (`float` or `double`).
/// @param x First factor.
/// @param y Second factor.
/// @param z Addend.
/// @return `x * y + z` rounded once.
template <class T>
T fmaT(T x, T y, T z) noexcept
{
    using Tr = FmaTraits<T>;
    if (!__builtin_isfinite(x) || !__builtin_isfinite(y) || !__builtin_isfinite(z) || x == static_cast<T>(0.0)
        || y == static_cast<T>(0.0))
        return x * y + z;
    if (z == static_cast<T>(0.0))
        return x * y;
    const LdBits bx = ldBits(static_cast<LD>(x));
    const LdBits by = ldBits(static_cast<LD>(y));
    const LdBits bz = ldBits(static_cast<LD>(z));
    const bool sp = ((bx.se ^ by.se) & 0x8000U) != 0U;
    const bool sz = (bz.se & 0x8000U) != 0U;
    int ep = effectiveExp(bx.se) + effectiveExp(by.se) - 2 * (16383 + 63);
    int ez = effectiveExp(bz.se) - 16383 - 63;
    U128 p = static_cast<U128>(bx.mant) * by.mant;
    U128 zz = bz.mant;
    // Normalise both operands so the top bit sits at bit 126.
    int tp = topBit(p);
    if (tp > 126) {
        const unsigned drop = static_cast<unsigned>(tp - 126);
        const bool lost = (p & ((static_cast<U128>(1) << drop) - 1U)) != 0U;
        p >>= drop;
        if (lost)
            p |= 1U;
        ep += tp - 126;
    } else {
        p <<= static_cast<unsigned>(126 - tp);
        ep -= 126 - tp;
    }
    const int tz = topBit(zz);
    zz <<= static_cast<unsigned>(126 - tz);
    ez -= 126 - tz;
    bool signA = sp;
    bool signB = sz;
    U128 a = p;
    U128 b = zz;
    int ea = ep;
    int eb = ez;
    const int topP = ep + 126;
    const int topZ = ez + 126;
    if (topZ > topP || (topZ == topP && zz > p)) {
        a = zz;
        b = p;
        ea = ez;
        eb = ep;
        signA = sz;
        signB = sp;
    }
    const int d = ea - eb;
    bool sticky = false;
    if (d >= 128) {
        sticky = b != 0U;
        b = 0U;
    } else if (d > 0) {
        const U128 lost = b & ((static_cast<U128>(1) << static_cast<unsigned>(d)) - 1U);
        sticky = lost != 0U;
        b >>= static_cast<unsigned>(d);
    }
    if (sticky)
        b |= 1U;
    U128 s;
    bool neg = signA;
    if (signA == signB) {
        s = a + b;
    } else {
        s = a - b;
        if (s == 0U) {
            const int rm = currentRound();
            return rm == 1 ? static_cast<T>(-0.0) : static_cast<T>(0.0);
        }
    }
    const int t = topBit(s);
    const int etop = ea + t;
    int lsb = etop - (Tr::kBits - 1);
    const int lsbMin = Tr::kEmin - (Tr::kBits - 1);
    const bool tiny = etop < Tr::kEmin;
    if (lsb < lsbMin)
        lsb = lsbMin;
    const int drop = lsb - ea;
    U128 q;
    bool inexact = false;
    bool incr = false;
    const int rm = currentRound();
    if (drop <= 0) {
        q = s << static_cast<unsigned>(-drop);
    } else {
        int cmp;
        if (drop > 128) {
            q = 0U;
            inexact = true;
            cmp = -1;
        } else if (drop == 128) {
            q = 0U;
            const U128 half = static_cast<U128>(1) << 127U;
            inexact = s != 0U;
            cmp = s > half ? 1 : (s == half ? 0 : -1);
        } else {
            q = s >> static_cast<unsigned>(drop);
            const U128 rem = s & ((static_cast<U128>(1) << static_cast<unsigned>(drop)) - 1U);
            const U128 half = static_cast<U128>(1) << static_cast<unsigned>(drop - 1);
            inexact = rem != 0U;
            cmp = rem > half ? 1 : (rem == half ? 0 : -1);
        }
        if (rm == 0)
            incr = cmp > 0 || (cmp == 0 && (q & 1U) != 0U);
        else if (rm == 1)
            incr = neg && inexact;
        else if (rm == 2)
            incr = !neg && inexact;
        if (incr)
            q += 1U;
    }
    if ((q >> 64U) != 0U) {
        q >>= 1U;
        lsb += 1;
    }
    uint32_t fl = 0U;
    if (inexact)
        fl |= kInx;
    if (tiny && inexact)
        fl |= kUnf;
    const int qTop = q == 0U ? -1000000 : topBit(q);
    const int resExp = lsb + qTop;
    T r;
    if (q != 0U && resExp > Tr::kEmax) {
        fl |= (kOvf | kInx);
        const bool toInf = rm == 0 || (rm == 1 && neg) || (rm == 2 && !neg);
        if (toInf)
            r = neg ? -__builtin_inf() : __builtin_inf();
        else
            r = static_cast<T>(scalbnL(
                static_cast<LD>(Tr::kBits >= 64 ? ~0ULL : ((static_cast<uint64_t>(1) << (Tr::kBits & 63)) - 1U)),
                Tr::kEmax - (Tr::kBits - 1)));
        if (!toInf && neg)
            r = -r;
    } else {
        const LD v = scalbnL(static_cast<LD>(static_cast<uint64_t>(q)), lsb);
        r = static_cast<T>(neg ? -v : v);
    }
    raiseFlags(fl);
    return r;
}

} // namespace

/// @brief Sign of the gamma function set by `lgamma`.
extern "C" int signgam = 1;

namespace {

/// @brief Compute `lgamma` for a narrow type and report the gamma sign.
/// @tparam T Result type.
/// @param x Argument.
/// @param sign Receives the sign of the gamma function.
/// @return Natural logarithm of the absolute gamma value.
template <class T>
T lgammaT(T x, int* sign) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r = lgammaCore(static_cast<LD>(x), sign, fl);
    s.end(fl);
    r = postFix(r, fl);
    return static_cast<T>(r);
}

/// @brief Compute `sincos` for any floating-point type.
/// @tparam T Floating-point type.
/// @param x Angle in radians.
/// @param sp Receives the sine.
/// @param cp Receives the cosine.
template <class T>
void sincosT(T x, T* sp, T* cp) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    const LD lx = static_cast<LD>(x);
    LD sv;
    LD cv;
    if (nanTest(lx)) {
        sv = lx;
        cv = lx;
    } else if (infTest(lx)) {
        fl |= kInvalid;
        sv = nanL();
        cv = nanL();
    } else if (lx == 0.0L) {
        sv = lx;
        cv = 1.0L;
    } else {
        sincosCore(lx, sv, cv);
    }
    s.end(fl);
    *sp = static_cast<T>(sv);
    *cp = static_cast<T>(cv);
}

/// @brief Compute `jn` or `yn` for a narrow type.
/// @tparam T Result type.
/// @param first True for `jn`, false for `yn`.
/// @param n Order.
/// @param x Argument.
/// @return Bessel function value.
template <class T>
T besselNT(bool first, int n, T x) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r = first ? jnCore(n, static_cast<LD>(x), fl) : ynCore(n, static_cast<LD>(x), fl);
    s.end(fl);
    r = postFix(r, fl);
    return static_cast<T>(r);
}

/// @brief Square root of a `double` with the `SSE` unit.
/// @param x Input value.
/// @return Square root rounded in the current mode.
inline double sseSqrt(double x) noexcept
{
    double r;
    __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x));
    return r;
}

/// @brief Square root of a `float` with the `SSE` unit.
/// @param x Input value.
/// @return Square root rounded in the current mode.
inline float sseSqrtf(float x) noexcept
{
    float r;
    __asm__("sqrtss %1, %0" : "=x"(r) : "x"(x));
    return r;
}

/// @brief Next step for `nexttoward` on a narrow type.
/// @tparam T Floating-point type.
/// @tparam U Unsigned integer type of the same width.
/// @param x Start value.
/// @param y Direction value.
/// @return Neighbour of `x` toward `y`.
template <class T, class U>
T nexttowardT(T x, LD y) noexcept
{
    if (x != x || y != y)
        return static_cast<T>(static_cast<LD>(x) + y);
    if (static_cast<LD>(x) == y)
        return static_cast<T>(y);
    return nextafterT<T, U>(x, static_cast<LD>(x) < y ? static_cast<T>(infL()) : -static_cast<T>(infL()));
}

} // namespace

namespace {

/// @brief Wrap a kernel so a tiny argument returned unchanged raises inexact and underflow.
/// @tparam K Wrapped kernel.
/// @param x Argument.
/// @param fl Flags to update.
/// @return Kernel result.
template <Kern1 K>
LD withTiny(LD x, uint32_t& fl) noexcept
{
    const LD r = K(x, fl);
    if (r == x && x != 0.0L && finiteL(x))
        fl |= kTinyId;
    return r;
}

} // namespace

/// @brief Define the three precision variants of a one-argument kernel function.
#define VICTORIOS_MATH1(name, kern)                                     \
    extern "C" double name(double x) { return call1<double>(kern, x); } \
    extern "C" float name##f(float x) { return call1<float>(kern, x); } \
    extern "C" long double name##l(long double x) { return call1<long double>(kern, x); }

/// @brief Define the three precision variants of a two-argument kernel function.
#define VICTORIOS_MATH2(name, kern)                                                  \
    extern "C" double name(double x, double y) { return call2<double>(kern, x, y); } \
    extern "C" float name##f(float x, float y) { return call2<float>(kern, x, y); }  \
    extern "C" long double name##l(long double x, long double y) { return call2<long double>(kern, x, y); }

/// @brief Define the three precision variants of a templated one-argument function.
#define VICTORIOS_MATHT1(name, expr)                             \
    extern "C" double name(double x) { return expr<double>(x); } \
    extern "C" float name##f(float x) { return expr<float>(x); } \
    extern "C" long double name##l(long double x) { return expr<long double>(x); }

VICTORIOS_MATH1(exp, kExp)
VICTORIOS_MATH1(exp2, kExp2)
VICTORIOS_MATH1(exp10, kExp10)
VICTORIOS_MATH1(pow10, kExp10)
VICTORIOS_MATH1(expm1, withTiny<kExpm1>)
VICTORIOS_MATH1(log, kLog)
VICTORIOS_MATH1(log2, kLog2)
VICTORIOS_MATH1(log10, kLog10)
VICTORIOS_MATH1(log1p, withTiny<kLog1p>)
VICTORIOS_MATH1(sin, withTiny<kSin>)
VICTORIOS_MATH1(cos, kCos)
VICTORIOS_MATH1(tan, withTiny<kTan>)
VICTORIOS_MATH1(asin, withTiny<kAsin>)
VICTORIOS_MATH1(acos, kAcos)
VICTORIOS_MATH1(atan, withTiny<kAtan>)
VICTORIOS_MATH1(sinh, withTiny<kSinh>)
VICTORIOS_MATH1(cosh, kCosh)
VICTORIOS_MATH1(tanh, withTiny<kTanh>)
VICTORIOS_MATH1(asinh, withTiny<kAsinh>)
VICTORIOS_MATH1(acosh, kAcosh)
VICTORIOS_MATH1(atanh, withTiny<kAtanh>)
VICTORIOS_MATH1(cbrt, kCbrt)
VICTORIOS_MATH1(erf, kErf)
VICTORIOS_MATH1(erfc, kErfc)
VICTORIOS_MATH1(tgamma, kTgamma)
VICTORIOS_MATH1(logb, kLogb)
VICTORIOS_MATH2(pow, kPow)
VICTORIOS_MATH2(atan2, kAtan2)
VICTORIOS_MATH2(hypot, kHypot)
VICTORIOS_MATH2(fmod, kFmod)
VICTORIOS_MATH2(remainder, kRemainder)
VICTORIOS_MATH2(drem, kRemainder)

extern "C" {

/// @brief Compute `lgamma` and store the sign in `signgam`.
/// @param x Argument.
/// @return Natural logarithm of the absolute gamma value.
double lgamma(double x)
{
    int sg = 1;
    const double r = lgammaT<double>(x, &sg);
    signgam = sg;
    return r;
}

/// @brief Compute float `lgamma` and store the sign in `signgam`.
/// @param x Argument.
/// @return Natural logarithm of the absolute gamma value.
float lgammaf(float x)
{
    int sg = 1;
    const float r = lgammaT<float>(x, &sg);
    signgam = sg;
    return r;
}

/// @brief Compute long double `lgamma` and store the sign in `signgam`.
/// @param x Argument.
/// @return Natural logarithm of the absolute gamma value.
long double lgammal(long double x)
{
    int sg = 1;
    const long double r = lgammaT<long double>(x, &sg);
    signgam = sg;
    return r;
}

/// @brief Reentrant `lgamma`.
/// @param x Argument.
/// @param signp Receives the sign of the gamma function.
/// @return Natural logarithm of the absolute gamma value.
double lgamma_r(double x, int* signp)
{
    return lgammaT<double>(x, signp);
}

/// @brief Reentrant float `lgamma`.
/// @param x Argument.
/// @param signp Receives the sign of the gamma function.
/// @return Natural logarithm of the absolute gamma value.
float lgammaf_r(float x, int* signp)
{
    return lgammaT<float>(x, signp);
}

/// @brief Reentrant long double `lgamma`.
/// @param x Argument.
/// @param signp Receives the sign of the gamma function.
/// @return Natural logarithm of the absolute gamma value.
long double lgammal_r(long double x, int* signp)
{
    return lgammaT<long double>(x, signp);
}

/// @brief Sine and cosine of a double value.
/// @param x Angle in radians.
/// @param s Receives the sine.
/// @param c Receives the cosine.
void sincos(double x, double* s, double* c)
{
    sincosT<double>(x, s, c);
}

/// @brief Sine and cosine of a float value.
/// @param x Angle in radians.
/// @param s Receives the sine.
/// @param c Receives the cosine.
void sincosf(float x, float* s, float* c)
{
    sincosT<float>(x, s, c);
}

/// @brief Sine and cosine of a long double value.
/// @param x Angle in radians.
/// @param s Receives the sine.
/// @param c Receives the cosine.
void sincosl(long double x, long double* s, long double* c)
{
    sincosT<long double>(x, s, c);
}

/// @brief Bessel function of the first kind, order zero.
/// @param x Argument.
/// @return `J0(x)`.
double j0(double x)
{
    return call1<double>(kJ0, x);
}

/// @brief Bessel function of the first kind, order zero (float).
/// @param x Argument.
/// @return `J0(x)`.
float j0f(float x)
{
    return call1<float>(kJ0, x);
}

/// @brief Bessel function of the first kind, order one.
/// @param x Argument.
/// @return `J1(x)`.
double j1(double x)
{
    return call1<double>(kJ1, x);
}

/// @brief Bessel function of the first kind, order one (float).
/// @param x Argument.
/// @return `J1(x)`.
float j1f(float x)
{
    return call1<float>(kJ1, x);
}

/// @brief Bessel function of the second kind, order zero.
/// @param x Argument.
/// @return `Y0(x)`.
double y0(double x)
{
    return call1<double>(kY0, x);
}

/// @brief Bessel function of the second kind, order zero (float).
/// @param x Argument.
/// @return `Y0(x)`.
float y0f(float x)
{
    return call1<float>(kY0, x);
}

/// @brief Bessel function of the second kind, order one.
/// @param x Argument.
/// @return `Y1(x)`.
double y1(double x)
{
    return call1<double>(kY1, x);
}

/// @brief Bessel function of the second kind, order one (float).
/// @param x Argument.
/// @return `Y1(x)`.
float y1f(float x)
{
    return call1<float>(kY1, x);
}

/// @brief Bessel function of the first kind of integer order.
/// @param n Order.
/// @param x Argument.
/// @return `Jn(x)`.
double jn(int n, double x)
{
    return besselNT<double>(true, n, x);
}

/// @brief Bessel function of the first kind of integer order (float).
/// @param n Order.
/// @param x Argument.
/// @return `Jn(x)`.
float jnf(int n, float x)
{
    return besselNT<float>(true, n, x);
}

/// @brief Bessel function of the second kind of integer order.
/// @param n Order.
/// @param x Argument.
/// @return `Yn(x)`.
double yn(int n, double x)
{
    return besselNT<double>(false, n, x);
}

/// @brief Bessel function of the second kind of integer order (float).
/// @param n Order.
/// @param x Argument.
/// @return `Yn(x)`.
float ynf(int n, float x)
{
    return besselNT<float>(false, n, x);
}

/// @brief Square root of a double value.
/// @param x Input value.
/// @return Square root of `x`.
double sqrt(double x)
{
    return sseSqrt(x);
}

/// @brief Square root of a float value.
/// @param x Input value.
/// @return Square root of `x`.
float sqrtf(float x)
{
    return sseSqrtf(x);
}

/// @brief Square root of a long double value.
/// @param x Input value.
/// @return Square root of `x`.
long double sqrtl(long double x)
{
    return x87Sqrt(x);
}

/// @brief Absolute value of a double.
/// @param x Input value.
/// @return Magnitude of `x`.
double fabs(double x)
{
    return __builtin_fabs(x);
}

/// @brief Absolute value of a float.
/// @param x Input value.
/// @return Magnitude of `x`.
float fabsf(float x)
{
    return __builtin_fabsf(x);
}

/// @brief Absolute value of a long double.
/// @param x Input value.
/// @return Magnitude of `x`.
long double fabsl(long double x)
{
    return absL(x);
}

/// @brief Combine the magnitude of `x` with the sign of `y`.
/// @param x Magnitude source.
/// @param y Sign source.
/// @return Combined value.
double copysign(double x, double y)
{
    return __builtin_copysign(x, y);
}

/// @brief Combine the magnitude of `x` with the sign of `y` (float).
/// @param x Magnitude source.
/// @param y Sign source.
/// @return Combined value.
float copysignf(float x, float y)
{
    return __builtin_copysignf(x, y);
}

/// @brief Combine the magnitude of `x` with the sign of `y` (long double).
/// @param x Magnitude source.
/// @param y Sign source.
/// @return Combined value.
long double copysignl(long double x, long double y)
{
    return copysignL(x, y);
}

/// @brief Largest integral value not above `x`.
/// @param x Input value.
/// @return Floor of `x`.
double floor(double x)
{
    return roundT<double>(x, RoundKind::Floor);
}

/// @brief Largest integral value not above `x` (float).
/// @param x Input value.
/// @return Floor of `x`.
float floorf(float x)
{
    return roundT<float>(x, RoundKind::Floor);
}

/// @brief Largest integral value not above `x` (long double).
/// @param x Input value.
/// @return Floor of `x`.
long double floorl(long double x)
{
    return roundInt(x, RoundKind::Floor);
}

/// @brief Smallest integral value not below `x`.
/// @param x Input value.
/// @return Ceiling of `x`.
double ceil(double x)
{
    return roundT<double>(x, RoundKind::Ceil);
}

/// @brief Smallest integral value not below `x` (float).
/// @param x Input value.
/// @return Ceiling of `x`.
float ceilf(float x)
{
    return roundT<float>(x, RoundKind::Ceil);
}

/// @brief Smallest integral value not below `x` (long double).
/// @param x Input value.
/// @return Ceiling of `x`.
long double ceill(long double x)
{
    return roundInt(x, RoundKind::Ceil);
}

/// @brief Integral part of `x`.
/// @param x Input value.
/// @return `x` truncated toward zero.
double trunc(double x)
{
    return roundT<double>(x, RoundKind::Trunc);
}

/// @brief Integral part of `x` (float).
/// @param x Input value.
/// @return `x` truncated toward zero.
float truncf(float x)
{
    return roundT<float>(x, RoundKind::Trunc);
}

/// @brief Integral part of `x` (long double).
/// @param x Input value.
/// @return `x` truncated toward zero.
long double truncl(long double x)
{
    return roundInt(x, RoundKind::Trunc);
}

/// @brief Round `x` to the nearest integer, halfway cases away from zero.
/// @param x Input value.
/// @return Rounded value.
double round(double x)
{
    return roundT<double>(x, RoundKind::Round);
}

/// @brief Round `x` to the nearest integer, halfway cases away from zero (float).
/// @param x Input value.
/// @return Rounded value.
float roundf(float x)
{
    return roundT<float>(x, RoundKind::Round);
}

/// @brief Round `x` to the nearest integer, halfway cases away from zero (long double).
/// @param x Input value.
/// @return Rounded value.
long double roundl(long double x)
{
    return roundInt(x, RoundKind::Round);
}

/// @brief Round to an integer in the current rounding mode, raising inexact.
/// @param x Input value.
/// @return Rounded value.
double rint(double x)
{
    return rintT<double>(x);
}

/// @brief Round to an integer in the current rounding mode, raising inexact (float).
/// @param x Input value.
/// @return Rounded value.
float rintf(float x)
{
    return rintT<float>(x);
}

/// @brief Round to an integer in the current rounding mode, raising inexact (long double).
/// @param x Input value.
/// @return Rounded value.
long double rintl(long double x)
{
    return rintT<long double>(x);
}

/// @brief Round to an integer in the current rounding mode without inexact.
/// @param x Input value.
/// @return Rounded value.
double nearbyint(double x)
{
    return nearbyintT<double>(x);
}

/// @brief Round to an integer in the current rounding mode without inexact (float).
/// @param x Input value.
/// @return Rounded value.
float nearbyintf(float x)
{
    return nearbyintT<float>(x);
}

/// @brief Round to an integer in the current rounding mode without inexact (long double).
/// @param x Input value.
/// @return Rounded value.
long double nearbyintl(long double x)
{
    return nearbyintT<long double>(x);
}

/// @brief Round to a `long` in the current rounding mode.
/// @param x Input value.
/// @return Rounded integer.
long lrint(double x)
{
    return static_cast<long>(lrintT<double>(x));
}

/// @brief Round to a `long` in the current rounding mode (float).
/// @param x Input value.
/// @return Rounded integer.
long lrintf(float x)
{
    return static_cast<long>(lrintT<float>(x));
}

/// @brief Round to a `long` in the current rounding mode (long double).
/// @param x Input value.
/// @return Rounded integer.
long lrintl(long double x)
{
    return static_cast<long>(lrintT<long double>(x));
}

/// @brief Round to a `long long` in the current rounding mode.
/// @param x Input value.
/// @return Rounded integer.
long long llrint(double x)
{
    return lrintT<double>(x);
}

/// @brief Round to a `long long` in the current rounding mode (float).
/// @param x Input value.
/// @return Rounded integer.
long long llrintf(float x)
{
    return lrintT<float>(x);
}

/// @brief Round to a `long long` in the current rounding mode (long double).
/// @param x Input value.
/// @return Rounded integer.
long long llrintl(long double x)
{
    return lrintT<long double>(x);
}

/// @brief Round to a `long`, halfway cases away from zero.
/// @param x Input value.
/// @return Rounded integer.
long lround(double x)
{
    return static_cast<long>(lroundT<double>(x));
}

/// @brief Round to a `long`, halfway cases away from zero (float).
/// @param x Input value.
/// @return Rounded integer.
long lroundf(float x)
{
    return static_cast<long>(lroundT<float>(x));
}

/// @brief Round to a `long`, halfway cases away from zero (long double).
/// @param x Input value.
/// @return Rounded integer.
long lroundl(long double x)
{
    return static_cast<long>(lroundT<long double>(x));
}

/// @brief Round to a `long long`, halfway cases away from zero.
/// @param x Input value.
/// @return Rounded integer.
long long llround(double x)
{
    return lroundT<double>(x);
}

/// @brief Round to a `long long`, halfway cases away from zero (float).
/// @param x Input value.
/// @return Rounded integer.
long long llroundf(float x)
{
    return lroundT<float>(x);
}

/// @brief Round to a `long long`, halfway cases away from zero (long double).
/// @param x Input value.
/// @return Rounded integer.
long long llroundl(long double x)
{
    return lroundT<long double>(x);
}

/// @brief Remainder and quotient bits of `x / y`.
/// @param x Dividend.
/// @param y Divisor.
/// @param q Receives the sign and low bits of the quotient.
/// @return round-to-nearest remainder.
double remquo(double x, double y, int* q)
{
    return remquoT<double>(x, y, q);
}

/// @brief Remainder and quotient bits of `x / y` (float).
/// @param x Dividend.
/// @param y Divisor.
/// @param q Receives the sign and low bits of the quotient.
/// @return round-to-nearest remainder.
float remquof(float x, float y, int* q)
{
    return remquoT<float>(x, y, q);
}

/// @brief Remainder and quotient bits of `x / y` (long double).
/// @param x Dividend.
/// @param y Divisor.
/// @param q Receives the sign and low bits of the quotient.
/// @return round-to-nearest remainder.
long double remquol(long double x, long double y, int* q)
{
    return remquoT<long double>(x, y, q);
}

/// @brief Split `x` into a fraction and a power of two.
/// @param x Input value.
/// @param e Receives the exponent.
/// @return Fraction in `[0.5, 1)`.
double frexp(double x, int* e)
{
    return static_cast<double>(frexpL(static_cast<LD>(x), e));
}

/// @brief Split `x` into a fraction and a power of two (float).
/// @param x Input value.
/// @param e Receives the exponent.
/// @return Fraction in `[0.5, 1)`.
float frexpf(float x, int* e)
{
    return static_cast<float>(frexpL(static_cast<LD>(x), e));
}

/// @brief Split `x` into a fraction and a power of two (long double).
/// @param x Input value.
/// @param e Receives the exponent.
/// @return Fraction in `[0.5, 1)`.
long double frexpl(long double x, int* e)
{
    return frexpL(x, e);
}

/// @brief Split `x` into integral and fractional parts.
/// @param x Input value.
/// @param ip Receives the integral part.
/// @return Fractional part.
double modf(double x, double* ip)
{
    LD i;
    const LD f = modfL(static_cast<LD>(x), &i);
    *ip = static_cast<double>(i);
    return static_cast<double>(f);
}

/// @brief Split `x` into integral and fractional parts (float).
/// @param x Input value.
/// @param ip Receives the integral part.
/// @return Fractional part.
float modff(float x, float* ip)
{
    LD i;
    const LD f = modfL(static_cast<LD>(x), &i);
    *ip = static_cast<float>(i);
    return static_cast<float>(f);
}

/// @brief Split `x` into integral and fractional parts (long double).
/// @param x Input value.
/// @param ip Receives the integral part.
/// @return Fractional part.
long double modfl(long double x, long double* ip)
{
    return modfL(x, ip);
}

/// @brief Unbiased exponent of `x` as an integer.
/// @param x Input value.
/// @return Exponent of `x`.
int ilogb(double x)
{
    return ilogbT<double>(x);
}

/// @brief Unbiased exponent of `x` as an integer (float).
/// @param x Input value.
/// @return Exponent of `x`.
int ilogbf(float x)
{
    return ilogbT<float>(x);
}

/// @brief Unbiased exponent of `x` as an integer (long double).
/// @param x Input value.
/// @return Exponent of `x`.
int ilogbl(long double x)
{
    return ilogbT<long double>(x);
}

/// @brief Multiply `x` by `2^e`.
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
double ldexp(double x, int e)
{
    return scalbnT<double>(x, e);
}

/// @brief Multiply `x` by `2^e` (float).
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
float ldexpf(float x, int e)
{
    return scalbnT<float>(x, e);
}

/// @brief Multiply `x` by `2^e` (long double).
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
long double ldexpl(long double x, int e)
{
    return scalbnT<long double>(x, e);
}

/// @brief Multiply `x` by `2^e`.
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
double scalbn(double x, int e)
{
    return scalbnT<double>(x, e);
}

/// @brief Multiply `x` by `2^e` (float).
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
float scalbnf(float x, int e)
{
    return scalbnT<float>(x, e);
}

/// @brief Multiply `x` by `2^e` (long double).
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
long double scalbnl(long double x, int e)
{
    return scalbnT<long double>(x, e);
}

/// @brief Multiply `x` by `2^e` with a `long` exponent.
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
double scalbln(double x, long e)
{
    return scalbnT<double>(x, e);
}

/// @brief Multiply `x` by `2^e` with a `long` exponent (float).
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
float scalblnf(float x, long e)
{
    return scalbnT<float>(x, e);
}

/// @brief Multiply `x` by `2^e` with a `long` exponent (long double).
/// @param x Significand.
/// @param e Exponent adjustment.
/// @return `x * 2^e`.
long double scalblnl(long double x, long e)
{
    return scalbnT<long double>(x, e);
}

/// @brief Legacy scaling function.
/// @param x Significand.
/// @param fn Exponent as a floating-point value.
/// @return `x * 2^fn`.
double scalb(double x, double fn)
{
    return scalbT<double>(x, fn);
}

/// @brief Legacy scaling function (float).
/// @param x Significand.
/// @param fn Exponent as a floating-point value.
/// @return `x * 2^fn`.
float scalbf(float x, float fn)
{
    return scalbT<float>(x, fn);
}

/// @brief Legacy scaling function (long double).
/// @param x Significand.
/// @param fn Exponent as a floating-point value.
/// @return `x * 2^fn`.
long double scalbl(long double x, long double fn)
{
    return scalbT<long double>(x, fn);
}

/// @brief Next representable value after `x` toward `y`.
/// @param x Start value.
/// @param y Direction.
/// @return Neighbour of `x`.
double nextafter(double x, double y)
{
    return nextafterT<double, uint64_t>(x, y);
}

/// @brief Next representable value after `x` toward `y` (float).
/// @param x Start value.
/// @param y Direction.
/// @return Neighbour of `x`.
float nextafterf(float x, float y)
{
    return nextafterT<float, uint32_t>(x, y);
}

/// @brief Next representable value after `x` toward `y` (long double).
/// @param x Start value.
/// @param y Direction.
/// @return Neighbour of `x`.
long double nextafterl(long double x, long double y)
{
    return nextafterL(x, y);
}

/// @brief Next representable value after `x` toward the long double `y`.
/// @param x Start value.
/// @param y Direction.
/// @return Neighbour of `x`.
double nexttoward(double x, long double y)
{
    return nexttowardT<double, uint64_t>(x, y);
}

/// @brief Next representable value after `x` toward the long double `y` (float).
/// @param x Start value.
/// @param y Direction.
/// @return Neighbour of `x`.
float nexttowardf(float x, long double y)
{
    return nexttowardT<float, uint32_t>(x, y);
}

/// @brief Next representable value after `x` toward `y` (long double).
/// @param x Start value.
/// @param y Direction.
/// @return Neighbour of `x`.
long double nexttowardl(long double x, long double y)
{
    return nextafterL(x, y);
}

/// @brief Positive difference of `x` and `y`.
/// @param x First value.
/// @param y Second value.
/// @return `x - y` when positive, otherwise zero.
double fdim(double x, double y)
{
    return fdimT<double>(x, y);
}

/// @brief Positive difference of `x` and `y` (float).
/// @param x First value.
/// @param y Second value.
/// @return `x - y` when positive, otherwise zero.
float fdimf(float x, float y)
{
    return fdimT<float>(x, y);
}

/// @brief Positive difference of `x` and `y` (long double).
/// @param x First value.
/// @param y Second value.
/// @return `x - y` when positive, otherwise zero.
long double fdiml(long double x, long double y)
{
    return fdimT<long double>(x, y);
}

/// @brief Larger of two values.
/// @param x First value.
/// @param y Second value.
/// @return Larger value.
double fmax(double x, double y)
{
    return fmaxT<double>(x, y);
}

/// @brief Larger of two values (float).
/// @param x First value.
/// @param y Second value.
/// @return Larger value.
float fmaxf(float x, float y)
{
    return fmaxT<float>(x, y);
}

/// @brief Larger of two values (long double).
/// @param x First value.
/// @param y Second value.
/// @return Larger value.
long double fmaxl(long double x, long double y)
{
    return fmaxT<long double>(x, y);
}

/// @brief Smaller of two values.
/// @param x First value.
/// @param y Second value.
/// @return Smaller value.
double fmin(double x, double y)
{
    return fminT<double>(x, y);
}

/// @brief Smaller of two values (float).
/// @param x First value.
/// @param y Second value.
/// @return Smaller value.
float fminf(float x, float y)
{
    return fminT<float>(x, y);
}

/// @brief Smaller of two values (long double).
/// @param x First value.
/// @param y Second value.
/// @return Smaller value.
long double fminl(long double x, long double y)
{
    return fminT<long double>(x, y);
}

/// @brief Fused multiply-add.
/// @param x First factor.
/// @param y Second factor.
/// @param z Addend.
/// @return `x * y + z` rounded once.
double fma(double x, double y, double z)
{
    return fmaT<double>(x, y, z);
}

/// @brief Fused multiply-add (float).
/// @param x First factor.
/// @param y Second factor.
/// @param z Addend.
/// @return `x * y + z` rounded once.
float fmaf(float x, float y, float z)
{
    return fmaT<float>(x, y, z);
}

/// @brief Multiply-add in extended precision.
/// @param x First factor.
/// @param y Second factor.
/// @param z Addend.
/// @return `x * y + z`.
long double fmal(long double x, long double y, long double z)
{
    return fmaT<long double>(x, y, z);
}

/// @brief Complex `double` alias for C `double _Complex` ABI.
__extension__ typedef _Complex double ComplexDouble;
/// @brief Complex `float` alias for C `float _Complex` ABI.
__extension__ typedef _Complex float ComplexFloat;
/// @brief Complex `long double` alias for C `long double _Complex` ABI.
__extension__ typedef _Complex long double ComplexLongDouble;

/// @brief Compute the complex square root of `z`.
/// @param z Complex input value.
/// @return Principal complex square root.
ComplexDouble csqrt(ComplexDouble z)
{
    const double re = __real__ z;
    const double im = __imag__ z;
    const double r = hypot(re, im);
    const double u = sqrt((r + fabs(re)) * 0.5);
    const double v = (u == 0.0) ? 0.0 : (im / (2.0 * u));
    ComplexDouble out = 0.0;
    if (re >= 0.0) {
        __real__ out = u;
        __imag__ out = v;
    } else {
        __real__ out = fabs(v);
        __imag__ out = copysign(u, im);
    }
    return out;
}

/// @brief Compute the complex square root of `z` (float).
/// @param z Complex float input value.
/// @return Principal complex float square root.
ComplexFloat csqrtf(ComplexFloat z)
{
    ComplexDouble dz = 0.0;
    __real__ dz = static_cast<double>(__real__ z);
    __imag__ dz = static_cast<double>(__imag__ z);
    const ComplexDouble dr = csqrt(dz);
    ComplexFloat out = 0.0f;
    __real__ out = static_cast<float>(__real__ dr);
    __imag__ out = static_cast<float>(__imag__ dr);
    return out;
}

/// @brief Compute the complex square root of `z` (long double).
/// @param z Complex long double input value.
/// @return Principal complex long double square root.
ComplexLongDouble csqrtl(ComplexLongDouble z)
{
    ComplexDouble dz = 0.0;
    __real__ dz = static_cast<double>(__real__ z);
    __imag__ dz = static_cast<double>(__imag__ z);
    const ComplexDouble dr = csqrt(dz);
    ComplexLongDouble out = 0.0L;
    __real__ out = static_cast<long double>(__real__ dr);
    __imag__ out = static_cast<long double>(__imag__ dr);
    return out;
}

/// @brief Compute complex power `z` raised to `w`.
/// @param z Complex base value.
/// @param w Complex exponent value.
/// @return Complex power result.
ComplexDouble cpow(ComplexDouble z, ComplexDouble w)
{
    const double zr = __real__ z;
    const double zi = __imag__ z;
    const double wr = __real__ w;
    const double wi = __imag__ w;
    ComplexDouble out = 0.0;
    if (zr == 0.0 && zi == 0.0) {
        if (wr == 0.0 && wi == 0.0) {
            __real__ out = 1.0;
            __imag__ out = 0.0;
        }
        return out;
    }
    const double lr = log(hypot(zr, zi));
    const double li = atan2(zi, zr);
    const double ar = wr * lr - wi * li;
    const double ai = wr * li + wi * lr;
    const double mag = exp(ar);
    __real__ out = mag * cos(ai);
    __imag__ out = mag * sin(ai);
    return out;
}

/// @brief Compute complex power `z` raised to `w` (float).
/// @param z Complex float base value.
/// @param w Complex float exponent value.
/// @return Complex float power result.
ComplexFloat cpowf(ComplexFloat z, ComplexFloat w)
{
    ComplexDouble dz = 0.0;
    ComplexDouble dw = 0.0;
    __real__ dz = static_cast<double>(__real__ z);
    __imag__ dz = static_cast<double>(__imag__ z);
    __real__ dw = static_cast<double>(__real__ w);
    __imag__ dw = static_cast<double>(__imag__ w);
    const ComplexDouble dr = cpow(dz, dw);
    ComplexFloat out = 0.0f;
    __real__ out = static_cast<float>(__real__ dr);
    __imag__ out = static_cast<float>(__imag__ dr);
    return out;
}

/// @brief Compute complex power `z` raised to `w` (long double).
/// @param z Complex long double base value.
/// @param w Complex long double exponent value.
/// @return Complex long double power result.
ComplexLongDouble cpowl(ComplexLongDouble z, ComplexLongDouble w)
{
    ComplexDouble dz = 0.0;
    ComplexDouble dw = 0.0;
    __real__ dz = static_cast<double>(__real__ z);
    __imag__ dz = static_cast<double>(__imag__ z);
    __real__ dw = static_cast<double>(__real__ w);
    __imag__ dw = static_cast<double>(__imag__ w);
    const ComplexDouble dr = cpow(dz, dw);
    ComplexLongDouble out = 0.0L;
    __real__ out = static_cast<long double>(__real__ dr);
    __imag__ out = static_cast<long double>(__imag__ dr);
    return out;
}

} // extern "C"
