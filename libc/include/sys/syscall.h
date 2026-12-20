#ifndef _VICTORIOS_SYS_SYSCALL_H
#define _VICTORIOS_SYS_SYSCALL_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Compatibility syscall number for `read()`.
#define SYS_read 0

/// @brief Invoke a compatibility system call by numeric identifier.
/// @param number Compatibility syscall number (`SYS_*`).
/// @return System call result, or `-1` with `errno` set.
long syscall(long number, ...);

#ifdef __cplusplus
}
#endif

#endif
