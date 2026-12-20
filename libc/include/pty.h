#ifndef _VICTORIOS_PTY_H
#define _VICTORIOS_PTY_H

#include <sys/ioctl.h>
#include <termios.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Open a new pseudo-terminal master and slave descriptor pair.
/// @param amaster Output master descriptor pointer.
/// @param aslave Output slave descriptor pointer.
/// @param name Optional output slave path buffer.
/// @param termp Optional initial `termios` attributes.
/// @param winp Optional initial `winsize` dimensions.
/// @return Zero on success, or `-1`.
int openpty(
    int* amaster, int* aslave, char* name, const struct termios* termp, const struct winsize* winp);

/// @brief Fork a child process attached to a new pseudo-terminal slave.
/// @param amaster Output master descriptor pointer in parent.
/// @param name Optional output slave path buffer.
/// @param termp Optional initial `termios` attributes.
/// @param winp Optional initial `winsize` dimensions.
/// @return Child `PID` in parent, `0` in child, or `-1` on error.
pid_t forkpty(
    int* amaster, char* name, const struct termios* termp, const struct winsize* winp);

/// @brief Make terminal `fd` the controlling terminal and duplicate onto `0`, `1`, and `2`.
/// @param fd Open slave terminal descriptor.
/// @return Zero on success, or `-1`.
int login_tty(int fd);

#ifdef __cplusplus
}
#endif

#endif
