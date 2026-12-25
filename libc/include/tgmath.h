#ifndef _VICTORIOS_TGMATH_H
#define _VICTORIOS_TGMATH_H

/// @file tgmath.h
/// @brief ISO C 2011 (C11) type-generic math macros (tgmath.h).
///
/// Provides type-generic macros that dispatch to the correct float, double,
/// long double, or complex variant of each math function based on the type
/// of the argument expressions.

#include <complex.h>
#include <math.h>

#ifdef __cplusplus
#error "tgmath.h is a C-only header; use math.h/complex.h in C++"
#endif

/* Helper macros for type-generic dispatch.  The order of _Generic
   associations matters: more specific types must appear before general
   ones.  Complex types are checked first, then long double, then double,
   then float, then integer types (which promote to double). */

#define __tgmath_promote(x)                                                                                            \
    _Generic((x),                                                                                                      \
        long double _Complex: (long double _Complex)0,                                                                 \
        double _Complex: (double _Complex)0,                                                                           \
        float _Complex: (float _Complex)0,                                                                             \
        long double: 0.0L,                                                                                             \
        double: 0.0,                                                                                                   \
        float: 0.0f,                                                                                                   \
        default: 0.0)

#define __tgmath_unary_real(FUNC, x)                                                                                   \
    _Generic(__tgmath_promote(x), long double: FUNC##l, double: FUNC, float: FUNC##f, default: FUNC)(x)

#define __tgmath_unary_cx(FUNC, x)                                                                                     \
    _Generic(__tgmath_promote(x),                                                                                      \
        long double _Complex: c##FUNC##l,                                                                              \
        double _Complex: c##FUNC,                                                                                      \
        float _Complex: c##FUNC##f,                                                                                    \
        long double: FUNC##l,                                                                                          \
        double: FUNC,                                                                                                  \
        float: FUNC##f,                                                                                                \
        default: FUNC)(x)

#define __tgmath_binary_real(FUNC, x, y)                                                                               \
    _Generic(__tgmath_promote(x) + __tgmath_promote(y),                                                                \
        long double: FUNC##l,                                                                                          \
        double: FUNC,                                                                                                  \
        float: FUNC##f,                                                                                                \
        default: FUNC)(x, y)

#define __tgmath_binary_cx(FUNC, x, y)                                                                                 \
    _Generic(__tgmath_promote(x) + __tgmath_promote(y),                                                                \
        long double _Complex: c##FUNC##l,                                                                              \
        double _Complex: c##FUNC,                                                                                      \
        float _Complex: c##FUNC##f,                                                                                    \
        long double: FUNC##l,                                                                                          \
        double: FUNC,                                                                                                  \
        float: FUNC##f,                                                                                                \
        default: FUNC)(x, y)

#define __tgmath_binary_real2(FUNC, x, y)                                                                              \
    _Generic(__tgmath_promote(y), long double: FUNC##l, double: FUNC, float: FUNC##f, default: FUNC)(x, y)

/* Type-generic macros for unary real/complex functions */
#define acos(x) __tgmath_unary_cx(acos, x)
#define asin(x) __tgmath_unary_cx(asin, x)
#define atan(x) __tgmath_unary_cx(atan, x)
#define acosh(x) __tgmath_unary_cx(acosh, x)
#define asinh(x) __tgmath_unary_cx(asinh, x)
#define atanh(x) __tgmath_unary_cx(atanh, x)
#define cos(x) __tgmath_unary_cx(cos, x)
#define sin(x) __tgmath_unary_cx(sin, x)
#define tan(x) __tgmath_unary_cx(tan, x)
#define cosh(x) __tgmath_unary_cx(cosh, x)
#define sinh(x) __tgmath_unary_cx(sinh, x)
#define tanh(x) __tgmath_unary_cx(tanh, x)
#define exp(x) __tgmath_unary_cx(exp, x)
#define exp2(x) __tgmath_unary_real(exp2, x)
#define expm1(x) __tgmath_unary_real(expm1, x)
#define log(x) __tgmath_unary_cx(log, x)
#define log10(x) __tgmath_unary_real(log10, x)
#define log2(x) __tgmath_unary_real(log2, x)
#define log1p(x) __tgmath_unary_real(log1p, x)
#define logb(x) __tgmath_unary_real(logb, x)
#define sqrt(x) __tgmath_unary_cx(sqrt, x)
#define cbrt(x) __tgmath_unary_real(cbrt, x)
#define fabs(x)                                                                                                        \
    _Generic(__tgmath_promote(x),                                                                                      \
        long double _Complex: cabsl,                                                                                   \
        double _Complex: cabs,                                                                                         \
        float _Complex: cabsf,                                                                                         \
        long double: fabsl,                                                                                            \
        double: fabs,                                                                                                  \
        float: fabsf,                                                                                                  \
        default: fabs)(x)
#define ceil(x) __tgmath_unary_real(ceil, x)
#define floor(x) __tgmath_unary_real(floor, x)
#define trunc(x) __tgmath_unary_real(trunc, x)
#define round(x) __tgmath_unary_real(round, x)
#define rint(x) __tgmath_unary_real(rint, x)
#define nearbyint(x) __tgmath_unary_real(nearbyint, x)
#define erf(x) __tgmath_unary_real(erf, x)
#define erfc(x) __tgmath_unary_real(erfc, x)
#define tgamma(x) __tgmath_unary_real(tgamma, x)
#define lgamma(x) __tgmath_unary_real(lgamma, x)

/* Type-generic macros for binary real functions */
#define atan2(y, x) __tgmath_binary_real(atan2, y, x)
#define pow(x, y) __tgmath_binary_cx(pow, x, y)
#define fmod(x, y) __tgmath_binary_real(fmod, x, y)
#define remainder(x, y) __tgmath_binary_real(remainder, x, y)
#define drem(x, y) __tgmath_binary_real(remainder, x, y)
#define copysign(x, y) __tgmath_binary_real(copysign, x, y)
#define nextafter(x, y) __tgmath_binary_real(nextafter, x, y)
#define fdim(x, y) __tgmath_binary_real(fdim, x, y)
#define fmax(x, y) __tgmath_binary_real(fmax, x, y)
#define fmin(x, y) __tgmath_binary_real(fmin, x, y)
#define hypot(x, y) __tgmath_binary_real(hypot, x, y)

/* Type-generic macros for ternary real functions */
#define fma(x, y, z)                                                                                                   \
    _Generic(__tgmath_promote(x) + __tgmath_promote(y) + __tgmath_promote(z),                                          \
        long double: fmal,                                                                                             \
        double: fma,                                                                                                   \
        float: fmaf,                                                                                                   \
        default: fma)(x, y, z)

/* Type-generic macros for classification / conversion */
#define ilogb(x) _Generic((x), long double: ilogbl, double: ilogb, float: ilogbf, default: ilogb)(x)
#define lrint(x) _Generic((x), long double: lrintl, double: lrint, float: lrintf, default: lrint)(x)
#define lround(x) _Generic((x), long double: lroundl, double: lround, float: lroundf, default: lround)(x)
#define llrint(x) _Generic((x), long double: llrintl, double: llrint, float: llrintf, default: llrint)(x)
#define llround(x) _Generic((x), long double: llroundl, double: llround, float: llroundf, default: llround)(x)
#define frexp(x, e) _Generic((x), long double: frexpl, double: frexp, float: frexpf, default: frexp)(x, e)
#define modf(x, i) _Generic((x), long double: modfl, double: modf, float: modff, default: modf)(x, i)
#define ldexp(x, e) _Generic((x), long double: ldexpl, double: ldexp, float: ldexpf, default: ldexp)(x, e)
#define scalbn(x, e) _Generic((x), long double: scalbnl, double: scalbn, float: scalbnf, default: scalbn)(x, e)
#define scalbln(x, e) _Generic((x), long double: scalblnl, double: scalbln, float: scalblnf, default: scalbln)(x, e)
#define scalb(x, e) _Generic((x), long double: scalbl, double: scalb, float: scalbf, default: scalb)(x, e)
#define nexttoward(x, y)                                                                                               \
    _Generic((x), long double: nexttowardl, double: nexttoward, float: nexttowardf, default: nexttoward)(x, y)
#define remquo(x, y, q) _Generic((x), long double: remquol, double: remquo, float: remquof, default: remquo)(x, y, q)

/* Complex-only type-generic macros */
#define carg(z) __tgmath_unary_real(carg, z)
#define cimag(z) __tgmath_unary_real(cimag, z)
#define conj(z) __tgmath_unary_real(conj, z)
#define creal(z) __tgmath_unary_real(creal, z)
#define cproj(z) __tgmath_unary_real(cproj, z)

#endif /* _VICTORIOS_TGMATH_H */
