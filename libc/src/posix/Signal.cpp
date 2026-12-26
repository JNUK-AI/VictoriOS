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

extern "C" {

/// @brief Signal trampoline assembly helper defined in `sigrestorer.S`.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sigrestorer(void);

/// @brief Shared flag tracking whether `SIGCHLD` disposition is `SIG_IGN`.
int __victorios_sigchld_ignored = 0;

/// @brief Per-signal assembly thunks defined in `sigrestorer.S`.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_1(void);
/// @brief Assembly signal thunk 2.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_2(void);
/// @brief Assembly signal thunk 3.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_3(void);
/// @brief Assembly signal thunk 4.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_4(void);
/// @brief Assembly signal thunk 5.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_5(void);
/// @brief Assembly signal thunk 6.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_6(void);
/// @brief Assembly signal thunk 7.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_7(void);
/// @brief Assembly signal thunk 8.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_8(void);
/// @brief Assembly signal thunk 9.
/// @satisfies POSIX-2024-SIG-001-02
void __victorios_sig_thunk_9(void);
/// @brief Assembly signal thunk 10.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_10(void);
/// @brief Assembly signal thunk 11.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_11(void);
/// @brief Assembly signal thunk 12.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_12(void);
/// @brief Assembly signal thunk 13.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_13(void);
/// @brief Assembly signal thunk 14.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_14(void);
/// @brief Assembly signal thunk 15.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_15(void);
/// @brief Assembly signal thunk 16.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_16(void);
/// @brief Assembly signal thunk 17.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_17(void);
/// @brief Assembly signal thunk 18.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_18(void);
/// @brief Assembly signal thunk 19.
/// @satisfies POSIX-2024-SIG-001-04
void __victorios_sig_thunk_19(void);
/// @brief Assembly signal thunk 20.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_20(void);
/// @brief Assembly signal thunk 21.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_21(void);
/// @brief Assembly signal thunk 22.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_22(void);
/// @brief Assembly signal thunk 23.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_23(void);
/// @brief Assembly signal thunk 24.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_24(void);
/// @brief Assembly signal thunk 25.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_25(void);
/// @brief Assembly signal thunk 26.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_26(void);
/// @brief Assembly signal thunk 27.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_27(void);
/// @brief Assembly signal thunk 28.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_28(void);
/// @brief Assembly signal thunk 29.
/// @satisfies POSIX-2024-SIG-001-05
void __victorios_sig_thunk_29(void);
/// @brief Assembly signal thunk 30.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_30(void);
/// @brief Assembly signal thunk 31.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_31(void);
/// @brief Assembly signal thunk 32.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_32(void);
/// @brief Assembly signal thunk 33.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_33(void);
/// @brief Assembly signal thunk 34.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_34(void);
/// @brief Assembly signal thunk 35.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_35(void);
/// @brief Assembly signal thunk 36.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_36(void);
/// @brief Assembly signal thunk 37.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_37(void);
/// @brief Assembly signal thunk 38.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_38(void);
/// @brief Assembly signal thunk 39.
/// @satisfies POSIX-2024-SIG-001-06
void __victorios_sig_thunk_39(void);
/// @brief Assembly signal thunk 40.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_40(void);
/// @brief Assembly signal thunk 41.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_41(void);
/// @brief Assembly signal thunk 42.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_42(void);
/// @brief Assembly signal thunk 43.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_43(void);
/// @brief Assembly signal thunk 44.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_44(void);
/// @brief Assembly signal thunk 45.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_45(void);
/// @brief Assembly signal thunk 46.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_46(void);
/// @brief Assembly signal thunk 47.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_47(void);
/// @brief Assembly signal thunk 48.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_48(void);
/// @brief Assembly signal thunk 49.
/// @satisfies POSIX-2024-SIG-001-07
void __victorios_sig_thunk_49(void);
/// @brief Assembly signal thunk 50.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_50(void);
/// @brief Assembly signal thunk 51.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_51(void);
/// @brief Assembly signal thunk 52.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_52(void);
/// @brief Assembly signal thunk 53.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_53(void);
/// @brief Assembly signal thunk 54.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_54(void);
/// @brief Assembly signal thunk 55.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_55(void);
/// @brief Assembly signal thunk 56.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_56(void);
/// @brief Assembly signal thunk 57.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_57(void);
/// @brief Assembly signal thunk 58.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_58(void);
/// @brief Assembly signal thunk 59.
/// @satisfies POSIX-2024-SIG-001-08
void __victorios_sig_thunk_59(void);
/// @brief Assembly signal thunk 60.
/// @satisfies POSIX-2024-SIG-001-09
void __victorios_sig_thunk_60(void);
/// @brief Assembly signal thunk 61.
/// @satisfies POSIX-2024-SIG-001-09
void __victorios_sig_thunk_61(void);
/// @brief Assembly signal thunk 62.
/// @satisfies POSIX-2024-SIG-001-09
void __victorios_sig_thunk_62(void);
/// @brief Assembly signal thunk 63.
/// @satisfies POSIX-2024-SIG-001-09
void __victorios_sig_thunk_63(void);
/// @brief Assembly signal thunk 64.
/// @satisfies POSIX-2024-SIG-001-09
void __victorios_sig_thunk_64(void);

} // extern "C"

namespace victorios::libc {

/// @brief Bitmask of delivered signals, updated by `__victorios_sig_trampoline`.
volatile uint64_t sigDeliveredMask = 0ULL;
/// @brief Per-signal delivery counters indexed by signal number (see `SignalOps.hpp`).
volatile uint64_t sigDeliveredCounts[65] {};

} // namespace victorios::libc

namespace {

/// @brief Stored user signal disposition for one signal number.
/// @satisfies POSIX-2024-SIG-001-09
struct SigSlot {
    /// @brief User handler address, `SIG_DFL` (`0`), or `SIG_IGN` (`1`).
    uint64_t fn;
    /// @brief Original `sa_flags` including `SA_SIGINFO`.
    uint32_t flags;
    /// @brief Original `sa_mask` as a 64-bit kernel mask.
    uint64_t mask;
};

/// @brief User dispositions indexed by signal number `[1, 64]`.
SigSlot g_sigSlots[65] {};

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
/// @satisfies POSIX-2024-SIG-001-09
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
/// @satisfies POSIX-2024-SIG-001-09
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
/// @satisfies POSIX-2024-SIG-001-09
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
/// @satisfies POSIX-2024-SIG-001-09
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
/// @satisfies POSIX-2024-SIG-001-10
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

} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal signal mask and timeout conversions.
namespace victorios::libc::sig_internal {

/// @brief Convert a `sigset_t` pointer into a 64-bit kernel bitmask. @param set Input. @return Result.
/// @satisfies POSIX-2024-SIG-001-10
uint64_t sigsetToMask(const sigset_t* set) noexcept
{
    return set != nullptr ? static_cast<uint64_t>(*set) : 0ULL;
}

/// @brief Convert a 64-bit kernel signal mask into `sigset_t`. @param mask Input. @param out Input.
/// @satisfies POSIX-2024-SIG-001-10
void maskToSigset(uint64_t mask, sigset_t* out) noexcept
{
    if (out != nullptr)
        *out = static_cast<sigset_t>(mask);
}

/// @brief Convert `timespec` into microkernel timer ticks (`kTimerHz` Hz). @param ts Input. @param valid Input. @return
/// Result.
/// @satisfies POSIX-2024-SIG-001-10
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

} // namespace victorios::libc::sig_internal
#pragma GCC visibility pop

using namespace victorios::libc::sig_internal;

/// @brief Send signal `sig` to process or process group `pid`.
/// @satisfies POSIX-2024-SIG-001-10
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Kill,
        static_cast<uint64_t>(static_cast<int64_t>(pid)), static_cast<uint64_t>(sig), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Send signal `sig` to process group `pgrp`.
/// @satisfies POSIX-2024-SIG-001-10
extern "C" int killpg(pid_t pgrp, int sig)
{
    if (pgrp < 0) {
        errno = EINVAL;
        return -1;
    }
    return kill(pgrp == 0 ? 0 : -pgrp, sig);
}

/// @brief Send signal `sig` to the calling thread.
/// @satisfies POSIX-2024-SIG-001-10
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
/// @satisfies POSIX-2024-SIG-001-10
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
/// @satisfies POSIX-2024-SIG-001-10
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
        victorios::ipc::IpcMessage nRep {};
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::SetNoCldWait, (act->sa_flags & SA_NOCLDWAIT) != 0 ? 1ULL : 0ULL, 0ULL, 0ULL, nRep);
    }
}

/// @brief Inspect or modify signal disposition for `signum`.
/// @satisfies POSIX-2024-SIG-001-10
extern "C" int sigaction(int signum, const struct sigaction* act, struct sigaction* oldact)
{
    if (signum < 1 || signum > 64) {
        errno = EINVAL;
        return -1;
    }
    KernelSigActionWire newAct {};
    KernelSigActionWire oldAct {};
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
extern "C" void (*signal(int signum, void (*handler)(int)))(int)
{
    struct sigaction act {};
    struct sigaction old {};
    act.sa_handler = handler;
    act.sa_flags   = SA_RESTART;
    (void)sigemptyset(&act.sa_mask);
    if (sigaction(signum, &act, &old) != 0)
        return SIG_ERR;
    return old.sa_handler;
}

/// @brief Save execution context and optionally the signal mask.
/// @satisfies POSIX-2024-SIG-001-11
extern "C" int sigsetjmp(sigjmp_buf env, int savemask)
{
    if (savemask != 0) {
        sigset_t cur {};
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
/// @satisfies POSIX-2024-SIG-001-11
extern "C" void siglongjmp(sigjmp_buf env, int val)
{
    if (env[0].__mask_saved != 0) {
        sigset_t mask = env[0].__mask;
        (void)sigprocmask(SIG_SETMASK, &mask, nullptr);
    }
    longjmp(env[0].__jb, val);
}

/// @brief Inspect or update blocked signal mask.
/// @satisfies POSIX-2024-SIG-001-11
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
/// @satisfies POSIX-2024-SIG-001-11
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
/// @satisfies POSIX-2024-SIG-001-11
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
/// @satisfies POSIX-2024-SIG-001-11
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
