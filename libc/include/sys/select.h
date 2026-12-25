#ifndef _VICTORIOS_SYS_SELECT_H
#define _VICTORIOS_SYS_SELECT_H

#include <signal.h>
#include <sys/time.h>
#include <time.h>

#ifdef __cplusplus
#define _VICTORIOS_RESTRICT __restrict
extern "C" {
#else
#define _VICTORIOS_RESTRICT restrict
#endif

/// @brief Maximum descriptor count tracked by `fd_set`.
#define FD_SETSIZE 1024

/// @brief Bitset of file descriptors passed to `select` and `pselect`.
typedef struct {
    /// @brief Bitmask words covering `FD_SETSIZE` descriptors.
    unsigned long fds_bits[FD_SETSIZE / (8 * sizeof(unsigned long))];
} fd_set;

/// @brief Clear all descriptor bits in `set`.
#define FD_ZERO(set)                                                                                                   \
    do {                                                                                                               \
        for (size_t __i = 0U; __i < sizeof((set)->fds_bits) / sizeof(unsigned long); ++__i)                            \
            (set)->fds_bits[__i] = 0UL;                                                                                \
    } while (0)

/// @brief Set descriptor bit `fd` inside `set`.
#define FD_SET(fd, set)                                                                                                \
    ((set)->fds_bits[(unsigned int)(fd) / (8U * sizeof(unsigned long))]                                                \
        |= (1UL << ((unsigned int)(fd) % (8U * sizeof(unsigned long)))))

/// @brief Clear descriptor bit `fd` inside `set`.
#define FD_CLR(fd, set)                                                                                                \
    ((set)->fds_bits[(unsigned int)(fd) / (8U * sizeof(unsigned long))]                                                \
        &= ~(1UL << ((unsigned int)(fd) % (8U * sizeof(unsigned long)))))

/// @brief Test whether descriptor bit `fd` is set in `set`.
#define FD_ISSET(fd, set)                                                                                              \
    (((set)->fds_bits[(unsigned int)(fd) / (8U * sizeof(unsigned long))]                                               \
         & (1UL << ((unsigned int)(fd) % (8U * sizeof(unsigned long)))))                                               \
        != 0UL)

/// @brief Monitor multiple descriptors for readability, writability, or errors.
/// @param nfds One plus highest descriptor number in any set.
/// @param readfds Optional readable descriptor set.
/// @param writefds Optional writable descriptor set.
/// @param exceptfds Optional exception descriptor set.
/// @param timeout Optional relative timeout.
/// @return Ready descriptor count, `0` on timeout, or `-1`.
int select(int nfds, fd_set* _VICTORIOS_RESTRICT readfds, fd_set* _VICTORIOS_RESTRICT writefds,
    fd_set* _VICTORIOS_RESTRICT exceptfds, struct timeval* _VICTORIOS_RESTRICT timeout);

/// @brief Monitor multiple descriptors with nanosecond timeout and atomic signal mask.
/// @param nfds One plus highest descriptor number in any set.
/// @param readfds Optional readable descriptor set.
/// @param writefds Optional writable descriptor set.
/// @param exceptfds Optional exception descriptor set.
/// @param timeout Optional nanosecond timeout.
/// @param sigmask Optional temporary signal mask.
/// @return Ready descriptor count, `0` on timeout, or `-1`.
int pselect(int nfds, fd_set* _VICTORIOS_RESTRICT readfds, fd_set* _VICTORIOS_RESTRICT writefds,
    fd_set* _VICTORIOS_RESTRICT exceptfds, const struct timespec* _VICTORIOS_RESTRICT timeout,
    const sigset_t* _VICTORIOS_RESTRICT sigmask);

#ifdef __cplusplus
}
#endif

#endif
