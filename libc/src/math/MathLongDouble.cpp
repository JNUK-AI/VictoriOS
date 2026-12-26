#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>

#pragma clang diagnostic ignored "-Wc99-extensions"
#pragma clang diagnostic ignored "-Wpedantic"
#pragma clang diagnostic ignored "-Wfloat-equal"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-const-variable"

/// @brief Sign of the gamma function set by lgamma.
extern "C" int signgam;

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
/// @brief Rounding operation selector. @satisfies POSIX-2024-C17-001-120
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

/// @brief Return positive infinity.
LD infL() noexcept;
/// @brief Return absolute value.
LD absL(LD x) noexcept;
/// @brief Copy sign from the second operand.
LD copysignL(LD x, LD s) noexcept;
/// @brief Read active floating-point flags.
uint32_t getFlags() noexcept;
/// @brief Raise floating-point flags.
void raiseFlags(uint32_t f) noexcept;
/// @brief Compute x87 hardware square root.
LD x87Sqrt(LD x) noexcept;
/// @brief Round an extended-precision value to integer.
LD roundInt(LD x, RoundKind kind) noexcept;
/// @brief Step toward target value.
LD nextafterL(LD x, LD y) noexcept;

/// @brief Bessel `J0` kernel. @param x Input. @param fl Input. @return Result.
LD kJ0(LD x, uint32_t& fl) noexcept;
/// @brief Bessel `J1` kernel. @param x Input. @param fl Input. @return Result.
LD kJ1(LD x, uint32_t& fl) noexcept;
/// @brief Bessel `Y0` kernel. @param x Input. @param fl Input. @return Result.
LD kY0(LD x, uint32_t& fl) noexcept;
/// @brief Bessel `Y1` kernel. @param x Input. @param fl Input. @return Result.
LD kY1(LD x, uint32_t& fl) noexcept;
/// @brief Bessel Jn core kernel. @param n Input. @param x Input. @param fl Input. @return Result.
LD jnCore(int n, LD x, uint32_t& fl) noexcept;
/// @brief Bessel Yn core kernel. @param n Input. @param x Input. @param fl Input. @return Result.
LD ynCore(int n, LD x, uint32_t& fl) noexcept;

/// @brief Error function kernel export.
LD erfK(LD x, uint32_t& fl) noexcept;
/// @brief Complementary error function kernel export.
LD erfcK(LD x, uint32_t& fl) noexcept;
/// @brief Gamma kernel export.
LD tgammaK(LD x, uint32_t& fl) noexcept;
/// @brief Log-gamma core kernel export.
LD lgammaCoreK(LD x, int* sign, uint32_t& fl) noexcept;

/// @brief Apply post-kernel range adjustment flags.
LD postFix(LD r, uint32_t fl) noexcept;

/// @brief Round to integer using active x87 rounding mode.
LD x87Rint(LD x) noexcept;
/// @brief Convert extended-precision value to integer via x87.
long long x87Fistp(LD x) noexcept;
/// @brief Run unary kernel for float.
float call1F(Kern1 k, float x) noexcept;
/// @brief Run unary kernel for double.
double call1D(Kern1 k, double x) noexcept;
/// @brief Run unary kernel for long double.
long double call1L(Kern1 k, long double x) noexcept;
} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

namespace {
using namespace victorios::libc::math_internal;
/// @brief Compute double hardware square root. @param x Input. @return Result. @satisfies POSIX-2024-C17-001-120
inline double sseSqrt(double x) noexcept
{
    double r;
    __asm__("sqrtsd %1, %0" : "=x"(r) : "x"(x));
    return r;
}
/// @brief Compute float hardware square root. @param x Input. @return Result. @satisfies POSIX-2024-C17-001-120
inline float sseSqrtf(float x) noexcept
{
    float r;
    __asm__("sqrtss %1, %0" : "=x"(r) : "x"(x));
    return r;
}
/// @brief Compute nextafter for narrow floating-point types. @param x Input. @param y Input. @return Result. @satisfies
/// POSIX-2024-C17-001-120
template <class T, class U> T nextafterT(T x, T y) noexcept
{
    if (x != x || y != y)
        return x + y;
    if (x == y)
        return y;
    U ux                  = __builtin_bit_cast(U, x);
    constexpr U kSignMask = static_cast<U>(1U) << (sizeof(U) * 8U - 1U);
    constexpr U kMagMask  = kSignMask - 1U;
    if ((ux & kMagMask) == 0U)
        ux = (y < static_cast<T>(0.0) ? kSignMask : static_cast<U>(0U)) | 1U;
    else if ((x > static_cast<T>(0.0)) == (y > x))
        ux += 1U;
    else
        ux -= 1U;
    const T r = __builtin_bit_cast(T, ux);
    if (!__builtin_isfinite(r))
        raiseFlags(kOvf | kInx);
    else if (r == static_cast<T>(0.0)
        || __builtin_fabs(static_cast<double>(r)) < (sizeof(T) == 4U ? 1.17549435e-38 : 2.2250738585072014e-308))
        raiseFlags(kUnf | kInx);
    return r;
}
/// @brief Compute nexttoward for narrow floating-point types. @param x Input. @param y Input. @return Result.
/// @satisfies POSIX-2024-C17-001-120
template <class T, class U> T nexttowardT(T x, LD y) noexcept
{
    if (x != x || y != y)
        return static_cast<T>(static_cast<LD>(x) + y);
    if (static_cast<LD>(x) == y)
        return static_cast<T>(y);
    return nextafterT<T, U>(x, static_cast<LD>(x) < y ? static_cast<T>(infL()) : -static_cast<T>(infL()));
}
/// @brief Copy sign onto narrow floating-point types. @param x Input. @param y Input. @return Result. @satisfies
/// POSIX-2024-C17-001-120
template <class T> T copysignT(T x, T y) noexcept
{
    return static_cast<T>(copysignL(static_cast<LD>(x), static_cast<LD>(y)));
}
/// @brief Compute fmax for any floating-point type. @param x Input. @param y Input. @return Result. @satisfies
/// POSIX-2024-C17-001-120
template <class T> T fmaxT(T x, T y) noexcept
{
    if (x != x)
        return y;
    if (y != y)
        return x;
    if (x == y)
        return __builtin_signbit(x) ? y : x;
    return x > y ? x : y;
}
/// @brief Compute fmin for any floating-point type. @param x Input. @param y Input. @return Result. @satisfies
/// POSIX-2024-C17-001-120
template <class T> T fminT(T x, T y) noexcept
{
    if (x != x)
        return y;
    if (y != y)
        return x;
    if (x == y)
        return __builtin_signbit(x) ? x : y;
    return x < y ? x : y;
}
/// @brief Compute fdim for any floating-point type. @param x Input. @param y Input. @return Result. @satisfies
/// POSIX-2024-C17-001-120
template <class T> T fdimT(T x, T y) noexcept
{
    if (x != x || y != y)
        return x + y;
    return x > y ? x - y : static_cast<T>(0.0);
}
/// @brief Compute Bessel order-n function for any floating-point type. @param first Input. @param n Input. @param x
/// Input. @return Result. @satisfies POSIX-2024-C17-001-120
template <class T> T besselNT(bool first, int n, T x) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r        = first ? jnCore(n, static_cast<LD>(x), fl) : ynCore(n, static_cast<LD>(x), fl);
    s.end(fl);
    r = postFix(r, fl);
    return static_cast<T>(r);
}

/// @brief Compute log-gamma for any floating-point type and record sign. @param x Input. @param sign Input. @return
/// Result. @satisfies POSIX-2024-C17-001-151
template <class T> T lgammaT(T x, int* sign) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r        = lgammaCoreK(static_cast<LD>(x), sign, fl);
    s.end(fl);
    r = postFix(r, fl);
    return static_cast<T>(r);
}

/// @brief Round value to integer with given operation. @param x Input. @param kind Input. @return Result. @satisfies
/// POSIX-2024-C17-001-151
template <class T> T roundT(T x, RoundKind kind) noexcept
{
    return static_cast<T>(roundInt(static_cast<LD>(x), kind));
}
/// @brief Round value using current rounding mode and raise inexact. @param x Input. @return Result. @satisfies
/// POSIX-2024-C17-001-151
template <class T> T rintT(T x) noexcept
{
    return static_cast<T>(x87Rint(static_cast<LD>(x)));
}
/// @brief Round value using current rounding mode without inexact. @param x Input. @return Result. @satisfies
/// POSIX-2024-C17-001-151
template <class T> T nearbyintT(T x) noexcept
{
    Scope s(false);
    const LD r = x87Rint(static_cast<LD>(x));
    s.end(0U);
    return static_cast<T>(r);
}
/// @brief Convert to signed 64-bit integer using current rounding mode. @param x Input. @return Result. @satisfies
/// POSIX-2024-C17-001-151
template <class T> long long lrintT(T x) noexcept
{
    return x87Fistp(static_cast<LD>(x));
}
/// @brief Round half away from zero and convert to signed 64-bit integer. @param x Input. @return Result. @satisfies
/// POSIX-2024-C17-001-151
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

} // namespace

extern "C" {
using namespace victorios::libc::math_internal;

/// @brief Square root of a double value. @satisfies POSIX-2024-C17-001-151
double sqrt(double x)
{
    return sseSqrt(x);
}

/// @brief Square root of a float value. @satisfies POSIX-2024-C17-001-151
float sqrtf(float x)
{
    return sseSqrtf(x);
}

/// @brief Square root of a long double value. @satisfies POSIX-2024-C17-001-151
long double sqrtl(long double x)
{
    return x87Sqrt(x);
}

/// @brief Absolute value of a double. @satisfies POSIX-2024-C17-001-151
double fabs(double x)
{
    return __builtin_fabs(x);
}

/// @brief Absolute value of a float. @satisfies POSIX-2024-C17-001-152
float fabsf(float x)
{
    return __builtin_fabsf(x);
}

/// @brief Absolute value of a long double. @satisfies POSIX-2024-C17-001-152
long double fabsl(long double x)
{
    return absL(x);
}

/// @brief Combine the magnitude of `x` with the sign of `y`. @satisfies POSIX-2024-C17-001-152
double copysign(double x, double y)
{
    return __builtin_copysign(x, y);
}

/// @brief Combine the magnitude of `x` with the sign of `y` (float). @satisfies POSIX-2024-C17-001-152
float copysignf(float x, float y)
{
    return __builtin_copysignf(x, y);
}

/// @brief Combine the magnitude of `x` with the sign of `y` (long double). @satisfies POSIX-2024-C17-001-152
long double copysignl(long double x, long double y)
{
    return copysignL(x, y);
}

/// @brief Largest integral value not above `x`. @satisfies POSIX-2024-C17-001-152
double floor(double x)
{
    return roundT<double>(x, RoundKind::Floor);
}

/// @brief Largest integral value not above `x` (float). @satisfies POSIX-2024-C17-001-152
float floorf(float x)
{
    return roundT<float>(x, RoundKind::Floor);
}

/// @brief Largest integral value not above `x` (long double). @satisfies POSIX-2024-C17-001-152
long double floorl(long double x)
{
    return roundInt(x, RoundKind::Floor);
}

/// @brief Smallest integral value not below `x`. @satisfies POSIX-2024-C17-001-152
double ceil(double x)
{
    return roundT<double>(x, RoundKind::Ceil);
}

/// @brief Smallest integral value not below `x` (float). @satisfies POSIX-2024-C17-001-152
float ceilf(float x)
{
    return roundT<float>(x, RoundKind::Ceil);
}

/// @brief Smallest integral value not below `x` (long double). @satisfies POSIX-2024-C17-001-153
long double ceill(long double x)
{
    return roundInt(x, RoundKind::Ceil);
}

/// @brief Integral part of `x`. @satisfies POSIX-2024-C17-001-153
double trunc(double x)
{
    return roundT<double>(x, RoundKind::Trunc);
}

/// @brief Integral part of `x` (float). @satisfies POSIX-2024-C17-001-153
float truncf(float x)
{
    return roundT<float>(x, RoundKind::Trunc);
}

/// @brief Integral part of `x` (long double). @satisfies POSIX-2024-C17-001-153
long double truncl(long double x)
{
    return roundInt(x, RoundKind::Trunc);
}

/// @brief Round `x` to the nearest integer, halfway cases away from zero. @satisfies POSIX-2024-C17-001-153
double round(double x)
{
    return roundT<double>(x, RoundKind::Round);
}

/// @brief Round `x` to the nearest integer, halfway cases away from zero (float). @satisfies POSIX-2024-C17-001-153
float roundf(float x)
{
    return roundT<float>(x, RoundKind::Round);
}

/// @brief Round `x` to the nearest integer, halfway cases away from zero (long double). @satisfies
/// POSIX-2024-C17-001-153
long double roundl(long double x)
{
    return roundInt(x, RoundKind::Round);
}

/// @brief Round to an integer in the current rounding mode, raising inexact. @satisfies POSIX-2024-C17-001-153
double rint(double x)
{
    return rintT<double>(x);
}

/// @brief Round to an integer in the current rounding mode, raising inexact (float). @satisfies POSIX-2024-C17-001-153
float rintf(float x)
{
    return rintT<float>(x);
}

/// @brief Round to an integer in the current rounding mode, raising inexact (long double). @satisfies
/// POSIX-2024-C17-001-153
long double rintl(long double x)
{
    return rintT<long double>(x);
}

/// @brief Round to an integer in the current rounding mode without inexact. @satisfies POSIX-2024-C17-001-154
double nearbyint(double x)
{
    return nearbyintT<double>(x);
}

/// @brief Round to an integer in the current rounding mode without inexact (float). @satisfies POSIX-2024-C17-001-154
float nearbyintf(float x)
{
    return nearbyintT<float>(x);
}

/// @brief Round to an integer in the current rounding mode without inexact (long double). @satisfies
/// POSIX-2024-C17-001-154
long double nearbyintl(long double x)
{
    return nearbyintT<long double>(x);
}

/// @brief Round to a `long` in the current rounding mode. @satisfies POSIX-2024-C17-001-154
long lrint(double x)
{
    return static_cast<long>(lrintT<double>(x));
}

/// @brief Round to a `long` in the current rounding mode (float). @satisfies POSIX-2024-C17-001-154
long lrintf(float x)
{
    return static_cast<long>(lrintT<float>(x));
}

/// @brief Round to a `long` in the current rounding mode (long double). @satisfies POSIX-2024-C17-001-154
long lrintl(long double x)
{
    return static_cast<long>(lrintT<long double>(x));
}

/// @brief Round to a `long long` in the current rounding mode. @satisfies POSIX-2024-C17-001-154
long long llrint(double x)
{
    return lrintT<double>(x);
}

/// @brief Round to a `long long` in the current rounding mode (float). @satisfies POSIX-2024-C17-001-154
long long llrintf(float x)
{
    return lrintT<float>(x);
}

/// @brief Round to a `long long` in the current rounding mode (long double). @satisfies POSIX-2024-C17-001-154
long long llrintl(long double x)
{
    return lrintT<long double>(x);
}

/// @brief Round to a `long`, halfway cases away from zero. @satisfies POSIX-2024-C17-001-154
long lround(double x)
{
    return static_cast<long>(lroundT<double>(x));
}

/// @brief Round to a `long`, halfway cases away from zero (float). @satisfies POSIX-2024-C17-001-155
long lroundf(float x)
{
    return static_cast<long>(lroundT<float>(x));
}

/// @brief Round to a `long`, halfway cases away from zero (long double). @satisfies POSIX-2024-C17-001-155
long lroundl(long double x)
{
    return static_cast<long>(lroundT<long double>(x));
}

/// @brief Round to a `long long`, halfway cases away from zero. @satisfies POSIX-2024-C17-001-155
long long llround(double x)
{
    return lroundT<double>(x);
}

/// @brief Round to a `long long`, halfway cases away from zero (float). @satisfies POSIX-2024-C17-001-155
long long llroundf(float x)
{
    return lroundT<float>(x);
}

/// @brief Round to a `long long`, halfway cases away from zero (long double). @satisfies POSIX-2024-C17-001-155
long long llroundl(long double x)
{
    return lroundT<long double>(x);
}

/// @brief Next representable value after `x` toward `y`. @satisfies POSIX-2024-C17-001-155
double nextafter(double x, double y)
{
    return nextafterT<double, uint64_t>(x, y);
}

/// @brief Next representable value after `x` toward `y` (float). @satisfies POSIX-2024-C17-001-155
float nextafterf(float x, float y)
{
    return nextafterT<float, uint32_t>(x, y);
}

/// @brief Next representable value after `x` toward `y` (long double). @satisfies POSIX-2024-C17-001-155
long double nextafterl(long double x, long double y)
{
    return nextafterL(x, y);
}

/// @brief Next representable value after `x` toward the long double `y`. @satisfies POSIX-2024-C17-001-155
double nexttoward(double x, long double y)
{
    return nexttowardT<double, uint64_t>(x, y);
}

/// @brief Next representable value after `x` toward the long double `y` (float). @satisfies POSIX-2024-C17-001-155
float nexttowardf(float x, long double y)
{
    return nexttowardT<float, uint32_t>(x, y);
}

/// @brief Next representable value after `x` toward `y` (long double). @satisfies POSIX-2024-C17-001-156
long double nexttowardl(long double x, long double y)
{
    return nextafterL(x, y);
}

/// @brief Positive difference of `x` and `y`. @satisfies POSIX-2024-C17-001-156
double fdim(double x, double y)
{
    return fdimT<double>(x, y);
}

/// @brief Positive difference of `x` and `y` (float). @satisfies POSIX-2024-C17-001-156
float fdimf(float x, float y)
{
    return fdimT<float>(x, y);
}

/// @brief Positive difference of `x` and `y` (long double). @satisfies POSIX-2024-C17-001-156
long double fdiml(long double x, long double y)
{
    return fdimT<long double>(x, y);
}

/// @brief Larger of two values. @satisfies POSIX-2024-C17-001-156
double fmax(double x, double y)
{
    return fmaxT<double>(x, y);
}

/// @brief Larger of two values (float). @satisfies POSIX-2024-C17-001-156
float fmaxf(float x, float y)
{
    return fmaxT<float>(x, y);
}

/// @brief Larger of two values (long double). @satisfies POSIX-2024-C17-001-156
long double fmaxl(long double x, long double y)
{
    return fmaxT<long double>(x, y);
}

/// @brief Smaller of two values. @satisfies POSIX-2024-C17-001-156
double fmin(double x, double y)
{
    return fminT<double>(x, y);
}

/// @brief Smaller of two values (float). @satisfies POSIX-2024-C17-001-156
float fminf(float x, float y)
{
    return fminT<float>(x, y);
}

/// @brief Smaller of two values (long double). @satisfies POSIX-2024-C17-001-156
long double fminl(long double x, long double y)
{
    return fminT<long double>(x, y);
}

/// @brief Bessel function of the first kind, order zero. @satisfies POSIX-2024-C17-001-157
double j0(double x)
{
    return call1D(kJ0, x);
}

/// @brief Bessel function of the first kind, order zero (float). @satisfies POSIX-2024-C17-001-157
float j0f(float x)
{
    return call1F(kJ0, x);
}

/// @brief Bessel function of the first kind, order one. @satisfies POSIX-2024-C17-001-157
double j1(double x)
{
    return call1D(kJ1, x);
}

/// @brief Bessel function of the first kind, order one (float). @satisfies POSIX-2024-C17-001-157
float j1f(float x)
{
    return call1F(kJ1, x);
}

/// @brief Bessel function of the second kind, order zero. @satisfies POSIX-2024-C17-001-157
double y0(double x)
{
    return call1D(kY0, x);
}

/// @brief Bessel function of the second kind, order zero (float). @satisfies POSIX-2024-C17-001-157
float y0f(float x)
{
    return call1F(kY0, x);
}

/// @brief Bessel function of the second kind, order one. @satisfies POSIX-2024-C17-001-157
double y1(double x)
{
    return call1D(kY1, x);
}

/// @brief Bessel function of the second kind, order one (float). @satisfies POSIX-2024-C17-001-157
float y1f(float x)
{
    return call1F(kY1, x);
}

/// @brief Bessel function of the first kind of integer order. @satisfies POSIX-2024-C17-001-157
double jn(int n, double x)
{
    return besselNT<double>(true, n, x);
}

/// @brief Bessel function of the first kind of integer order (float). @satisfies POSIX-2024-C17-001-157
float jnf(int n, float x)
{
    return besselNT<float>(true, n, x);
}

/// @brief Bessel function of the second kind of integer order. @satisfies POSIX-2024-C17-001-158
double yn(int n, double x)
{
    return besselNT<double>(false, n, x);
}

/// @brief Bessel function of the second kind of integer order (float). @satisfies POSIX-2024-C17-001-158
float ynf(int n, float x)
{
    return besselNT<float>(false, n, x);
}

/// @brief Compute `erf` for a `double` value. @satisfies POSIX-2024-C17-001-158
double erf(double x)
{
    return call1D(erfK, x);
}

/// @brief Compute `erff` for a `float` value. @satisfies POSIX-2024-C17-001-158
float erff(float x)
{
    return call1F(erfK, x);
}

/// @brief Compute `erfl` for a `long double` value. @satisfies POSIX-2024-C17-001-158
long double erfl(long double x)
{
    return call1L(erfK, x);
}

/// @brief Compute `erfc` for a `double` value. @satisfies POSIX-2024-C17-001-158
double erfc(double x)
{
    return call1D(erfcK, x);
}

/// @brief Compute `erfcf` for a `float` value. @satisfies POSIX-2024-C17-001-158
float erfcf(float x)
{
    return call1F(erfcK, x);
}

/// @brief Compute `erfcl` for a `long double` value. @satisfies POSIX-2024-C17-001-158
long double erfcl(long double x)
{
    return call1L(erfcK, x);
}

/// @brief Compute `tgamma` for a `double` value. @satisfies POSIX-2024-C17-001-158
double tgamma(double x)
{
    return call1D(tgammaK, x);
}

/// @brief Compute `tgammaf` for a `float` value. @satisfies POSIX-2024-C17-001-158
float tgammaf(float x)
{
    return call1F(tgammaK, x);
}

/// @brief Compute `tgammal` for a `long double` value. @satisfies POSIX-2024-C17-001-159
long double tgammal(long double x)
{
    return call1L(tgammaK, x);
}

/// @brief Compute `lgamma` and store the sign in `signgam`. @satisfies POSIX-2024-C17-001-159
double lgamma(double x)
{
    int sg         = 1;
    const double r = lgammaT<double>(x, &sg);
    signgam        = sg;
    return r;
}

/// @brief Compute float `lgamma` and store the sign in `signgam`. @satisfies POSIX-2024-C17-001-159
float lgammaf(float x)
{
    int sg        = 1;
    const float r = lgammaT<float>(x, &sg);
    signgam       = sg;
    return r;
}

/// @brief Compute long double `lgamma` and store the sign in `signgam`. @satisfies POSIX-2024-C17-001-159
long double lgammal(long double x)
{
    int sg              = 1;
    const long double r = lgammaT<long double>(x, &sg);
    signgam             = sg;
    return r;
}

/// @brief Reentrant `lgamma`. @satisfies POSIX-2024-C17-001-159
double lgamma_r(double x, int* signp)
{
    return lgammaT<double>(x, signp);
}

/// @brief Reentrant float `lgamma`. @satisfies POSIX-2024-C17-001-159
float lgammaf_r(float x, int* signp)
{
    return lgammaT<float>(x, signp);
}

/// @brief Reentrant long double `lgamma`. @satisfies POSIX-2024-C17-001-159
long double lgammal_r(long double x, int* signp)
{
    return lgammaT<long double>(x, signp);
}

} // extern "C"
