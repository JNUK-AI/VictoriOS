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
/// @brief Internal math helpers required by fused multiply-add.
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
/// @brief Exception flag for overflow.
inline constexpr uint32_t kOvf = 0x08U;
/// @brief Exception flag for underflow.
inline constexpr uint32_t kUnf = 0x10U;
/// @brief Exception flag for inexact result.
inline constexpr uint32_t kInx = 0x20U;
/// @brief Extract raw bits of an extended-precision value.
LdBits ldBits(LD x) noexcept;
/// @brief Scale an extended-precision value by a power of two.
LD scalbnL(LD x, long n) noexcept;
/// @brief Raise floating-point flags.
void raiseFlags(uint32_t f) noexcept;
/// @brief Double-double extended precision pair.
struct DD {
    /// @brief High-order component.
    LD hi;
    /// @brief Low-order residual component.
    LD lo;
};
/// @brief Unary kernel pointer type.
using Kern1 = LD (*)(LD, uint32_t&);
/// @brief Binary kernel pointer type.
using Kern2 = LD (*)(LD, LD, uint32_t&);
/// @brief Exception flag for invalid operation.
inline constexpr uint32_t kInvalid = 0x01U;
/// @brief Exception flag for divide by zero.
inline constexpr uint32_t kDivZero = 0x04U;
/// @brief Smallest positive normal extended-precision value.
inline constexpr LD kLdMin = 3.36210314311209350626e-4932L;
/// @brief Largest finite extended-precision value.
inline constexpr LD kLdMax = 1.18973149535723176502e+4932L;
/// @brief Return canonical quiet NaN.
LD nanL() noexcept;
/// @brief Return positive infinity.
LD infL() noexcept;
/// @brief Test whether sign bit is set. @param x Input. @return Result.
bool negL(LD x) noexcept;
/// @brief Return absolute value.
LD absL(LD x) noexcept;
/// @brief Test whether value is NaN. @param x Input. @return Result.
bool nanTest(LD x) noexcept;
/// @brief Test whether value is infinite. @param x Input. @return Result.
bool infTest(LD x) noexcept;
/// @brief Compute hardware square root. @param x Input. @return Result.
LD x87Sqrt(LD x) noexcept;
/// @brief Record overflow or underflow flags. @param r Input. @param fl Input.
void rangeFlags(LD r, uint32_t& fl) noexcept;
/// @brief Return sign-preserving invalid NaN.
LD invalidNan(uint32_t& fl) noexcept;
/// @brief Construct double-double from scalar.
DD ddFrom(LD a) noexcept;
/// @brief Add two double-double values.
DD ddAdd(DD a, DD b) noexcept;
/// @brief Multiply two double-double values.
DD ddMul(DD a, DD b) noexcept;
/// @brief Round double-double to extended precision.
LD ddRound(DD a) noexcept;
/// @brief Base-2 exponential core kernel.
LD exp2Core(LD t) noexcept;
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
/// @brief Compute power kernel.
LD kPow(LD x, LD y, uint32_t& fl) noexcept;
/// @brief Compute hypotenuse kernel.
LD kHypot(LD x, LD y, uint32_t& fl) noexcept;
/// @brief Compute cube root kernel.
LD kCbrt(LD x, uint32_t& fl) noexcept;

/// @brief Tiny identity underflow marker.
inline constexpr uint32_t kTinyId = 0x100U;
/// @brief Construct extended-precision value from raw bits. @param mant Input. @param se Input. @return Result.
LD ldFromBits(uint64_t mant, uint16_t se) noexcept;
/// @brief Compute x87 partial remainder.
LD x87Prem(LD x, LD y) noexcept;
/// @brief Round to integer using active x87 rounding mode. @param x Input. @return Result.
LD x87Rint(LD x) noexcept;
/// @brief Compute x87 y times log2(x). @param x Input. @param y Input. @return Result.
LD x87Yl2x(LD x, LD y) noexcept;
/// @brief Negate a double-double value.
DD ddNeg(DD a) noexcept;
/// @brief Multiply a double-double value by a scalar.
DD ddMulL(DD a, LD b) noexcept;
/// @brief Compute double-double logarithm of mantissa.
DD ddLogMantissa(DD m) noexcept;
/// @brief Compute double-double base-2 exponential.
DD ddExp2(DD t) noexcept;
/// @brief Natural logarithm of two constant.
inline constexpr LD kLn2 = 0.693147180559945309417232121458176568L;

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief Internal power, hypotenuse, and cube root definitions.
namespace victorios::libc::math_internal {
#include "MathTables.inc"
/// @brief Test whether a finite value is an odd integer. @param y Input. @return Result.
/// @satisfies POSIX-2024-C17-001-121
bool isOddInteger(LD y) noexcept
{
    if (absL(y) >= 18446744073709551616.0L)
        return false;
    const LD t = x87Prem(absL(y), 2.0L);
    return t == 1.0L;
}

/// @brief Handle zero or infinite base for `kPow`. @param x Input. @param y Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-121
LD kPowZeroOrInfBase(LD x, LD y, uint32_t& fl) noexcept
{
    const bool odd = (y == x87Rint(y)) && isOddInteger(y);
    if (infTest(x)) {
        const bool neg = x < 0.0L && odd;
        return y < 0.0L ? (neg ? -0.0L : 0.0L) : (neg ? -infL() : infL());
    }
    const bool neg = negL(x) && odd;
    if (y < 0.0L) {
        fl |= kDivZero;
        return neg ? -infL() : infL();
    }
    return neg ? -0.0L : 0.0L;
}

/// @brief Handle special-case inputs for `kPow`. @param x Input. @param y Input. @param fl Input. @param handled Input.
/// @return Result.
/// @satisfies POSIX-2024-C17-001-121
LD kPowSpecial(LD x, LD y, uint32_t& fl, bool& handled) noexcept
{
    handled = true;
    if (y == 0.0L || x == 1.0L)
        return 1.0L;
    if (nanTest(x) || nanTest(y))
        return nanL();
    const LD ax = absL(x);
    if (infTest(y)) {
        if (ax == 1.0L)
            return 1.0L;
        return ((ax < 1.0L) == (y > 0.0L)) ? 0.0L : infL();
    }
    if (infTest(x) || x == 0.0L)
        return kPowZeroOrInfBase(x, y, fl);
    handled = false;
    return 0.0L;
}

/// @brief Kernel for `pow`. @param x Input. @param y Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-121
LD kPow(LD x, LD y, uint32_t& fl) noexcept
{
    bool handled     = false;
    const LD special = kPowSpecial(x, y, fl, handled);
    if (handled)
        return special;
    const bool yInt = (y == x87Rint(y));
    bool neg        = false;
    if (x < 0.0L) {
        if (!yInt)
            return invalidNan(fl);
        neg = isOddInteger(y);
    }
    const LD ax = absL(x);
    int e       = static_cast<int>(ldBits(ax).se & 0x7FFFU) - 16383;
    LD ms       = ax;
    if (e == -16383) {
        ms = scalbnL(ax, 256);
        e  = static_cast<int>(ldBits(ms).se & 0x7FFFU) - 16383 - 256;
    }
    LD m = ldFromBits(ldBits(ms).mant, 0x3FFFU);
    if (m > 1.41421356237309504880L) {
        m *= 0.5L;
        e += 1;
    }
    const DD lm = ddMul(ddLogMantissa(ddFrom(m)), DD { kLog2eP1, kLog2eP2 });
    const DD t  = ddMulL(ddAdd(ddFrom(static_cast<LD>(e)), lm), y);
    LD r;
    if (t.hi >= 16384.0L) {
        r = infL();
    } else if (t.hi < -16447.0L) {
        r = 0.0L;
    } else {
        const DD d = ddExp2(t);
        r          = ddRound(d);
        if (d.lo != 0.0L && r != 0.0L)
            fl |= kTinyId;
    }
    rangeFlags(r, fl);
    return neg ? -r : r;
}

/// @brief Kernel for `hypot`. @param x Input. @param y Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-121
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
        a          = b;
        b          = t;
    }
    if (b == 0.0L)
        return a;
    const int e = static_cast<int>(ldBits(a).se & 0x7FFFU) - 16383;
    LD sa       = a;
    LD sb       = b;
    int sh      = 0;
    if (e > 8000 || e < -8000) {
        sh = e;
        sa = scalbnL(a, -sh);
        sb = scalbnL(b, -sh);
    }
    const LD r0 = x87Sqrt(sa * sa + sb * sb);
    const LD r  = sh == 0 ? r0 : scalbnL(r0, sh);
    rangeFlags(r, fl);
    return r;
}

/// @brief Kernel for `cbrt`. @param x Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-121
LD kCbrt(LD x, uint32_t& fl) noexcept
{
    (void)fl;
    if (nanTest(x) || infTest(x) || x == 0.0L)
        return x;
    LD ax     = absL(x);
    int shift = 0;
    if (ax < 1.0e-4000L) {
        ax    = scalbnL(ax, 3000);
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

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

namespace {
using namespace victorios::libc::math_internal;
/// @brief Format parameters for the generic fused multiply-add.
/// @tparam T Floating-point type.
/// @satisfies POSIX-2024-C17-001-121
template <class T> struct FmaTraits;

/// @brief Format parameters for `float`.
/// @satisfies POSIX-2024-C17-001-121
template <> struct FmaTraits<float> {
    /// @brief Significand width in bits.
    static constexpr int kBits = 24;
    /// @brief Exponent of the smallest normal number.
    static constexpr int kEmin = -126;
    /// @brief Exponent of the largest finite number.
    static constexpr int kEmax = 127;
};

/// @brief Format parameters for `double`.
/// @satisfies POSIX-2024-C17-001-121
template <> struct FmaTraits<double> {
    /// @brief Significand width in bits.
    static constexpr int kBits = 53;
    /// @brief Exponent of the smallest normal number.
    static constexpr int kEmin = -1022;
    /// @brief Exponent of the largest finite number.
    static constexpr int kEmax = 1023;
};

/// @brief Format parameters for `long double`.
/// @satisfies POSIX-2024-C17-001-121
template <> struct FmaTraits<long double> {
    /// @brief Significand width in bits.
    static constexpr int kBits = 64;
    /// @brief Exponent of the smallest normal number.
    static constexpr int kEmin = -16382;
    /// @brief Exponent of the largest finite number.
    static constexpr int kEmax = 16383;
};

/// @brief Biased exponent of an extended value with subnormals counted as one. @param se Input. @return Result.
/// @satisfies POSIX-2024-C17-001-134
inline int effectiveExp(uint16_t se) noexcept
{
    const int e = static_cast<int>(se & 0x7FFFU);
    return e == 0 ? 1 : e;
}

/// @brief Unsigned 128-bit integer used for exact intermediate sums.
using U128 = unsigned __int128;

/// @brief Find the position of the highest set bit. @param v Input. @return Result.
/// @satisfies POSIX-2024-C17-001-134
int topBit(U128 v) noexcept
{
    const uint64_t hi = static_cast<uint64_t>(v >> 64U);
    if (hi != 0U)
        return 127 - __builtin_clzll(hi);
    return 63 - __builtin_clzll(static_cast<uint64_t>(v));
}

/// @brief Read the rounding mode from `MXCSR`. @return Result.
/// @satisfies POSIX-2024-C17-001-134
int currentRound() noexcept
{
    uint32_t mx = 0U;
    __asm__ volatile("stmxcsr %0" : "=m"(mx));
    return static_cast<int>((mx >> 13U) & 3U);
}

/// @brief Exact aligned sum state produced by the first stage of `fmaT`.
/// @satisfies POSIX-2024-C17-001-134
struct FmaSum {
    /// @brief Exact unrounded significand sum.
    U128 sig { 0U };
    /// @brief Exponent of the least-significant bit of `sig`.
    int exp { 0 };
    /// @brief True when the sum is negative.
    bool neg { false };
};

/// @brief Normalise a 128-bit significand so its top bit sits at bit 126. @param v Input. @param e Input.
/// @satisfies POSIX-2024-C17-001-134
void fmaNorm126(U128& v, int& e) noexcept
{
    const int tp = topBit(v);
    if (tp > 126) {
        const unsigned drop = static_cast<unsigned>(tp - 126);
        const bool lost     = (v & ((static_cast<U128>(1) << drop) - 1U)) != 0U;
        v >>= drop;
        if (lost)
            v |= 1U;
        e += tp - 126;
    } else {
        v <<= static_cast<unsigned>(126 - tp);
        e -= 126 - tp;
    }
}

/// @brief Shift right by `d` bits while preserving a sticky bit in bit 0. @param v Input. @param d Input. @return
/// Result.
/// @satisfies POSIX-2024-C17-001-134
U128 fmaShiftSticky(U128 v, int d) noexcept
{
    if (d <= 0)
        return v;
    if (d >= 128)
        return v != 0U ? U128 { 1U } : U128 { 0U };
    const bool sticky = (v & ((static_cast<U128>(1) << static_cast<unsigned>(d)) - 1U)) != 0U;
    return (v >> static_cast<unsigned>(d)) | (sticky ? U128 { 1U } : U128 { 0U });
}

/// @brief Compute exact aligned sum of `x * y` and `z` as an `FmaSum`. @param x Input. @param y Input. @param z Input.
/// @return Result.
/// @satisfies POSIX-2024-C17-001-134
FmaSum fmaExactSum(LD x, LD y, LD z) noexcept
{
    const LdBits bx = ldBits(x);
    const LdBits by = ldBits(y);
    const LdBits bz = ldBits(z);
    const bool sp   = ((bx.se ^ by.se) & 0x8000U) != 0U;
    const bool sz   = (bz.se & 0x8000U) != 0U;
    int ep          = effectiveExp(bx.se) + effectiveExp(by.se) - 2 * (16383 + 63);
    int ez          = effectiveExp(bz.se) - 16383 - 63;
    U128 p          = static_cast<U128>(bx.mant) * by.mant;
    U128 zz         = bz.mant;
    fmaNorm126(p, ep);
    fmaNorm126(zz, ez);
    const bool swap  = (ez > ep) || (ez == ep && zz > p);
    const U128 a     = swap ? zz : p;
    const int ea     = swap ? ez : ep;
    const U128 b     = fmaShiftSticky(swap ? p : zz, ea - (swap ? ep : ez));
    const bool signA = swap ? sz : sp;
    return FmaSum { (sp == sz) ? (a + b) : (a - b), ea, signA };
}

/// @brief Decide whether `fmaRoundShift` increments `q`. @param rm Input. @param neg Input. @param inexact Input.
/// @param cmp Input. @param odd Input. @return Result.
/// @satisfies POSIX-2024-C17-001-134
bool fmaShouldIncr(int rm, bool neg, bool inexact, int cmp, bool odd) noexcept
{
    if (rm == 0)
        return cmp > 0 || (cmp == 0 && odd);
    if (rm == 1)
        return neg && inexact;
    if (rm == 2)
        return !neg && inexact;
    return false;
}

/// @brief Shift and round an exact `FmaSum` significand right by `drop` bits. @param s Input. @param drop Input. @param
/// neg Input. @param rm Input. @param inexact Input. @return Result.
/// @satisfies POSIX-2024-C17-001-134
U128 fmaRoundShift(U128 s, int drop, bool neg, int rm, bool& inexact) noexcept
{
    if (drop <= 0)
        return s << static_cast<unsigned>(-drop);
    U128 q  = 0U;
    int cmp = -1;
    if (drop > 128) {
        inexact = true;
    } else if (drop == 128) {
        const U128 half = static_cast<U128>(1) << 127U;
        inexact         = s != 0U;
        cmp             = s > half ? 1 : (s == half ? 0 : -1);
    } else {
        q               = s >> static_cast<unsigned>(drop);
        const U128 rem  = s & ((static_cast<U128>(1) << static_cast<unsigned>(drop)) - 1U);
        const U128 half = static_cast<U128>(1) << static_cast<unsigned>(drop - 1);
        inexact         = rem != 0U;
        cmp             = rem > half ? 1 : (rem == half ? 0 : -1);
    }
    return fmaShouldIncr(rm, neg, inexact, cmp, (q & 1U) != 0U) ? (q + 1U) : q;
}

/// @brief Produce the overflowed `fmaT` result and update exception flags. @return Result value. @param rm Input.
/// @param neg Input. @param fl Input.
/// @tparam T Floating-point type (`float` or `double`).
/// @satisfies POSIX-2024-C17-001-134
template <class T> T fmaOverflowValue(int rm, bool neg, uint32_t& fl) noexcept
{
    using Tr = FmaTraits<T>;
    fl |= (kOvf | kInx);
    const bool toInf = rm == 0 || (rm == 1 && neg) || (rm == 2 && !neg);
    if (toInf)
        return neg ? -__builtin_inf() : __builtin_inf();
    const uint64_t maxSig = Tr::kBits >= 64 ? ~0ULL : ((static_cast<uint64_t>(1) << (Tr::kBits & 63)) - 1U);
    T r                   = static_cast<T>(scalbnL(static_cast<LD>(maxSig), Tr::kEmax - (Tr::kBits - 1)));
    return neg ? -r : r;
}

/// @brief Finalise a rounded `fmaT` significand into type `T` and raise exception flags. @return Result value. @param
/// sum Input. @param rm Input.
/// @tparam T Floating-point type (`float` or `double`).
/// @satisfies POSIX-2024-C17-001-135
template <class T> T fmaFinalise(const FmaSum& sum, int rm) noexcept
{
    using Tr         = FmaTraits<T>;
    const int etop   = sum.exp + topBit(sum.sig);
    const int lsbMin = Tr::kEmin - (Tr::kBits - 1);
    const int lsbRaw = etop - (Tr::kBits - 1);
    int lsb          = lsbRaw < lsbMin ? lsbMin : lsbRaw;
    bool inexact     = false;
    U128 q           = fmaRoundShift(sum.sig, lsb - sum.exp, sum.neg, rm, inexact);
    if ((q >> 64U) != 0U) {
        q >>= 1U;
        lsb += 1;
    }
    uint32_t fl = (inexact ? kInx : 0U) | ((etop < Tr::kEmin && inexact) ? kUnf : 0U);
    T r;
    if (q != 0U && lsb + topBit(q) > Tr::kEmax) {
        r = fmaOverflowValue<T>(rm, sum.neg, fl);
    } else {
        const LD v = scalbnL(static_cast<LD>(static_cast<uint64_t>(q)), lsb);
        r          = static_cast<T>(sum.neg ? -v : v);
    }
    raiseFlags(fl);
    return r;
}

/// @brief Compute a fused multiply-add with a single rounding. @return Result value. @param x Input. @param y Input.
/// @param z Input.
/// @tparam T Floating-point type (`float` or `double`).
/// @satisfies POSIX-2024-C17-001-135
template <class T> T fmaT(T x, T y, T z) noexcept
{
    if (!__builtin_isfinite(x) || !__builtin_isfinite(y) || !__builtin_isfinite(z) || x == static_cast<T>(0.0)
        || y == static_cast<T>(0.0)) {
        return x * y + z;
    }
    if (z == static_cast<T>(0.0))
        return x * y;
    const FmaSum sum = fmaExactSum(static_cast<LD>(x), static_cast<LD>(y), static_cast<LD>(z));
    const int rm     = currentRound();
    if (sum.sig == 0U)
        return rm == 1 ? static_cast<T>(-0.0) : static_cast<T>(0.0);
    return fmaFinalise<T>(sum, rm);
}

} // namespace

extern "C" {
using namespace victorios::libc::math_internal;

/// @brief Complex `double` alias for C `double _Complex` ABI.
__extension__ typedef _Complex double ComplexDouble;
/// @brief Complex `float` alias for C `float _Complex` ABI.
__extension__ typedef _Complex float ComplexFloat;
/// @brief Complex `long double` alias for C `long double _Complex` ABI.
__extension__ typedef _Complex long double ComplexLongDouble;

/// @brief Compute the complex square root of `z`.
/// @satisfies POSIX-2024-C17-001-135
ComplexDouble csqrt(ComplexDouble z)
{
    const double re   = __real__ z;
    const double im   = __imag__ z;
    const double r    = hypot(re, im);
    const double u    = sqrt((r + fabs(re)) * 0.5);
    const double v    = (u == 0.0) ? 0.0 : (im / (2.0 * u));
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
/// @satisfies POSIX-2024-C17-001-135
ComplexFloat csqrtf(ComplexFloat z)
{
    ComplexDouble dz       = 0.0;
    __real__ dz            = static_cast<double>(__real__ z);
    __imag__ dz            = static_cast<double>(__imag__ z);
    const ComplexDouble dr = csqrt(dz);
    ComplexFloat out       = 0.0f;
    __real__ out           = static_cast<float>(__real__ dr);
    __imag__ out           = static_cast<float>(__imag__ dr);
    return out;
}

/// @brief Compute the complex square root of `z` (long double).
/// @satisfies POSIX-2024-C17-001-135
ComplexLongDouble csqrtl(ComplexLongDouble z)
{
    ComplexDouble dz       = 0.0;
    __real__ dz            = static_cast<double>(__real__ z);
    __imag__ dz            = static_cast<double>(__imag__ z);
    const ComplexDouble dr = csqrt(dz);
    ComplexLongDouble out  = 0.0L;
    __real__ out           = static_cast<long double>(__real__ dr);
    __imag__ out           = static_cast<long double>(__imag__ dr);
    return out;
}

/// @brief Compute complex power `z` raised to `w`.
/// @satisfies POSIX-2024-C17-001-135
ComplexDouble cpow(ComplexDouble z, ComplexDouble w)
{
    const double zr   = __real__ z;
    const double zi   = __imag__ z;
    const double wr   = __real__ w;
    const double wi   = __imag__ w;
    ComplexDouble out = 0.0;
    if (zr == 0.0 && zi == 0.0) {
        if (wr == 0.0 && wi == 0.0) {
            __real__ out = 1.0;
            __imag__ out = 0.0;
        }
        return out;
    }
    const double lr  = log(hypot(zr, zi));
    const double li  = atan2(zi, zr);
    const double ar  = wr * lr - wi * li;
    const double ai  = wr * li + wi * lr;
    const double mag = exp(ar);
    __real__ out     = mag * cos(ai);
    __imag__ out     = mag * sin(ai);
    return out;
}

/// @brief Compute complex power `z` raised to `w` (float).
/// @satisfies POSIX-2024-C17-001-135
ComplexFloat cpowf(ComplexFloat z, ComplexFloat w)
{
    ComplexDouble dz       = 0.0;
    ComplexDouble dw       = 0.0;
    __real__ dz            = static_cast<double>(__real__ z);
    __imag__ dz            = static_cast<double>(__imag__ z);
    __real__ dw            = static_cast<double>(__real__ w);
    __imag__ dw            = static_cast<double>(__imag__ w);
    const ComplexDouble dr = cpow(dz, dw);
    ComplexFloat out       = 0.0f;
    __real__ out           = static_cast<float>(__real__ dr);
    __imag__ out           = static_cast<float>(__imag__ dr);
    return out;
}

/// @brief Compute complex power `z` raised to `w` (long double).
/// @satisfies POSIX-2024-C17-001-135
ComplexLongDouble cpowl(ComplexLongDouble z, ComplexLongDouble w)
{
    ComplexDouble dz       = 0.0;
    ComplexDouble dw       = 0.0;
    __real__ dz            = static_cast<double>(__real__ z);
    __imag__ dz            = static_cast<double>(__imag__ z);
    __real__ dw            = static_cast<double>(__real__ w);
    __imag__ dw            = static_cast<double>(__imag__ w);
    const ComplexDouble dr = cpow(dz, dw);
    ComplexLongDouble out  = 0.0L;
    __real__ out           = static_cast<long double>(__real__ dr);
    __imag__ out           = static_cast<long double>(__imag__ dr);
    return out;
}

/// @brief Fused multiply-add.
/// @satisfies POSIX-2024-C17-001-135
double fma(double x, double y, double z)
{
    return fmaT<double>(x, y, z);
}

/// @brief Fused multiply-add (float).
/// @satisfies POSIX-2024-C17-001-135
float fmaf(float x, float y, float z)
{
    return fmaT<float>(x, y, z);
}

/// @brief Multiply-add in extended precision.
/// @satisfies POSIX-2024-C17-001-136
long double fmal(long double x, long double y, long double z)
{
    return fmaT<long double>(x, y, z);
}

/// @brief Compute `pow` for `double` values.
/// @satisfies POSIX-2024-C17-001-136
double pow(double x, double y)
{
    return call2D(kPow, x, y);
}

/// @brief Compute `powf` for `float` values.
/// @satisfies POSIX-2024-C17-001-136
float powf(float x, float y)
{
    return call2F(kPow, x, y);
}

/// @brief Compute `powl` for `long double` values.
/// @satisfies POSIX-2024-C17-001-136
long double powl(long double x, long double y)
{
    return call2L(kPow, x, y);
}

/// @brief Compute `hypot` for `double` values.
/// @satisfies POSIX-2024-C17-001-136
double hypot(double x, double y)
{
    return call2D(kHypot, x, y);
}

/// @brief Compute `hypotf` for `float` values.
/// @satisfies POSIX-2024-C17-001-136
float hypotf(float x, float y)
{
    return call2F(kHypot, x, y);
}

/// @brief Compute `hypotl` for `long double` values.
/// @satisfies POSIX-2024-C17-001-136
long double hypotl(long double x, long double y)
{
    return call2L(kHypot, x, y);
}

/// @brief Compute `cbrt` for a `double` value.
/// @satisfies POSIX-2024-C17-001-136
double cbrt(double x)
{
    return call1D(kCbrt, x);
}

/// @brief Compute `cbrtf` for a `float` value.
/// @satisfies POSIX-2024-C17-001-136
float cbrtf(float x)
{
    return call1F(kCbrt, x);
}

/// @brief Compute `cbrtl` for a `long double` value.
/// @satisfies POSIX-2024-C17-001-136
long double cbrtl(long double x)
{
    return call1L(kCbrt, x);
}

} // extern "C"
