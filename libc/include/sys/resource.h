#ifndef _VICTORIOS_SYS_RESOURCE_H
#define _VICTORIOS_SYS_RESOURCE_H

#include <sys/time.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Resource limit value type.
typedef unsigned long rlim_t;

/// @brief Sentinel representing an unlimited resource limit.
#define RLIM_INFINITY (~0UL)

/// @brief Maximum CPU time in seconds.
#define RLIMIT_CPU 0
/// @brief Maximum file size in bytes.
#define RLIMIT_FSIZE 1
/// @brief Maximum data segment size in bytes.
#define RLIMIT_DATA 2
/// @brief Maximum stack size in bytes.
#define RLIMIT_STACK 3
/// @brief Maximum core file size in bytes.
#define RLIMIT_CORE 4
/// @brief Maximum resident set size in bytes.
#define RLIMIT_RSS 5
/// @brief Maximum locked-in-memory address space in bytes.
#define RLIMIT_MEMLOCK 8
/// @brief Maximum number of processes per user.
#define RLIMIT_NPROC 6
/// @brief Maximum open file descriptors.
#define RLIMIT_NOFILE 7
/// @brief Maximum virtual address space size in bytes.
#define RLIMIT_AS 9
/// @brief Maximum number of file locks.
#define RLIMIT_LOCKS 10
/// @brief Maximum number of pending signals per user.
#define RLIMIT_SIGPENDING 11
/// @brief Maximum bytes in POSIX message queues.
#define RLIMIT_MSGQUEUE 12
/// @brief Saved maximum resource limit value.
#define RLIM_SAVED_MAX RLIM_INFINITY
/// @brief Saved minimum resource limit value.
#define RLIM_SAVED_CUR 0UL
/// @brief Number of resource limit identifiers.
#define RLIM_NLIMITS 16

/// @brief Query resource usage of the calling process.
#define RUSAGE_SELF 0
/// @brief Query resource usage of terminated children.
#define RUSAGE_CHILDREN (-1)

/// @brief Priority target selector for a process ID.
#define PRIO_PROCESS 0
/// @brief Priority target selector for a process group ID.
#define PRIO_PGRP 1
/// @brief Priority target selector for a user ID.
#define PRIO_USER 2

/// @brief Soft and hard resource limit pair.
struct rlimit {
    /// @brief Current soft limit.
    rlim_t rlim_cur;
    /// @brief Maximum hard limit.
    rlim_t rlim_max;
};

/// @brief Process resource utilization snapshot.
struct rusage {
    /// @brief Total user CPU time.
    struct timeval ru_utime;
    /// @brief Total system CPU time.
    struct timeval ru_stime;
    /// @brief Maximum resident set size in kilobytes.
    long ru_maxrss;
    /// @brief Integral shared text memory size.
    long ru_ixrss;
    /// @brief Integral unshared data size.
    long ru_idrss;
    /// @brief Integral unshared stack size.
    long ru_isrss;
    /// @brief Soft page faults without `I/O`.
    long ru_minflt;
    /// @brief Hard page faults requiring `I/O`.
    long ru_majflt;
    /// @brief Number of swaps.
    long ru_nswap;
    /// @brief Block input operations.
    long ru_inblock;
    /// @brief Block output operations.
    long ru_oublock;
    /// @brief `IPC` messages sent.
    long ru_msgsnd;
    /// @brief `IPC` messages received.
    long ru_msgrcv;
    /// @brief Signals received.
    long ru_nsignals;
    /// @brief Voluntary context switches.
    long ru_nvcsw;
    /// @brief Involuntary context switches.
    long ru_nivcsw;
};

/// @brief Query soft and hard limits for `resource`.
/// @param resource Resource identifier (`RLIMIT_*`).
/// @param rlim Output `rlimit` structure.
/// @return Zero on success, or `-1`.
int getrlimit(int resource, struct rlimit* rlim);

/// @brief Set soft and hard limits for `resource`.
/// @param resource Resource identifier (`RLIMIT_*`).
/// @param rlim Input `rlimit` structure.
/// @return Zero on success, or `-1`.
int setrlimit(int resource, const struct rlimit* rlim);

/// @brief Query resource usage statistics for `who`.
/// @param who Usage target (`RUSAGE_SELF` or `RUSAGE_CHILDREN`).
/// @param usage Output `rusage` structure.
/// @return Zero on success, or `-1`.
int getrusage(int who, struct rusage* usage);

/// @brief Query scheduling priority for `which` and `who`.
/// @param which Selector kind (`PRIO_*`).
/// @param who Target identifier.
/// @return Priority value (`-20..19`), or `-1` on error.
int getpriority(int which, id_t who);

/// @brief Set scheduling priority for `which` and `who`.
/// @param which Selector kind (`PRIO_*`).
/// @param who Target identifier.
/// @param prio New priority value.
/// @return Zero on success, or `-1`.
int setpriority(int which, id_t who, int prio);

#ifdef __cplusplus
}
#endif

#endif
