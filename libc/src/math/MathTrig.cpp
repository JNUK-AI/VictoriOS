#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>

#pragma clang diagnostic ignored "-Wc99-extensions"
#pragma clang diagnostic ignored "-Wpedantic"
#pragma clang diagnostic ignored "-Wfloat-equal"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-const-variable"

#pragma GCC visibility push(hidden)
/// @brief Internal math types and helpers shared across libm translation units.
namespace victorios::libc::math_internal {

/// @brief Extended-precision floating-point type used by every kernel.
using LD = long double;
/// @brief Bit layout of an x87 extended-precision value.
struct LdBits {
    /// @brief Explicit 64-bit significand.
    uint64_t mant;
    /// @brief Sign bit in bit 15 and 15-bit biased exponent.
    uint16_t se;
};
/// @brief Double-double extended precision pair.
struct DD {
    /// @brief High-order component.
    LD hi;
    /// @brief Low-order residual component.
    LD lo;
};
/// @brief Rounding operation selector. @satisfies POSIX-2024-C17-001-117
enum class RoundKind {
    /// @brief Round toward negative infinity.
    Floor,
    /// @brief Round toward positive infinity.
    Ceil,
    /// @brief Round toward zero.
    Trunc,
    /// @brief Round to nearest integer with ties away from zero.
    Round,
};
/// @brief Unary kernel pointer type.
using Kern1 = LD (*)(LD, uint32_t&);
/// @brief Binary kernel pointer type.
using Kern2 = LD (*)(LD, LD, uint32_t&);
/// @brief Exception flag for invalid operation.
inline constexpr uint32_t kInvalid = 0x01U;
/// @brief Exception flag for divide by zero.
inline constexpr uint32_t kDivZero = 0x04U;
/// @brief Exception flag for overflow.
inline constexpr uint32_t kOvf = 0x08U;
/// @brief Exception flag for underflow.
inline constexpr uint32_t kUnf = 0x10U;
/// @brief Exception flag for inexact result.
inline constexpr uint32_t kInx = 0x20U;
/// @brief Mask of all flags handled here.
inline constexpr uint32_t kAllFlags = 0x3DU;
/// @brief Tiny identity underflow marker.
inline constexpr uint32_t kTinyId = 0x100U;
/// @brief Smallest positive normal extended-precision value.
inline constexpr LD kLdMin = 3.36210314311209350626e-4932L;
/// @brief Largest finite extended-precision value.
inline constexpr LD kLdMax = 1.18973149535723176502e+4932L;

/// @brief Guard isolating kernel floating-point flags and rounding mode.
struct Scope {
    /// @brief Saved floating-point exception flags.
    uint32_t saved;
    /// @brief Saved x87 control word.
    uint16_t cw;
    /// @brief True when round-to-nearest was forced.
    bool forced;
    /// @brief Construct a kernel rounding scope. @param forceNearest Input.
    explicit Scope(bool forceNearest = true) noexcept;
    /// @brief Restore saved state and raise combined flags. @param fl Input.
    void end(uint32_t fl) noexcept;
};

/// @brief Extract raw bits of an extended-precision value.
LdBits ldBits(LD x) noexcept;
/// @brief Return canonical quiet NaN.
LD nanL() noexcept;
/// @brief Return positive infinity.
LD infL() noexcept;
/// @brief Test whether the sign bit is set.
bool negL(LD x) noexcept;
/// @brief Return absolute value.
LD absL(LD x) noexcept;
/// @brief Copy sign from the second operand.
LD copysignL(LD x, LD s) noexcept;
/// @brief Test whether a value is finite.
bool finiteL(LD x) noexcept;
/// @brief Test whether a value is NaN.
bool nanTest(LD x) noexcept;
/// @brief Test whether a value is infinite.
bool infTest(LD x) noexcept;
/// @brief Read active floating-point flags.
uint32_t getFlags() noexcept;
/// @brief Compute x87 hardware square root.
LD x87Sqrt(LD x) noexcept;
/// @brief Compute x87 hardware two-argument arctangent.
LD x87Atan2(LD y, LD x) noexcept;
/// @brief Compute x87 hardware y * log2(x).
LD x87Yl2x(LD x, LD y) noexcept;
/// @brief Round to integer with active x87 rounding mode.
LD x87Rint(LD x) noexcept;
/// @brief Record overflow or underflow flags for a result.
void rangeFlags(LD r, uint32_t& fl) noexcept;
/// @brief Return sign-preserving invalid NaN.
LD invalidNan(uint32_t& fl) noexcept;
/// @brief Run unary kernel for float.
float call1F(Kern1 k, float x) noexcept;
/// @brief Run unary kernel for double.
double call1D(Kern1 k, double x) noexcept;
/// @brief Run unary kernel for long double.
long double call1L(Kern1 k, long double x) noexcept;
/// @brief Run binary kernel for float.
float call2F(Kern2 k, float x, float y) noexcept;
/// @brief Run binary kernel for double.
double call2D(Kern2 k, double x, double y) noexcept;
/// @brief Run binary kernel for long double.
long double call2L(Kern2 k, long double x, long double y) noexcept;
/// @brief Run unary kernel with tiny-identity flag for float.
float call1TinyF(Kern1 k, float x) noexcept;
/// @brief Run unary kernel with tiny-identity flag for double.
double call1TinyD(Kern1 k, double x) noexcept;
/// @brief Run unary kernel with tiny-identity flag for long double.
long double call1TinyL(Kern1 k, long double x) noexcept;
/// @brief Divide two double-double values.
DD ddDiv(DD a, DD b) noexcept;
/// @brief Construct double-double from scalar.
DD ddFrom(LD a) noexcept;
/// @brief Round double-double to extended precision.
LD ddRound(DD a) noexcept;
/// @brief Compute small-angle double-double sine and cosine.
void ddSinCosSmall(DD r, DD& s, DD& c) noexcept;
/// @brief Natural exponential core kernel.
LD expCore(LD x) noexcept;
/// @brief Log1p core kernel.
LD log1pCore(LD x) noexcept;
/// @brief Sine core kernel.
LD kSin(LD x, uint32_t& fl) noexcept;
/// @brief Cosine core kernel.
LD kCos(LD x, uint32_t& fl) noexcept;

/// @brief Negate a double-double value.
DD ddNeg(DD a) noexcept;
/// @brief Exponential minus one core kernel. @param x Input. @return Result.
LD expm1Core(LD x) noexcept;
/// @brief Two divided by pi constant.
inline constexpr LD kInvPiO2 = 0.636619772367581343075535053490057448L;
/// @brief Pi divided by two constant.
inline constexpr LD kPiO2L = 1.570796326794896619231321691639751442L;
/// @brief Natural logarithm of two constant.
inline constexpr LD kLn2 = 0.693147180559945309417232121458176568L;

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief Internal trigonometric and hyperbolic kernel definitions.
namespace victorios::libc::math_internal {

#include "MathTables.inc"

/// @brief Extract one bit from the two-over-pi bit table. @param p Input. @return Result. @satisfies
/// POSIX-2024-C17-001-117
uint64_t twoOverPiBit(long p) noexcept
{
    constexpr long kBitCount = 530L * 32L;
    if (p < 1 || p > kBitCount)
        return 0U;
    const long w = (p - 1) / 32;
    const int sh = 31 - static_cast<int>((p - 1) % 32);
    return (kTwoOverPiBits[w] >> sh) & 1U;
}
/// @brief Extract a 64-bit window from the two-over-pi bit table. @param pos Input. @return Result. @satisfies
/// POSIX-2024-C17-001-117
uint64_t twoOverPiWindow(long pos) noexcept
{
    uint64_t r = 0U;
    for (int i = 0; i < 64; ++i)
        r = (r << 1U) | twoOverPiBit(pos + i);
    return r;
}

/// @brief Reduce large angle by pi over two using Payne-Hanek method. @param ax Positive finite angle. @param q Output
/// quadrant index. @return Reduced angle. @satisfies POSIX-2024-C17-001-117
LD reduceHuge(LD ax, int& q) noexcept
{
    const LdBits b       = ldBits(ax);
    const uint64_t m     = b.mant;
    const long e         = static_cast<long>(b.se & 0x7FFFU) - 16383L - 63L;
    const uint64_t f0    = twoOverPiWindow(e + 1);
    const uint64_t f1    = twoOverPiWindow(e + 65);
    const uint64_t f2    = twoOverPiWindow(e + 129);
    const uint64_t ibits = (twoOverPiBit(e - 1) << 1U) | twoOverPiBit(e);
    using U128           = unsigned __int128;
    const U128 mask      = ~static_cast<uint64_t>(0);
    const U128 t0        = static_cast<U128>(m) * f0;
    const U128 t1        = static_cast<U128>(m) * f1;
    const U128 t2        = static_cast<U128>(m) * f2;
    const U128 lo        = (t1 & mask) + (t2 >> 64U);
    uint64_t fracLo      = static_cast<uint64_t>(lo);
    const U128 hi        = (t0 & mask) + (t1 >> 64U) + (lo >> 64U);
    uint64_t fracHi      = static_cast<uint64_t>(hi);
    const uint64_t ip    = static_cast<uint64_t>(t0 >> 64U) + static_cast<uint64_t>(hi >> 64U) + m * ibits;
    int quad             = static_cast<int>(ip & 3U);
    bool neg             = false;
    if ((fracHi >> 63U) != 0U) {
        U128 full = static_cast<U128>(0) - ((static_cast<U128>(fracHi) << 64U) | fracLo);
        fracHi    = static_cast<uint64_t>(full >> 64U);
        fracLo    = static_cast<uint64_t>(full);
        neg       = true;
        quad      = (quad + 1) & 3;
    }
    LD fr = static_cast<LD>(fracLo) * 5.42101086242752217003726400434970855712890625e-20L;
    fr    = (static_cast<LD>(fracHi) + fr) * 5.42101086242752217003726400434970855712890625e-20L;
    LD r  = fr * kPiO2P5 + fr * kPiO2P4 + fr * kPiO2P3 + fr * kPiO2P2 + fr * kPiO2P1;
    q     = quad;
    return neg ? -r : r;
}

/// @brief Reduce an angle to `[-pi/4, pi/4]` plus a quadrant. @param x Input. @param q Input. @return Result.
/// @satisfies POSIX-2024-C17-001-117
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
        r          = ax - k * kPiO2P1;
        r -= k * kPiO2P2;
        r -= k * kPiO2P3;
        r -= k * kPiO2P4;
        r -= k * kPiO2P5;
        quad = static_cast<int>(static_cast<long long>(k) & 3LL);
    } else {
        r = reduceHuge(ax, quad);
    }
    if (negL(x)) {
        r    = -r;
        quad = (-quad) & 3;
    }
    q = quad;
    return r;
}

/// @brief Reciprocal factorials for the sine and cosine series. @satisfies POSIX-2024-C17-001-117
struct InvFactorials {
    /// @brief Table of `1 / n!`.
    LD v[32];

    /// @brief Fill the table at compile time.
    constexpr InvFactorials() noexcept
        : v {}
    {
        v[0] = 1.0L;
        for (int i = 1; i < 32; ++i)
            v[i] = v[i - 1] / static_cast<LD>(i);
    }
};

/// @brief Reciprocal factorial table instance.
constexpr InvFactorials kInvFact {};

/// @brief Compute the sine for `|r| <= pi / 4` with a Taylor polynomial. @param r Input. @return Result. @satisfies
/// POSIX-2024-C17-001-117
LD sinPoly(LD r) noexcept
{
    const LD r2 = r * r;
    LD s        = 0.0L;
    for (int k = 13; k >= 1; --k)
        s = s * r2 + (((k & 1) != 0) ? -kInvFact.v[2 * k + 1] : kInvFact.v[2 * k + 1]);
    return r + r * r2 * s;
}

/// @brief Compute the cosine for `|r| <= pi / 4` with a Taylor polynomial. @param r Input. @return Result. @satisfies
/// POSIX-2024-C17-001-117
LD cosPoly(LD r) noexcept
{
    const LD r2 = r * r;
    LD s        = 0.0L;
    for (int k = 13; k >= 2; --k)
        s = s * r2 + (((k & 1) != 0) ? -kInvFact.v[2 * k] : kInvFact.v[2 * k]);
    return 1.0L - r2 * (0.5L - r2 * s);
}

/// @brief Kernel for `sin`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-117
LD kSin(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return invalidNan(fl);
    if (x == 0.0L)
        return x;
    int q      = 0;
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

/// @brief Kernel for `cos`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-117
LD kCos(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return invalidNan(fl);
    int q      = 0;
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

/// @brief Kernel for `tan`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
LD kTan(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x))
        return x;
    if (infTest(x))
        return invalidNan(fl);
    if (x == 0.0L)
        return x;
    int q      = 0;
    const LD r = reducePio2(x, q);
    DD sn;
    DD cs;
    ddSinCosSmall(ddFrom(r), sn, cs);
    if ((q & 1) == 0)
        return ddRound(ddDiv(sn, cs));
    return ddRound(ddDiv(ddNeg(cs), sn));
}

/// @brief Kernel for `atan`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
LD kAtan(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || x == 0.0L)
        return x;
    return x87Atan2(x, 1.0L);
}

/// @brief Kernel for `atan2`. @param y Input. @param x Input. @param fl Input. @return Result. @satisfies
/// POSIX-2024-C17-001-160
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

/// @brief Kernel for `asin`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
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

/// @brief Kernel for `acos`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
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

/// @brief Kernel for `sinh`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
LD kSinh(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x) || infTest(x) || x == 0.0L)
        return x;
    const LD ax = absL(x);
    LD r;
    if (ax < 0.5L) {
        const LD e = expm1Core(ax);
        r          = 0.5L * (e + e / (e + 1.0L));
    } else if (ax < 22.0L) {
        const LD e = expCore(ax);
        r          = 0.5L * (e - 1.0L / e);
    } else if (ax < 11300.0L) {
        r = 0.5L * expCore(ax);
    } else {
        r = expCore(ax - kLn2);
    }
    rangeFlags(r, fl);
    return negL(x) ? -r : r;
}

/// @brief Kernel for `cosh`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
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
        r          = 0.5L * (e + 1.0L / e);
    } else if (ax < 11300.0L) {
        r = 0.5L * expCore(ax);
    } else {
        r = expCore(ax - kLn2);
    }
    rangeFlags(r, fl);
    return r;
}

/// @brief Kernel for `tanh`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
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
        r          = e / (e + 2.0L);
    }
    return negL(x) ? -r : r;
}

/// @brief Kernel for `asinh`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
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

/// @brief Kernel for `acosh`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-160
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

/// @brief Kernel for `atanh`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-161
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

/// @brief Compute sine and cosine together. @param x Input. @param s Input. @param c Input. @satisfies
/// POSIX-2024-C17-001-161
void sincosCore(LD x, LD& s, LD& c) noexcept
{
    int q       = 0;
    const LD r  = reducePio2(x, q);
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

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

extern "C" {
using namespace victorios::libc::math_internal;

/// @brief Compute `sin` for a `double` value. @satisfies POSIX-2024-C17-001-161
double sin(double x)
{
    return call1TinyD(kSin, x);
}

/// @brief Compute `sinf` for a `float` value. @satisfies POSIX-2024-C17-001-161
float sinf(float x)
{
    return call1TinyF(kSin, x);
}

/// @brief Compute `sinl` for a `long double` value. @satisfies POSIX-2024-C17-001-161
long double sinl(long double x)
{
    return call1TinyL(kSin, x);
}

/// @brief Compute `cos` for a `double` value. @satisfies POSIX-2024-C17-001-161
double cos(double x)
{
    return call1D(kCos, x);
}

/// @brief Compute `cosf` for a `float` value. @satisfies POSIX-2024-C17-001-161
float cosf(float x)
{
    return call1F(kCos, x);
}

/// @brief Compute `cosl` for a `long double` value. @satisfies POSIX-2024-C17-001-161
long double cosl(long double x)
{
    return call1L(kCos, x);
}

/// @brief Compute `tan` for a `double` value. @satisfies POSIX-2024-C17-001-161
double tan(double x)
{
    return call1TinyD(kTan, x);
}

/// @brief Compute `tanf` for a `float` value. @satisfies POSIX-2024-C17-001-161
float tanf(float x)
{
    return call1TinyF(kTan, x);
}

/// @brief Compute `tanl` for a `long double` value. @satisfies POSIX-2024-C17-001-162
long double tanl(long double x)
{
    return call1TinyL(kTan, x);
}

/// @brief Compute `asin` for a `double` value. @satisfies POSIX-2024-C17-001-162
double asin(double x)
{
    return call1TinyD(kAsin, x);
}

/// @brief Compute `asinf` for a `float` value. @satisfies POSIX-2024-C17-001-162
float asinf(float x)
{
    return call1TinyF(kAsin, x);
}

/// @brief Compute `asinl` for a `long double` value. @satisfies POSIX-2024-C17-001-162
long double asinl(long double x)
{
    return call1TinyL(kAsin, x);
}

/// @brief Compute `acos` for a `double` value. @satisfies POSIX-2024-C17-001-162
double acos(double x)
{
    return call1D(kAcos, x);
}

/// @brief Compute `acosf` for a `float` value. @satisfies POSIX-2024-C17-001-162
float acosf(float x)
{
    return call1F(kAcos, x);
}

/// @brief Compute `acosl` for a `long double` value. @satisfies POSIX-2024-C17-001-162
long double acosl(long double x)
{
    return call1L(kAcos, x);
}

/// @brief Compute `atan` for a `double` value. @satisfies POSIX-2024-C17-001-162
double atan(double x)
{
    return call1TinyD(kAtan, x);
}

/// @brief Compute `atanf` for a `float` value. @satisfies POSIX-2024-C17-001-162
float atanf(float x)
{
    return call1TinyF(kAtan, x);
}

/// @brief Compute `atanl` for a `long double` value. @satisfies POSIX-2024-C17-001-162
long double atanl(long double x)
{
    return call1TinyL(kAtan, x);
}

/// @brief Compute `atan2` for `double` values. @satisfies POSIX-2024-C17-001-163
double atan2(double x, double y)
{
    return call2D(kAtan2, x, y);
}

/// @brief Compute `atan2f` for `float` values. @satisfies POSIX-2024-C17-001-163
float atan2f(float x, float y)
{
    return call2F(kAtan2, x, y);
}

/// @brief Compute `atan2l` for `long double` values. @satisfies POSIX-2024-C17-001-163
long double atan2l(long double x, long double y)
{
    return call2L(kAtan2, x, y);
}

/// @brief Compute `sinh` for a `double` value. @satisfies POSIX-2024-C17-001-163
double sinh(double x)
{
    return call1TinyD(kSinh, x);
}

/// @brief Compute `sinhf` for a `float` value. @satisfies POSIX-2024-C17-001-163
float sinhf(float x)
{
    return call1TinyF(kSinh, x);
}

/// @brief Compute `sinhl` for a `long double` value. @satisfies POSIX-2024-C17-001-163
long double sinhl(long double x)
{
    return call1TinyL(kSinh, x);
}

/// @brief Compute `cosh` for a `double` value. @satisfies POSIX-2024-C17-001-163
double cosh(double x)
{
    return call1D(kCosh, x);
}

/// @brief Compute `coshf` for a `float` value. @satisfies POSIX-2024-C17-001-163
float coshf(float x)
{
    return call1F(kCosh, x);
}

/// @brief Compute `coshl` for a `long double` value. @satisfies POSIX-2024-C17-001-163
long double coshl(long double x)
{
    return call1L(kCosh, x);
}

/// @brief Compute `tanh` for a `double` value. @satisfies POSIX-2024-C17-001-163
double tanh(double x)
{
    return call1TinyD(kTanh, x);
}

/// @brief Compute `tanhf` for a `float` value. @satisfies POSIX-2024-C17-001-164
float tanhf(float x)
{
    return call1TinyF(kTanh, x);
}

/// @brief Compute `tanhl` for a `long double` value. @satisfies POSIX-2024-C17-001-164
long double tanhl(long double x)
{
    return call1TinyL(kTanh, x);
}

/// @brief Compute `asinh` for a `double` value. @satisfies POSIX-2024-C17-001-164
double asinh(double x)
{
    return call1TinyD(kAsinh, x);
}

/// @brief Compute `asinhf` for a `float` value. @satisfies POSIX-2024-C17-001-164
float asinhf(float x)
{
    return call1TinyF(kAsinh, x);
}

/// @brief Compute `asinhl` for a `long double` value. @satisfies POSIX-2024-C17-001-164
long double asinhl(long double x)
{
    return call1TinyL(kAsinh, x);
}

/// @brief Compute `acosh` for a `double` value. @satisfies POSIX-2024-C17-001-164
double acosh(double x)
{
    return call1D(kAcosh, x);
}

/// @brief Compute `acoshf` for a `float` value. @satisfies POSIX-2024-C17-001-164
float acoshf(float x)
{
    return call1F(kAcosh, x);
}

/// @brief Compute `acoshl` for a `long double` value. @satisfies POSIX-2024-C17-001-164
long double acoshl(long double x)
{
    return call1L(kAcosh, x);
}

/// @brief Compute `atanh` for a `double` value. @satisfies POSIX-2024-C17-001-164
double atanh(double x)
{
    return call1TinyD(kAtanh, x);
}

/// @brief Compute `atanhf` for a `float` value. @satisfies POSIX-2024-C17-001-164
float atanhf(float x)
{
    return call1TinyF(kAtanh, x);
}

/// @brief Compute `atanhl` for a `long double` value. @satisfies POSIX-2024-C17-001-165
long double atanhl(long double x)
{
    return call1TinyL(kAtanh, x);
}

} // extern "C"
