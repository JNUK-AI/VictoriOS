#ifndef _VICTORIOS_ERRNO_H
#define _VICTORIOS_ERRNO_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Operation not permitted.
#define EPERM 1
/// @brief No such file or directory.
#define ENOENT 2
/// @brief No such process.
#define ESRCH 3
/// @brief Interrupted system call.
#define EINTR 4
/// @brief Input/output error.
#define EIO 5
/// @brief No such device or address.
#define ENXIO 6
/// @brief Argument list too long.
#define E2BIG 7
/// @brief Executable format error.
#define ENOEXEC 8
/// @brief Bad file descriptor.
#define EBADF 9
/// @brief No child processes.
#define ECHILD 10
/// @brief Resource temporarily unavailable.
#define EAGAIN 11
/// @brief Out of memory.
#define ENOMEM 12
/// @brief Permission denied.
#define EACCES 13
/// @brief Bad address.
#define EFAULT 14
/// @brief Block device required.
#define ENOTBLK 15
/// @brief Device or resource busy.
#define EBUSY 16
/// @brief File exists.
#define EEXIST 17
/// @brief Cross-device link.
#define EXDEV 18
/// @brief No such device.
#define ENODEV 19
/// @brief Not a directory.
#define ENOTDIR 20
/// @brief Is a directory.
#define EISDIR 21
/// @brief Invalid argument.
#define EINVAL 22
/// @brief Too many open files in system.
#define ENFILE 23
/// @brief Too many open files in process.
#define EMFILE 24
/// @brief Inappropriate `ioctl` for device.
#define ENOTTY 25
/// @brief Text file busy.
#define ETXTBSY 26
/// @brief File too large.
#define EFBIG 27
/// @brief No space left on device.
#define ENOSPC 28
/// @brief Illegal seek.
#define ESPIPE 29
/// @brief Read-only file system.
#define EROFS 30
/// @brief Too many links.
#define EMLINK 31
/// @brief Broken pipe.
#define EPIPE 32
/// @brief Mathematics argument out of domain.
#define EDOM 33
/// @brief Result too large.
#define ERANGE 34
/// @brief Resource deadlock avoided.
#define EDEADLK 35
/// @brief File name too long.
#define ENAMETOOLONG 36
/// @brief No locks available.
#define ENOLCK 37
/// @brief Function not implemented.
#define ENOSYS 38
/// @brief Directory not empty.
#define ENOTEMPTY 39
/// @brief Too many levels of symbolic links.
#define ELOOP 40
/// @brief Operation blocks (`EAGAIN` alias).
#define EWOULDBLOCK EAGAIN
/// @brief No message of desired type.
#define ENOMSG 42
/// @brief Identifier removed.
#define EIDRM 43
/// @brief Value too large for defined data type.
#define EOVERFLOW 75
/// @brief Illegal byte sequence.
#define EILSEQ 84
/// @brief Socket operation on non-socket.
#define ENOTSOCK 88
/// @brief Destination address required.
#define EDESTADDRREQ 89
/// @brief Message too long.
#define EMSGSIZE 90
/// @brief Protocol wrong type for socket.
#define EPROTOTYPE 91
/// @brief Protocol not available.
#define ENOPROTOOPT 92
/// @brief Protocol not supported.
#define EPROTONOSUPPORT 93
/// @brief Socket type not supported.
#define ESOCKTNOSUPPORT 94
/// @brief Operation not supported.
#define EOPNOTSUPP 95
/// @brief Operation not supported (`EOPNOTSUPP` alias).
#define ENOTSUP EOPNOTSUPP
/// @brief Protocol family not supported.
#define EPFNOSUPPORT 96
/// @brief Address family not supported by protocol.
#define EAFNOSUPPORT 97
/// @brief Address already in use.
#define EADDRINUSE 98
/// @brief Cannot assign requested address.
#define EADDRNOTAVAIL 99
/// @brief Network is down.
#define ENETDOWN 100
/// @brief Network is unreachable.
#define ENETUNREACH 101
/// @brief Network dropped connection on reset.
#define ENETRESET 102
/// @brief Software caused connection abort.
#define ECONNABORTED 103
/// @brief Connection reset by peer.
#define ECONNRESET 104
/// @brief No buffer space available.
#define ENOBUFS 105
/// @brief Transport endpoint is already connected.
#define EISCONN 106
/// @brief Transport endpoint is not connected.
#define ENOTCONN 107
/// @brief Cannot send after transport endpoint shutdown.
#define ESHUTDOWN 108
/// @brief Connection timed out.
#define ETIMEDOUT 110
/// @brief Connection refused.
#define ECONNREFUSED 111
/// @brief Host is down.
#define EHOSTDOWN 112
/// @brief No route to host.
#define EHOSTUNREACH 113
/// @brief Operation already in progress.
#define EALREADY 114
/// @brief Operation now in progress.
#define EINPROGRESS 115
/// @brief Stale file handle.
#define ESTALE 116
/// @brief Operation cancelled (asynchronous `AIO`, timers, locks).
#define ECANCELED 125
/// @brief Owner died (robust mutex).
#define EOWNERDEAD 130
/// @brief State not recoverable (robust mutex).
#define ENOTRECOVERABLE 131
/// @brief Operation timed out (`ETIMEOUT` alias for `ETIMEDOUT`).
#define ETIMEOUT ETIMEDOUT
/// @brief File name too long (`ENAMETOLONG` alias for `ENAMETOOLONG`).
#define ENAMETOLONG ENAMETOOLONG

/// @brief Return a pointer to the calling thread `errno` slot.
/// @return Pointer to thread-local `errno` integer.
int* __errno_location(void);

/// @brief Thread-local error status variable.
#define errno (*__errno_location())

#ifdef __cplusplus
}
#endif

#endif
