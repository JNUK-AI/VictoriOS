#ifndef _VICTORIOS_SCHED_H
#define _VICTORIOS_SCHED_H

#include <stdint.h>
#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Standard time-sharing scheduling policy.
#define SCHED_OTHER 0
/// @brief First-in, first-out real-time scheduling policy.
#define SCHED_FIFO 1
/// @brief Round-robin real-time scheduling policy.
#define SCHED_RR 2

/// @brief Maximum `CPU` count represented in `cpu_set_t`.
#define CPU_SETSIZE 64

#ifndef SS_REPL_MAX
/// @brief Maximum sporadic-server replenishments (X/Open option, also in `signal.h`).
#define SS_REPL_MAX 32
#endif

/// @brief Scheduling priority parameter structure.
struct sched_param {
    /// @brief Scheduling priority level.
    int sched_priority;
    /// @brief Sporadic server low priority.
    int sched_ss_low_priority;
    /// @brief Sporadic server high priority.
    int sched_ss_high_priority;
    /// @brief Sporadic server replenishment period.
    struct timespec sched_ss_repl_period;
    /// @brief Sporadic server maximum replenishments.
    int sched_ss_max_repl;
    /// @brief Sporadic server initial budget.
    struct timespec sched_ss_init_budget;
};

/// @brief Bitmask of logical `CPU` cores for affinity calls.
typedef struct {
    /// @brief Raw 64-bit `CPU` mask storage.
    uint64_t __bits[1];
} cpu_set_t;

/// @brief Clear all `CPU` bits in `set`.
#define CPU_ZERO(set) ((void)((set)->__bits[0] = 0ULL))
/// @brief Enable `CPU` index `cpu` in `set`.
#define CPU_SET(cpu, set) ((void)((cpu) < CPU_SETSIZE ? ((set)->__bits[0] |= (1ULL << (cpu))) : 0ULL))
/// @brief Clear `CPU` index `cpu` in `set`.
#define CPU_CLR(cpu, set) ((void)((cpu) < CPU_SETSIZE ? ((set)->__bits[0] &= ~(1ULL << (cpu))) : 0ULL))
/// @brief Test whether `CPU` index `cpu` is set in `set`.
#define CPU_ISSET(cpu, set) ((cpu) < CPU_SETSIZE && (((set)->__bits[0] & (1ULL << (cpu))) != 0ULL))
/// @brief Return number of enabled `CPU` bits in `set`.
#define CPU_COUNT(set) (__builtin_popcountll((set)->__bits[0]))

/// @brief Yield processor to another runnable thread.
/// @return Zero on success, or `-1`.
int sched_yield(void);

/// @brief Set scheduling policy and parameters for a process.
/// @param pid Target process id, or zero for the calling process.
/// @param policy Scheduling policy (`SCHED_*`).
/// @param param Priority parameter.
/// @return Zero on success, or `-1`.
int sched_setscheduler(pid_t pid, int policy, const struct sched_param* param);

/// @brief Query scheduling policy for a process.
/// @param pid Target process id, or zero for the calling process.
/// @return Scheduling policy, or `-1`.
int sched_getscheduler(pid_t pid);

/// @brief Set scheduling parameters for a process.
/// @param pid Target process id, or zero for the calling process.
/// @param param Priority parameter.
/// @return Zero on success, or `-1`.
int sched_setparam(pid_t pid, const struct sched_param* param);

/// @brief Query scheduling parameters for a process.
/// @param pid Target process id, or zero for the calling process.
/// @param param Output priority parameter.
/// @return Zero on success, or `-1`.
int sched_getparam(pid_t pid, struct sched_param* param);
/// @brief Get the `SCHED_RR` scheduling quantum for a process.
/// @param pid Process id, or zero for the calling process.
/// @param tp Output time interval.
/// @return Zero on success, or `-1` with `errno` set.
int sched_rr_get_interval(pid_t pid, struct timespec* tp);

/// @brief Query `CPU` affinity mask for process `pid`.
/// @param pid Target process `PID`, or `0` for caller.
/// @param cpusetsize Byte size of `mask`.
/// @param mask Output `cpu_set_t` buffer.
/// @return Zero on success, or `-1`.
int sched_getaffinity(pid_t pid, size_t cpusetsize, cpu_set_t* mask);

/// @brief Update `CPU` affinity mask for process `pid`.
/// @param pid Target process `PID`, or `0` for caller.
/// @param cpusetsize Byte size of `mask`.
/// @param mask Input `cpu_set_t` mask.
/// @return Zero on success, or `-1`.
int sched_setaffinity(pid_t pid, size_t cpusetsize, const cpu_set_t* mask);

/// @brief Query maximum priority value for `policy`.
/// @param policy Scheduling policy (`SCHED_*`).
/// @return Maximum priority integer, or `-1`.
int sched_get_priority_max(int policy);

/// @brief Query minimum priority value for `policy`.
/// @param policy Scheduling policy (`SCHED_*`).
/// @return Minimum priority integer, or `-1`.
int sched_get_priority_min(int policy);

/// @brief Scheduling policy constants.
#define SCHED_SPORADIC 4

#ifndef _POSIX_SPORADIC_SERVER
/// @brief Sporadic server option is supported (mapped to round-robin semantics).
#define _POSIX_SPORADIC_SERVER 200809L
#endif
#ifndef _POSIX_THREAD_SPORADIC_SERVER
/// @brief Thread sporadic server option is supported.
#define _POSIX_THREAD_SPORADIC_SERVER 200809L
#endif
#define SCHED_BATCH 3

#ifdef __cplusplus
}
#endif

#endif
