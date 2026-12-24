#ifndef _VICTORIOS_SETJMP_H
#define _VICTORIOS_SETJMP_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Non-local jump context buffer storing `x86_64` callee-saved registers.
typedef long jmp_buf[8];
/// @brief Jump buffer with saved signal mask for `sigsetjmp`/`siglongjmp`.
typedef struct {
    /// @brief Saved register state.
    jmp_buf __jb;
    /// @brief Saved signal mask when `savemask` was non-zero.
    unsigned long __mask;
    /// @brief Whether `__mask` is valid.
    int __mask_saved;
} sigjmp_buf[1];

/// @brief Save calling execution context into `env`.
/// @param env Jump buffer receiving registers, stack pointer, and return address.
/// @return Zero on direct return, or non-zero value supplied to `longjmp`.
int setjmp(jmp_buf env);

/// @brief Save calling execution context, optionally saving the signal mask.
/// @param env Jump buffer receiving registers, stack pointer, and return address.
/// @param savemask Non-zero to save the current signal mask in `env`.
/// @return Zero on direct return, or non-zero value supplied to `siglongjmp`.
int sigsetjmp(sigjmp_buf env, int savemask);

/// @brief Restore execution context and signal mask saved in `env`.
/// @param env Jump buffer previously initialised by `sigsetjmp`.
/// @param val Return value delivered to `sigsetjmp` (`1` when `val == 0`).
void siglongjmp(sigjmp_buf env, int val);

/// @brief Restore execution context saved in `env`.
/// @param env Jump buffer previously initialised by `setjmp`.
/// @param val Return value delivered to `setjmp` (`1` when `val == 0`).
void longjmp(jmp_buf env, int val);

/// @brief Save calling execution context without modifying signal masks.
/// @param env Jump buffer receiving registers, stack pointer, and return address.
/// @return Zero on direct return, or non-zero value supplied to `_longjmp`.
int _setjmp(jmp_buf env);

/// @brief Restore execution context without modifying signal masks.
/// @param env Jump buffer previously initialised by `_setjmp`.
/// @param val Return value delivered to `_setjmp` (`1` when `val == 0`).
void _longjmp(jmp_buf env, int val);

#ifdef __cplusplus
}
#endif

#endif
