#include "../ipc/IpcClient.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/libc/TimeAndPath.hpp"

#include <errno.h>
#include <setjmp.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace victorios::libc {
/// @brief Re-arm POSIX timers after a signal delivery (defined in `TimeSysv.cpp`).
void timerSignalHook(int sig) noexcept;
} // namespace victorios::libc

#pragma GCC visibility push(hidden)
/// @brief Internal signal helper declarations shared across signal translation units.
namespace victorios::libc::sig_internal {

/// @brief Convert a POSIX signal set pointer into a 64-bit kernel mask.
uint64_t sigsetToMask(const sigset_t* set) noexcept;
/// @brief Convert a 64-bit kernel mask into a POSIX signal set.
void maskToSigset(uint64_t mask, sigset_t* out) noexcept;
/// @brief Convert a relative timespec duration into kernel timer ticks.
uint64_t timespecToTicks(const struct timespec* ts, bool& valid) noexcept;

} // namespace victorios::libc::sig_internal
#pragma GCC visibility pop

using namespace victorios::libc::sig_internal;

/// @brief Wait up to `timeout` for a signal in `set`.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigtimedwait(const sigset_t* set, siginfo_t* info, const struct timespec* timeout)
{
    if (set == nullptr) {
        errno = EINVAL;
        return -1;
    }
    bool valid = true;
    // A null timeout waits indefinitely; the kernel treats tick count 0 as EAGAIN.
    const uint64_t ticks = timeout != nullptr ? timespecToTicks(timeout, valid) : UINT64_MAX;
    if (!valid) {
        errno = EINVAL;
        return -1;
    }
    uint64_t waitMask = sigsetToMask(set);
    siginfo_t localInfo {};
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SigTimedWait), __builtin_bit_cast(uint64_t, &waitMask),
        __builtin_bit_cast(uint64_t, info != nullptr ? info : &localInfo), ticks);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Synchronously wait for a signal in `set`.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigwait(const sigset_t* set, int* sig)
{
    if (set == nullptr || sig == nullptr) {
        return EINVAL;
    }
    siginfo_t info {};
    const int rc = sigtimedwait(set, &info, nullptr);
    if (rc < 0)
        return errno;
    *sig = rc;
    return 0;
}

/// @brief Synchronously wait for a signal in `set` and report metadata.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigwaitinfo(const sigset_t* set, siginfo_t* info)
{
    if (set == nullptr) {
        errno = EINVAL;
        return -1;
    }
    return sigtimedwait(set, info, nullptr);
}

/// @brief Queue signal `sig` with payload `value` to process `pid`.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigqueue(pid_t pid, int sig, const union sigval value)
{
    // Route through posix.elf so the target pid is resolved to a kernel
    // thread and kill()-style permission checks apply.
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SigQueueVal,
        static_cast<uint64_t>(static_cast<int64_t>(pid)), static_cast<uint64_t>(static_cast<int64_t>(sig)),
        __builtin_bit_cast(uint64_t, value.sival_ptr), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Suspend calling thread until a signal arrives.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int pause(void)
{
    sigset_t cur {};
    if (sigprocmask(SIG_BLOCK, nullptr, &cur) != 0)
        return -1;
    return sigsuspend(&cur);
}

/// @brief Clear all signals from `set`.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigemptyset(sigset_t* set)
{
    if (set == nullptr) {
        errno = EINVAL;
        return -1;
    }
    *set = 0UL;
    return 0;
}

/// @brief Add all signals to `set`.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigfillset(sigset_t* set)
{
    if (set == nullptr) {
        errno = EINVAL;
        return -1;
    }
    // POSIX: sigfillset adds every valid signal, including SIGKILL/SIGSTOP
    // (they can be members of a set; only blocking/catching them is barred).
    *set = 0ULL;
    for (int sig = 1; sig <= 64; ++sig)
        *set |= static_cast<sigset_t>(victorios::libc::sigMaskBit(sig));
    return 0;
}

/// @brief Add `signum` to `set`.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigaddset(sigset_t* set, int signum)
{
    const uint64_t bit = victorios::libc::sigMaskBit(signum);
    // Reject invalid signal numbers and internal reserved RT signals (32..33).
    if (set == nullptr || bit == 0ULL || (signum >= 32 && signum < SIGRTMIN)) {
        errno = EINVAL;
        return -1;
    }
    *set |= static_cast<sigset_t>(bit);
    return 0;
}

/// @brief Remove `signum` from `set`.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigdelset(sigset_t* set, int signum)
{
    const uint64_t bit = victorios::libc::sigMaskBit(signum);
    if (set == nullptr || bit == 0ULL || (signum >= 32 && signum < SIGRTMIN)) {
        errno = EINVAL;
        return -1;
    }
    *set &= ~static_cast<sigset_t>(bit);
    return 0;
}

/// @brief Test whether `signum` is a member of `set`.
/// @satisfies POSIX-2024-SIG-001-03
extern "C" int sigismember(const sigset_t* set, int signum)
{
    const uint64_t bit = victorios::libc::sigMaskBit(signum);
    if (set == nullptr || bit == 0ULL || (signum >= 32 && signum < SIGRTMIN)) {
        errno = EINVAL;
        return -1;
    }
    return (*set & static_cast<sigset_t>(bit)) != 0UL ? 1 : 0;
}

/// @brief Test whether `set` contains zero signals.
/// @satisfies POSIX-2024-SIG-001-12
extern "C" int sigisemptyset(const sigset_t* set)
{
    if (set == nullptr) {
        errno = EINVAL;
        return -1;
    }
    return *set == 0UL ? 1 : 0;
}

/// @brief Add `signum` to the current signal mask (Single UNIX Specification `sighold`).
/// @satisfies POSIX-2024-SIG-001-12
extern "C" int sighold(int signum)
{
    if (victorios::libc::sigMaskBit(signum) == 0ULL) {
        errno = EINVAL;
        return -1;
    }
    sigset_t set {};
    sigemptyset(&set);
    sigaddset(&set, signum);
    return sigprocmask(SIG_BLOCK, &set, nullptr);
}

/// @brief Remove `signum` from the current signal mask (Single UNIX Specification `sigrelse`).
/// @satisfies POSIX-2024-SIG-001-12
extern "C" int sigrelse(int signum)
{
    if (victorios::libc::sigMaskBit(signum) == 0ULL) {
        errno = EINVAL;
        return -1;
    }
    sigset_t set {};
    sigemptyset(&set);
    sigaddset(&set, signum);
    return sigprocmask(SIG_UNBLOCK, &set, nullptr);
}

/// @brief Set the disposition of `signum` to `SIG_IGN` (Single UNIX Specification `sigignore`).
/// @satisfies POSIX-2024-SIG-001-12
extern "C" int sigignore(int signum)
{
    struct sigaction sa {};
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    return sigaction(signum, &sa, nullptr);
}

/// @brief Set the disposition of `signum` (Single UNIX Specification `sigset`).
extern "C" void (*sigset(int signum, void (*disp)(int)))(int)
{
    // SVR4/POSIX sigset semantics: SIG_HOLD blocks the signal instead of
    // installing a handler; any other disposition also releases the signal.
    static uint64_t heldMask = 0ULL;
    const uint64_t bit       = victorios::libc::sigMaskBit(signum);
    if (bit == 0ULL) {
        errno = EINVAL;
        return SIG_ERR;
    }
    struct sigaction old {};
    if (sigaction(signum, nullptr, &old) != 0)
        return SIG_ERR;
    if (disp == SIG_HOLD) {
        sigset_t set {};
        sigemptyset(&set);
        sigaddset(&set, signum);
        if (sigprocmask(SIG_BLOCK, &set, nullptr) != 0)
            return SIG_ERR;
        // A signal counts as held when it was held by sigset or is blocked.
        sigset_t cur {};
        (void)sigprocmask(SIG_BLOCK, nullptr, &cur);
        const bool wasHeld = (heldMask & bit) != 0ULL || sigismember(&cur, signum) == 1;
        void (*prev)(int)  = wasHeld ? SIG_HOLD : old.sa_handler;
        heldMask |= bit;
        return prev;
    }
    struct sigaction sa {};
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = disp;
    sa.sa_flags   = 0;
    if (sigaction(signum, &sa, &old) != 0)
        return SIG_ERR;
    sigset_t set {};
    sigemptyset(&set);
    sigaddset(&set, signum);
    (void)sigprocmask(SIG_UNBLOCK, &set, nullptr);
    heldMask &= ~bit;
    return old.sa_handler;
}

/// @brief Wait for a signal (Single UNIX Specification `sigpause`).
/// @satisfies POSIX-2024-SIG-001-12
extern "C" int sigpause(int signum)
{
    // POSIX: remove signum from the signal mask, suspend until a signal is
    // caught, then restore the previous mask and return -1/EINTR.
    sigset_t cur {};
    if (sigprocmask(SIG_BLOCK, nullptr, &cur) != 0)
        return -1;
    if (sigdelset(&cur, signum) != 0)
        return -1;
    sigset_t old {};
    if (sigprocmask(SIG_SETMASK, &cur, &old) != 0)
        return -1;
    (void)pause();
    (void)sigprocmask(SIG_SETMASK, &old, nullptr);
    errno = EINTR;
    return -1;
}

/// @brief Convert signal number `signum` to its name without `"SIG"` prefix.
/// @satisfies POSIX-2024-SIG-001-12
extern "C" int sig2str(int signum, char* str)
{
    return victorios::libc::sig2strCore(signum, str, SIG2STR_MAX);
}

/// @brief Convert signal name `str` (without `"SIG"` prefix) to its signal number.
/// @satisfies POSIX-2024-SIG-001-12
extern "C" int str2sig(const char* str, int* pnum)
{
    if (pnum == nullptr)
        return -1;
    return victorios::libc::str2sigCore(str, *pnum);
}

/// @brief Print a signal description for `sig` to `stderr`.
/// @satisfies POSIX-2024-SIG-001-12
extern "C" void psignal(int sig, const char* s)
{
    if (s != nullptr && s[0] != '\0') {
        (void)write(STDERR_FILENO, s, strlen(s));
        (void)write(STDERR_FILENO, ": ", 2U);
    }
    char name[SIG2STR_MAX] {};
    if (sig2str(sig, name) == 0) {
        (void)write(STDERR_FILENO, "SIG", 3U);
        (void)write(STDERR_FILENO, name, strlen(name));
    } else {
        (void)write(STDERR_FILENO, "Unknown signal", 14U);
    }
    (void)write(STDERR_FILENO, "\n", 1U);
}

/// @brief Print a signal description for `pinfo` to `stderr`.
/// @satisfies POSIX-2024-SIG-001-12
extern "C" void psiginfo(const siginfo_t* pinfo, const char* s)
{
    psignal(pinfo != nullptr ? pinfo->si_signo : 0, s);
}

/// @brief Allow or forbid signals to interrupt system calls.
/// @satisfies POSIX-2024-SIG-001-12
extern "C" int siginterrupt(int sig, int flag)
{
    struct sigaction act {};
    if (sigaction(sig, nullptr, &act) != 0)
        return -1;
    if (flag != 0)
        act.sa_flags &= ~SA_RESTART;
    else
        act.sa_flags |= SA_RESTART;
    return sigaction(sig, &act, nullptr);
}
