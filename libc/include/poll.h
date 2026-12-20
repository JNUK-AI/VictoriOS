#ifndef _VICTORIOS_POLL_H
#define _VICTORIOS_POLL_H

#include <signal.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Descriptor count type for `poll`.
typedef unsigned long nfds_t;

/// @brief Readable normal data is ready.
#define POLLIN 0x001
/// @brief Readable priority data is ready.
#define POLLPRI 0x002
/// @brief Writing does not block.
#define POLLOUT 0x004
/// @brief Error condition occurred.
#define POLLERR 0x008
/// @brief Priority-band data can be read.
#define POLLPRI 0x002
/// @brief Hang-up occurred on the descriptor.
#define POLLHUP 0x010
/// @brief The descriptor is invalid.
#define POLLNVAL 0x020
/// @brief Normal-band data can be read.
#define POLLRDNORM 0x040
/// @brief Priority-band data can be read.
#define POLLRDBAND 0x080
/// @brief Normal-band data can be written.
#define POLLWRNORM 0x100
/// @brief Priority-band data can be written.
#define POLLWRBAND 0x200
/// @brief Hangup occurred on descriptor.
#define POLLHUP 0x010
/// @brief Invalid request or closed file descriptor.
#define POLLNVAL 0x020

/// @brief Descriptor and event bitmask pair passed to `poll`.
struct pollfd {
    /// @brief Open file descriptor to monitor.
    int fd;
    /// @brief Requested event bitmask.
    short events;
    /// @brief Returned event bitmask.
    short revents;
};

/// @brief Wait for events on an array of file descriptors.
/// @param fds Array of `pollfd` entries.
/// @param nfds Number of entries in `fds`.
/// @param timeout Timeout in milliseconds (`-1` blocks indefinitely).
/// @return Number of ready descriptors, `0` on timeout, or `-1`.
int poll(struct pollfd* fds, nfds_t nfds, int timeout);

/// @brief Wait for events on `fds` with nanosecond timeout and signal mask.
/// @param fds Array of `pollfd` entries.
/// @param nfds Number of entries in `fds`.
/// @param timeout_ts Optional timeout specification, or `NULL`.
/// @param sigmask Optional temporary signal mask, or `NULL`.
/// @return Number of ready descriptors, `0` on timeout, or `-1`.
int ppoll(struct pollfd* fds, nfds_t nfds, const struct timespec* timeout_ts,
    const sigset_t* sigmask);

#ifdef __cplusplus
}
#endif

#endif
