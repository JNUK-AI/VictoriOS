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

extern "C" {

/// @brief Signal trampoline assembly helper defined in `sigrestorer.S`.
void __victorios_sigrestorer(void);

/// @brief Shared flag tracking whether `SIGCHLD` disposition is `SIG_IGN`.
int __victorios_sigchld_ignored = 0;

/// @brief Per-signal assembly thunks defined in `sigrestorer.S`.
void __victorios_sig_thunk_1(void);
/// @brief Assembly signal thunk 2.
void __victorios_sig_thunk_2(void);
/// @brief Assembly signal thunk 3.
void __victorios_sig_thunk_3(void);
/// @brief Assembly signal thunk 4.
void __victorios_sig_thunk_4(void);
/// @brief Assembly signal thunk 5.
void __victorios_sig_thunk_5(void);
/// @brief Assembly signal thunk 6.
void __victorios_sig_thunk_6(void);
/// @brief Assembly signal thunk 7.
void __victorios_sig_thunk_7(void);
/// @brief Assembly signal thunk 8.
void __victorios_sig_thunk_8(void);
/// @brief Assembly signal thunk 9.
void __victorios_sig_thunk_9(void);
/// @brief Assembly signal thunk 10.
void __victorios_sig_thunk_10(void);
/// @brief Assembly signal thunk 11.
void __victorios_sig_thunk_11(void);
/// @brief Assembly signal thunk 12.
void __victorios_sig_thunk_12(void);
/// @brief Assembly signal thunk 13.
void __victorios_sig_thunk_13(void);
/// @brief Assembly signal thunk 14.
void __victorios_sig_thunk_14(void);
/// @brief Assembly signal thunk 15.
void __victorios_sig_thunk_15(void);
/// @brief Assembly signal thunk 16.
void __victorios_sig_thunk_16(void);
/// @brief Assembly signal thunk 17.
void __victorios_sig_thunk_17(void);
/// @brief Assembly signal thunk 18.
void __victorios_sig_thunk_18(void);
/// @brief Assembly signal thunk 19.
void __victorios_sig_thunk_19(void);
/// @brief Assembly signal thunk 20.
void __victorios_sig_thunk_20(void);
/// @brief Assembly signal thunk 21.
void __victorios_sig_thunk_21(void);
/// @brief Assembly signal thunk 22.
void __victorios_sig_thunk_22(void);
/// @brief Assembly signal thunk 23.
void __victorios_sig_thunk_23(void);
/// @brief Assembly signal thunk 24.
void __victorios_sig_thunk_24(void);
/// @brief Assembly signal thunk 25.
void __victorios_sig_thunk_25(void);
/// @brief Assembly signal thunk 26.
void __victorios_sig_thunk_26(void);
/// @brief Assembly signal thunk 27.
void __victorios_sig_thunk_27(void);
/// @brief Assembly signal thunk 28.
void __victorios_sig_thunk_28(void);
/// @brief Assembly signal thunk 29.
void __victorios_sig_thunk_29(void);
/// @brief Assembly signal thunk 30.
void __victorios_sig_thunk_30(void);
/// @brief Assembly signal thunk 31.
void __victorios_sig_thunk_31(void);
/// @brief Assembly signal thunk 32.
void __victorios_sig_thunk_32(void);
/// @brief Assembly signal thunk 33.
void __victorios_sig_thunk_33(void);
/// @brief Assembly signal thunk 34.
void __victorios_sig_thunk_34(void);
/// @brief Assembly signal thunk 35.
void __victorios_sig_thunk_35(void);
/// @brief Assembly signal thunk 36.
void __victorios_sig_thunk_36(void);
/// @brief Assembly signal thunk 37.
void __victorios_sig_thunk_37(void);
/// @brief Assembly signal thunk 38.
void __victorios_sig_thunk_38(void);
/// @brief Assembly signal thunk 39.
void __victorios_sig_thunk_39(void);
/// @brief Assembly signal thunk 40.
void __victorios_sig_thunk_40(void);
/// @brief Assembly signal thunk 41.
void __victorios_sig_thunk_41(void);
/// @brief Assembly signal thunk 42.
void __victorios_sig_thunk_42(void);
/// @brief Assembly signal thunk 43.
void __victorios_sig_thunk_43(void);
/// @brief Assembly signal thunk 44.
void __victorios_sig_thunk_44(void);
/// @brief Assembly signal thunk 45.
void __victorios_sig_thunk_45(void);
/// @brief Assembly signal thunk 46.
void __victorios_sig_thunk_46(void);
/// @brief Assembly signal thunk 47.
void __victorios_sig_thunk_47(void);
/// @brief Assembly signal thunk 48.
void __victorios_sig_thunk_48(void);
/// @brief Assembly signal thunk 49.
void __victorios_sig_thunk_49(void);
/// @brief Assembly signal thunk 50.
void __victorios_sig_thunk_50(void);
/// @brief Assembly signal thunk 51.
void __victorios_sig_thunk_51(void);
/// @brief Assembly signal thunk 52.
void __victorios_sig_thunk_52(void);
/// @brief Assembly signal thunk 53.
void __victorios_sig_thunk_53(void);
/// @brief Assembly signal thunk 54.
void __victorios_sig_thunk_54(void);
/// @brief Assembly signal thunk 55.
void __victorios_sig_thunk_55(void);
/// @brief Assembly signal thunk 56.
void __victorios_sig_thunk_56(void);
/// @brief Assembly signal thunk 57.
void __victorios_sig_thunk_57(void);
/// @brief Assembly signal thunk 58.
void __victorios_sig_thunk_58(void);
/// @brief Assembly signal thunk 59.
void __victorios_sig_thunk_59(void);
/// @brief Assembly signal thunk 60.
void __victorios_sig_thunk_60(void);
/// @brief Assembly signal thunk 61.
void __victorios_sig_thunk_61(void);
/// @brief Assembly signal thunk 62.
void __victorios_sig_thunk_62(void);
/// @brief Assembly signal thunk 63.
void __victorios_sig_thunk_63(void);
/// @brief Assembly signal thunk 64.
void __victorios_sig_thunk_64(void);

} // extern "C"

namespace victorios::libc {

/// @brief Bitmask of delivered signals, updated by `__victorios_sig_trampoline`.
volatile uint64_t sigDeliveredMask = 0ULL;
/// @brief Per-signal delivery counters indexed by signal number (see `SignalOps.hpp`).
volatile uint64_t sigDeliveredCounts[65] { };

} // namespace victorios::libc

namespace {

/// @brief Stored user signal disposition for one signal number.
struct SigSlot {
    /// @brief User handler address, `SIG_DFL` (`0`), or `SIG_IGN` (`1`).
    uint64_t fn;
    /// @brief Original `sa_flags` including `SA_SIGINFO`.
    uint32_t flags;
    /// @brief Original `sa_mask` as a 64-bit kernel mask.
    uint64_t mask;
};

/// @brief User dispositions indexed by signal number `[1, 64]`.
SigSlot g_sigSlots[65] { };

/// @brief Assembly thunk addresses indexed by signal number `[1, 64]`.
void (*const g_sigThunks[65])(void) = {
    nullptr,
    &__victorios_sig_thunk_1,
    &__victorios_sig_thunk_2,
    &__victorios_sig_thunk_3,
    &__victorios_sig_thunk_4,
    &__victorios_sig_thunk_5,
    &__victorios_sig_thunk_6,
    &__victorios_sig_thunk_7,
    &__victorios_sig_thunk_8,
    &__victorios_sig_thunk_9,
    &__victorios_sig_thunk_10,
    &__victorios_sig_thunk_11,
    &__victorios_sig_thunk_12,
    &__victorios_sig_thunk_13,
    &__victorios_sig_thunk_14,
    &__victorios_sig_thunk_15,
    &__victorios_sig_thunk_16,
    &__victorios_sig_thunk_17,
    &__victorios_sig_thunk_18,
    &__victorios_sig_thunk_19,
    &__victorios_sig_thunk_20,
    &__victorios_sig_thunk_21,
    &__victorios_sig_thunk_22,
    &__victorios_sig_thunk_23,
    &__victorios_sig_thunk_24,
    &__victorios_sig_thunk_25,
    &__victorios_sig_thunk_26,
    &__victorios_sig_thunk_27,
    &__victorios_sig_thunk_28,
    &__victorios_sig_thunk_29,
    &__victorios_sig_thunk_30,
    &__victorios_sig_thunk_31,
    &__victorios_sig_thunk_32,
    &__victorios_sig_thunk_33,
    &__victorios_sig_thunk_34,
    &__victorios_sig_thunk_35,
    &__victorios_sig_thunk_36,
    &__victorios_sig_thunk_37,
    &__victorios_sig_thunk_38,
    &__victorios_sig_thunk_39,
    &__victorios_sig_thunk_40,
    &__victorios_sig_thunk_41,
    &__victorios_sig_thunk_42,
    &__victorios_sig_thunk_43,
    &__victorios_sig_thunk_44,
    &__victorios_sig_thunk_45,
    &__victorios_sig_thunk_46,
    &__victorios_sig_thunk_47,
    &__victorios_sig_thunk_48,
    &__victorios_sig_thunk_49,
    &__victorios_sig_thunk_50,
    &__victorios_sig_thunk_51,
    &__victorios_sig_thunk_52,
    &__victorios_sig_thunk_53,
    &__victorios_sig_thunk_54,
    &__victorios_sig_thunk_55,
    &__victorios_sig_thunk_56,
    &__victorios_sig_thunk_57,
    &__victorios_sig_thunk_58,
    &__victorios_sig_thunk_59,
    &__victorios_sig_thunk_60,
    &__victorios_sig_thunk_61,
    &__victorios_sig_thunk_62,
    &__victorios_sig_thunk_63,
    &__victorios_sig_thunk_64,
};

} // namespace

extern "C" {

/// @brief Common signal trampoline reached from the per-signal assembly thunks.
/// @param sig Signal number.
/// @param info `siginfo_t` pointer for `SA_SIGINFO` handlers.
/// @param ctx `ucontext_t` pointer for `SA_SIGINFO` handlers.
void __victorios_sig_trampoline(int sig, void* info, void* ctx)
{
    victorios::libc::sigDeliveredMask |= (1ULL << static_cast<unsigned>(sig));
    if (sig >= 1 && sig <= 64)
        (void)__atomic_fetch_add(&victorios::libc::sigDeliveredCounts[sig], 1ULL, __ATOMIC_RELAXED);
    if (sig < 1 || sig > 64)
        return;
    // Re-arm POSIX timers whose expiration raised this signal.
    victorios::libc::timerSignalHook(sig);
    const SigSlot& slot = g_sigSlots[sig];
    if (slot.fn <= 1ULL)
        return;
    if ((slot.flags & SA_SIGINFO) != 0)
        __builtin_bit_cast(void (*)(int, void*, void*), static_cast<uintptr_t>(slot.fn))(sig, info, ctx);
    else
        __builtin_bit_cast(void (*)(int), static_cast<uintptr_t>(slot.fn))(sig);
}

} // extern "C"

namespace victorios::libc {

/// @brief Check for freshly delivered non-`SA_RESTART` signals (documented in `SignalOps.hpp`).
bool sigCheckEintr(uint64_t& seen) noexcept
{
    const uint64_t now   = sigDeliveredMask;
    const uint64_t fresh = now & ~seen;
    seen                 = now;
    for (int s = 1; s <= 64; ++s) {
        if ((fresh & (1ULL << static_cast<unsigned>(s))) != 0ULL && (g_sigSlots[s].flags & SA_RESTART) == 0U)
            return true;
    }
    return false;
}

/// @brief Check for freshly delivered signals and consume their bits (documented in `SignalOps.hpp`).
bool sigConsumeEintr(uint64_t& seen) noexcept
{
    const uint64_t now   = sigDeliveredMask;
    const uint64_t fresh = now & ~seen;
    seen                 = now;
    uint64_t eintrBits   = 0ULL;
    for (int s = 1; s <= 64; ++s) {
        if ((fresh & (1ULL << static_cast<unsigned>(s))) != 0ULL && (g_sigSlots[s].flags & SA_RESTART) == 0U)
            eintrBits |= (1ULL << static_cast<unsigned>(s));
    }
    if (eintrBits != 0ULL)
        (void)__atomic_and_fetch(&sigDeliveredMask, ~eintrBits, __ATOMIC_SEQ_CST);
    return eintrBits != 0ULL;
}

/// @brief Compare per-signal delivery counters (documented in `SignalOps.hpp`).
bool sigConsumeEintrCounts(uint64_t* seen) noexcept
{
    if (seen == nullptr)
        return false;
    bool eintr = false;
    for (int s = 1; s <= 64; ++s) {
        const uint64_t now = sigDeliveredCounts[s];
        if (now != seen[s]) {
            seen[s] = now;
            if ((g_sigSlots[s].flags & SA_RESTART) == 0U)
                eintr = true;
        }
    }
    return eintr;
}

} // namespace victorios::libc

namespace {

/// @brief Microkernel `sigaction` wire payload matching `KernelSigAction`.
struct KernelSigActionWire {
    /// @brief Signal handler address, `SIG_DFL`, or `SIG_IGN`.
    uint64_t handler;
    /// @brief Signal delivery flags (`SA_RESTORER`, `SA_SIGINFO`, `SA_RESTART`).
    uint32_t flags;
    /// @brief Reserved padding bytes.
    uint32_t reserved;
    /// @brief User signal return trampoline address.
    uint64_t restorer;
    /// @brief Blocked signal bitmask applied during handler execution.
    uint64_t mask;
};

/// @brief Convert a `sigset_t` pointer into a 64-bit kernel bitmask.
/// @param set Signal set pointer, or `nullptr`.
/// @return 64-bit signal mask.
uint64_t sigsetToMask(const sigset_t* set) noexcept
{
    return set != nullptr ? static_cast<uint64_t>(*set) : 0ULL;
}

/// @brief Convert a 64-bit kernel signal mask into `sigset_t`.
/// @param mask 64-bit signal mask.
/// @param out Output `sigset_t` pointer.
void maskToSigset(uint64_t mask, sigset_t* out) noexcept
{
    if (out != nullptr)
        *out = static_cast<sigset_t>(mask);
}

/// @brief Convert `timespec` into microkernel timer ticks (`kTimerHz` Hz).
/// @param ts Input timeout, or `nullptr`.
/// @param valid Output flag set to false on negative seconds or invalid nanoseconds.
/// @return Non-zero tick count when `ts` is non-null, or `0` for unbounded wait.
uint64_t timespecToTicks(const struct timespec* ts, bool& valid) noexcept
{
    valid = true;
    if (ts == nullptr)
        return 0ULL;
    if (ts->tv_sec < 0 || ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000L) {
        valid = false;
        return 0ULL;
    }
    const uint64_t totalNs = static_cast<uint64_t>(ts->tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts->tv_nsec);
    const uint64_t ticks   = (totalNs + victorios::abi::kNsPerTick - 1ULL) / victorios::abi::kNsPerTick;
    return ticks > 0ULL ? ticks : 1ULL;
}

} // namespace

/// @brief Send signal `sig` to process or process group `pid`.
/// @param pid Target process or group identifier.
/// @param sig Signal number (`0` to check existence).
/// @return Zero on success, or `-1`.
extern "C" int kill(pid_t pid, int sig)
{
    auto& transport = victorios::libc::detail::syscallTransport();
    // Stop/continue signals must also update posix.elf job-control state.
    const bool jobControl = sig == SIGSTOP || sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU || sig == SIGCONT;
    if (!jobControl && pid > 0 && pid == getpid()) {
        // Process-directed: address the process identifier, not the calling
        // thread, so the kernel delivers the signal to every thread of the
        // process that does not block it.
        const int64_t rc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
            static_cast<uint64_t>(static_cast<int64_t>(pid)), static_cast<uint64_t>(sig), (1ULL << 33U));
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        return 0;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Kill,
        static_cast<uint64_t>(static_cast<int64_t>(pid)), static_cast<uint64_t>(sig), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Send signal `sig` to process group `pgrp`.
/// @param pgrp Target process group ID.
/// @param sig Signal number.
/// @return Zero on success, or `-1`.
extern "C" int killpg(pid_t pgrp, int sig)
{
    if (pgrp < 0) {
        errno = EINVAL;
        return -1;
    }
    return kill(pgrp == 0 ? 0 : -pgrp, sig);
}

/// @brief Send signal `sig` to the calling thread.
/// @param sig Signal number.
/// @return Zero on success, or `-1` on error.
extern "C" int raise(int sig)
{
    if (sig == SIGSTOP || sig == SIGCONT || sig == SIGTSTP || sig == SIGTTIN || sig == SIGTTOU)
        return kill(getpid(), sig); // Job-control signals stay process-directed.
    // POSIX `raise()` targets the calling thread so new threads start with an
    // empty pending set.
    auto& transport  = victorios::libc::detail::syscallTransport();
    const int64_t rc = transport.syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid), 0ULL, static_cast<uint64_t>(sig), (1ULL << 32U));
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Populate the kernel wire struct and local slot for `sigaction`.
/// @param signum Signal number in `[1, 64]`.
/// @param act New user signal action.
/// @param newAct Output wire structure for the kernel syscall.
static void prepareKernelSigAction(int signum, const struct sigaction* act, KernelSigActionWire& newAct) noexcept
{
    const uint64_t fn = (act->sa_flags & SA_SIGINFO) != 0 ? __builtin_bit_cast(uint64_t, act->sa_sigaction)
                                                          : __builtin_bit_cast(uint64_t, act->sa_handler);
    newAct.handler    = fn;
    newAct.flags      = static_cast<uint32_t>(act->sa_flags);
    newAct.mask
        = sigsetToMask(&act->sa_mask) & ~(victorios::libc::sigMaskBit(SIGKILL) | victorios::libc::sigMaskBit(SIGSTOP));
    g_sigSlots[signum].fn    = fn;
    g_sigSlots[signum].flags = static_cast<uint32_t>(act->sa_flags);
    g_sigSlots[signum].mask  = newAct.mask;
    if (fn != __builtin_bit_cast(uint64_t, SIG_DFL) && fn != __builtin_bit_cast(uint64_t, SIG_IGN)) {
        newAct.handler  = __builtin_bit_cast(uint64_t, g_sigThunks[signum]);
        newAct.restorer = ((act->sa_flags & SA_RESTORER) != 0 && act->sa_restorer != nullptr)
            ? __builtin_bit_cast(uint64_t, act->sa_restorer)
            : __builtin_bit_cast(uint64_t, &__victorios_sigrestorer);
        newAct.flags |= static_cast<uint32_t>(SA_RESTORER);
    }
}

/// @brief Update custom signal handler count and `SIGCHLD` server state after `sigaction`.
/// @param signum Signal number in `[1, 64]`.
/// @param act Newly installed signal action.
static void commitSigActionState(int signum, const struct sigaction* act) noexcept
{
    uint32_t customCount = 0U;
    for (int s = 1; s <= 64; ++s) {
        if (s != 9 && s != 19 && s != 32 && s != 33 && g_sigSlots[s].fn > 1ULL)
            ++customCount;
    }
    victorios::libc::detail::setCustomSignalHandlerCount(customCount);
    if (signum == SIGCHLD) {
        __victorios_sigchld_ignored = (act->sa_handler == SIG_IGN) ? 1 : 0;
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage nRep { };
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::SetNoCldWait, (act->sa_flags & SA_NOCLDWAIT) != 0 ? 1ULL : 0ULL, 0ULL, 0ULL, nRep);
    }
}

/// @brief Inspect or modify signal disposition for `signum`.
/// @param signum Signal number.
/// @param act Optional new disposition, or `NULL`.
/// @param oldact Optional previous disposition output, or `NULL`.
/// @return Zero on success, or `-1`.
extern "C" int sigaction(int signum, const struct sigaction* act, struct sigaction* oldact)
{
    if (signum < 1 || signum > 64) {
        errno = EINVAL;
        return -1;
    }
    KernelSigActionWire newAct { };
    KernelSigActionWire oldAct { };
    const SigSlot prevSlot = g_sigSlots[signum];
    if (act != nullptr)
        prepareKernelSigAction(signum, act, newAct);
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SigAction),
        static_cast<uint64_t>(static_cast<int64_t>(signum)),
        act != nullptr ? __builtin_bit_cast(uint64_t, &newAct) : 0ULL,
        oldact != nullptr ? __builtin_bit_cast(uint64_t, &oldAct) : 0ULL);
    if (rc < 0LL) {
        if (act != nullptr)
            g_sigSlots[signum] = prevSlot;
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (act != nullptr)
        commitSigActionState(signum, act);
    if (oldact != nullptr) {
        (void)memset(oldact, 0, sizeof(*oldact));
        oldact->sa_handler  = __builtin_bit_cast(void (*)(int), static_cast<uintptr_t>(prevSlot.fn));
        oldact->sa_flags    = static_cast<int>(prevSlot.flags);
        oldact->sa_restorer = __builtin_bit_cast(void (*)(void), static_cast<uintptr_t>(oldAct.restorer));
        maskToSigset(prevSlot.mask, &oldact->sa_mask);
    }
    return 0;
}

/// @brief Install simple signal handler `handler` for `signum`.
/// @param signum Signal number.
/// @param handler Signal handler function or `SIG_DFL`/`SIG_IGN`.
/// @return Previous handler, or `SIG_ERR` on error.
extern "C" void (*signal(int signum, void (*handler)(int)))(int)
{
    struct sigaction act { };
    struct sigaction old { };
    act.sa_handler = handler;
    act.sa_flags   = SA_RESTART;
    (void)sigemptyset(&act.sa_mask);
    if (sigaction(signum, &act, &old) != 0)
        return SIG_ERR;
    return old.sa_handler;
}

/// @brief Save execution context and optionally the signal mask.
/// @param env Jump buffer.
/// @param savemask Non-zero to save the signal mask.
/// @return Zero on direct return, or the value passed to `siglongjmp`.
extern "C" int sigsetjmp(sigjmp_buf env, int savemask)
{
    if (savemask != 0) {
        sigset_t cur { };
        if (sigprocmask(SIG_BLOCK, nullptr, &cur) != 0)
            return -1;
        env[0].__mask       = cur;
        env[0].__mask_saved = 1;
    } else {
        env[0].__mask_saved = 0;
    }
    return setjmp(env[0].__jb);
}

/// @brief Restore execution context and signal mask.
/// @param env Jump buffer from `sigsetjmp`.
/// @param val Value delivered to `sigsetjmp`.
extern "C" void siglongjmp(sigjmp_buf env, int val)
{
    if (env[0].__mask_saved != 0) {
        sigset_t mask = env[0].__mask;
        (void)sigprocmask(SIG_SETMASK, &mask, nullptr);
    }
    longjmp(env[0].__jb, val);
}

/// @brief Inspect or update blocked signal mask.
/// @param how Mask operation (`SIG_BLOCK`, `SIG_UNBLOCK`, `SIG_SETMASK`).
/// @param set Optional input mask, or `NULL`.
/// @param oldset Optional previous mask output, or `NULL`.
/// @return Zero on success, or `-1`.
extern "C" int sigprocmask(int how, const sigset_t* set, sigset_t* oldset)
{
    uint64_t inMask  = sigsetToMask(set) & ~0x0000000180000000ULL;
    uint64_t outMask = 0ULL;
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SigProcMask), static_cast<uint64_t>(how),
        set != nullptr ? __builtin_bit_cast(uint64_t, &inMask) : 0ULL,
        oldset != nullptr ? __builtin_bit_cast(uint64_t, &outMask) : 0ULL);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (oldset != nullptr)
        maskToSigset(outMask, oldset);
    return 0;
}

/// @brief Replace signal mask and sleep until an unblocked signal arrives.
/// @param mask Temporary signal mask.
/// @return Always `-1` with `errno = EINTR`.
extern "C" int sigsuspend(const sigset_t* mask)
{
    if (mask == nullptr) {
        errno = EINVAL;
        return -1;
    }
    uint64_t raw     = sigsetToMask(mask);
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SigSuspend), __builtin_bit_cast(uint64_t, &raw), 0ULL,
        0ULL);
    errno = victorios::libc::toErrno(rc);
    return -1;
}

/// @brief Query pending blocked signals for the calling thread.
/// @param set Output signal mask.
/// @return Zero on success, or `-1`.
extern "C" int sigpending(sigset_t* set)
{
    if (set == nullptr) {
        errno = EINVAL;
        return -1;
    }
    uint64_t mask    = 0ULL;
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SigPending), __builtin_bit_cast(uint64_t, &mask), 0ULL,
        0ULL);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    maskToSigset(mask, set);
    return 0;
}

/// @brief Inspect or install alternate signal stack.
/// @param ss Optional new stack descriptor.
/// @param old_ss Optional previous stack descriptor output.
/// @return Zero on success, or `-1`.
extern "C" int sigaltstack(const stack_t* ss, stack_t* old_ss)
{
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SigAltStack),
        ss != nullptr ? __builtin_bit_cast(uint64_t, ss) : 0ULL,
        old_ss != nullptr ? __builtin_bit_cast(uint64_t, old_ss) : 0ULL, 0ULL);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Wait up to `timeout` for a signal in `set`.
/// @param set Target signal mask.
/// @param info Optional signal metadata output.
/// @param timeout Optional relative timeout, or `NULL`.
/// @return Signal number on success, or `-1`.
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
    siginfo_t localInfo { };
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
/// @param set Target signal mask.
/// @param sig Output signal number.
/// @return Zero on success, or an `errno` code.
extern "C" int sigwait(const sigset_t* set, int* sig)
{
    if (set == nullptr || sig == nullptr) {
        return EINVAL;
    }
    siginfo_t info { };
    const int rc = sigtimedwait(set, &info, nullptr);
    if (rc < 0)
        return errno;
    *sig = rc;
    return 0;
}

/// @brief Synchronously wait for a signal in `set` and report metadata.
/// @param set Target signal mask.
/// @param info Signal metadata output.
/// @return Signal number on success, or `-1`.
extern "C" int sigwaitinfo(const sigset_t* set, siginfo_t* info)
{
    if (set == nullptr) {
        errno = EINVAL;
        return -1;
    }
    return sigtimedwait(set, info, nullptr);
}

/// @brief Queue signal `sig` with payload `value` to process `pid`.
/// @param pid Target process ID.
/// @param sig Signal number.
/// @param value Queued signal payload.
/// @return Zero on success, or `-1`.
extern "C" int sigqueue(pid_t pid, int sig, const union sigval value)
{
    // Route through posix.elf so the target pid is resolved to a kernel
    // thread and kill()-style permission checks apply.
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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
/// @return Always `-1` with `errno = EINTR`.
extern "C" int pause(void)
{
    sigset_t cur { };
    if (sigprocmask(SIG_BLOCK, nullptr, &cur) != 0)
        return -1;
    return sigsuspend(&cur);
}

/// @brief Clear all signals from `set`.
/// @param set Target signal mask.
/// @return Zero on success, or `-1`.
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
/// @param set Target signal mask.
/// @return Zero on success, or `-1`.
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
/// @param set Target signal mask.
/// @param signum Signal number.
/// @return Zero on success, or `-1`.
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
/// @param set Target signal mask.
/// @param signum Signal number.
/// @return Zero on success, or `-1`.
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
/// @param set Signal mask.
/// @param signum Signal number.
/// @return `1` if present, `0` if absent, or `-1` on error.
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
/// @param set Signal mask.
/// @return `1` if empty, `0` if non-empty, or `-1` on error.
extern "C" int sigisemptyset(const sigset_t* set)
{
    if (set == nullptr) {
        errno = EINVAL;
        return -1;
    }
    return *set == 0UL ? 1 : 0;
}

/// @brief Add `signum` to the current signal mask (Single UNIX Specification `sighold`).
/// @param signum Signal number.
/// @return `0` on success, or `-1`.
extern "C" int sighold(int signum)
{
    if (victorios::libc::sigMaskBit(signum) == 0ULL) {
        errno = EINVAL;
        return -1;
    }
    sigset_t set { };
    sigemptyset(&set);
    sigaddset(&set, signum);
    return sigprocmask(SIG_BLOCK, &set, nullptr);
}

/// @brief Remove `signum` from the current signal mask (Single UNIX Specification `sigrelse`).
/// @param signum Signal number.
/// @return `0` on success, or `-1`.
extern "C" int sigrelse(int signum)
{
    if (victorios::libc::sigMaskBit(signum) == 0ULL) {
        errno = EINVAL;
        return -1;
    }
    sigset_t set { };
    sigemptyset(&set);
    sigaddset(&set, signum);
    return sigprocmask(SIG_UNBLOCK, &set, nullptr);
}

/// @brief Set the disposition of `signum` to `SIG_IGN` (Single UNIX Specification `sigignore`).
/// @param signum Signal number.
/// @return `0` on success, or `-1`.
extern "C" int sigignore(int signum)
{
    struct sigaction sa { };
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    return sigaction(signum, &sa, nullptr);
}

/// @brief Set the disposition of `signum` (Single UNIX Specification `sigset`).
/// @param signum Signal number.
/// @param disp Disposition (`SIG_DFL`, `SIG_IGN`, or handler).
/// @return Previous disposition, or `SIG_ERR`.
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
    struct sigaction old { };
    if (sigaction(signum, nullptr, &old) != 0)
        return SIG_ERR;
    if (disp == SIG_HOLD) {
        sigset_t set { };
        sigemptyset(&set);
        sigaddset(&set, signum);
        if (sigprocmask(SIG_BLOCK, &set, nullptr) != 0)
            return SIG_ERR;
        // A signal counts as held when it was held by sigset or is blocked.
        sigset_t cur { };
        (void)sigprocmask(SIG_BLOCK, nullptr, &cur);
        const bool wasHeld = (heldMask & bit) != 0ULL || sigismember(&cur, signum) == 1;
        void (*prev)(int)  = wasHeld ? SIG_HOLD : old.sa_handler;
        heldMask |= bit;
        return prev;
    }
    struct sigaction sa { };
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = disp;
    sa.sa_flags   = 0;
    if (sigaction(signum, &sa, &old) != 0)
        return SIG_ERR;
    sigset_t set { };
    sigemptyset(&set);
    sigaddset(&set, signum);
    (void)sigprocmask(SIG_UNBLOCK, &set, nullptr);
    heldMask &= ~bit;
    return old.sa_handler;
}

/// @brief Wait for a signal (Single UNIX Specification `sigpause`).
/// @param signum Signal number to wait for (or mask).
/// @return `-1` with `errno = EINTR`.
extern "C" int sigpause(int signum)
{
    // POSIX: remove signum from the signal mask, suspend until a signal is
    // caught, then restore the previous mask and return -1/EINTR.
    sigset_t cur { };
    if (sigprocmask(SIG_BLOCK, nullptr, &cur) != 0)
        return -1;
    if (sigdelset(&cur, signum) != 0)
        return -1;
    sigset_t old { };
    if (sigprocmask(SIG_SETMASK, &cur, &old) != 0)
        return -1;
    (void)pause();
    (void)sigprocmask(SIG_SETMASK, &old, nullptr);
    errno = EINTR;
    return -1;
}

/// @brief Convert signal number `signum` to its name without `"SIG"` prefix.
/// @param signum Signal number.
/// @param str Destination buffer of size `SIG2STR_MAX`.
/// @return Zero on success, or `-1` on invalid input.
extern "C" int sig2str(int signum, char* str)
{
    return victorios::libc::sig2strCore(signum, str, SIG2STR_MAX);
}

/// @brief Convert signal name `str` (without `"SIG"` prefix) to its signal number.
/// @param str Input signal name string.
/// @param pnum Output signal number pointer.
/// @return Zero on success, or `-1` on unknown name.
extern "C" int str2sig(const char* str, int* pnum)
{
    if (pnum == nullptr)
        return -1;
    return victorios::libc::str2sigCore(str, *pnum);
}

/// @brief Print a signal description for `sig` to `stderr`.
/// @param sig Signal number.
/// @param s Optional prefix message, or `NULL`.
extern "C" void psignal(int sig, const char* s)
{
    if (s != nullptr && s[0] != '\0') {
        (void)write(STDERR_FILENO, s, strlen(s));
        (void)write(STDERR_FILENO, ": ", 2U);
    }
    char name[SIG2STR_MAX] { };
    if (sig2str(sig, name) == 0) {
        (void)write(STDERR_FILENO, "SIG", 3U);
        (void)write(STDERR_FILENO, name, strlen(name));
    } else {
        (void)write(STDERR_FILENO, "Unknown signal", 14U);
    }
    (void)write(STDERR_FILENO, "\n", 1U);
}

/// @brief Print a signal description for `pinfo` to `stderr`.
/// @param pinfo Signal information pointer, or `NULL`.
/// @param s Optional prefix message, or `NULL`.
extern "C" void psiginfo(const siginfo_t* pinfo, const char* s)
{
    psignal(pinfo != nullptr ? pinfo->si_signo : 0, s);
}

/// @brief Allow or forbid signals to interrupt system calls.
/// @param sig Signal number.
/// @param flag Non-zero to interrupt calls, or zero to restart them.
/// @return Zero on success, or `-1` on error.
extern "C" int siginterrupt(int sig, int flag)
{
    struct sigaction act { };
    if (sigaction(sig, nullptr, &act) != 0)
        return -1;
    if (flag != 0)
        act.sa_flags &= ~SA_RESTART;
    else
        act.sa_flags |= SA_RESTART;
    return sigaction(sig, &act, nullptr);
}
