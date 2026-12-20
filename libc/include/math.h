#ifndef _VICTORIOS_MATH_H
#define _VICTORIOS_MATH_H
/// @brief Floating-point class: infinity.
#define FP_INFINITE 1
/// @brief Floating-point class: not a number.
#define FP_NAN 0
/// @brief Floating-point class: normal.
#define FP_NORMAL 4
/// @brief Floating-point class: subnormal.
#define FP_SUBNORMAL 3
/// @brief Floating-point class: zero.
#define FP_ZERO 2
/// @brief `ilogb` result for zero.
#define FP_ILOGB0 (-2147483647)
/// @brief `ilogb` result for `NaN`.
#define FP_ILOGBNAN (-2147483647)
/// @brief Evaluation precision type for float expressions.
typedef float float_t;
/// @brief Evaluation precision type for double expressions.
typedef double double_t;
/// @brief Floating-point evaluation method (double precision).
#define FLT_EVAL_METHOD 0

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Positive `double` overflow sentinel.
#define HUGE_VAL (__builtin_huge_val())
/// @brief Largest finite `float` value.
#define MAXFLOAT 3.40282346638528859812e+38F
/// @brief Positive `float` overflow sentinel.
#define HUGE_VALF (__builtin_huge_valf())
/// @brief Positive `long double` overflow sentinel.
#define HUGE_VALL (__builtin_huge_vall())
/// @brief Infinity constant.
#define INFINITY (__builtin_inff())
/// @brief Not-a-number constant.
#define NAN (__builtin_nanf(""))
/// @brief Euler's number `e`.
#define M_E 2.7182818284590452354
/// @brief Base-2 logarithm of `e`.
#define M_LOG2E 1.4426950408889634074
/// @brief Base-10 logarithm of `e`.
#define M_LOG10E 0.43429448190325182765
/// @brief Natural logarithm of 2.
#define M_LN2 0.69314718055994530942
/// @brief Natural logarithm of 10.
#define M_LN10 2.30258509299404568402
/// @brief Pi.
#define M_PI 3.14159265358979323846
/// @brief Pi divided by 2.
#define M_PI_2 1.57079632679489661923
/// @brief Pi divided by 4.
#define M_PI_4 0.78539816339744830962
/// @brief Reciprocal of pi.
#define M_1_PI 0.31830988618379067154
/// @brief Two times reciprocal of pi.
#define M_2_PI 0.63661977236758134308
/// @brief Two times reciprocal of square root of pi.
#define M_2_SQRTPI 1.12837916709551257390
/// @brief Square root of 2.
#define M_SQRT2 1.41421356237309504880
/// @brief Reciprocal of square root of 2.
#define M_SQRT1_2 0.70710678118654752440
/// @brief Sign of the gamma function (`lgamma_r` global).
extern int signgam;
/// @brief `math_errhandling`: `errno` reporting enabled.
#define MATH_ERRNO 1
/// @brief `math_errhandling`: floating-point exception reporting enabled.
#define MATH_ERREXCEPT 2
/// @brief Current math error handling mode bitmask (`MATH_ERRNO`/`MATH_ERREXCEPT`).
#define math_errhandling (MATH_ERRNO | MATH_ERREXCEPT)
/// @brief Positive `float` overflow sentinel.
#define HUGE_VALF (__builtin_huge_valf())
/// @brief Positive single-precision infinity.
#define INFINITY (__builtin_inff())
/// @brief Quiet single-precision Not-a-Number (`NaN`).
#define NAN (__builtin_nanf(""))

/// @brief Mathematical constant pi.
#define M_PI 3.14159265358979323846
/// @brief Mathematical constant `pi / 2`.
#define M_PI_2 1.57079632679489661923
/// @brief Mathematical constant `e`.
#define M_E 2.7182818284590452354

/// @brief Test whether `x` is `NaN`.
#define isnan(x) __builtin_isnan(x)
/// @brief Test whether `x` is infinite.
#define isinf(x) __builtin_isinf(x)
/// @brief Test whether `x` is finite.
#define isfinite(x) __builtin_isfinite(x)
/// @brief Test whether sign bit of `x` is set.
#define signbit(x) __builtin_signbit(x)

/// @brief Compute double absolute value.
/// @param x Input value.
/// @return Magnitude of `x`.
double fabs(double x);
/// @brief Compute float absolute value.
/// @param x Input value.
/// @return Magnitude of `x`.
float fabsf(float x);
/// @brief Compute floor of `x`.
/// @param x Input value.
/// @return Largest integer `<= x`.
double floor(double x);
/// @brief Compute float floor of `x`.
/// @param x Input value.
/// @return Largest integer `<= x`.
float floorf(float x);
/// @brief Compute ceiling of `x`.
/// @param x Input value.
/// @return Smallest integer `>= x`.
double ceil(double x);
/// @brief Compute float ceiling of `x`.
/// @param x Input value.
/// @return Smallest integer `>= x`.
float ceilf(float x);
/// @brief Truncate `x` toward zero.
/// @param x Input value.
/// @return Integral part of `x`.
double trunc(double x);
/// @brief Truncate float `x` toward zero.
/// @param x Input value.
/// @return Integral part of `x`.
float truncf(float x);
/// @brief Round `x` to nearest integer.
/// @param x Input value.
/// @return Rounded value.
double round(double x);
/// @brief Round float `x` to nearest integer.
/// @param x Input value.
/// @return Rounded value.
float roundf(float x);
/// @brief Compute floating-point remainder of `x / y`.
/// @param x Dividend.
/// @param y Divisor.
/// @return Remainder with sign of `x`.
double fmod(double x, double y);
/// @brief Compute float remainder of `x / y`.
/// @param x Dividend.
/// @param y Divisor.
/// @return Remainder with sign of `x`.
float fmodf(float x, float y);
/// @brief Combine magnitude of `x` with sign of `y`.
/// @param x Magnitude source.
/// @param y Sign source.
/// @return Combined value.
double copysign(double x, double y);
/// @brief Combine float magnitude of `x` with sign of `y`.
/// @param x Magnitude source.
/// @param y Sign source.
/// @return Combined value.
float copysignf(float x, float y);
/// @brief Multiply `x` by `2^exp`.
/// @param x Significand.
/// @param exp Binary exponent.
/// @return Scaled value.
double ldexp(double x, int exp);
/// @brief Multiply float `x` by `2^exp`.
/// @param x Significand.
/// @param exp Binary exponent.
/// @return Scaled value.
float ldexpf(float x, int exp);
/// @brief Split `x` into normalized mantissa and exponent.
/// @param x Input value.
/// @param exp Output exponent pointer.
/// @return Normalized mantissa in `[0.5, 1)`.
double frexp(double x, int* exp);
/// @brief Split float `x` into normalized mantissa and exponent.
/// @param x Input value.
/// @param exp Output exponent pointer.
/// @return Normalized mantissa in `[0.5, 1)`.
float frexpf(float x, int* exp);
/// @brief Compute square root of `x`.
/// @param x Non-negative input value.
/// @return Square root of `x`.
double sqrt(double x);
/// @brief Compute float square root of `x`.
/// @param x Non-negative input value.
/// @return Square root of `x`.
float sqrtf(float x);
/// @brief Compute base-`e` exponential `e^x`.
/// @param x Exponent value.
/// @return Exponential of `x`.
double exp(double x);
/// @brief Compute float base-`e` exponential `e^x`.
/// @param x Exponent value.
/// @return Exponential of `x`.
float expf(float x);
/// @brief Compute natural logarithm of `x`.
/// @param x Positive input value.
/// @return Natural logarithm of `x`.
double log(double x);
/// @brief Compute float natural logarithm of `x`.
/// @param x Positive input value.
/// @return Natural logarithm of `x`.
float logf(float x);
/// @brief Compute base-10 logarithm of `x`.
/// @param x Positive input value.
/// @return Base-10 logarithm of `x`.
double log10(double x);
/// @brief Compute float base-10 logarithm of `x`.
/// @param x Positive input value.
/// @return Base-10 logarithm of `x`.
float log10f(float x);
/// @brief Compute base-2 logarithm of `x`.
/// @param x Positive input value.
/// @return Base-2 logarithm of `x`.
double log2(double x);
/// @brief Compute float base-2 logarithm of `x`.
/// @param x Positive input value.
/// @return Base-2 logarithm of `x`.
float log2f(float x);
/// @brief Compute `x` raised to power `y`.
/// @param x Base value.
/// @param y Exponent value.
/// @return `x^y`.
double pow(double x, double y);
/// @brief Compute float `x` raised to power `y`.
/// @param x Base value.
/// @param y Exponent value.
/// @return `x^y`.
float powf(float x, float y);
/// @brief Compute sine of `x` radians.
/// @param x Angle in radians.
/// @return Sine of `x`.
double sin(double x);
/// @brief Compute float sine of `x` radians.
/// @param x Angle in radians.
/// @return Sine of `x`.
float sinf(float x);
/// @brief Compute cosine of `x` radians.
/// @param x Angle in radians.
/// @return Cosine of `x`.
double cos(double x);
/// @brief Compute float cosine of `x` radians.
/// @param x Angle in radians.
/// @return Cosine of `x`.
float cosf(float x);
/// @brief Compute tangent of `x` radians.
/// @param x Angle in radians.
/// @return Tangent of `x`.
double tan(double x);
/// @brief Compute float tangent of `x` radians.
/// @param x Angle in radians.
/// @return Tangent of `x`.
float tanf(float x);
/// @brief Compute principal arc tangent of `x`.
/// @param x Input value.
/// @return Angle in radians.
double atan(double x);
/// @brief Compute float principal arc tangent of `x`.
/// @param x Input value.
/// @return Angle in radians.
float atanf(float x);
/// @brief Compute full-quadrant arc tangent of `y / x`.
/// @param y Vertical coordinate.
/// @param x Horizontal coordinate.
/// @return Angle in radians.
double atan2(double y, double x);
/// @brief Compute float full-quadrant arc tangent of `y / x`.
/// @param y Vertical coordinate.
/// @param x Horizontal coordinate.
/// @return Angle in radians.
float atan2f(float y, float x);

/// @brief `C99` floating-point classification macros.
#define fpclassify(x) __builtin_fpclassify(FP_NAN, FP_INFINITE, FP_NORMAL, FP_SUBNORMAL, FP_ZERO, (x))
#define isgreater __builtin_isgreater
#define isgreaterequal __builtin_isgreaterequal
#define isless __builtin_isless
#define islessequal __builtin_islessequal
#define islessgreater __builtin_islessgreater
#define isunordered __builtin_isunordered

/// @brief `C99` normal-number test macro.
#define isnormal(x) __builtin_isnormal(x)

/// @brief Sign of the gamma function (lgamma_r global).
extern int signgam;

/// @brief Mathematical constants.
#define M_LOG2E 1.4426950408889634074
#define M_LOG10E 0.43429448190325182765
#define M_LN2 0.69314718055994530942
#define M_LN10 2.30258509299404568402
#define M_PI_4 0.78539816339744830962
#define M_1_PI 0.31830988618379067154
#define M_2_PI 0.63661977236758134308
#define M_2_SQRTPI 1.12837916709551257390
#define M_SQRT2 1.41421356237309504880
#define M_SQRT1_2 0.70710678118654752440

/// @brief Positive difference of two floats.
float fdimf(float a, float b);
/// @brief Maximum of two floats.
float fmaxf(float a, float b);
/// @brief Minimum of two floats.
float fminf(float a, float b);
/// @brief Fused multiply-add of three doubles.
double fma(double a, double b, double c);
/// @brief Fused multiply-add of three floats.
float fmaf(float a, float b, float c);
/// @brief Fused multiply-add of three long doubles.
long double fmal(long double a, long double b, long double c);
/// @brief Additional `C99` math function declarations.
/// @brief `acos` math function.
double acos(double x);
/// @brief `acosf` math function.
float acosf(float x);
/// @brief `acosh` math function.
double acosh(double x);
/// @brief `acoshf` math function.
float acoshf(float x);
/// @brief `acoshl` math function.
long double acoshl(long double x);
/// @brief `acosl` math function.
long double acosl(long double x);
/// @brief `asin` math function.
double asin(double x);
/// @brief `asinf` math function.
float asinf(float x);
/// @brief `asinh` math function.
double asinh(double x);
/// @brief `asinhf` math function.
float asinhf(float x);
/// @brief `asinhl` math function.
long double asinhl(long double x);
/// @brief `asinl` math function.
long double asinl(long double x);
/// @brief `atan2l` math function.
long double atan2l(long double a, long double b);
/// @brief `atanh` math function.
double atanh(double x);
/// @brief `atanhf` math function.
float atanhf(float x);
/// @brief `atanhl` math function.
long double atanhl(long double x);
/// @brief `atanl` math function.
long double atanl(long double x);
/// @brief `cbrt` math function.
double cbrt(double x);
/// @brief `cbrtf` math function.
float cbrtf(float x);
/// @brief `cbrtl` math function.
long double cbrtl(long double x);
/// @brief `ceill` math function.
long double ceill(long double x);
/// @brief `copysignl` math function.
long double copysignl(long double a, long double b);
/// @brief `cosh` math function.
double cosh(double x);
/// @brief `coshf` math function.
float coshf(float x);
/// @brief `coshl` math function.
long double coshl(long double x);
/// @brief `cosl` math function.
long double cosl(long double x);
/// @brief `erf` math function.
double erf(double x);
/// @brief `erfc` math function.
double erfc(double x);
/// @brief `erfcf` math function.
float erfcf(float x);
/// @brief `erfcl` math function.
long double erfcl(long double x);
/// @brief `erff` math function.
float erff(float x);
/// @brief `erfl` math function.
long double erfl(long double x);
/// @brief `exp2` math function.
double exp2(double x);
/// @brief `exp2f` math function.
float exp2f(float x);
/// @brief `exp2l` math function.
long double exp2l(long double x);
/// @brief `expl` math function.
long double expl(long double x);
/// @brief `expm1` math function.
double expm1(double x);
/// @brief `expm1f` math function.
float expm1f(float x);
/// @brief `expm1l` math function.
long double expm1l(long double x);
/// @brief `fabsl` math function.
long double fabsl(long double x);
/// @brief `fdim` math function.
double fdim(double a, double b);
/// @brief `fdiml` math function.
long double fdiml(long double a, long double b);
/// @brief `floorl` math function.
long double floorl(long double x);
/// @brief `fmax` math function.
double fmax(double a, double b);
/// @brief `fmaxl` math function.
long double fmaxl(long double a, long double b);
/// @brief `fmin` math function.
double fmin(double a, double b);
/// @brief `fminl` math function.
long double fminl(long double a, long double b);
/// @brief `fmodl` math function.
long double fmodl(long double a, long double b);
/// @brief `hypot` math function.
double hypot(double a, double b);
/// @brief `hypotl` math function.
long double hypotl(long double a, long double b);
/// @brief `j0` math function.
double j0(double x);
/// @brief `j1` math function.
double j1(double x);
/// @brief `lgamma` math function.
double lgamma(double x);
/// @brief `lgammaf` math function.
float lgammaf(float x);
/// @brief `lgammal` math function.
long double lgammal(long double x);
/// @brief `log10l` math function.
long double log10l(long double x);
/// @brief `log1p` math function.
double log1p(double x);
/// @brief `log1pf` math function.
float log1pf(float x);
/// @brief `log1pl` math function.
long double log1pl(long double x);
/// @brief `log2l` math function.
long double log2l(long double x);
/// @brief `logb` math function.
double logb(double x);
/// @brief `logbf` math function.
float logbf(float x);
/// @brief `logbl` math function.
long double logbl(long double x);
/// @brief `logl` math function.
long double logl(long double x);
/// @brief `nearbyint` math function.
double nearbyint(double x);
/// @brief `nearbyintf` math function.
float nearbyintf(float x);
/// @brief `nearbyintl` math function.
long double nearbyintl(long double x);
/// @brief `nextafter` math function.
double nextafter(double a, double b);
/// @brief `nextafterl` math function.
long double nextafterl(long double a, long double b);
/// @brief `nexttoward` math function.
double nexttoward(double a, long double b);
/// @brief `nexttowardf` math function.
float nexttowardf(float a, long double b);
/// @brief `nexttowardl` math function.
long double nexttowardl(long double a, long double b);
/// @brief `powl` math function.
long double powl(long double a, long double b);
/// @brief `remainder` math function.
double remainder(double a, double b);
/// @brief `remainderl` math function.
long double remainderl(long double a, long double b);
/// @brief `rint` math function.
double rint(double x);
/// @brief `rintf` math function.
float rintf(float x);
/// @brief `rintl` math function.
long double rintl(long double x);
/// @brief `roundl` math function.
long double roundl(long double x);
/// @brief `sinh` math function.
double sinh(double x);
/// @brief `sinhf` math function.
float sinhf(float x);
/// @brief `sinhl` math function.
long double sinhl(long double x);
/// @brief `sinl` math function.
long double sinl(long double x);
/// @brief `sqrtl` math function.
long double sqrtl(long double x);
/// @brief `tanh` math function.
double tanh(double x);
/// @brief `tanhf` math function.
float tanhf(float x);
/// @brief `tanhl` math function.
long double tanhl(long double x);
/// @brief `tanl` math function.
long double tanl(long double x);
/// @brief `tgamma` math function.
double tgamma(double x);
/// @brief `tgammaf` math function.
float tgammaf(float x);
/// @brief `tgammal` math function.
long double tgammal(long double x);
/// @brief `truncl` math function.
long double truncl(long double x);
/// @brief `y0` math function.
double y0(double x);
/// @brief `y1` math function.
double y1(double x);

/// @brief `frexpl` math function.
long double frexpl(long double x0, int* a1);
/// @brief `hypotf` math function.
float hypotf(float x0, float x1);
/// @brief `ilogb` math function.
int ilogb(double x0);
/// @brief `ilogbf` math function.
int ilogbf(float x0);
/// @brief `ilogbl` math function.
int ilogbl(long double x0);
/// @brief `jn` math function.
double jn(int x0, double x1);
/// @brief `ldexpl` math function.
long double ldexpl(long double x0, int x1);
/// @brief `llrint` math function.
long long llrint(double x0);
/// @brief `llrintf` math function.
long long llrintf(float x0);
/// @brief `llrintl` math function.
long long llrintl(long double x0);
/// @brief `llround` math function.
long long llround(double x0);
/// @brief `llroundf` math function.
long long llroundf(float x0);
/// @brief `llroundl` math function.
long long llroundl(long double x0);
/// @brief `lrint` math function.
long lrint(double x0);
/// @brief `lrintf` math function.
long lrintf(float x0);
/// @brief `lrintl` math function.
long lrintl(long double x0);
/// @brief `lround` math function.
long lround(double x0);
/// @brief `lroundf` math function.
long lroundf(float x0);
/// @brief `lroundl` math function.
long lroundl(long double x0);
/// @brief `modf` math function.
double modf(double x0, double* a1);
/// @brief `modff` math function.
float modff(float x0, float* a1);
/// @brief `modfl` math function.
long double modfl(long double x0, long double* a1);
/// @brief `nan` math function.
double nan(const char* a0);
/// @brief `nanf` math function.
float nanf(const char* a0);
/// @brief `nanl` math function.
long double nanl(const char* a0);
/// @brief `nextafterf` math function.
float nextafterf(float x0, float x1);
/// @brief `remainderf` math function.
float remainderf(float x0, float x1);
/// @brief `remquo` math function.
double remquo(double x0, double x1, int* a2);
/// @brief `remquof` math function.
float remquof(float x0, float x1, int* a2);
/// @brief `remquol` math function.
long double remquol(long double x0, long double x1, int* a2);
/// @brief `scalbln` math function.
double scalbln(double x0, long);
/// @brief `scalblnf` math function.
float scalblnf(float x0, long);
/// @brief `scalblnl` math function.
long double scalblnl(long double x0, long);
/// @brief `scalbn` math function.
double scalbn(double x0, int x1);
/// @brief `scalbnf` math function.
float scalbnf(float x0, int x1);
/// @brief `scalbnl` math function.
long double scalbnl(long double x0, int x1);
/// @brief `yn` math function.
double yn(int x0, double x1);

/// @brief Legacy name for the round-to-nearest remainder.
double drem(double x, double y);
/// @brief Base-10 exponential.
double exp10(double x);
/// @brief Legacy name for the base-10 exponential.
double pow10(double x);
/// @brief Legacy scaling by a power of two.
double scalb(double x, double fn);
/// @brief Reentrant log-gamma function.
double lgamma_r(double x, int* signp);
/// @brief Sine and cosine together.
void sincos(double x, double* s, double* c);
/// @brief Legacy name for the round-to-nearest remainder.
float dremf(float x, float y);
/// @brief Base-10 exponential.
float exp10f(float x);
/// @brief Legacy name for the base-10 exponential.
float pow10f(float x);
/// @brief Legacy scaling by a power of two.
float scalbf(float x, float fn);
/// @brief Reentrant log-gamma function.
float lgammaf_r(float x, int* signp);
/// @brief Sine and cosine together.
void sincosf(float x, float* s, float* c);
/// @brief Legacy name for the round-to-nearest remainder.
long double dreml(long double x, long double y);
/// @brief Base-10 exponential.
long double exp10l(long double x);
/// @brief Legacy name for the base-10 exponential.
long double pow10l(long double x);
/// @brief Legacy scaling by a power of two.
long double scalbl(long double x, long double fn);
/// @brief Reentrant log-gamma function.
long double lgammal_r(long double x, int* signp);
/// @brief Sine and cosine together.
void sincosl(long double x, long double* s, long double* c);
/// @brief Bessel function of the first kind, order zero.
float j0f(float x);
/// @brief Bessel function of the first kind, order one.
float j1f(float x);
/// @brief Bessel function of the second kind, order zero.
float y0f(float x);
/// @brief Bessel function of the second kind, order one.
float y1f(float x);
/// @brief Bessel function of the first kind of integer order.
float jnf(int n, float x);
/// @brief Bessel function of the second kind of integer order.
float ynf(int n, float x);

#ifdef __cplusplus
}
#endif

#endif
