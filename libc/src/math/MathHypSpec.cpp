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
/// @brief Rounding operation selector.
/// @satisfies POSIX-2024-C17-001-118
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
/// @brief Return positive infinity.
LD infL() noexcept;
/// @brief Test whether the sign bit is set.
bool negL(LD x) noexcept;
/// @brief Return absolute value.
LD absL(LD x) noexcept;
/// @brief Copy sign from the second operand.
LD copysignL(LD x, LD s) noexcept;
/// @brief Test whether a value is NaN.
bool nanTest(LD x) noexcept;
/// @brief Test whether a value is infinite.
bool infTest(LD x) noexcept;
/// @brief Read active floating-point flags.
uint32_t getFlags() noexcept;
/// @brief Compute x87 hardware square root.
LD x87Sqrt(LD x) noexcept;
/// @brief Compute x87 hardware y * log2(x).
LD x87Yl2x(LD x, LD y) noexcept;
/// @brief Round to integer with active x87 rounding mode.
LD x87Rint(LD x) noexcept;
/// @brief Compute x87 partial remainder.
LD x87Prem(LD x, LD y) noexcept;
/// @brief Apply post-kernel range adjustment flags.
LD postFix(LD r, uint32_t fl) noexcept;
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
/// @brief Double-double pi constant.
DD ddPi() noexcept;
/// @brief Compute small-angle double-double sine and cosine.
void ddSinCosSmall(DD r, DD& s, DD& c) noexcept;
/// @brief Natural exponential core kernel.
LD expCore(LD x) noexcept;
/// @brief Log1p core kernel.
LD log1pCore(LD x) noexcept;
/// @brief Round an extended-precision value to integer.
LD roundInt(LD x, RoundKind kind) noexcept;

/// @brief Exact error-free sum of two extended-precision values. @param a Input. @param b Input. @return Result.
DD twoSum(LD a, LD b) noexcept;
/// @brief Exact error-free product of two extended-precision values. @param a Input. @param b Input. @return Result.
DD twoProd(LD a, LD b) noexcept;
/// @brief Negate a double-double value.
DD ddNeg(DD a) noexcept;
/// @brief Multiply a double-double value by a scalar.
DD ddMulL(DD a, LD b) noexcept;
/// @brief Compute double-double exponential. @param u Input. @return Result.
DD ddExp(DD u) noexcept;
/// @brief Natural logarithm of two constant.
inline constexpr LD kLn2 = 0.693147180559945309417232121458176568L;
/// @brief Euler-Mascheroni constant.
inline constexpr LD kEuler = 0.577215664901532860606512090082402431L;
/// @brief Pi constant in extended precision.
inline constexpr LD kPiL = 3.141592653589793238462643383279502884L;

/// @brief Simultaneous sine and cosine core kernel.
void sincosCore(LD x, LD& s, LD& c) noexcept;
} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

/// @brief Sign of the gamma function set by lgamma.
extern "C" int signgam = 1;

namespace {
using namespace victorios::libc::math_internal;
#include "MathTables.inc"

/// @brief Compute exponential of negative square of argument. @param x Input value. @return Exponential result.
/// @satisfies POSIX-2024-C17-001-118
LD expNegSquare(LD x) noexcept
{
    const LdBits b = ldBits(x);
    const LD xh    = ldFromBits(b.mant & 0xFFFFFFFF00000000ULL, b.se);
    const LD xl    = x - xh;
    return expCore(-xh * xh) * expCore(-(xl * (x + xh)));
}

/// @brief Compute `erf(x)` by the positive-term power series for `0 <= x < 6`. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-118
LD erfSeries(LD x) noexcept
{
    const DD x2 = twoProd(x, x);
    const DD u2 = ddMulL(x2, 2.0L);
    DD term     = ddFrom(x);
    DD sum      = ddFrom(x);
    for (int n = 1; n < 700; ++n) {
        term = ddDivL(ddMul(term, u2), static_cast<LD>(2 * n + 1));
        sum  = ddAdd(sum, term);
        if (term.hi < sum.hi * 1.0e-40L)
            break;
    }
    const DD e = ddExp(ddNeg(x2));
    return ddRound(ddMul(ddMul(DD { kTwoOverSqrtPiP1, kTwoOverSqrtPiP2 }, e), sum));
}

/// @brief Compute `erfc(x)` by a continued fraction for `x >= 2`. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-118
LD erfcFraction(LD x) noexcept
{
    const int depth = x < 5.0L ? 160 : 60;
    LD t            = x;
    for (int k = depth; k >= 1; --k)
        t = x + (0.5L * static_cast<LD>(k)) / t;
    return expNegSquare(x) / (1.7724538509055160272981674833411451827975L * t);
}

/// @brief Kernel for `erf`. @param x Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-118
LD kErf(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || x == 0.0L)
        return x;
    const LD ax = absL(x);
    LD r        = ax >= 6.0L ? 1.0L : erfSeries(ax);
    if (r > 1.0L)
        r = 1.0L;
    return negL(x) ? -r : r;
}

/// @brief Kernel for `erfc`. @param x Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-118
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

/// @brief Evaluate the Taylor series of `lgamma(1 + e)` for small `e`. @param e Input. @return Result.
/// @satisfies POSIX-2024-C17-001-118
LD lgammaNearOne(LD e) noexcept
{
    LD sum  = 0.0L;
    LD p    = e * e;
    LD sign = 1.0L;
    for (int k = 0; k < 25; ++k) {
        sum += sign * kLgammaTaylor[k] * p;
        p *= e;
        sign = -sign;
    }
    return -kEuler * e + sum;
}

/// @brief Compute `lgamma(z)` for a positive pair with extra precision. @param z0 Input. @return Result.
/// @satisfies POSIX-2024-C17-001-118
DD lgammaPositiveDD(DD z0) noexcept
{
    const LD x = z0.hi;
    if (x == 1.0L || x == 2.0L)
        return ddFrom(0.0L);
    if (absL(x - 1.0L) < 0.15L)
        return ddFrom(lgammaNearOne(x - 1.0L));
    if (absL(x - 2.0L) < 0.15L)
        return ddFrom(lgammaNearOne(x - 2.0L) + log1pCore(x - 2.0L));
    DD z    = z0;
    DD prod = ddFrom(1.0L);
    while (z.hi < 12.0L) {
        prod = ddMul(prod, z);
        z    = ddAdd(z, ddFrom(1.0L));
    }
    const DD lz  = ddLogPos(z);
    DD r         = ddAdd(ddSub(ddMul(ddSub(z, ddFrom(0.5L)), lz), z), DD { kHalfLn2PiP1, kHalfLn2PiP2 });
    LD sum       = 0.0L;
    const LD zi  = 1.0L / z.hi;
    const LD zi2 = zi * zi;
    LD p         = zi;
    for (int k = 0; k < 16; ++k) {
        sum += kStirling[k] * p;
        p *= zi2;
    }
    r = ddAdd(r, ddFrom(sum));
    if (prod.hi != 1.0L)
        r = ddSub(r, ddLogPos(prod));
    return r;
}

/// @brief Compute `|sin(pi * r)|` for `|r| <= 0.5` as a pair. @param r Input. @return Result.
/// @satisfies POSIX-2024-C17-001-118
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

/// @brief Compute `ln|gamma(x)|` for a non-integer or positive argument as a pair. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-118
DD lgammaDD(LD x) noexcept
{
    if (x > 0.0L)
        return lgammaPositiveDD(ddFrom(x));
    const LD n  = x87Rint(x);
    const DD s  = sinPiDD(x - n);
    const DD lp = ddLogPos(ddDiv(ddPi(), s));
    return ddSub(lp, lgammaPositiveDD(twoSum(1.0L, -x)));
}

/// @brief Compute `lgamma` for any finite argument. @param x Input. @param sign Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-148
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
    *sign        = (x87Prem(fl2, 2.0L) == 0.0L) ? 1 : -1;
    return ddRound(lgammaDD(x));
}

/// @brief Evaluate `tgamma` for finite positive arguments. @param x Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-148
LD kTgammaPos(LD x, uint32_t& fl) noexcept
{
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
    LD g = ddRound(ddExp(lgammaDD(x)));
    rangeFlags(g, fl);
    return g;
}

/// @brief Kernel for `tgamma`. @param x Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-148
LD kTgamma(LD x, uint32_t& fl) noexcept
{
    if (nanTest(x) || x == infL())
        return x;
    if (x == -infL())
        return invalidNan(fl);
    if (x == 0.0L) {
        fl |= kDivZero;
        return copysignL(infL(), x);
    }
    if (x > 0.0L)
        return kTgammaPos(x, fl);
    if (x87Rint(x) == x)
        return invalidNan(fl);
    const bool evenFloor = (x87Prem(roundInt(x, RoundKind::Floor), 2.0L) == 0.0L);
    if (x < -1800.0L) {
        fl |= (kUnf | kInx);
        return evenFloor ? 0.0L : -0.0L;
    }
    LD res = ddRound(ddExp(lgammaDD(x)));
    rangeFlags(res, fl);
    return evenFloor ? res : -res;
}

/// @brief Result of the Bessel function setup for one argument.
/// @satisfies POSIX-2024-C17-001-148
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

/// @brief Evaluate `J(n, x)` by its power series for small `x`. @param n Input. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-148
LD besselSeries(int n, LD x) noexcept
{
    const LD h = 0.5L * x;
    LD term    = 1.0L;
    for (int i = 1; i <= n; ++i)
        term *= h / static_cast<LD>(i);
    LD sum     = term;
    const LD q = -h * h;
    for (int k = 1; k < 60; ++k) {
        term *= q / (static_cast<LD>(k) * static_cast<LD>(n + k));
        sum += term;
        if (absL(term) < 1.0e-24L * absL(sum))
            break;
    }
    return sum;
}

/// @brief Compute `J0`, `J1`, `Y0`, `Y1` and `J(n)` for `0 < x < 1` via power series. @param x Input. @param n Input.
/// @return Result.
/// @satisfies POSIX-2024-C17-001-148
BesselSet besselMillerSmall(LD x, int n) noexcept
{
    BesselSet out {};
    LD jv[64];
    for (int k = 0; k < 64; ++k)
        jv[k] = besselSeries(k, x);
    out.j0 = jv[0];
    out.j1 = jv[1];
    out.jn = n < 64 ? jv[n] : besselSeries(n, x);
    LD a   = 0.0L;
    LD d   = 0.0L;
    for (int k = 1; 2 * k + 1 < 64; ++k) {
        const LD sg = (k & 1) != 0 ? 1.0L : -1.0L;
        a += sg * jv[2 * k] / static_cast<LD>(k);
        d += sg * (jv[2 * k - 1] - jv[2 * k + 1]) / static_cast<LD>(k);
    }
    const LD lg        = x87Yl2x(0.5L * x, kLn2) + kEuler;
    const LD twoOverPi = 2.0L / kPiL;
    out.y0             = twoOverPi * (lg * jv[0] + 2.0L * a);
    out.y1             = -twoOverPi * (jv[0] / x - lg * jv[1] + d);
    return out;
}

/// @brief Accumulators tracked across Miller downward recurrence steps.
/// @satisfies POSIX-2024-C17-001-148
struct MillerState {
    /// @brief Current `J(k)` estimate.
    LD jc { 1.0e-200L };
    /// @brief Previous `J(k + 1)` estimate.
    LD jp { 0.0L };
    /// @brief Normalisation sum.
    LD sum { 0.0L };
    /// @brief `Y0` series accumulator.
    LD a { 0.0L };
    /// @brief `Y1` series accumulator.
    LD d { 0.0L };
    /// @brief Captured `J(n)` value.
    LD jn { 0.0L };
    /// @brief Captured `J(1)` value.
    LD jOne { 0.0L };
};

/// @brief Rescale Miller recurrence accumulators when magnitude grows large. @param st Input.
/// @satisfies POSIX-2024-C17-001-148
void millerRescale(MillerState& st) noexcept
{
    if (absL(st.jc) <= 1.0e1000L)
        return;
    constexpr LD kSc = 1.0e-1000L;
    st.jc *= kSc;
    st.jp *= kSc;
    st.sum *= kSc;
    st.a *= kSc;
    st.d *= kSc;
    st.jn *= kSc;
    st.jOne *= kSc;
}

/// @brief Compute `J0`, `J1`, `Y0`, `Y1` and `J(n)` for `0 < x < 25` or large `n`. @param x Input. @param n Input.
/// @return Result.
/// @satisfies POSIX-2024-C17-001-148
BesselSet besselMiller(LD x, int n) noexcept
{
    if (x < 1.0L)
        return besselMillerSmall(x, n);
    int m = (n > static_cast<int>(x) ? n : static_cast<int>(x)) + 60;
    if ((m & 1) != 0)
        ++m;
    MillerState st {};
    const LD inv = 2.0L / x;
    for (int k = m; k >= 1; --k) {
        const LD jm = inv * static_cast<LD>(k) * st.jc - st.jp;
        if (k == n)
            st.jn = st.jc;
        if (k == 1)
            st.jOne = st.jc;
        if ((k & 1) == 0) {
            const int h = k / 2;
            const LD sg = (h & 1) != 0 ? 1.0L : -1.0L;
            st.sum += 2.0L * st.jc;
            st.a += sg * st.jc / static_cast<LD>(h);
            st.d += sg * (jm - st.jp) / static_cast<LD>(h);
        }
        st.jp = st.jc;
        st.jc = jm;
        millerRescale(st);
    }
    if (n == 0)
        st.jn = st.jc;
    st.sum += st.jc;
    BesselSet out {};
    out.j0             = st.jc / st.sum;
    out.j1             = st.jOne / st.sum;
    out.jn             = st.jn / st.sum;
    const LD lg        = x87Yl2x(0.5L * x, kLn2) + kEuler;
    const LD twoOverPi = 2.0L / kPiL;
    out.y0             = twoOverPi * (lg * out.j0 + 2.0L * st.a / st.sum);
    out.y1             = -twoOverPi * (out.j0 / x - lg * out.j1 + st.d / st.sum);
    return out;
}

/// @brief Compute order zero or one Bessel functions with the Hankel expansion. @param nu Input. @param x Input. @param
/// jv Input. @param yv Input.
/// @satisfies POSIX-2024-C17-001-148
void besselHankel(int nu, LD x, LD& jv, LD& yv) noexcept
{
    const LD mu = 4.0L * static_cast<LD>(nu * nu);
    LD p        = 1.0L;
    LD q        = 0.0L;
    LD term     = 1.0L;
    LD prev     = 1.0e30L;
    for (int k = 1; k < 80; ++k) {
        const LD odd = static_cast<LD>(2 * k - 1);
        term *= (mu - odd * odd) / (static_cast<LD>(k) * 8.0L * x);
        if (absL(term) > prev)
            break;
        prev            = absL(term);
        const bool even = (k & 1) == 0;
        const int half  = even ? k / 2 : (k - 1) / 2;
        const LD sg     = (half & 1) != 0 ? -1.0L : 1.0L;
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
    jv          = sc * (p * cc - q * ss);
    yv          = sc * (p * ss + q * cc);
}

/// @brief Compute all required Bessel values for a positive finite argument. @param x Input. @param n Input. @return
/// Result.
/// @satisfies POSIX-2024-C17-001-149
BesselSet besselAll(LD x, int n) noexcept
{
    if (x < 25.0L || static_cast<LD>(n) >= x)
        return besselMiller(x, n);
    BesselSet out {};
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
        a          = b;
        b          = c;
        if (k + 1 == n)
            out.jn = c;
    }
    return out;
}

} // namespace

namespace {
using namespace victorios::libc::math_internal;
} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal Bessel kernel exports.
namespace victorios::libc::math_internal {
/// @brief Kernel for `j0`. @param x Input value. @param fl Input value. @return Result value.

/// @brief Error function kernel export.
/// @satisfies POSIX-2024-C17-001-149
LD erfK(LD x, uint32_t& fl) noexcept
{
    return kErf(x, fl);
}
/// @brief Complementary error function kernel export. @param x Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-149
LD erfcK(LD x, uint32_t& fl) noexcept
{
    return kErfc(x, fl);
}
/// @brief Gamma kernel export. @param x Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-149
LD tgammaK(LD x, uint32_t& fl) noexcept
{
    return kTgamma(x, fl);
}
/// @brief Log-gamma core kernel export. @param x Input. @param sign Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-149
LD lgammaCoreK(LD x, int* sign, uint32_t& fl) noexcept
{
    return lgammaCore(x, sign, fl);
}

/// @brief Bessel `J0` kernel.
/// @satisfies POSIX-2024-C17-001-149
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
/// @satisfies POSIX-2024-C17-001-149
LD kJ1(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || x == 0.0L)
        return x;
    if (infTest(x))
        return 0.0L;
    const LD ax = absL(x);
    const LD r  = ax < 1.0e-12L ? 0.5L * ax : besselAll(ax, 1).j1;
    return negL(x) ? -r : r;
}

/// @brief Check the argument domain of a second-kind Bessel function. @param x Input. @param fl Input. @param out
/// Input. @return Result.
/// @satisfies POSIX-2024-C17-001-149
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
/// @satisfies POSIX-2024-C17-001-149
LD kY0(LD x, uint32_t& fl) noexcept
{
    LD out;
    if (yDomain(x, fl, out))
        return out;
    return besselAll(x, 0).y0;
}

/// @brief Kernel for `y1`.
/// @satisfies POSIX-2024-C17-001-149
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
/// @satisfies POSIX-2024-C17-001-150
LD jnCore(int n, LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x))
        return x;
    bool neg = false;
    if (n < 0) {
        n   = -n;
        neg = (n & 1) != 0;
    }
    if (negL(x)) {
        x   = -x;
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
/// @satisfies POSIX-2024-C17-001-150
LD ynCore(int n, LD x, uint32_t& fl) noexcept
{
    bool neg = false;
    if (n < 0) {
        n   = -n;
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
            a          = c;
            c          = t;
            if (infTest(c))
                break;
        }
        r = c;
    }
    rangeFlags(r, fl);
    return neg ? -r : r;
}

/// @brief Simultaneous sine and cosine core kernel.
void sincosCore(LD x, LD& s, LD& c) noexcept;
} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

extern "C" {
using namespace victorios::libc::math_internal;

} // extern "C"
