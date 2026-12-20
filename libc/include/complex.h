#ifndef _VICTORIOS_COMPLEX_H
#define _VICTORIOS_COMPLEX_H

/* Freestanding complex type built on the compiler's complex support. */
#undef complex
#undef _Complex_I
#undef I

#ifdef __cplusplus
/// @brief Complex number type keyword (C++ mode).
#define complex __complex__
#else
/// @brief Complex number type keyword (C mode).
#define complex _Complex
#endif
/// @brief Imaginary unit constant.
#define _Complex_I (__extension__ __builtin_complex(0.0, 1.0))
/// @brief Imaginary unit alias.
#define I _Complex_I

#ifdef __cplusplus
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc99-extensions"
#pragma clang diagnostic ignored "-Wpedantic"
extern "C" {
#endif

/// @brief Real part of a complex value (function form).
double creal(double complex z);
/// @brief Single-precision real part (function form).
float crealf(float complex z);
/// @brief Long-double real part (function form).
long double creall(long double complex z);
/// @brief Imaginary part of a complex value (function form).
double cimag(double complex z);
/// @brief Single-precision imaginary part (function form).
float cimagf(float complex z);
/// @brief Long-double imaginary part (function form).
long double cimagl(long double complex z);
/// @brief Complex conjugate (function form).
double complex conj(double complex z);
/// @brief Single-precision conjugate (function form).
float complex conjf(float complex z);
/// @brief Long-double conjugate (function form).
long double complex conjl(long double complex z);

/// @brief Real part of a complex value.
#define creal(z) (__extension__ __builtin_creal(z))
/// @brief Imaginary part of a complex value.
#define cimag(z) (__extension__ __builtin_cimag(z))
/// @brief Complex conjugate.
#define conj(z) (__extension__ __builtin_conj(z))
/// @brief Magnitude (absolute value) of a complex number.
double cabs(double complex z);
/// @brief Single-precision magnitude.
float cabsf(float complex z);
/// @brief Long-double magnitude.
long double cabsl(long double complex z);
/// @brief Phase angle (argument) of a complex number.
double carg(double complex z);
/// @brief Single-precision phase angle.
float cargf(float complex z);
/// @brief Long-double phase angle.
long double cargl(long double complex z);
/// @brief Arc cosine of a complex value.
double complex cacos(double complex z);
/// @brief Arc sine of a complex value.
double complex casin(double complex z);
/// @brief Arc tangent of a complex value.
double complex catan(double complex z);
/// @brief Cosine of a complex value.
double complex ccos(double complex z);
/// @brief Sine of a complex value.
double complex csin(double complex z);
/// @brief Tangent of a complex value.
double complex ctan(double complex z);
/// @brief Hyperbolic arc cosine of a complex value.
double complex cacosh(double complex z);
/// @brief Hyperbolic arc sine of a complex value.
double complex casinh(double complex z);
/// @brief Hyperbolic arc tangent of a complex value.
double complex catanh(double complex z);
/// @brief Hyperbolic cosine of a complex value.
double complex ccosh(double complex z);
/// @brief Hyperbolic sine of a complex value.
double complex csinh(double complex z);
/// @brief Hyperbolic tangent of a complex value.
double complex ctanh(double complex z);
/// @brief Exponential of a complex value.
double complex cexp(double complex z);
/// @brief Natural logarithm of a complex value.
double complex clog(double complex z);
/// @brief Complex power function.
double complex cpow(double complex z, double complex w);
/// @brief Complex square root.
double complex csqrt(double complex z);
/// @brief Projection onto the Riemann sphere.
double complex cproj(double complex z);
/// @brief Single-precision arc cosine.
float complex cacosf(float complex z);
/// @brief Single-precision arc sine.
float complex casinf(float complex z);
/// @brief Single-precision arc tangent.
float complex catanf(float complex z);
/// @brief Single-precision cosine.
float complex ccosf(float complex z);
/// @brief Single-precision sine.
float complex csinf(float complex z);
/// @brief Single-precision tangent.
float complex ctanf(float complex z);
/// @brief Single-precision hyperbolic arc cosine.
float complex cacoshf(float complex z);
/// @brief Single-precision hyperbolic arc sine.
float complex casinhf(float complex z);
/// @brief Single-precision hyperbolic arc tangent.
float complex catanhf(float complex z);
/// @brief Single-precision hyperbolic cosine.
float complex ccoshf(float complex z);
/// @brief Single-precision hyperbolic sine.
float complex csinhf(float complex z);
/// @brief Single-precision hyperbolic tangent.
float complex ctanhf(float complex z);
/// @brief Single-precision exponential.
float complex cexpf(float complex z);
/// @brief Single-precision logarithm.
float complex clogf(float complex z);
/// @brief Single-precision power.
float complex cpowf(float complex z, float complex w);
/// @brief Single-precision square root.
float complex csqrtf(float complex z);
/// @brief Single-precision projection.
float complex cprojf(float complex z);
/// @brief Long-double arc cosine.
long double complex cacosl(long double complex z);
/// @brief Long-double arc sine.
long double complex casinl(long double complex z);
/// @brief Long-double arc tangent.
long double complex catanl(long double complex z);
/// @brief Long-double cosine.
long double complex ccosl(long double complex z);
/// @brief Long-double sine.
long double complex csinl(long double complex z);
/// @brief Long-double tangent.
long double complex ctanl(long double complex z);
/// @brief Long-double hyperbolic cosine.
long double complex ccoshl(long double complex z);
/// @brief Long-double hyperbolic sine.
long double complex csinhl(long double complex z);
/// @brief Long-double hyperbolic tangent.
long double complex ctanhl(long double complex z);
/// @brief Long-double exponential.
long double complex cexpl(long double complex z);
/// @brief Long-double logarithm.
long double complex clogl(long double complex z);
/// @brief Long-double power.
long double complex cpowl(long double complex z, long double complex w);
/// @brief Long-double square root.
long double complex csqrtl(long double complex z);
/// @brief Long-double projection.
long double complex cprojl(long double complex z);

/// @brief Long-double hyperbolic arc cosine.
long double complex cacoshl(long double complex z);
/// @brief Long-double hyperbolic arc sine.
long double complex casinhl(long double complex z);
/// @brief Long-double hyperbolic arc tangent.
long double complex catanhl(long double complex z);

#ifdef __cplusplus
}
#pragma clang diagnostic pop
#endif
#endif
