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
/// @satisfies POSIX-2024-C17-001-112
struct LdBits {
    /// @brief Explicit 64-bit significand.
    uint64_t mant;
    /// @brief Sign bit in bit 15 and 15-bit biased exponent.
    uint16_t se;
};
/// @brief Double-double extended precision pair.
/// @satisfies POSIX-2024-C17-001-112
struct DD {
    /// @brief High-order component.
    LD hi;
    /// @brief Low-order residual component.
    LD lo;
};
/// @brief Rounding operation selector.
/// @satisfies POSIX-2024-C17-001-112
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
/// @satisfies POSIX-2024-C17-001-112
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

/// @brief Extract raw bits of an extended-precision value. @param x Input. @return Result.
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
/// @brief Clear active floating-point flags.
void clearFlags() noexcept;
/// @brief Raise floating-point flags.
void raiseFlags(uint32_t f) noexcept;
/// @brief Compute x87 hardware square root.
LD x87Sqrt(LD x) noexcept;
/// @brief Compute x87 hardware two-argument arctangent.
LD x87Atan2(LD y, LD x) noexcept;
/// @brief Compute x87 hardware 2^x - 1.
LD x87F2xm1(LD x) noexcept;
/// @brief Compute x87 hardware y * log2(x).
LD x87Yl2x(LD x, LD y) noexcept;
/// @brief Compute x87 hardware y * log2(x + 1).
LD x87Yl2xp1(LD x, LD y) noexcept;
/// @brief Round to integer with active x87 rounding mode.
LD x87Rint(LD x) noexcept;
/// @brief Compute x87 partial remainder.
LD x87Prem(LD x, LD y) noexcept;
/// @brief Compute x87 IEEE remainder.
LD x87Prem1(LD x, LD y) noexcept;
/// @brief Convert extended-precision value to integer via x87.
long long x87Fistp(LD x) noexcept;
/// @brief Compute exact power of two.
LD pow2i(int n) noexcept;
/// @brief Scale an extended-precision value by a power of two.
LD scalbnL(LD x, long n) noexcept;
/// @brief Return signed overflow value.
LD ovfResult(bool negative) noexcept;
/// @brief Return signed underflow value.
LD unfResult(bool negative) noexcept;
/// @brief Apply post-kernel range adjustment flags.
LD postFix(LD r, uint32_t fl) noexcept;
/// @brief Record overflow or underflow flags for a result.
void rangeFlags(LD r, uint32_t& fl) noexcept;
/// @brief Return sign-preserving invalid NaN. @param fl Input. @return Result.
LD invalidNan(uint32_t& fl) noexcept;
/// @brief Run unary kernel for float. @param k Input. @param x Input. @return Result.
float call1F(Kern1 k, float x) noexcept;
/// @brief Run unary kernel for double. @param k Input. @param x Input. @return Result.
double call1D(Kern1 k, double x) noexcept;
/// @brief Run unary kernel for long double. @param k Input. @param x Input. @return Result.
long double call1L(Kern1 k, long double x) noexcept;
/// @brief Run binary kernel for float. @param k Input. @param x Input. @param y Input. @return Result.
float call2F(Kern2 k, float x, float y) noexcept;
/// @brief Run binary kernel for double. @param k Input. @param x Input. @param y Input. @return Result.
double call2D(Kern2 k, double x, double y) noexcept;
/// @brief Run binary kernel for long double. @param k Input. @param x Input. @param y Input. @return Result.
long double call2L(Kern2 k, long double x, long double y) noexcept;
/// @brief Run unary kernel with tiny-identity flag for float. @param k Input. @param x Input. @return Result.
float call1TinyF(Kern1 k, float x) noexcept;
/// @brief Run unary kernel with tiny-identity flag for double. @param k Input. @param x Input. @return Result.
double call1TinyD(Kern1 k, double x) noexcept;
/// @brief Run unary kernel with tiny-identity flag for long double. @param k Input. @param x Input. @return Result.
long double call1TinyL(Kern1 k, long double x) noexcept;
/// @brief Record float tiny underflow flag. @param t Input. @param fl Input.
void tinyFlagsF(float t, uint32_t fl) noexcept;
/// @brief Record double tiny underflow flag. @param t Input. @param fl Input.
void tinyFlagsD(double t, uint32_t fl) noexcept;
/// @brief Record long double tiny underflow flag. @param t Input. @param fl Input.
void tinyFlagsL(long double t, uint32_t fl) noexcept;

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief Internal core math helper definitions.
namespace victorios::libc::math_internal {

/// @brief Extract raw bits of an extended-precision value.
/// @satisfies POSIX-2024-C17-001-112
LdBits ldBits(LD x) noexcept
{
    LdBits b {};
    __builtin_memcpy(&b, &x, 10);
    return b;
}

/// @brief Build an extended-precision value from raw bits.
/// @satisfies POSIX-2024-C17-001-112
LD ldFromBits(uint64_t mant, uint16_t se) noexcept
{
    LD x = 0.0L;
    __builtin_memcpy(&x, &mant, 8);
    __builtin_memcpy(static_cast<char*>(static_cast<void*>(&x)) + 8, &se, 2);
    return x;
}

/// @brief Quiet `NaN` of extended precision. @return Result.
/// @satisfies POSIX-2024-C17-001-112
LD nanL() noexcept
{
    return __builtin_nanl("");
}

/// @brief Positive infinity of extended precision. @return Result.
/// @satisfies POSIX-2024-C17-001-112
LD infL() noexcept
{
    return __builtin_infl();
}

/// @brief Test the sign bit of an extended-precision value.
/// @satisfies POSIX-2024-C17-001-112
bool negL(LD x) noexcept
{
    return (ldBits(x).se & 0x8000U) != 0U;
}

/// @brief Absolute value of an extended-precision value. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-112
LD absL(LD x) noexcept
{
    LdBits b = ldBits(x);
    return ldFromBits(b.mant, static_cast<uint16_t>(b.se & 0x7FFFU));
}

/// @brief Copy the sign of `s` onto the magnitude of `x`. @param x Input. @param s Input. @return Result.
/// @satisfies POSIX-2024-C17-001-129
LD copysignL(LD x, LD s) noexcept
{
    LdBits b = ldBits(x);
    return ldFromBits(b.mant, static_cast<uint16_t>((b.se & 0x7FFFU) | (ldBits(s).se & 0x8000U)));
}

/// @brief Test for a finite value. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-129
bool finiteL(LD x) noexcept
{
    return (ldBits(x).se & 0x7FFFU) != 0x7FFFU;
}

/// @brief Test for `NaN`.
/// @satisfies POSIX-2024-C17-001-129
bool nanTest(LD x) noexcept
{
    return x != x;
}

/// @brief Test for an infinite value.
/// @satisfies POSIX-2024-C17-001-129
bool infTest(LD x) noexcept
{
    return (ldBits(x).se & 0x7FFFU) == 0x7FFFU && (ldBits(x).mant << 1U) == 0U;
}

/// @brief Read the combined exception flags of the x87 unit and `SSE`. @return Result.
/// @satisfies POSIX-2024-C17-001-129
uint32_t getFlags() noexcept
{
    uint16_t sw = 0U;
    uint32_t mx = 0U;
    __asm__ volatile("fnstsw %0" : "=m"(sw));
    __asm__ volatile("stmxcsr %0" : "=m"(mx));
    return (sw | mx) & kAllFlags;
}

/// @brief Clear the exception flags of the x87 unit and `SSE`.
/// @satisfies POSIX-2024-C17-001-129
void clearFlags() noexcept
{
    uint32_t mx = 0U;
    __asm__ volatile("fnclex");
    __asm__ volatile("stmxcsr %0" : "=m"(mx));
    mx &= ~kAllFlags;
    __asm__ volatile("ldmxcsr %0" : : "m"(mx));
}

/// @brief Raise exception flags (without trapping). @param f Input.
/// @satisfies POSIX-2024-C17-001-129
void raiseFlags(uint32_t f) noexcept
{
    uint32_t mx = 0U;
    __asm__ volatile("stmxcsr %0" : "=m"(mx));
    mx |= (f & kAllFlags);
    __asm__ volatile("ldmxcsr %0" : : "m"(mx));
}

/// @brief Construct a kernel rounding scope.
Scope::Scope(bool forceNearest) noexcept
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

/// @brief Restore saved state and raise combined flags.
void Scope::end(uint32_t fl) noexcept
{
    clearFlags();
    if (forced)
        __asm__ volatile("fldcw %0" : : "m"(cw));
    raiseFlags(saved | fl);
}

/// @brief Compute the square root with the x87 unit.
/// @satisfies POSIX-2024-C17-001-129
LD x87Sqrt(LD x) noexcept
{
    LD r;
    __asm__("fsqrt" : "=t"(r) : "0"(x));
    return r;
}

/// @brief Compute the arc tangent of `y / x` with the x87 unit. @param y Input. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-129
LD x87Atan2(LD y, LD x) noexcept
{
    LD r;
    __asm__("fpatan" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
    return r;
}

/// @brief Compute `2^x - 1` for `|x| <= 1`. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-129
LD x87F2xm1(LD x) noexcept
{
    LD r;
    __asm__("f2xm1" : "=t"(r) : "0"(x));
    return r;
}

/// @brief Compute `y * log2(x)`.
/// @satisfies POSIX-2024-C17-001-130
LD x87Yl2x(LD x, LD y) noexcept
{
    LD r;
    __asm__("fyl2x" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
    return r;
}

/// @brief Compute `y * log2(x + 1)` for small `x`. @param x Input. @param y Input. @return Result.
/// @satisfies POSIX-2024-C17-001-130
LD x87Yl2xp1(LD x, LD y) noexcept
{
    LD r;
    __asm__("fyl2xp1" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
    return r;
}

/// @brief Round to an integral value in the current rounding mode.
/// @satisfies POSIX-2024-C17-001-130
LD x87Rint(LD x) noexcept
{
    LD r;
    __asm__("frndint" : "=t"(r) : "0"(x));
    return r;
}

/// @brief Truncating remainder loop (`fprem`). @param x Input. @param y Input. @return Result.
/// @satisfies POSIX-2024-C17-001-130
LD x87Prem(LD x, LD y) noexcept
{
    __asm__ volatile("1: fprem; fnstsw %%ax; testb $4, %%ah; jnz 1b" : "+t"(x) : "u"(y) : "ax", "cc");
    return x;
}

/// @brief Round-to-nearest remainder loop (`fprem1`). @param x Input. @param y Input. @return Result.
/// @satisfies POSIX-2024-C17-001-130
LD x87Prem1(LD x, LD y) noexcept
{
    __asm__ volatile("1: fprem1; fnstsw %%ax; testb $4, %%ah; jnz 1b" : "+t"(x) : "u"(y) : "ax", "cc");
    return x;
}

/// @brief Convert to a 64-bit integer using the current rounding mode. @param x Input. @return Result.
/// @satisfies POSIX-2024-C17-001-130
long long x87Fistp(LD x) noexcept
{
    long long r = 0;
    __asm__ volatile("fistpll %0" : "=m"(r) : "t"(x) : "st");
    return r;
}

/// @brief Build the power of two `2^n` exactly. @param n Input. @return Result.
/// @satisfies POSIX-2024-C17-001-130
LD pow2i(int n) noexcept
{
    return ldFromBits(0x8000000000000000ULL, static_cast<uint16_t>(0x3FFF + n));
}

/// @brief Multiply by `2^n` with correct overflow and underflow behaviour. @param x Input. @param n Input. @return
/// Result.
/// @satisfies POSIX-2024-C17-001-130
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

/// @brief Result of an overflow in the active rounding mode. @param negative Input. @return Result.
/// @satisfies POSIX-2024-C17-001-130
LD ovfResult(bool negative) noexcept
{
    volatile LD big = kLdMax;
    LD r            = big * 2.0L;
    return negative ? -r : r;
}

/// @brief Result of an underflow to zero in the active rounding mode. @param negative Input. @return Result.
/// @satisfies POSIX-2024-C17-001-130
LD unfResult(bool negative) noexcept
{
    volatile LD tiny = 1.0e-4900L;
    LD r             = tiny * tiny;
    return negative ? -r : r;
}

/// @brief Fix up overflow and underflow results after the guard ends. @param r Input. @param fl Input. @return Result.
/// @satisfies POSIX-2024-C17-001-131
LD postFix(LD r, uint32_t fl) noexcept
{
    if ((fl & kOvf) != 0U && infTest(r))
        return ovfResult(negL(r));
    if ((fl & kUnf) != 0U && r == 0.0L)
        return unfResult(negL(r));
    return r;
}

/// @brief Smallest positive normal value of a floating-point type. @return Result value.
/// @tparam T Floating-point type.
/// @satisfies POSIX-2024-C17-001-131
template <class T> constexpr LD minNormal() noexcept
{
    if constexpr (sizeof(T) == 4U)
        return 1.17549435082228750797e-38L;
    else if constexpr (sizeof(T) == 8U)
        return 2.22507385850720138309e-308L;
    else
        return kLdMin;
}

/// @brief Raise the flags owed after returning a tiny argument unchanged. @param t Input value. @param fl Input value.
/// @tparam T Result type.
/// @satisfies POSIX-2024-C17-001-131
template <class T> inline void tinyFlags(T t, uint32_t fl) noexcept
{
    if ((fl & kTinyId) == 0U)
        return;
    uint32_t f2 = kInx;
    if (absL(static_cast<LD>(t)) < minNormal<T>())
        f2 |= kUnf;
    raiseFlags(f2);
}

/// @brief Mark overflow or underflow of a finite result.
/// @satisfies POSIX-2024-C17-001-131
void rangeFlags(LD r, uint32_t& fl) noexcept
{
    if (infTest(r))
        fl |= (kOvf | kInx);
    else if (r == 0.0L)
        fl |= (kUnf | kInx);
    else if (absL(r) < kLdMin)
        fl |= (kUnf | kInx);
}

/// @brief Run a one-argument kernel and narrow the result. @return Result value. @param k Input. @param x Input.
/// @tparam T Result type (`float`, `double` or `long double`).
/// @satisfies POSIX-2024-C17-001-131
template <class T> T call1(Kern1 k, T x) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r        = k(static_cast<LD>(x), fl);
    s.end(fl);
    r         = postFix(r, fl);
    const T t = static_cast<T>(r);
    tinyFlags<T>(t, fl);
    return t;
}

/// @brief Run a two-argument kernel and narrow the result. @return Result value. @param k Input. @param x Input. @param
/// y Input.
/// @tparam T Result type (`float`, `double` or `long double`).
/// @satisfies POSIX-2024-C17-001-131
template <class T> T call2(Kern2 k, T x, T y) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r        = k(static_cast<LD>(x), static_cast<LD>(y), fl);
    s.end(fl);
    r         = postFix(r, fl);
    const T t = static_cast<T>(r);
    tinyFlags<T>(t, fl);
    return t;
}

/// @brief Record float tiny underflow flag.
/// @satisfies POSIX-2024-C17-001-131
void tinyFlagsF(float t, uint32_t fl) noexcept
{
    tinyFlags<float>(t, fl);
}
/// @brief Record double tiny underflow flag.
/// @satisfies POSIX-2024-C17-001-131
void tinyFlagsD(double t, uint32_t fl) noexcept
{
    tinyFlags<double>(t, fl);
}
/// @brief Record long double tiny underflow flag.
/// @satisfies POSIX-2024-C17-001-131
void tinyFlagsL(long double t, uint32_t fl) noexcept
{
    tinyFlags<long double>(t, fl);
}
/// @brief Run unary kernel for float.
/// @satisfies POSIX-2024-C17-001-131
float call1F(Kern1 k, float x) noexcept
{
    return call1<float>(k, x);
}
/// @brief Run unary kernel for double.
/// @satisfies POSIX-2024-C17-001-132
double call1D(Kern1 k, double x) noexcept
{
    return call1<double>(k, x);
}
/// @brief Run unary kernel for long double.
/// @satisfies POSIX-2024-C17-001-132
long double call1L(Kern1 k, long double x) noexcept
{
    return call1<long double>(k, x);
}
/// @brief Run binary kernel for float.
/// @satisfies POSIX-2024-C17-001-132
float call2F(Kern2 k, float x, float y) noexcept
{
    return call2<float>(k, x, y);
}
/// @brief Run binary kernel for double.
/// @satisfies POSIX-2024-C17-001-132
double call2D(Kern2 k, double x, double y) noexcept
{
    return call2<double>(k, x, y);
}
/// @brief Run binary kernel for long double.
/// @satisfies POSIX-2024-C17-001-132
long double call2L(Kern2 k, long double x, long double y) noexcept
{
    return call2<long double>(k, x, y);
}
/// @brief Run unary kernel with tiny-identity flag for float.
/// @satisfies POSIX-2024-C17-001-132
float call1TinyF(Kern1 k, float x) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r        = k(static_cast<LD>(x), fl);
    if (r == static_cast<LD>(x) && r != 0.0L && finiteL(r))
        fl |= kTinyId;
    s.end(fl);
    r             = postFix(r, fl);
    const float t = static_cast<float>(r);
    tinyFlags<float>(t, fl);
    return t;
}
/// @brief Run unary kernel with tiny-identity flag for double.
/// @satisfies POSIX-2024-C17-001-132
double call1TinyD(Kern1 k, double x) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r        = k(static_cast<LD>(x), fl);
    if (r == static_cast<LD>(x) && r != 0.0L && finiteL(r))
        fl |= kTinyId;
    s.end(fl);
    r              = postFix(r, fl);
    const double t = static_cast<double>(r);
    tinyFlags<double>(t, fl);
    return t;
}
/// @brief Run unary kernel with tiny-identity flag for long double.
/// @satisfies POSIX-2024-C17-001-132
long double call1TinyL(Kern1 k, long double x) noexcept
{
    Scope s;
    uint32_t fl = 0U;
    LD r        = k(x, fl);
    if (r == x && r != 0.0L && finiteL(r))
        fl |= kTinyId;
    s.end(fl);
    r = postFix(r, fl);
    tinyFlags<long double>(r, fl);
    return r;
}
/// @brief Return sign-preserving invalid NaN.
/// @satisfies POSIX-2024-C17-001-132
LD invalidNan(uint32_t& fl) noexcept
{
    fl |= kInvalid;
    return nanL();
}

} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief External declaration of simultaneous sine and cosine kernel.
namespace victorios::libc::math_internal {
/// @brief Simultaneous sine and cosine core kernel.
void sincosCore(LD x, LD& s, LD& c) noexcept;
} // namespace victorios::libc::math_internal
#pragma GCC visibility pop

namespace {
using namespace victorios::libc::math_internal;
/// @brief Compute simultaneous sine and cosine for a typed output pair. @param x Input. @param sp Input. @param cp
/// Input.
/// @satisfies POSIX-2024-C17-001-132
template <class T> void sincosT(T x, T* sp, T* cp) noexcept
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
} // namespace

extern "C" {
using namespace victorios::libc::math_internal;

/// @brief Sine and cosine of a double value.
/// @satisfies POSIX-2024-C17-001-133
void sincos(double x, double* s, double* c)
{
    sincosT<double>(x, s, c);
}

/// @brief Sine and cosine of a float value.
/// @satisfies POSIX-2024-C17-001-133
void sincosf(float x, float* s, float* c)
{
    sincosT<float>(x, s, c);
}

/// @brief Sine and cosine of a long double value.
/// @satisfies POSIX-2024-C17-001-133
void sincosl(long double x, long double* s, long double* c)
{
    sincosT<long double>(x, s, c);
}

} // extern "C"
