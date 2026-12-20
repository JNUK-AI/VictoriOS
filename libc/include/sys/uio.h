#ifndef _VICTORIOS_SYS_UIO_H
#define _VICTORIOS_SYS_UIO_H

#include <sys/socket.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Read from `fd` into multiple scatter-gather `iov` buffers.
/// @param fd Open file descriptor.
/// @param iov Array of `iovec` descriptors.
/// @param iovcnt Element count in `iov`.
/// @return Total bytes read, or `-1`.
ssize_t readv(int fd, const struct iovec* iov, int iovcnt);

/// @brief Write to `fd` from multiple scatter-gather `iov` buffers.
/// @param fd Open file descriptor.
/// @param iov Array of `iovec` descriptors.
/// @param iovcnt Element count in `iov`.
/// @return Total bytes written, or `-1`.
ssize_t writev(int fd, const struct iovec* iov, int iovcnt);

/// @brief Read from `fd` at `offset` into multiple `iov` buffers.
/// @param fd Open file descriptor.
/// @param iov Array of `iovec` descriptors.
/// @param iovcnt Element count in `iov`.
/// @param offset Starting file byte offset.
/// @return Total bytes read, or `-1`.
ssize_t preadv(int fd, const struct iovec* iov, int iovcnt, off_t offset);

/// @brief Write to `fd` at `offset` from multiple `iov` buffers.
/// @param fd Open file descriptor.
/// @param iov Array of `iovec` descriptors.
/// @param iovcnt Element count in `iov`.
/// @param offset Starting file byte offset.
/// @return Total bytes written, or `-1`.
ssize_t pwritev(int fd, const struct iovec* iov, int iovcnt, off_t offset);

#ifdef __cplusplus
}
#endif

#endif
