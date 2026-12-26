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
/// @brief Rounding operation selector. @satisfies POSIX-2024-C17-001-116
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
/// @brief Construct an extended-precision value from raw bits.
LD ldFromBits(uint64_t mant, uint16_t se) noexcept;
/// @brief Return canonical quiet NaN.
LD nanL() noexcept;
/// @brief Return positive infinity.
LD infL() noexcept;
/// @brief Return absolute value.
LD absL(LD x) noexcept;
/// @brief Test whether a value is NaN.
bool nanTest(LD x) noexcept;
/// @brief Test whether a value is infinite.
bool infTest(LD x) noexcept;
/// @brief Read active floating-point flags.
uint32_t getFlags() noexcept;
/// @brief Compute x87 hardware 2^x - 1.
LD x87F2xm1(LD x) noexcept;
/// @brief Compute x87 hardware y * log2(x).
LD x87Yl2x(LD x, LD y) noexcept;
/// @brief Compute x87 hardware y * log2(x + 1).
LD x87Yl2xp1(LD x, LD y) noexcept;
/// @brief Round to integer with active x87 rounding mode.
LD x87Rint(LD x) noexcept;
/// @brief Scale an extended-precision value by a power of two.
LD scalbnL(LD x, long n) noexcept;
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
/// @brief Run unary kernel with tiny-identity flag for float.
float call1TinyF(Kern1 k, float x) noexcept;
/// @brief Run unary kernel with tiny-identity flag for double.
double call1TinyD(Kern1 k, double x) noexcept;
/// @brief Run unary kernel with tiny-identity flag for long double.
long double call1TinyL(Kern1 k, long double x) noexcept;
/// @brief Add two double-double values.
DD ddAdd(DD a, DD b) noexcept;
/// @brief Subtract two double-double values.
DD ddSub(DD a, DD b) noexcept;
/// @brief Multiply two double-double values.
DD ddMul(DD a, DD b) noexcept;
/// @brief Divide a double-double value by a scalar.
DD ddDivL(DD a, LD b) noexcept;
/// @brief Divide two double-double values.
DD ddDiv(DD a, DD b) noexcept;
/// @brief Construct double-double from scalar.
DD ddFrom(LD a) noexcept;
/// @brief Round double-double to extended precision.
LD ddRound(DD a) noexcept;
/// @brief Natural logarithm of positive double-double.
DD ddLogPos(DD x) noexcept;
/// @brief Scale double-double by a power of two.
DD ddScale(DD a, long n) noexcept;
/// @brief Double-double pi constant.
DD ddPi() noexcept;
/// @brief Compute small-angle double-double sine and cosine.
void ddSinCosSmall(DD r, DD& s, DD& c) noexcept;
/// @brief Natural exponential core kernel.
LD expCore(LD x) noexcept;
/// @brief Base-2 exponential core kernel.
LD exp2Core(LD t) noexcept;
/// @brief Natural logarithm core kernel.
LD logCore(LD x, LD scale) noexcept;
/// @brief Log1p core kernel.
LD log1pCore(LD x) noexcept;

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief Internal exponential, logarithm, and double-double definitions.
namespace victorios::libc::math_internal {

#include "MathTables.inc"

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

/// @brief Compute `2^t` for finite `t`. @param t Input. @return Result. @satisfies POSIX-2024-C17-001-116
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

/// @brief Compute `e^x` for finite `x`. @param x Input. @return Result. @satisfies POSIX-2024-C17-001-116
LD expCore(LD x) noexcept
{
    if (x > 12000.0L)
        return infL();
    if (x < -12000.0L)
        return 0.0L;
    const LD k = x87Rint(x * kLog2e);
    LD r       = x - k * kLn2P1;
    r -= k * kLn2P2;
    r -= k * kLn2P3;
    const LD f = x87F2xm1(r * kLog2e) + 1.0L;
    return scalbnL(f, static_cast<long>(k));
}

/// @brief Compute `e^x - 1` for finite `x`. @satisfies POSIX-2024-C17-001-116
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

/// @brief Compute the logarithm of `x` scaled by `scale` for `x > 0`. @param x Input. @param scale Input. @return
/// Result. @satisfies POSIX-2024-C17-001-116
LD logCore(LD x, LD scale) noexcept
{
    if (x > 0.72L && x < 1.28L)
        return x87Yl2xp1(x - 1.0L, scale);
    return x87Yl2x(x, scale);
}

/// @brief Compute `ln(1 + x)` for `x > -1`. @param x Input. @return Result. @satisfies POSIX-2024-C17-001-116
LD log1pCore(LD x) noexcept
{
    if (absL(x) < 0.29L)
        return x87Yl2xp1(x, kLn2);
    return x87Yl2x(1.0L + x, kLn2);
}

/// @brief Kernel for `exp`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-116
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

/// @brief Kernel for `exp2`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-116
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

/// @brief Kernel for `exp10`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-116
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
    LD rr      = x - k * kLog10of2Q1;
    rr -= k * kLog10of2Q2;
    rr -= k * kLog10of2Q3;
    const LD r = scalbnL(x87F2xm1(rr * l2) + 1.0L, static_cast<long>(k));
    rangeFlags(r, fl);
    return r;
}

/// @brief Kernel for `expm1`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-116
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

/// @brief Kernel for `log`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-137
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

/// @brief Kernel for `log2`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-137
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

/// @brief Kernel for `log10`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-137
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

/// @brief Kernel for `log1p`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-137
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

/// @brief Split an extended value into a 32-bit high part and a remainder. @param a Input. @param hi Input. @param lo
/// Input. @satisfies POSIX-2024-C17-001-137
void splitLD(LD a, LD& hi, LD& lo) noexcept
{
    const LdBits b = ldBits(a);
    hi             = ldFromBits(b.mant & 0xFFFFFFFF00000000ULL, b.se);
    lo             = a - hi;
}

inline /// @brief Compute fast error-free sum of ordered operands. @param a Larger operand. @param b Smaller operand.
       /// @return Double-double sum. @satisfies POSIX-2024-C17-001-137
    DD quickTwoSum(LD a, LD b) noexcept
{
    const LD sum = a + b;
    return DD { sum, b - (sum - a) };
}

/// @brief Add two numbers and keep the rounding error. @satisfies POSIX-2024-C17-001-137
DD twoSum(LD a, LD b) noexcept
{
    const LD sum = a + b;
    const LD bb  = sum - a;
    return DD { sum, (a - (sum - bb)) + (b - bb) };
}

/// @brief Multiply two numbers and keep the rounding error. @satisfies POSIX-2024-C17-001-137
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

/// @brief Promote a number to a pair. @param a Input. @return Result. @satisfies POSIX-2024-C17-001-137
DD ddFrom(LD a) noexcept
{
    return DD { a, 0.0L };
}

/// @brief Negate a pair. @param a Input. @return Result. @satisfies POSIX-2024-C17-001-137
DD ddNeg(DD a) noexcept
{
    return DD { -a.hi, -a.lo };
}

/// @brief Add two pairs. @param a Input. @param b Input. @return Result. @satisfies POSIX-2024-C17-001-138
DD ddAdd(DD a, DD b) noexcept
{
    DD s       = twoSum(a.hi, b.hi);
    const DD t = twoSum(a.lo, b.lo);
    s.lo += t.hi;
    s = quickTwoSum(s.hi, s.lo);
    s.lo += t.lo;
    return quickTwoSum(s.hi, s.lo);
}

/// @brief Subtract two pairs. @param a Input. @param b Input. @return Result. @satisfies POSIX-2024-C17-001-138
DD ddSub(DD a, DD b) noexcept
{
    return ddAdd(a, ddNeg(b));
}

/// @brief Multiply two pairs. @param a Input. @param b Input. @return Result. @satisfies POSIX-2024-C17-001-138
DD ddMul(DD a, DD b) noexcept
{
    DD p = twoProd(a.hi, b.hi);
    p.lo += a.hi * b.lo + a.lo * b.hi;
    return quickTwoSum(p.hi, p.lo);
}

/// @brief Multiply a pair by a number. @param a Input. @param b Input. @return Result. @satisfies
/// POSIX-2024-C17-001-138
DD ddMulL(DD a, LD b) noexcept
{
    DD p = twoProd(a.hi, b);
    p.lo += a.lo * b;
    return quickTwoSum(p.hi, p.lo);
}

/// @brief Divide a pair by a number. @param a Input. @param b Input. @return Result. @satisfies POSIX-2024-C17-001-138
DD ddDivL(DD a, LD b) noexcept
{
    const LD q1 = a.hi / b;
    const DD r1 = ddSub(a, twoProd(q1, b));
    const LD q2 = r1.hi / b;
    const DD r2 = ddSub(r1, twoProd(q2, b));
    const LD q3 = r2.hi / b;
    return ddAdd(quickTwoSum(q1, q2), ddFrom(q3));
}

/// @brief Divide two pairs. @param a Input. @param b Input. @return Result. @satisfies POSIX-2024-C17-001-138
DD ddDiv(DD a, DD b) noexcept
{
    const LD q1 = a.hi / b.hi;
    const DD r1 = ddSub(a, ddMulL(b, q1));
    const LD q2 = r1.hi / b.hi;
    const DD r2 = ddSub(r1, ddMulL(b, q2));
    const LD q3 = r2.hi / b.hi;
    return ddAdd(quickTwoSum(q1, q2), ddFrom(q3));
}

/// @brief Round a pair to one number. @param a Input. @return Result. @satisfies POSIX-2024-C17-001-138
LD ddRound(DD a) noexcept
{
    return a.hi + a.lo;
}

/// @brief Natural logarithm of two times an integer-valued number. @param n Input. @return Result. @satisfies
/// POSIX-2024-C17-001-138
DD ddLn2Times(LD n) noexcept
{
    return ddAdd(ddAdd(twoProd(n, kLn2P1), twoProd(n, kLn2P2)), ddFrom(n * kLn2P3));
}

/// @brief Natural logarithm of a pair close to one. @param m Input. @return Result. @satisfies POSIX-2024-C17-001-138
DD ddLogMantissa(DD m) noexcept
{
    const DD z           = ddDiv(ddSub(m, ddFrom(1.0L)), ddAdd(m, ddFrom(1.0L)));
    const DD z2          = ddMul(z, z);
    constexpr int kTerms = 30;
    DD acc               = ddDiv(ddFrom(1.0L), ddFrom(static_cast<LD>(2 * kTerms + 1)));
    for (int k = kTerms - 1; k >= 0; --k)
        acc = ddAdd(ddMul(acc, z2), ddDiv(ddFrom(1.0L), ddFrom(static_cast<LD>(2 * k + 1))));
    return ddMulL(ddMul(z, acc), 2.0L);
}

/// @brief Natural logarithm of a positive pair. @param x Input. @return Result. @satisfies POSIX-2024-C17-001-138
DD ddLogPos(DD x) noexcept
{
    int e   = static_cast<int>(ldBits(x.hi).se & 0x7FFFU) - 16383;
    int pre = 0;
    if (e == -16383) {
        pre = 256;
        e   = static_cast<int>(ldBits(scalbnL(x.hi, pre)).se & 0x7FFFU) - 16383 - pre;
    }
    DD m { scalbnL(x.hi, -e), scalbnL(x.lo, -e) };
    if (m.hi > 1.41421356237309504880L) {
        m.hi *= 0.5L;
        m.lo *= 0.5L;
        e += 1;
    }
    return ddAdd(ddLn2Times(static_cast<LD>(e)), ddLogMantissa(m));
}

/// @brief Exponential of a small pair. @param u Input. @return Result. @satisfies POSIX-2024-C17-001-139
DD ddExpSmall(DD u) noexcept
{
    DD acc = ddFrom(1.0L);
    for (int k = 32; k >= 1; --k)
        acc = ddAdd(ddFrom(1.0L), ddDivL(ddMul(u, acc), static_cast<LD>(k)));
    return acc;
}

/// @brief Scale a pair by a power of two. @param a Input. @param n Input. @return Result. @satisfies
/// POSIX-2024-C17-001-139
DD ddScale(DD a, long n) noexcept
{
    return DD { scalbnL(a.hi, n), scalbnL(a.lo, n) };
}

/// @brief Exponential of a pair. @satisfies POSIX-2024-C17-001-139
DD ddExp(DD u) noexcept
{
    const LD n = x87Rint(u.hi * (kLog2eP1 + kLog2eP2));
    const DD r = ddSub(u, ddLn2Times(n));
    return ddScale(ddExpSmall(r), static_cast<long>(n));
}

/// @brief Compute `2^t` for a pair with `|t| < 16000`. @param t Input. @return Result. @satisfies
/// POSIX-2024-C17-001-139
DD ddExp2(DD t) noexcept
{
    const LD n   = x87Rint(t.hi);
    const DD f   = ddSub(t, ddFrom(n));
    const DD ln2 = ddAdd(ddAdd(ddFrom(kLn2P1), ddFrom(kLn2P2)), ddFrom(kLn2P3));
    return ddScale(ddExpSmall(ddMul(f, ln2)), static_cast<long>(n));
}

/// @brief Sine and cosine of a small pair by Taylor series. @param r Input. @param s Input. @param c Input. @satisfies
/// POSIX-2024-C17-001-139
void ddSinCosSmall(DD r, DD& s, DD& c) noexcept
{
    constexpr int kMax = 36;
    DD invf[kMax + 1];
    invf[0] = ddFrom(1.0L);
    for (int i = 1; i <= kMax; ++i)
        invf[i] = ddDivL(invf[i - 1], static_cast<LD>(i));
    const DD r2 = ddMul(r, r);
    DD sa       = ((17 & 1) != 0) ? ddNeg(invf[35]) : invf[35];
    for (int k = 16; k >= 0; --k) {
        const DD c0 = ((k & 1) != 0) ? ddNeg(invf[2 * k + 1]) : invf[2 * k + 1];
        sa          = ddAdd(ddMul(sa, r2), c0);
    }
    s     = ddMul(r, sa);
    DD ca = ((18 & 1) != 0) ? ddNeg(invf[36]) : invf[36];
    for (int k = 17; k >= 0; --k) {
        const DD c0 = ((k & 1) != 0) ? ddNeg(invf[2 * k]) : invf[2 * k];
        ca          = ddAdd(ddMul(ca, r2), c0);
    }
    c = ca;
}

/// @brief Pi as a pair. @return Result. @satisfies POSIX-2024-C17-001-139
DD ddPi() noexcept
{
    return DD { kPiP1, kPiP2 };
}

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

extern "C" {
using namespace victorios::libc::math_internal;

/// @brief Compute `exp` for a `double` value. @satisfies POSIX-2024-C17-001-139
double exp(double x)
{
    return call1D(kExp, x);
}

/// @brief Compute `expf` for a `float` value. @satisfies POSIX-2024-C17-001-139
float expf(float x)
{
    return call1F(kExp, x);
}

/// @brief Compute `expl` for a `long double` value. @satisfies POSIX-2024-C17-001-139
long double expl(long double x)
{
    return call1L(kExp, x);
}

/// @brief Compute `exp2` for a `double` value. @satisfies POSIX-2024-C17-001-139
double exp2(double x)
{
    return call1D(kExp2, x);
}

/// @brief Compute `exp2f` for a `float` value. @satisfies POSIX-2024-C17-001-140
float exp2f(float x)
{
    return call1F(kExp2, x);
}

/// @brief Compute `exp2l` for a `long double` value. @satisfies POSIX-2024-C17-001-140
long double exp2l(long double x)
{
    return call1L(kExp2, x);
}

/// @brief Compute `exp10` for a `double` value. @satisfies POSIX-2024-C17-001-140
double exp10(double x)
{
    return call1D(kExp10, x);
}

/// @brief Compute `exp10f` for a `float` value. @satisfies POSIX-2024-C17-001-140
float exp10f(float x)
{
    return call1F(kExp10, x);
}

/// @brief Compute `exp10l` for a `long double` value. @satisfies POSIX-2024-C17-001-140
long double exp10l(long double x)
{
    return call1L(kExp10, x);
}

/// @brief Compute `pow10` for a `double` value. @satisfies POSIX-2024-C17-001-140
double pow10(double x)
{
    return call1D(kExp10, x);
}

/// @brief Compute `pow10f` for a `float` value. @satisfies POSIX-2024-C17-001-140
float pow10f(float x)
{
    return call1F(kExp10, x);
}

/// @brief Compute `pow10l` for a `long double` value. @satisfies POSIX-2024-C17-001-140
long double pow10l(long double x)
{
    return call1L(kExp10, x);
}

/// @brief Compute `expm1` for a `double` value. @satisfies POSIX-2024-C17-001-140
double expm1(double x)
{
    return call1TinyD(kExpm1, x);
}

/// @brief Compute `expm1f` for a `float` value. @satisfies POSIX-2024-C17-001-140
float expm1f(float x)
{
    return call1TinyF(kExpm1, x);
}

/// @brief Compute `expm1l` for a `long double` value. @satisfies POSIX-2024-C17-001-141
long double expm1l(long double x)
{
    return call1TinyL(kExpm1, x);
}

/// @brief Compute `log` for a `double` value. @satisfies POSIX-2024-C17-001-141
double log(double x)
{
    return call1D(kLog, x);
}

/// @brief Compute `logf` for a `float` value. @satisfies POSIX-2024-C17-001-141
float logf(float x)
{
    return call1F(kLog, x);
}

/// @brief Compute `logl` for a `long double` value. @satisfies POSIX-2024-C17-001-141
long double logl(long double x)
{
    return call1L(kLog, x);
}

/// @brief Compute `log2` for a `double` value. @satisfies POSIX-2024-C17-001-141
double log2(double x)
{
    return call1D(kLog2, x);
}

/// @brief Compute `log2f` for a `float` value. @satisfies POSIX-2024-C17-001-141
float log2f(float x)
{
    return call1F(kLog2, x);
}

/// @brief Compute `log2l` for a `long double` value. @satisfies POSIX-2024-C17-001-141
long double log2l(long double x)
{
    return call1L(kLog2, x);
}

/// @brief Compute `log10` for a `double` value. @satisfies POSIX-2024-C17-001-141
double log10(double x)
{
    return call1D(kLog10, x);
}

/// @brief Compute `log10f` for a `float` value. @satisfies POSIX-2024-C17-001-141
float log10f(float x)
{
    return call1F(kLog10, x);
}

/// @brief Compute `log10l` for a `long double` value. @satisfies POSIX-2024-C17-001-141
long double log10l(long double x)
{
    return call1L(kLog10, x);
}

/// @brief Compute `log1p` for a `double` value. @satisfies POSIX-2024-C17-001-142
double log1p(double x)
{
    return call1TinyD(kLog1p, x);
}

/// @brief Compute `log1pf` for a `float` value. @satisfies POSIX-2024-C17-001-142
float log1pf(float x)
{
    return call1TinyF(kLog1p, x);
}

/// @brief Compute `log1pl` for a `long double` value. @satisfies POSIX-2024-C17-001-142
long double log1pl(long double x)
{
    return call1TinyL(kLog1p, x);
}

} // extern "C"
