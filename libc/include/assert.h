#ifndef _VICTORIOS_ASSERT_H
#define _VICTORIOS_ASSERT_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Abort execution after printing failed assertion diagnostics.
#if defined(__cplusplus) || (defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 202311L))
[[noreturn]] void abort(void);
#else
void abort(void);
#endif

#ifdef NDEBUG
/// @brief Disabled runtime assertion macro under `NDEBUG`.
#define assert(expr) ((void)0)
#else
/// @brief Verify `expr` evaluates non-zero and abort on failure.
#define assert(expr) ((expr) ? (void)0 : abort())
#endif

#if !defined(__cplusplus) && !defined(static_assert)
/// @brief `C11` compile-time assertion macro alias.
#define static_assert _Static_assert
#endif

#ifdef __cplusplus
}
#endif

#endif
