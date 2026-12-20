#ifndef _VICTORIOS_SYS_WAIT_H
#define _VICTORIOS_SYS_WAIT_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Return immediately if no child has exited.
#define WNOHANG 1
/// @brief Also report stopped children.
#define WUNTRACED 2
/// @brief Also report continued children.
#define WCONTINUED 8

/// @brief Extract exit code from wait status.
#define WEXITSTATUS(s) (((s) & 0xff00) >> 8)
/// @brief Extract terminating signal number from wait status.
#define WTERMSIG(s) ((s) & 0x7f)
/// @brief Extract stopping signal number from wait status.
#define WSTOPSIG(s) WEXITSTATUS(s)
/// @brief Test whether child exited normally.
#define WIFEXITED(s) (WTERMSIG(s) == 0)
/// @brief True when a child continued after a job-control stop.
#define WIFCONTINUED(s) ((s) == 0xffff)
/// @brief Test whether child terminated due to a signal.
#define WIFSIGNALED(s) (((signed char)(((s) & 0x7f) + 1) >> 1) > 0)
/// @brief Test whether child is currently stopped.
#define WIFSTOPPED(s) (((s) & 0xff) == 0x7f)
/// @brief Test whether child produced a core dump.
#define WCOREDUMP(s) ((s) & 0x80)

#ifndef _SIGINFO_DEFINED
#include <signal.h>
#endif

/// @brief Process selector type for `waitid`.
typedef enum {
    /// @brief Match any child process.
    P_ALL = 0,
    /// @brief Match a specific child process ID.
    P_PID = 1,
    /// @brief Match any child in process group ID.
    P_PGID = 2
} idtype_t;

/// @brief Wait for any child process to change state.
/// @param status Optional output status pointer.
/// @return Reaped child process ID, or `-1`.
pid_t wait(int* status);

/// @brief Wait for child process `pid` to change state.
/// @param pid Target child `PID`, `-1`, `0`, or `-pgid`.
/// @param status Optional output status pointer.
/// @param options Wait options (`WNOHANG`, `WUNTRACED`).
/// @return Reaped child process ID, `0` under `WNOHANG`, or `-1`.
pid_t waitpid(pid_t pid, int* status, int options);

struct rusage;

/// @brief Wait for any child process and optionally collect resource usage.
/// @param status Optional output status pointer.
/// @param options Wait options.
/// @param rusage Optional resource usage output pointer.
/// @return Reaped child process ID, or `-1`.
pid_t wait3(int* status, int options, struct rusage* rusage);

/// @brief Wait for child `pid` and optionally collect resource usage.
/// @param pid Target child `PID` selector.
/// @param status Optional output status pointer.
/// @param options Wait options.
/// @param rusage Optional resource usage output pointer.
/// @return Reaped child process ID, or `-1`.
pid_t wait4(pid_t pid, int* status, int options, struct rusage* rusage);

/// @brief Wait for a child matching `idtype` and `id` and fill `infop`.
/// @param idtype Selector kind (`P_ALL`, `P_PID`, `P_PGID`).
/// @param id Process or group identifier.
/// @param infop Output signal info structure.
/// @param options Wait options.
/// @return Zero on success, or `-1`.
int waitid(idtype_t idtype, id_t id, siginfo_t* infop, int options);

/// @brief Wait status flag constants.
#define WEXITED 0x04
#define WSTOPPED 0x80
#define WNOWAIT 0x01000000

#ifdef __cplusplus
}
#endif

#endif
