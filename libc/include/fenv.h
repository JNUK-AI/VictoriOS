#ifndef _VICTORIOS_FENV_H
#define _VICTORIOS_FENV_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Floating-point exception flag: invalid operation.
#define FE_INVALID 0x01
/// @brief Floating-point exception flag: divide by zero.
#define FE_DIVBYZERO 0x04
/// @brief Floating-point exception flag: overflow.
#define FE_OVERFLOW 0x08
/// @brief Floating-point exception flag: underflow.
#define FE_UNDERFLOW 0x10
/// @brief Floating-point exception flag: inexact result.
#define FE_INEXACT 0x20
/// @brief All floating-point exception flags.
#define FE_ALL_EXCEPT 0x3D

/// @brief Rounding mode: to nearest.
#define FE_TONEAREST 0
/// @brief Rounding mode: downward.
#define FE_DOWNWARD 1
/// @brief Rounding mode: upward.
#define FE_UPWARD 2
/// @brief Rounding mode: toward zero.
#define FE_TOWARDZERO 3

/// @brief Default floating-point environment (nearest, all exceptions masked).
#define FE_DFL_ENV ((const fenv_t*)0)

/// @brief Opaque floating-point environment.
typedef uint32_t fenv_t;
/// @brief Unsigned integer type for exception flags.
typedef uint32_t fexcept_t;

/// @brief Clear the supported exception flags.
/// @param excepts FE_* flags to clear.
/// @return Zero on success.
int feclearexcept(int excepts);

/// @brief Raise the supported exception flags.
/// @param excepts FE_* flags to raise.
/// @return Zero on success.
int feraiseexcept(int excepts);

/// @brief Test the current exception flags.
/// @param excepts FE_* flags to test.
/// @return Bitmask of the flags that are currently raised.
int fetestexcept(int excepts);

/// @brief Get the current rounding mode.
/// @return FE_* rounding code.
int fegetround(void);

/// @brief Set the rounding mode.
/// @param round FE_* rounding code.
/// @return Zero on success, or non-zero for an invalid code.
int fesetround(int round);

/// @brief Save the current floating-point environment.
/// @param envp Output environment.
/// @return Zero on success.
int fegetenv(fenv_t* envp);

/// @brief Restore a saved floating-point environment.
/// @param envp Environment from `fegetenv`.
/// @return Zero on success.
int fesetenv(const fenv_t* envp);

/// @brief Save the environment, clear flags, and set rounding.
/// @param envp Output environment.
/// @return Zero on success.
int feholdexcept(fenv_t* envp);

/// @brief Restore the held environment and raise its saved flags.
/// @param envp Environment from `feholdexcept`.
/// @return Zero on success.
int feupdateenv(const fenv_t* envp);

/// @brief Save the current exception flags into `flagp`.
/// @param flagp Output flag storage.
/// @param excepts `FE_*` flags to save.
/// @return Zero on success.
int fegetexceptflag(fexcept_t* flagp, int excepts);
/// @brief Restore exception flags from `flagp`.
/// @param flagp Flags saved by `fegetexceptflag`.
/// @param excepts `FE_*` flags to restore.
/// @return Zero on success.
int fesetexceptflag(const fexcept_t* flagp, int excepts);
#ifdef __cplusplus
}
#endif

#endif
