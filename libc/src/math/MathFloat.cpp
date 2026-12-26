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
/// @brief Rounding operation selector. @satisfies POSIX-2024-C17-001-119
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
/// @brief Raise floating-point flags.
void raiseFlags(uint32_t f) noexcept;
/// @brief Round to integer with active x87 rounding mode.
LD x87Rint(LD x) noexcept;
/// @brief Compute x87 partial remainder.
LD x87Prem(LD x, LD y) noexcept;
/// @brief Compute x87 IEEE remainder.
LD x87Prem1(LD x, LD y) noexcept;
/// @brief Convert extended-precision value to integer via x87.
long long x87Fistp(LD x) noexcept;
/// @brief Scale an extended-precision value by a power of two.
LD scalbnL(LD x, long n) noexcept;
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
/// @brief Round an extended-precision value to integer.
LD roundInt(LD x, RoundKind kind) noexcept;
/// @brief IEEE modulo kernel.
LD kFmod(LD x, LD y, uint32_t& fl) noexcept;
/// @brief IEEE remainder kernel.
LD kRemainder(LD x, LD y, uint32_t& fl) noexcept;
/// @brief Binary exponent logb kernel.
LD kLogb(LD x, uint32_t& fl) noexcept;
/// @brief Split into fraction and binary exponent.
LD frexpL(LD x, int* e) noexcept;
/// @brief Split into integer and fractional parts.
LD modfL(LD x, LD* ip) noexcept;
/// @brief Step toward target value.
LD nextafterL(LD x, LD y) noexcept;

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief Internal rounding, remainder, and exponent definitions.
namespace victorios::libc::math_internal {

/// @brief Decide whether to increment magnitude when rounding. @param kind Rounding mode. @param neg True for negative
/// values. @param halfOrMore True when remainder is at least half. @return True to round away from zero. @satisfies
/// POSIX-2024-C17-001-119
bool shouldRoundUp(RoundKind kind, bool neg, bool halfOrMore) noexcept
{
    if (kind == RoundKind::Floor)
        return neg;
    if (kind == RoundKind::Ceil)
        return !neg;
    if (kind == RoundKind::Trunc)
        return false;
    return halfOrMore;
}

/// @brief Round to an integral value without raising any flag. @param x Input. @param kind Input. @return Result.
/// @satisfies POSIX-2024-C17-001-119
LD roundInt(LD x, RoundKind kind) noexcept
{
    const LdBits b = ldBits(x);
    const int e    = static_cast<int>(b.se & 0x7FFFU);
    const bool neg = (b.se & 0x8000U) != 0U;
    if (e >= 0x3FFF + 63)
        return x;
    if (e < 0x3FFF) {
        if (x == 0.0L)
            return x;
        const LD mag = shouldRoundUp(kind, neg, e == 0x3FFE) ? 1.0L : 0.0L;
        return neg ? -mag : mag;
    }
    const int sh            = 63 - (e - 0x3FFF);
    const uint64_t fracMask = (1ULL << static_cast<unsigned>(sh)) - 1ULL;
    const uint64_t frac     = b.mant & fracMask;
    if (frac == 0U)
        return x;
    uint64_t ip = b.mant & ~fracMask;
    uint16_t se = b.se;
    if (shouldRoundUp(kind, neg, frac >= (1ULL << static_cast<unsigned>(sh - 1)))) {
        ip += (1ULL << static_cast<unsigned>(sh));
        if (ip == 0U) {
            ip = 0x8000000000000000ULL;
            se = static_cast<uint16_t>(se + 1U);
        }
    }
    return ldFromBits(ip, se);
}

/// @brief Round `x` to an integer with a given operation and narrow the result. @param x Input value. @param kind Input
/// value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-119
template <class T> T roundT(T x, RoundKind kind) noexcept
{
    return static_cast<T>(roundInt(static_cast<LD>(x), kind));
}

/// @brief Round `x` using the current rounding mode and raise inexact. @param x Input value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-119
template <class T> T rintT(T x) noexcept
{
    return static_cast<T>(x87Rint(static_cast<LD>(x)));
}

/// @brief Round `x` using the current rounding mode without inexact. @param x Input value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-119
template <class T> T nearbyintT(T x) noexcept
{
    Scope s(false);
    const LD r = x87Rint(static_cast<LD>(x));
    s.end(0U);
    return static_cast<T>(r);
}

/// @brief Convert to a signed 64-bit integer using the current rounding mode. @param x Input value. @return Result
/// value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-119
template <class T> long long lrintT(T x) noexcept
{
    return x87Fistp(static_cast<LD>(x));
}

/// @brief Round half away from zero and convert to a 64-bit integer. @param x Input value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-119
template <class T> long long lroundT(T x) noexcept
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

/// @brief Kernel for the floating-point remainder `fmod`. @param x Input. @param y Input. @param fl Input. @return
/// Result. @satisfies POSIX-2024-C17-001-119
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

/// @brief Kernel for the round-to-nearest remainder. @param x Input. @param y Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-119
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

/// @brief Compute `remquo` for any floating-point type. @param x Input value. @param y Input value. @param quo Input
/// value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-143
template <class T> T remquoT(T x, T y, int* quo) noexcept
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
        const LD t  = x87Prem(ax, 8.0L * ay);
        q           = static_cast<int>(static_cast<long long>(x87Rint((t - ra) / ay)) & 7LL);
        r           = x87Prem1(lx, ly);
        if (r == 0.0L)
            r = copysignL(0.0L, lx);
    }
    s.end(fl);
    *quo = (negL(lx) != negL(ly)) ? -q : q;
    return static_cast<T>(r);
}

/// @brief Split into a fraction in `[0.5, 1)` and a power of two. @param x Input. @param e Input. @return Result.
/// @satisfies POSIX-2024-C17-001-143
LD frexpL(LD x, int* e) noexcept
{
    *e = 0;
    if (!finiteL(x) || x == 0.0L)
        return x;
    LdBits b = ldBits(x);
    int ex   = static_cast<int>(b.se & 0x7FFFU);
    int adj  = 0;
    if (ex == 0) {
        x *= 18446744073709551616.0L;
        b   = ldBits(x);
        ex  = static_cast<int>(b.se & 0x7FFFU);
        adj = -64;
    }
    *e = ex - 0x3FFE + adj;
    return ldFromBits(b.mant, static_cast<uint16_t>((b.se & 0x8000U) | 0x3FFEU));
}

/// @brief Split into integral and fractional parts. @param x Input. @param ip Input. @return Result. @satisfies
/// POSIX-2024-C17-001-143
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
    *ip        = t;
    const LD f = x - t;
    return f == 0.0L ? copysignL(0.0L, x) : f;
}

/// @brief Kernel for `logb`. @param x Input. @param fl Input. @return Result. @satisfies POSIX-2024-C17-001-143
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

/// @brief Compute `ilogb` for any floating-point type. @param x Input value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-143
template <class T> int ilogbT(T x) noexcept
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

/// @brief Step to the next representable `float` or `double` value. @param x Input value. @param y Input value. @return
/// Result value.
/// @tparam T Floating-point type.
/// @tparam U Unsigned integer type of the same width. @satisfies POSIX-2024-C17-001-143
template <class T, class U> T nextafterT(T x, T y) noexcept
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
    const U ex      = ux & expMask;
    if (ex == expMask)
        raiseFlags(kOvf | kInx);
    else if (ex == 0U)
        raiseFlags(kUnf | kInx);
    return r;
}

/// @brief Step extended-precision mantissa and exponent by one unit in the last place. @param up Input. @param m Input.
/// @param ex Input. @satisfies POSIX-2024-C17-001-143
void stepLdMantissa(bool up, uint64_t& m, int& ex) noexcept
{
    if (up) {
        if (m == ~0ULL) {
            m = 0x8000000000000000ULL;
            ++ex;
            return;
        }
        m += 1ULL;
        if (ex == 0 && (m >> 63U) != 0U)
            ex = 1;
        return;
    }
    if (m == 0x8000000000000000ULL && ex > 1) {
        m = ~0ULL;
        --ex;
    } else if (m == 0x8000000000000000ULL && ex == 1) {
        m  = 0x7FFFFFFFFFFFFFFFULL;
        ex = 0;
    } else {
        m -= 1ULL;
    }
}

/// @brief Step to the next representable `long double` value. @param x Input. @param y Input. @return Result.
/// @satisfies POSIX-2024-C17-001-143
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
    const LdBits b      = ldBits(x);
    const uint16_t sign = static_cast<uint16_t>(b.se & 0x8000U);
    int ex              = static_cast<int>(b.se & 0x7FFFU);
    uint64_t m          = b.mant;
    stepLdMantissa((x < y) == (sign == 0U), m, ex);
    const LD r = ldFromBits(m, static_cast<uint16_t>(sign | static_cast<uint16_t>(ex)));
    if (ex == 0x7FFF)
        raiseFlags(kOvf | kInx);
    else if (ex == 0)
        raiseFlags(kUnf | kInx);
    return r;
}

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

namespace {
using namespace victorios::libc::math_internal;
/// @brief Multiply by a power of two for float and double values. @param x Input value. @param n Input value. @return
/// Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-143
template <class T> T scalbnT(T x, long n) noexcept
{
    if (x != x || x == static_cast<T>(0.0))
        return x;
    const LD lx = static_cast<LD>(x);
    if (infTest(lx))
        return x;
    return static_cast<T>(scalbnL(lx, n));
}

/// @brief Compute the legacy `scalb` function. @param x Input value. @param fn Input value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-143
template <class T> T scalbT(T x, T fn) noexcept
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

/// @brief Compute `fmax` for any floating-point type. @param x Input value. @param y Input value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-144
template <class T> T fmaxT(T x, T y) noexcept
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

/// @brief Compute `fmin` for any floating-point type. @param x Input value. @param y Input value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-144
template <class T> T fminT(T x, T y) noexcept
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

/// @brief Compute `fdim` for any floating-point type. @param x Input value. @param y Input value. @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-144
template <class T> T fdimT(T x, T y) noexcept
{
    if (x != x || y != y)
        return x + y;
    if (x > y)
        return x - y;
    return static_cast<T>(0.0);
}

/// @brief Copy the sign of `y` onto `x` for float and double values. @param x Input value. @param y Input value.
/// @return Result value.
/// @tparam T Floating-point type. @satisfies POSIX-2024-C17-001-144
template <class T> T copysignT(T x, T y) noexcept
{
    return static_cast<T>(copysignL(static_cast<LD>(x), static_cast<LD>(y)));
}

} // namespace

extern "C" {
using namespace victorios::libc::math_internal;

/// @brief Compute `fmod` for `double` values. @satisfies POSIX-2024-C17-001-144
double fmod(double x, double y)
{
    return call2D(kFmod, x, y);
}

/// @brief Compute `fmodf` for `float` values. @satisfies POSIX-2024-C17-001-144
float fmodf(float x, float y)
{
    return call2F(kFmod, x, y);
}

/// @brief Compute `fmodl` for `long double` values. @satisfies POSIX-2024-C17-001-144
long double fmodl(long double x, long double y)
{
    return call2L(kFmod, x, y);
}

/// @brief Compute `remainder` for `double` values. @satisfies POSIX-2024-C17-001-144
double remainder(double x, double y)
{
    return call2D(kRemainder, x, y);
}

/// @brief Compute `remainderf` for `float` values. @satisfies POSIX-2024-C17-001-144
float remainderf(float x, float y)
{
    return call2F(kRemainder, x, y);
}

/// @brief Compute `remainderl` for `long double` values. @satisfies POSIX-2024-C17-001-144
long double remainderl(long double x, long double y)
{
    return call2L(kRemainder, x, y);
}

/// @brief Compute `drem` for `double` values. @satisfies POSIX-2024-C17-001-145
double drem(double x, double y)
{
    return call2D(kRemainder, x, y);
}

/// @brief Compute `dremf` for `float` values. @satisfies POSIX-2024-C17-001-145
float dremf(float x, float y)
{
    return call2F(kRemainder, x, y);
}

/// @brief Compute `dreml` for `long double` values. @satisfies POSIX-2024-C17-001-145
long double dreml(long double x, long double y)
{
    return call2L(kRemainder, x, y);
}

/// @brief Remainder and quotient bits of `x / y`. @satisfies POSIX-2024-C17-001-145
double remquo(double x, double y, int* q)
{
    return remquoT<double>(x, y, q);
}

/// @brief Remainder and quotient bits of `x / y` (float). @satisfies POSIX-2024-C17-001-145
float remquof(float x, float y, int* q)
{
    return remquoT<float>(x, y, q);
}

/// @brief Remainder and quotient bits of `x / y` (long double). @satisfies POSIX-2024-C17-001-145
long double remquol(long double x, long double y, int* q)
{
    return remquoT<long double>(x, y, q);
}

/// @brief Compute `logb` for a `double` value. @satisfies POSIX-2024-C17-001-145
double logb(double x)
{
    return call1D(kLogb, x);
}

/// @brief Compute `logbf` for a `float` value. @satisfies POSIX-2024-C17-001-145
float logbf(float x)
{
    return call1F(kLogb, x);
}

/// @brief Compute `logbl` for a `long double` value. @satisfies POSIX-2024-C17-001-145
long double logbl(long double x)
{
    return call1L(kLogb, x);
}

/// @brief Split `x` into a fraction and a power of two. @satisfies POSIX-2024-C17-001-145
double frexp(double x, int* e)
{
    return static_cast<double>(frexpL(static_cast<LD>(x), e));
}

/// @brief Split `x` into a fraction and a power of two (float). @satisfies POSIX-2024-C17-001-146
float frexpf(float x, int* e)
{
    return static_cast<float>(frexpL(static_cast<LD>(x), e));
}

/// @brief Split `x` into a fraction and a power of two (long double). @satisfies POSIX-2024-C17-001-146
long double frexpl(long double x, int* e)
{
    return frexpL(x, e);
}

/// @brief Split `x` into integral and fractional parts. @satisfies POSIX-2024-C17-001-146
double modf(double x, double* ip)
{
    LD i;
    const LD f = modfL(static_cast<LD>(x), &i);
    *ip        = static_cast<double>(i);
    return static_cast<double>(f);
}

/// @brief Split `x` into integral and fractional parts (float). @satisfies POSIX-2024-C17-001-146
float modff(float x, float* ip)
{
    LD i;
    const LD f = modfL(static_cast<LD>(x), &i);
    *ip        = static_cast<float>(i);
    return static_cast<float>(f);
}

/// @brief Split `x` into integral and fractional parts (long double). @satisfies POSIX-2024-C17-001-146
long double modfl(long double x, long double* ip)
{
    return modfL(x, ip);
}

/// @brief Unbiased exponent of `x` as an integer. @satisfies POSIX-2024-C17-001-146
int ilogb(double x)
{
    return ilogbT<double>(x);
}

/// @brief Unbiased exponent of `x` as an integer (float). @satisfies POSIX-2024-C17-001-146
int ilogbf(float x)
{
    return ilogbT<float>(x);
}

/// @brief Unbiased exponent of `x` as an integer (long double). @satisfies POSIX-2024-C17-001-146
int ilogbl(long double x)
{
    return ilogbT<long double>(x);
}

/// @brief Multiply `x` by `2^e`. @satisfies POSIX-2024-C17-001-146
double ldexp(double x, int e)
{
    return scalbnT<double>(x, e);
}

/// @brief Multiply `x` by `2^e` (float). @satisfies POSIX-2024-C17-001-146
float ldexpf(float x, int e)
{
    return scalbnT<float>(x, e);
}

/// @brief Multiply `x` by `2^e` (long double). @satisfies POSIX-2024-C17-001-147
long double ldexpl(long double x, int e)
{
    return scalbnT<long double>(x, e);
}

/// @brief Multiply `x` by `2^e`. @satisfies POSIX-2024-C17-001-147
double scalbn(double x, int e)
{
    return scalbnT<double>(x, e);
}

/// @brief Multiply `x` by `2^e` (float). @satisfies POSIX-2024-C17-001-147
float scalbnf(float x, int e)
{
    return scalbnT<float>(x, e);
}

/// @brief Multiply `x` by `2^e` (long double). @satisfies POSIX-2024-C17-001-147
long double scalbnl(long double x, int e)
{
    return scalbnT<long double>(x, e);
}

/// @brief Multiply `x` by `2^e` with a `long` exponent. @satisfies POSIX-2024-C17-001-147
double scalbln(double x, long e)
{
    return scalbnT<double>(x, e);
}

/// @brief Multiply `x` by `2^e` with a `long` exponent (float). @satisfies POSIX-2024-C17-001-147
float scalblnf(float x, long e)
{
    return scalbnT<float>(x, e);
}

/// @brief Multiply `x` by `2^e` with a `long` exponent (long double). @satisfies POSIX-2024-C17-001-147
long double scalblnl(long double x, long e)
{
    return scalbnT<long double>(x, e);
}

/// @brief Legacy scaling function. @satisfies POSIX-2024-C17-001-147
double scalb(double x, double fn)
{
    return scalbT<double>(x, fn);
}

/// @brief Legacy scaling function (float). @satisfies POSIX-2024-C17-001-147
float scalbf(float x, float fn)
{
    return scalbT<float>(x, fn);
}

/// @brief Legacy scaling function (long double). @satisfies POSIX-2024-C17-001-147
long double scalbl(long double x, long double fn)
{
    return scalbT<long double>(x, fn);
}

} // extern "C"
