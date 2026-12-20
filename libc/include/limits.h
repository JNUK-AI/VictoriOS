#ifndef _VICTORIOS_LIMITS_H
#define _VICTORIOS_LIMITS_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Number of bits in one `char`.
#define CHAR_BIT 8
/// @brief Minimum signed `char` value.
#define SCHAR_MIN (-128)
/// @brief Maximum signed `char` value.
#define SCHAR_MAX 127
/// @brief Maximum unsigned `char` value.
#define UCHAR_MAX 255
/// @brief Minimum `char` value.
#define CHAR_MIN SCHAR_MIN
/// @brief Maximum `char` value.
#define CHAR_MAX SCHAR_MAX
/// @brief Minimum signed `short` value.
#define SHRT_MIN (-32768)
/// @brief Maximum signed `short` value.
#define SHRT_MAX 32767
/// @brief Maximum unsigned `short` value.
#define USHRT_MAX 65535
/// @brief Minimum signed `int` value.
#define INT_MIN (-2147483647 - 1)
/// @brief Maximum signed `int` value.
#define INT_MAX 2147483647
/// @brief Maximum unsigned `int` value.
#define UINT_MAX 4294967295U
/// @brief Minimum signed `long` value.
#define LONG_MIN (-9223372036854775807L - 1L)
/// @brief Maximum signed `long` value.
#define LONG_MAX 9223372036854775807L
/// @brief Maximum unsigned `long` value.
#define ULONG_MAX 18446744073709551615UL
/// @brief Minimum signed `long long` value.
#define LLONG_MIN (-9223372036854775807LL - 1LL)
/// @brief Maximum signed `long long` value.
#define LLONG_MAX 9223372036854775807LL
/// @brief Maximum unsigned `long long` value.
#define ULLONG_MAX 18446744073709551615ULL

/// @brief Maximum supported pathname length including null terminator.
#define PATH_MAX 4096
/// @brief Maximum filename component byte length.
#define NAME_MAX 255
/// @brief Atomic pipe write guarantee size in bytes.
#define PIPE_BUF 4096
/// @brief Maximum open file descriptors per process.
#define OPEN_MAX 64
/// @brief Maximum supplementary group IDs per process.
#define NGROUPS_MAX 32
/// @brief Maximum `iovec` elements in one scatter-gather call.
#define IOV_MAX 1024
/// @brief Maximum value of `ssize_t`.
#define SSIZE_MAX LONG_MAX

/// @brief Maximum base value for bc arithmetic.
#define BC_BASE_MAX 36
/// @brief Maximum array size for bc arithmetic.
#define BC_DIM_MAX 2048
/// @brief Maximum scale for bc arithmetic.
#define BC_SCALE_MAX 99
/// @brief Maximum string length for bc arithmetic.
#define BC_STRING_MAX 1000
/// @brief Maximum nesting depth for bc expressions.
#define EXPR_NEST_MAX 32
/// @brief Maximum line length for text utilities.
#define LINE_MAX 2048
/// @brief Maximum arguments to nl_langinfo-style calls.
#define NL_ARGMAX 4096
/// @brief Maximum language name length.
#define NL_LANGMAX 14
/// @brief Maximum message number for catgets.
#define NL_MSGMAX 32767
/// @brief Maximum set number for catgets.
#define NL_SETMAX 255
/// @brief Maximum text size for catgets.
#define NL_TEXTMAX 2048
/// @brief Maximum bytes in a multibyte character.
#define MB_LEN_MAX 16
/// @brief Maximum collation weights.
#define COLL_WEIGHTS_MAX 255
/// @brief Maximum character class name length.
#define CHARCLASS_NAME_MAX 14
/// @brief Maximum duplicate `RE` length.
#define RE_DUP_MAX 255
/// @brief Maximum bytes in a terminal line.
#define MAX_CANON 255
/// @brief Maximum terminal input bytes.
#define MAX_INPUT 255
/// @brief Maximum symbolic link loops.
#define SYMLOOP_MAX 8
/// @brief Maximum login name length.
#define LOGIN_NAME_MAX 256
/// @brief Maximum host name length.
#define HOST_NAME_MAX 255
/// @brief Maximum tty name length.
#define TTY_NAME_MAX 32
/// @brief Maximum bytes in a timezone name.
#define TZNAME_MAX 6
/// @brief Maximum iov entries per `writev` call.
#define IOV_MAX 1024
/// @brief Minimum guaranteed stream count.
#define STREAM_MAX 8
/// @brief Minimum guaranteed semaphore count.
#define SEM_NSEMS_MAX 256
/// @brief Minimum guaranteed message queue count.
#define MQ_OPEN_MAX 8
/// @brief Minimum guaranteed timer count.
#define DELAYTIMER_MAX 32
/// @brief Maximum argument list bytes.
#define ARG_MAX 2097152
/// @brief Maximum child processes per user.
#define CHILD_MAX 25
/// @brief Maximum open message queues per process.
#define AIO_LISTIO_MAX 2
/// @brief Maximum asynchronous I/O operations.
#define AIO_MAX 32
/// @brief Maximum link count.
#define LINK_MAX 8
/// @brief Maximum canonical input line.
#define MAX_CANON_ 255
/// @brief Minimum symbolic link bytes.
#define SYMLINK_MAX 255
/// @brief Minimum clock resolution in nanoseconds.
#define CLOCKRES_MIN 20000000
/// @brief Maximum realtime signal queue depth.
#define RTSIG_MAX 32
/// @brief Maximum queued signals per process.
#define SIGQUEUE_MAX 128
/// @brief Maximum semaphore value.
#define SEM_VALUE_MAX 32767
/// @brief Maximum message priority.
#define MQ_PRIO_MAX 32
/// @brief Maximum thread keys per process.
#define THREAD_KEYS_MAX 1024
/// @brief Maximum threads per process.
#define THREAD_THREADS_MAX 16384
/// @brief `_POSIX2` bc base maximum.
#define _POSIX2_BC_BASE_MAX 36
/// @brief `_POSIX2` bc dimension maximum.
#define _POSIX2_BC_DIM_MAX 2048
/// @brief `_POSIX2` bc scale maximum.
#define _POSIX2_BC_SCALE_MAX 99
/// @brief `_POSIX2` bc string maximum.
#define _POSIX2_BC_STRING_MAX 1000
/// @brief `_POSIX2` character class name maximum.
#define _POSIX2_CHARCLASS_NAME_MAX 14
/// @brief `_POSIX2` collation weights maximum.
#define _POSIX2_COLL_WEIGHTS_MAX 2
/// @brief `_POSIX2` expression nesting maximum.
#define _POSIX2_EXPR_NEST_MAX 32
/// @brief `_POSIX2` line maximum.
#define _POSIX2_LINE_MAX 2048
/// @brief `_POSIX` asynchronous I/O list maximum.
#define _POSIX_AIO_LISTIO_MAX 2
/// @brief `_POSIX` asynchronous I/O maximum.
#define _POSIX_AIO_MAX 32
/// @brief `_POSIX` argument maximum.
#define _POSIX_ARG_MAX 4096
/// @brief `_POSIX` child maximum.
#define _POSIX_CHILD_MAX 25
/// @brief `_POSIX` clock resolution minimum.
#define _POSIX_CLOCKRES_MIN 20000000
/// @brief `_POSIX` delay timer maximum.
#define _POSIX_DELAYTIMER_MAX 32
/// @brief `_POSIX` host name maximum.
#define _POSIX_HOST_NAME_MAX 255
/// @brief `_POSIX` link maximum.
#define _POSIX_LINK_MAX 8
/// @brief `_POSIX` login name maximum.
#define _POSIX_LOGIN_NAME_MAX 9
/// @brief `_POSIX` canonical input maximum.
#define _POSIX_MAX_CANON 255
/// @brief `_POSIX` input maximum.
#define _POSIX_MAX_INPUT 255
/// @brief `_POSIX` open message queue maximum.
#define _POSIX_MQ_OPEN_MAX 8
/// @brief `_POSIX` message priority maximum.
#define _POSIX_MQ_PRIO_MAX 32
/// @brief `_POSIX` name maximum.
#define _POSIX_NAME_MAX 14
/// @brief `_POSIX` supplementary groups maximum.
#define _POSIX_NGROUPS_MAX 8
/// @brief `_POSIX` open file maximum.
#define _POSIX_OPEN_MAX 20
/// @brief `_POSIX` path maximum.
#define _POSIX_PATH_MAX 256
/// @brief `_POSIX` pipe buffer minimum.
#define _POSIX_PIPE_BUF 512
/// @brief `_POSIX` regular expression duplicate maximum.
#define _POSIX_RE_DUP_MAX 255
/// @brief `_POSIX` realtime signal maximum.
#define _POSIX_RTSIG_MAX 8
/// @brief `_POSIX` named semaphore maximum.
#define _POSIX_SEM_NSEMS_MAX 256
/// @brief `_POSIX` semaphore value maximum.
#define _POSIX_SEM_VALUE_MAX 32767
/// @brief `_POSIX` queued signal maximum.
#define _POSIX_SIGQUEUE_MAX 64
/// @brief `_POSIX` ssize maximum.
#define _POSIX_SSIZE_MAX 32767
/// @brief `_POSIX` supplementary replacement maximum.
#define _POSIX_SS_REPL_MAX 4
/// @brief `_POSIX` stream maximum.
#define _POSIX_STREAM_MAX 8
/// @brief `_POSIX` symbolic link maximum.
#define _POSIX_SYMLINK_MAX 255
/// @brief `_POSIX` symbolic link loop maximum.
#define _POSIX_SYMLOOP_MAX 8
/// @brief `_POSIX` thread destructor iterations.
#define _POSIX_THREAD_DESTRUCTOR_ITERATIONS 4
/// @brief `_POSIX` thread keys maximum.
#define _POSIX_THREAD_KEYS_MAX 128
/// @brief `_POSIX` threads maximum.
#define _POSIX_THREAD_THREADS_MAX 16384
/// @brief `_POSIX` timer maximum.
#define _POSIX_TIMER_MAX 32
/// @brief `_POSIX` tty name maximum.
#define _POSIX_TTY_NAME_MAX 9
/// @brief `_POSIX` timezone name maximum.
#define _POSIX_TZNAME_MAX 6
/// @brief `_XOPEN` iov maximum.
#define _XOPEN_IOV_MAX 16
/// @brief `_XOPEN` name maximum.
#define _XOPEN_NAME_MAX 255
/// @brief `_XOPEN` path maximum.
#define _XOPEN_PATH_MAX 1024

/// @brief Word size in bits.
#define LONG_BIT 64
#define WORD_BIT 32

/// @brief Default process priority.
#define NZERO 20

#ifdef __cplusplus
}
#endif

#endif
