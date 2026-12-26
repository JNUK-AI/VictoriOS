#ifndef _VICTORIOS_BITS_CONFNAME_H
#define _VICTORIOS_BITS_CONFNAME_H

/// @file confname.h
/// @brief POSIX system, path, and string configuration name constants (`_SC_*`, `_PC_*`, `_CS_*`).

/// @brief `sysconf` name for maximum argument length.
#define _SC_ARG_MAX 0
/// @brief `sysconf` name for maximum child processes per user.
#define _SC_CHILD_MAX 1
/// @brief `sysconf` name for clock ticks per second.
#define _SC_CLK_TCK 2
/// @brief `sysconf` name for maximum supplementary groups.
#define _SC_NGROUPS_MAX 3
/// @brief `sysconf` name for maximum open file descriptors.
#define _SC_OPEN_MAX 4
/// @brief `sysconf` name for system memory page size.
#define _SC_PAGESIZE 30
/// @brief `sysconf` alias for `_SC_PAGESIZE`.
#define _SC_PAGE_SIZE _SC_PAGESIZE
/// @brief `sysconf` name for maximum input line length.
#define _SC_LINE_MAX 43
/// @brief `sysconf` name for password buffer size.
#define _SC_GETPW_R_SIZE_MAX 70
/// @brief `sysconf` name for group buffer size.
#define _SC_GETGR_R_SIZE_MAX 69
/// @brief `sysconf` name for configured processor count.
#define _SC_NPROCESSORS_CONF 83
/// @brief `sysconf` name for online processor count.
#define _SC_NPROCESSORS_ONLN 84
/// @brief `sysconf` name for total physical memory pages.
#define _SC_PHYS_PAGES 85
/// @brief `sysconf` name for maximum host name length.
#define _SC_HOST_NAME_MAX 180
/// @brief `sysconf` name for maximum login name length.
#define _SC_LOGIN_NAME_MAX 71
/// @brief `sysconf` name for maximum symbolic link loop count.
#define _SC_SYMLOOP_MAX 8
/// @brief `sysconf` name for maximum path length.
#define _SC_PATH_MAX 90
/// @brief `sysconf` name for maximum file name length.
#define _SC_NAME_MAX 14
/// @brief `sysconf` name for maximum arguments to `exec`.
#define _SC_EXEC_MAX 0
/// @brief `sysconf` name for pipe buffer size.
#define _SC_PIPE_BUF 512
/// @brief `sysconf` name for asynchronous I/O support.
#define _SC_ASYNC_IO 12
/// @brief `sysconf` name for synchronised I/O support.
#define _SC_SYNC_IO 13
/// @brief `sysconf` name for job control support.
#define _SC_JOB_CONTROL 7
/// @brief `sysconf` name for saved-ids support.
#define _SC_SAVED_IDS 91
/// @brief `sysconf` name for version of POSIX.1 supported.
#define _SC_VERSION 200809L
/// @brief `sysconf` name for number of supported streams.
#define _SC_STREAM_MAX 20
/// @brief `sysconf` name for timezone string length.
#define _SC_TZNAME_MAX 6

/// @brief `confstr` name for maximum path length.
#define _CS_PATH 0
/// @brief `confstr` name for maximum name length.
#define _CS_NAME_MAX 1
/// @brief `confstr` name for maximum line length.
#define _CS_LINE_MAX 2
/// @brief `confstr` name for POSIX version.
#define _CS_POSIX_VERSION 3
/// @brief `confstr` name for `V7` version.
#define _CS_V7_VERSION 4

/// @brief `pathconf` name for maximum path length.
#define _PC_PATH_MAX 0
/// @brief `pathconf` name for maximum file name length.
#define _PC_NAME_MAX 1
/// @brief `pathconf` name for pipe buffer size.
#define _PC_PIPE_BUF 2
/// @brief `pathconf` name for no-truncation flag.
#define _PC_NO_TRUNC 3
/// @brief `pathconf` name for asynchronous I/O flag.
#define _PC_ASYNC_IO 4
/// @brief `pathconf` name for synchronised I/O flag.
#define _PC_SYNC_IO 5
/// @brief `pathconf` name for link count limit.
#define _PC_LINK_MAX 6
/// @brief `pathconf` name for file size bits.
#define _PC_FILESIZEBITS 7
/// @brief `pathconf` name for terminal special-char disable value.
#define _PC_VDISABLE 8
/// @brief `pathconf` name for maximum arguments.
#define _PC_ARG_MAX 9
/// @brief `pathconf` name for maximum open files.
#define _PC_OPEN_MAX 10

/// @brief `confstr` name constants.
#define _CS_POSIX_V7_ILP32_OFF32_CFLAGS 1
#define _CS_POSIX_V7_ILP32_OFFBIG_CFLAGS 2
#define _CS_POSIX_V7_LP64_OFF64_CFLAGS 3
#define _CS_POSIX_V7_LPBIG_OFFBIG_CFLAGS 4
#define _CS_POSIX_V6_WIDTH_RESTRICTED_ENVS 5
#define _CS_GNU_LIBC_VERSION 6
#define _CS_GNU_LIBPTHREAD_VERSION 7
#define _CS_POSIX_V5_WIDTH_RESTRICTED_ENVS 8
#define _CS_POSIX_V7_THREADS_CFLAGS 9
#define _CS_POSIX_V7_THREADS_LDFLAGS 10

/// @brief `confstr` linker-flag name constants.
#define _CS_POSIX_V7_ILP32_OFF32_LDFLAGS 11
#define _CS_POSIX_V7_ILP32_OFFBIG_LDFLAGS 12
#define _CS_POSIX_V7_LP64_OFF64_LDFLAGS 13
#define _CS_POSIX_V7_LPBIG_OFFBIG_LDFLAGS 14

/// @brief `confstr` library name constants.
#define _CS_POSIX_V7_ILP32_OFF32_LIBS 15
#define _CS_POSIX_V7_ILP32_OFFBIG_LIBS 16
#define _CS_POSIX_V7_LP64_OFF64_LIBS 17
#define _CS_POSIX_V7_LPBIG_OFFBIG_LIBS 18
#define _CS_POSIX_V6_ILP32_OFF32_LIBS 19
#define _CS_POSIX_V6_ILP32_OFFBIG_LIBS 20
#define _CS_POSIX_V6_LP64_OFF64_LIBS 21
#define _CS_POSIX_V6_LPBIG_OFFBIG_LIBS 22

/// @brief More `confstr` name constants.
#define _CS_POSIX_V7_WIDTH_RESTRICTED_ENVS 23
#define _CS_POSIX_V6_ILP32_OFF32_CFLAGS 24

/// @brief `confstr` environment constants.
#define _CS_V7_ENV 25

/// @brief Additional `sysconf` and `pathconf` name constants.
#define _PC_ALLOC_SIZE_MIN 200
#define _PC_CHOWN_RESTRICTED 201
#define _PC_MAX_CANON 202
#define _PC_MAX_INPUT 203
#define _PC_REC_INCR_XFER_SIZE 204
#define _PC_REC_MAX_XFER_SIZE 205
#define _PC_REC_MIN_XFER_SIZE 206
#define _PC_REC_XFER_ALIGN 207
#define _PC_SYMLINK_MAX 208
#define _SC_2_CHAR_TERM 209
#define _SC_2_C_BIND 210
#define _SC_2_C_DEV 211
#define _SC_2_FORT_DEV 212
#define _SC_2_FORT_RUN 213
#define _SC_2_LOCALEDEF 214
#define _SC_2_PBS 215
#define _SC_2_PBS_ACCOUNTING 216
#define _SC_2_PBS_CHECKPOINT 217
#define _SC_2_PBS_LOCATE 218
#define _SC_2_PBS_MESSAGE 219
#define _SC_2_PBS_TRACK 220
#define _SC_2_SW_DEV 221
#define _SC_2_UPE 222
#define _SC_2_VERSION 223
#define _SC_ADVISORY_INFO 224
#define _SC_AIO_LISTIO_MAX 225
#define _SC_AIO_MAX 226
#define _SC_AIO_PRIO_DELTA_MAX 227
#define _SC_ASYNCHRONOUS_IO 228
#define _SC_ATEXIT_MAX 229
#define _SC_BARRIERS 230
#define _SC_BC_BASE_MAX 231
#define _SC_BC_DIM_MAX 232
#define _SC_BC_SCALE_MAX 233
#define _SC_BC_STRING_MAX 234
#define _SC_CLOCK_SELECTION 235
#define _SC_COLL_WEIGHTS_MAX 236
#define _SC_CPUTIME 237
#define _SC_DELAYTIMER_MAX 238
#define _SC_EXPR_NEST_MAX 239
#define _SC_FSYNC 240
#define _SC_IOV_MAX 241
#define _SC_IPV6 242
#define _SC_MAPPED_FILES 243
#define _SC_MEMLOCK 244
#define _SC_MEMLOCK_RANGE 245
#define _SC_MEMORY_PROTECTION 246
#define _SC_MESSAGE_PASSING 247
#define _SC_MONOTONIC_CLOCK 248
#define _SC_MQ_OPEN_MAX 249
#define _SC_MQ_PRIO_MAX 250
#define _SC_PRIORITIZED_IO 251
#define _SC_PRIORITY_SCHEDULING 252
#define _SC_RAW_SOCKETS 253
#define _SC_READER_WRITER_LOCKS 254
#define _SC_REALTIME_SIGNALS 255
#define _SC_REGEXP 256
#define _SC_RE_DUP_MAX 257
#define _SC_RTSIG_MAX 258
#define _SC_SEMAPHORES 259
#define _SC_SEM_NSEMS_MAX 260
#define _SC_SEM_VALUE_MAX 261
#define _SC_SHARED_MEMORY_OBJECTS 262
#define _SC_SHELL 263
#define _SC_SIGQUEUE_MAX 264
#define _SC_SPAWN 265
#define _SC_SPIN_LOCKS 266
#define _SC_SPORADIC_SERVER 267
#define _SC_SS_REPL_MAX 268
#define _SC_SYNCHRONIZED_IO 269
#define _SC_THREADS 270
#define _SC_THREAD_ATTR_STACKADDR 271
#define _SC_THREAD_ATTR_STACKSIZE 272
#define _SC_THREAD_CPUTIME 273
#define _SC_THREAD_DESTRUCTOR_ITERATIONS 274
#define _SC_THREAD_KEYS_MAX 275
#define _SC_THREAD_PRIORITY_SCHEDULING 276
#define _SC_THREAD_PRIO_INHERIT 277
#define _SC_THREAD_PRIO_PROTECT 278
#define _SC_THREAD_PROCESS_SHARED 279
#define _SC_THREAD_ROBUST_PRIO_INHERIT 280
#define _SC_THREAD_ROBUST_PRIO_PROTECT 281
#define _SC_THREAD_SAFE_FUNCTIONS 282
#define _SC_THREAD_SPORADIC_SERVER 283
#define _SC_THREAD_STACK_MIN 284
#define _SC_THREAD_THREADS_MAX 285
#define _SC_TIMEOUTS 286
#define _SC_TIMERS 287
#define _SC_TIMER_MAX 288
#define _SC_TRACE 289
#define _SC_TRACE_EVENT_FILTER 290
#define _SC_TRACE_EVENT_NAME_MAX 291
#define _SC_TRACE_INHERIT 292
#define _SC_TRACE_LOG 293
#define _SC_TRACE_NAME_MAX 294
#define _SC_TRACE_SYS_MAX 295
#define _SC_TRACE_USER_EVENT_MAX 296
#define _SC_TTY_NAME_MAX 297
#define _SC_TYPED_MEMORY_OBJECTS 298
#define _SC_V7_ILP32_OFF32 299
#define _SC_V7_ILP32_OFFBIG 300
#define _SC_V7_LP64_OFF64 301
#define _SC_V7_LPBIG_OFFBIG 302
#define _SC_XOPEN_CRYPT 303
#define _SC_XOPEN_ENH_I18N 304
#define _SC_XOPEN_REALTIME 305
#define _SC_XOPEN_REALTIME_THREADS 306
#define _SC_XOPEN_SHM 307
#define _SC_XOPEN_STREAMS 308
#define _SC_XOPEN_UNIX 309
#define _SC_XOPEN_UUCP 310
#define _SC_XOPEN_VERSION 311

/// @brief `pathconf` name: maximum symbolic links in a path.
#define _PC_2_SYMLINKS 30
/// @brief `pathconf` name: maximum asynchronous I/O operations.
#define _PC_ASYNC_IO2 31
/// @brief `pathconf` name: maximum prioritised I/O operations.
#define _PC_PRIO_IO 32
/// @brief `pathconf` name: timestamp resolution in nanoseconds.
#define _PC_TIMESTAMP_RESOLUTION 33
#define _CS_V6_ENV 26

#endif
