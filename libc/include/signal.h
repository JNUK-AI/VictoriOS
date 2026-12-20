#ifndef _VICTORIOS_SIGNAL_H
#define _VICTORIOS_SIGNAL_H

#include <features.h>
#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Atomic integer type safe inside asynchronous signal handlers.
typedef volatile int sig_atomic_t;

/// @brief Bitmask type storing blocked or pending signals.
typedef unsigned long sigset_t;

/// @brief Hangup signal.
#define SIGHUP 1
/// @brief Interactive interrupt signal.
#define SIGINT 2
/// @brief Quit signal.
#define SIGQUIT 3
/// @brief Illegal instruction signal.
#define SIGILL 4
/// @brief Trace or breakpoint trap signal.
#define SIGTRAP 5
/// @brief Abort signal.
#define SIGABRT 6
/// @brief Bus error signal.
#define SIGBUS 7
/// @brief Floating-point exception signal.
#define SIGFPE 8
/// @brief Unblockable kill signal.
#define SIGKILL 9
/// @brief User-defined signal 1.
#define SIGUSR1 10
/// @brief Segmentation violation signal.
#define SIGSEGV 11
/// @brief User-defined signal 2.
#define SIGUSR2 12
/// @brief Broken pipe write signal.
#define SIGPIPE 13
/// @brief Alarm clock timer signal.
#define SIGALRM 14
/// @brief Termination request signal.
#define SIGTERM 15
/// @brief Child status change signal.
#define SIGCHLD 17
/// @brief Continue stopped process signal.
#define SIGCONT 18
/// @brief Unblockable stop signal.
#define SIGSTOP 19
/// @brief Terminal stop signal.
#define SIGTSTP 20
/// @brief Background terminal read signal.
#define SIGTTIN 21
/// @brief Background terminal write signal.
#define SIGTTOU 22
/// @brief Urgent socket condition signal.
#define SIGURG 23
/// @brief CPU time limit exceeded signal.
#define SIGXCPU 24
/// @brief File size limit exceeded signal.
#define SIGXFSZ 25
/// @brief Virtual interval timer signal.
#define SIGVTALRM 26
/// @brief Profiling timer signal.
#define SIGPROF 27
/// @brief Terminal window resize signal.
#define SIGWINCH 28
/// @brief Asynchronous input-output signal.
#define SIGIO 29
/// @brief Pollable event signal alias for `SIGIO`.
#define SIGPOLL SIGIO
/// @brief Power failure restart signal.
#define SIGPWR 30
/// @brief Invalid system call signal.
#define SIGSYS 31
/// @brief First real-time signal number (signals `32..33` reserved internally).
#define SIGRTMIN 34
/// @brief Last real-time signal number.
#define SIGRTMAX 64
/// @brief Total signal number upper bound.
#define NSIG 65

/// @brief Signal handler function pointer type (`sighandler_t`).
typedef void (*sighandler_t)(int);

/// @brief Default signal disposition handler sentinel.
#define SIG_DFL ((void (*)(int))0)
/// @brief Ignore signal disposition handler sentinel.
#define SIG_IGN ((void (*)(int))1)
/// @brief Error return sentinel from `signal()`.
#define SIG_ERR ((void (*)(int)) - 1)
/// @brief Special `sigset()` disposition that holds the signal blocked.
#define SIG_HOLD ((void (*)(int))2)

/// @brief Signal sent by `kill()` (`si_code`).
#define SI_USER 0
/// @brief Signal sent by `sigqueue()` (`si_code`).
#define SI_QUEUE (-1)
/// @brief Signal from an expired POSIX timer (`si_code`).
#define SI_TIMER (-2)
/// @brief Signal from completed asynchronous `IO` (`si_code`).
#define SI_ASYNCIO (-4)
/// @brief Signal from a message arriving on a `mq` (`si_code`).
#define SI_MESGQ (-3)
/// @brief Signal sent by `tkill()`/`tgkill()` (`si_code`).
#define SI_TKILL (-6)

/// @brief Illegal opcode (`si_code` for `SIGILL`).
#define ILL_ILLOPC 1
/// @brief Illegal operand (`si_code` for `SIGILL`).
#define ILL_ILLOPN 2
/// @brief Illegal addressing mode (`si_code` for `SIGILL`).
#define ILL_ILLADR 3
/// @brief Illegal trap (`si_code` for `SIGILL`).
#define ILL_ILLTRP 4
/// @brief Privileged opcode (`si_code` for `SIGILL`).
#define ILL_PRVOPC 5
/// @brief Privileged register (`si_code` for `SIGILL`).
#define ILL_PRVREG 6
/// @brief Coprocessor error (`si_code` for `SIGILL`).
#define ILL_COPROC 7
/// @brief Internal stack error (`si_code` for `SIGILL`).
#define ILL_BADSTK 8

/// @brief Integer divide by zero (`si_code` for `SIGFPE`).
#define FPE_INTDIV 1
/// @brief Integer overflow (`si_code` for `SIGFPE`).
#define FPE_INTOVF 2
/// @brief Floating-point divide by zero (`si_code` for `SIGFPE`).
#define FPE_FLTDIV 3
/// @brief Floating-point overflow (`si_code` for `SIGFPE`).
#define FPE_FLTOVF 4
/// @brief Floating-point underflow (`si_code` for `SIGFPE`).
#define FPE_FLTUND 5
/// @brief Floating-point inexact result (`si_code` for `SIGFPE`).
#define FPE_FLTRES 6
/// @brief Invalid floating-point operation (`si_code` for `SIGFPE`).
#define FPE_FLTINV 7
/// @brief Subscript out of range (`si_code` for `SIGFPE`).
#define FPE_FLTSUB 8

/// @brief Address not mapped to object (`si_code` for `SIGSEGV`).
#define SEGV_MAPERR 1
/// @brief Invalid permissions for mapped object (`si_code` for `SIGSEGV`).
#define SEGV_ACCERR 2

/// @brief Invalid address alignment (`si_code` for `SIGBUS`).
#define BUS_ADRALN 1
/// @brief Nonexistent physical address (`si_code` for `SIGBUS`).
#define BUS_ADRERR 2
/// @brief Object-specific hardware error (`si_code` for `SIGBUS`).
#define BUS_OBJERR 3

/// @brief Process breakpoint (`si_code` for `SIGTRAP`).
#define TRAP_BRKPT 1
/// @brief Process trace trap (`si_code` for `SIGTRAP`).
#define TRAP_TRACE 2

/// @brief Maximum sporadic-server replenishments (X/Open option).
#define SS_REPL_MAX 32

/// @brief Do not turn stopped children into zombies.
#define SA_NOCLDSTOP 1
/// @brief Do not wait on child processes.
#define SA_NOCLDWAIT 2
/// @brief Pass `siginfo_t` and context pointers to `sa_sigaction`.
#define SA_SIGINFO 4
/// @brief Execute handler on alternate signal stack.
#define SA_ONSTACK 0x08000000
/// @brief Restart interrupted syscalls where supported.
#define SA_RESTART 0x10000000
/// @brief Do not mask the delivered signal during handler execution.
#define SA_NODEFER 0x40000000
/// @brief Reset disposition to `SIG_DFL` upon entry.
#define SA_RESETHAND 0x80000000
/// @brief Use `sa_restorer` signal trampoline.
#define SA_RESTORER 0x04000000

/// @brief Child exited normally (`si_code` for `SIGCHLD`).
#define CLD_EXITED 1
/// @brief Child was killed by a signal (`si_code` for `SIGCHLD`).
#define CLD_KILLED 2
/// @brief Child dumped core (`si_code` for `SIGCHLD`).
#define CLD_DUMPED 3
/// @brief Child was trapped (`si_code` for `SIGCHLD`).
#define CLD_TRAPPED 4
/// @brief Child was stopped (`si_code` for `SIGCHLD`).
#define CLD_STOPPED 5
/// @brief Child was continued (`si_code` for `SIGCHLD`).
#define CLD_CONTINUED 6

/// @brief Add signals to the blocked mask.
#define SIG_BLOCK 0
/// @brief Remove signals from the blocked mask.
#define SIG_UNBLOCK 1
/// @brief Replace the blocked signal mask.
#define SIG_SETMASK 2

/// @brief Signal payload value union for `sigqueue`.
union sigval {
    /// @brief Integer payload value.
    int sival_int;
    /// @brief Pointer payload value.
    void* sival_ptr;
};

/// @brief Signal metadata passed to `SA_SIGINFO` handlers and `sigtimedwait`.
typedef struct {
    /// @brief Signal number delivered.
    int si_signo;
    /// @brief Errno value associated with the signal.
    int si_errno;
    /// @brief Signal cause code.
    int si_code;
    /// @brief Alignment padding before sender process identifier.
    int __si_pad0;
    /// @brief Sending process identifier.
    pid_t si_pid;
    /// @brief Sending real user identifier.
    uid_t si_uid;
    /// @brief Queued signal value payload or faulting address.
    union {
        /// @brief Queued signal value payload.
        union sigval si_value;
        /// @brief Faulting instruction or memory address.
        void* si_addr;
    };
    /// @brief Exit status or signal for `SIGCHLD`.
    int si_status;
    /// @brief Reserved padding to match 128-byte kernel `siginfo_t` buffer.
    unsigned char __si_pad[92];
} siginfo_t;

/// @brief Alternate signal stack descriptor.
typedef struct {
    /// @brief Base address of the alternate stack buffer.
    void* ss_sp;
    /// @brief Stack status flags (`SS_DISABLE`, `SS_ONSTACK`).
    int ss_flags;
    /// @brief Byte size of the alternate stack buffer.
    size_t ss_size;
} stack_t;

/// @brief Saved machine register context for signal handlers.
typedef struct {
    /// @brief General-purpose `x86_64` register slots.
    unsigned long gregs[23];
} mcontext_t;

/// @brief User-space execution context passed to `SA_SIGINFO` handlers.
typedef struct ucontext {
    /// @brief Pointer to the resumed context, or `NULL`.
    struct ucontext* uc_link;
    /// @brief Signal mask blocked when this context is active.
    sigset_t uc_sigmask;
    /// @brief Stack descriptor used by this context.
    stack_t uc_stack;
    /// @brief Machine-specific saved register state.
    mcontext_t uc_mcontext;
} ucontext_t;

/// @brief Signal disposition specification for `sigaction`.
struct sigaction {
    /// @brief Union holding standard or extended handler pointer.
    union {
        /// @brief Standard one-argument signal handler.
        void (*sa_handler)(int);
        /// @brief Extended three-argument `SA_SIGINFO` handler.
        void (*sa_sigaction)(int, siginfo_t*, void*);
    };
    /// @brief Additional signals blocked while handler runs.
    sigset_t sa_mask;
    /// @brief Action flags (`SA_*`).
    int sa_flags;
    /// @brief Signal trampoline restorer address.
    void (*sa_restorer)(void);
};

/// @brief Alternate stack active flag.
#define SS_ONSTACK 1
/// @brief Alternate stack disabled flag.
#define SS_DISABLE 2
/// @brief Minimum alternate signal stack size.
#define MINSIGSTKSZ 2048
/// @brief Recommended alternate signal stack size.
#define SIGSTKSZ 8192

struct timespec;

/// @brief Send signal `sig` to process or process group `pid`.
/// @param pid Target process or group identifier.
/// @param sig Signal number (`0` to check existence).
/// @return Zero on success, or `-1`.
int kill(pid_t pid, int sig);

/// @brief Send signal `sig` to process group `pgrp`.
/// @param pgrp Target process group ID.
/// @param sig Signal number.
/// @return Zero on success, or `-1`.
int killpg(pid_t pgrp, int sig);

/// @brief Send signal `sig` to the calling thread.
/// @param sig Signal number.
/// @return Zero on success, or non-zero on error.
int raise(int sig);

/// @brief Inspect or modify signal disposition for `signum`.
/// @param signum Signal number.
/// @param act Optional new disposition, or `NULL`.
/// @param oldact Optional previous disposition output, or `NULL`.
/// @return Zero on success, or `-1`.
int sigaction(int signum, const struct sigaction* act, struct sigaction* oldact);

/// @brief Install simple signal handler `handler` for `signum`.
/// @param signum Signal number.
/// @param handler Signal handler function or `SIG_DFL`/`SIG_IGN`.
/// @return Previous handler, or `SIG_ERR` on error.
void (*signal(int signum, void (*handler)(int)))(int);

/// @brief Inspect or update blocked signal mask.
/// @param how Mask operation (`SIG_BLOCK`, `SIG_UNBLOCK`, `SIG_SETMASK`).
/// @param set Optional input mask, or `NULL`.
/// @param oldset Optional previous mask output, or `NULL`.
/// @return Zero on success, or `-1`.
int sigprocmask(int how, const sigset_t* set, sigset_t* oldset);

/// @brief Replace signal mask and sleep until an unblocked signal arrives.
/// @param mask Temporary signal mask.
/// @return Always `-1` with `errno = EINTR`.
int sigsuspend(const sigset_t* mask);

/// @brief Query pending blocked signals for the calling thread.
/// @param set Output signal mask.
/// @return Zero on success, or `-1`.
int sigpending(sigset_t* set);

/// @brief Inspect or install alternate signal stack.
/// @param ss Optional new stack descriptor.
/// @param old_ss Optional previous stack descriptor output.
/// @return Zero on success, or `-1`.
int sigaltstack(const stack_t* ss, stack_t* old_ss);

/// @brief Wait up to `timeout` for a signal in `set`.
/// @param set Target signal mask.
/// @param info Optional signal metadata output.
/// @param timeout Optional relative timeout, or `NULL`.
/// @return Signal number on success, or `-1`.
int sigtimedwait(const sigset_t* set, siginfo_t* info, const struct timespec* timeout);

/// @brief Synchronously wait for a signal in `set`.
/// @param set Target signal mask.
/// @param sig Output signal number.
/// @return Zero on success, or an `errno` code.
int sigwait(const sigset_t* set, int* sig);

/// @brief Synchronously wait for a signal in `set` and report metadata.
/// @param set Target signal mask.
/// @param info Signal metadata output.
/// @return Signal number on success, or `-1`.
int sigwaitinfo(const sigset_t* set, siginfo_t* info);

/// @brief Queue signal `sig` with payload `value` to process `pid`.
/// @param pid Target process ID.
/// @param sig Signal number.
/// @param value Queued signal payload.
/// @return Zero on success, or `-1`.
int sigqueue(pid_t pid, int sig, const union sigval value);

/// @brief Clear all signals from `set`.
/// @param set Target signal mask.
/// @return Zero on success, or `-1`.
int sigemptyset(sigset_t* set);

/// @brief Add all signals to `set`.
/// @param set Target signal mask.
/// @return Zero on success, or `-1`.
int sigfillset(sigset_t* set);

/// @brief Add `signum` to `set`.
/// @param set Target signal mask.
/// @param signum Signal number.
/// @return Zero on success, or `-1`.
int sigaddset(sigset_t* set, int signum);

/// @brief Remove `signum` from `set`.
/// @param set Target signal mask.
/// @param signum Signal number.
/// @return Zero on success, or `-1`.
int sigdelset(sigset_t* set, int signum);

/// @brief Test whether `signum` is a member of `set`.
/// @param set Signal mask.
/// @param signum Signal number.
/// @return `1` if present, `0` if absent, or `-1` on error.
int sigismember(const sigset_t* set, int signum);

/// @brief Test whether `set` contains zero signals.
/// @param set Signal mask.
/// @return `1` if empty, `0` if non-empty, or `-1` on error.
int sigisemptyset(const sigset_t* set);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Add `signum` to the current signal mask (Single UNIX Specification `sighold`).
int sighold(int signum);
/// @brief Remove `signum` from the current signal mask (Single UNIX Specification `sigrelse`).
int sigrelse(int signum);
#endif
/// @brief Set the disposition of `signum` to `SIG_IGN` (Single UNIX Specification `sigignore`).
int sigignore(int signum);
#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Set the disposition of `signum` (Single UNIX Specification `sigset`).
void (*sigset(int signum, void (*disp)(int)))(int);
#endif
/// @brief Wait for a signal (Single UNIX Specification `sigpause`).
int sigpause(int signum);

/// @brief Deliver signal notification when event triggers.
#define SIGEV_SIGNAL 0
/// @brief Suppress asynchronous event notification.
#define SIGEV_NONE 1
/// @brief Deliver notification by invoking thread function.
#define SIGEV_THREAD 2

/// @brief Asynchronous notification specification for POSIX timers.
struct sigevent {
    /// @brief Notification mechanism (`SIGEV_*`).
    int sigev_notify;
    /// @brief Signal number for `SIGEV_SIGNAL`.
    int sigev_signo;
    /// @brief Data value passed with signal notification.
    union sigval sigev_value;
    /// @brief Thread callback for `SIGEV_THREAD`.
    void (*sigev_notify_function)(union sigval);
    /// @brief Optional thread attributes pointer.
    pthread_attr_t* sigev_notify_attributes;
};

/// @brief Maximum buffer size required by `sig2str`.
#define SIG2STR_MAX 32

/// @brief Convert signal number `signum` to its name without `"SIG"` prefix.
/// @param signum Signal number.
/// @param str Destination buffer of size `SIG2STR_MAX`.
/// @return Zero on success, or `-1` on invalid input.
int sig2str(int signum, char* str);

/// @brief Convert signal name `str` (without `"SIG"` prefix) to its signal number.
/// @param str Input signal name string.
/// @param pnum Output signal number pointer.
/// @return Zero on success, or `-1` on unknown name.
int str2sig(const char* str, int* pnum);

/// @brief Print a signal description for `sig` to `stderr`.
/// @param sig Signal number.
/// @param s Optional prefix message, or `NULL`.
void psignal(int sig, const char* s);

/// @brief Print a signal description for `pinfo` to `stderr`.
/// @param pinfo Signal information pointer, or `NULL`.
/// @param s Optional prefix message, or `NULL`.
void psiginfo(const siginfo_t* pinfo, const char* s);

/// @brief Allow or forbid signals to interrupt system calls.
/// @param sig Signal number.
/// @param flag Non-zero to interrupt calls, or zero to restart them.
/// @return Zero on success, or `-1` on error.
int siginterrupt(int sig, int flag);

/// @brief Update the blocked signal mask for the calling thread.
/// @param how `SIG_BLOCK`, `SIG_UNBLOCK`, or `SIG_SETMASK`.
/// @param set New signal set, or `NULL`.
/// @param oldset Output previous signal set, or `NULL`.
/// @return Zero on success, or positive error number.
int pthread_sigmask(int how, const sigset_t* set, sigset_t* oldset);

/// @brief Send signal `sig` to `thread`.
/// @param thread Target thread handle.
/// @param sig Signal number (`0` to validate).
/// @return Zero on success, or positive error number.
int pthread_kill(pthread_t thread, int sig);

#ifdef __cplusplus
}
#endif

#endif
