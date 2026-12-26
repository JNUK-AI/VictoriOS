#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/libc/TimeAndPath.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/sys/SignalState.hpp"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/mman.h>
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/times.h>
#include <time.h>
#include <unistd.h>

namespace {

/// @brief Maximum per-process POSIX interval timers.
constexpr size_t kMaxLocalTimers = 16U;
/// @brief Nanoseconds per microkernel timer tick, shared with the kernel ABI.
constexpr uint64_t kNsPerTick = victorios::abi::kNsPerTick;
/// @brief Microseconds per microkernel timer tick, shared with the kernel ABI.
constexpr uint64_t kUsPerTick = victorios::abi::kUsPerTick;
/// @brief Nanoseconds per second.
constexpr uint64_t kNsPerSec = 1000000000ULL;

/// @brief Local POSIX timer slot backed by kernel `ITIMER_REAL`. @satisfies POSIX-2024-FS-001-06
struct LocalPosixTimer {
    /// @brief True when this slot is allocated.
    bool used { false };
    /// @brief Clock domain (`CLOCK_REALTIME`, `CLOCK_MONOTONIC`, or `CLOCK_BOOTTIME`).
    clockid_t clockid { CLOCK_REALTIME };
    /// @brief Notification mechanism (`SIGEV_SIGNAL` or `SIGEV_NONE`).
    int notify { SIGEV_SIGNAL };
    /// @brief Signal number delivered on expiration.
    int signo { SIGALRM };
    /// @brief Signal value payload associated with this timer.
    union sigval sival {};
    /// @brief Next monotonic expiration timestamp in nanoseconds (`0` when disarmed).
    uint64_t nextFireNs { 0ULL };
    /// @brief Periodic reload interval in nanoseconds (`0` for one-shot).
    uint64_t intervalNs { 0ULL };
    /// @brief Accumulated overrun count since the last `timer_getoverrun` reset.
    int overruns { 0 };
    /// @brief Timestamp of the last signal delivery for this timer.
    uint64_t lastDeliveredNs { 0ULL };
    /// @brief Absolute CLOCK_REALTIME deadline in nanoseconds (`0` when relative or monotonic).
    uint64_t absRealNs { 0ULL };
    /// @brief Thread notification callback for `SIGEV_THREAD` timers.
    void (*notifyFn)(union sigval) { nullptr };
    /// @brief Generation counter used to cancel pending `SIGEV_THREAD` workers.
    uint32_t threadGen { 0U };
};

/// @brief Startup payload for a detached `SIGEV_THREAD` timer worker. @satisfies POSIX-2024-FS-001-06
struct SigevThreadArgs {
    /// @brief Timer slot index in `g_localTimers`.
    size_t slot;
    /// @brief Generation captured when the timer was armed.
    uint32_t gen;
    /// @brief Initial delay in nanoseconds.
    uint64_t initialNs;
    /// @brief Repeat interval in nanoseconds (`0` for one-shot).
    uint64_t intervalNs;
    /// @brief Callback invoked on timer expiration.
    void (*fn)(union sigval);
    /// @brief Signal value passed to `fn`.
    union sigval sival;
};

/// @brief Per-process POSIX timer table.
LocalPosixTimer g_localTimers[kMaxLocalTimers] {};

/// @brief Sleep for the timer delay and invoke the `SIGEV_THREAD` callback. @param rawArg Input. @return Result.
/// @satisfies POSIX-2024-FS-001-06
void* runSigevThreadTimer(void* rawArg)
{
    auto* args                = static_cast<SigevThreadArgs*>(rawArg);
    const size_t slot         = args->slot;
    const uint32_t gen        = args->gen;
    uint64_t delayNs          = args->initialNs;
    const uint64_t intervalNs = args->intervalNs;
    void (*fn)(union sigval)  = args->fn;
    const union sigval sival  = args->sival;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(args);

    for (;;) {
        struct timespec req {};
        req.tv_sec  = static_cast<time_t>(delayNs / kNsPerSec);
        req.tv_nsec = static_cast<long>(delayNs % kNsPerSec);
        struct timespec rem {};
        while (nanosleep(&req, &rem) != 0 && errno == EINTR) {
            if (!g_localTimers[slot].used || g_localTimers[slot].threadGen != gen)
                return nullptr;
            req = rem;
        }
        if (!g_localTimers[slot].used || g_localTimers[slot].threadGen != gen)
            return nullptr;
        if (fn)
            fn(sival);
        if (intervalNs == 0ULL)
            return nullptr;
        if (!g_localTimers[slot].used || g_localTimers[slot].threadGen != gen)
            return nullptr;
        delayNs = intervalNs;
    }
}

/// @brief Return monotonic nanoseconds elapsed since boot from `vDSO` or kernel timer ticks. @return Result. @satisfies
/// POSIX-2024-FS-001-06
uint64_t nowMonotonicNs() noexcept
{
    victorios::abi::VdsoSnapshot snap {};
    const auto* vdso = __builtin_bit_cast(
        const volatile victorios::abi::VdsoClockData*, static_cast<uintptr_t>(victorios::mm::kUserVdsoPageAddr));
    int64_t sec  = 0LL;
    int64_t nsec = 0LL;
    if (victorios::abi::readVdsoSnapshot(vdso, snap) && victorios::abi::computeMonotonicTimespec(snap, sec, nsec)) {
        return static_cast<uint64_t>(sec) * kNsPerSec + static_cast<uint64_t>(nsec);
    }
    const int64_t ticks = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    const uint64_t us = ticks > 0LL ? static_cast<uint64_t>(ticks) * kUsPerTick : 0ULL;
    return us * 1000ULL;
}

/// @brief Convert a `timeval` duration to 10-millisecond kernel ticks. @param tv Input. @param valid Input. @return
/// Result. @satisfies POSIX-2024-FS-001-06
uint64_t timevalToTicksImpl(const struct timeval& tv, bool& valid) noexcept
{
    if (tv.tv_sec < 0 || tv.tv_usec < 0 || tv.tv_usec >= 1000000L) {
        valid = false;
        return 0ULL;
    }
    valid                  = true;
    const uint64_t totalUs = static_cast<uint64_t>(tv.tv_sec) * 1000000ULL + static_cast<uint64_t>(tv.tv_usec);
    return totalUs == 0ULL ? 0ULL : ((totalUs + kUsPerTick - 1ULL) / kUsPerTick);
}

/// @brief Convert a 10-millisecond kernel tick count into a `timeval` duration. @param ticks Input. @param tv Input.
/// @satisfies POSIX-2024-FS-001-06
void ticksToTimevalImpl(uint64_t ticks, struct timeval& tv) noexcept
{
    const uint64_t totalUs = ticks * kUsPerTick;
    tv.tv_sec              = static_cast<time_t>(totalUs / 1000000ULL);
    tv.tv_usec             = static_cast<suseconds_t>(totalUs % 1000000ULL);
}

/// @brief Map a POSIX clock identifier to its kernel interval timer domain. @param clockid Input. @return Result.
/// @satisfies POSIX-2024-FS-001-06
size_t timerDomainOf(clockid_t clockid) noexcept
{
    if (clockid == CLOCK_PROCESS_CPUTIME_ID)
        return 1U;
    if (clockid == CLOCK_THREAD_CPUTIME_ID)
        return 2U;
    return 0U;
}

/// @brief Read the current time of a timer clock in nanoseconds. @param clockid Input. @return Result. @satisfies
/// POSIX-2024-FS-001-06
uint64_t timerNowNs(clockid_t clockid) noexcept
{
    if (clockid == CLOCK_PROCESS_CPUTIME_ID || clockid == CLOCK_THREAD_CPUTIME_ID) {
        uint64_t cpuTicks[2] { 0ULL, 0ULL };
        const uint64_t mode = (clockid == CLOCK_PROCESS_CPUTIME_ID) ? 1ULL : 0ULL;
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), __builtin_bit_cast(uint64_t, &cpuTicks[0]),
            mode, 0ULL);
        return (cpuTicks[0] + cpuTicks[1]) * kNsPerTick;
    }
    return nowMonotonicNs();
}

/// @brief Arm or disarm the kernel interval timer for each domain's earliest active `LocalPosixTimer`.
void armEarliestItimerImpl() noexcept;

/// @brief Map a timer clock domain index to its corresponding POSIX `clockid_t`. @param domain Input. @return Result.
/// @satisfies POSIX-2024-FS-001-06
clockid_t domainToClock(size_t domain) noexcept
{
    if (domain == 1U)
        return CLOCK_PROCESS_CPUTIME_ID;
    if (domain == 2U)
        return CLOCK_THREAD_CPUTIME_ID;
    return CLOCK_MONOTONIC;
}

/// @brief Update a single expired local timer's overrun count, next deadline, and signal delivery. @param tm Input.
/// @param now Input. @param sig Input. @satisfies POSIX-2024-FS-001-06
void expireOneLocalTimer(LocalPosixTimer& tm, uint64_t now, int sig) noexcept
{
    if (tm.intervalNs > 0ULL && tm.lastDeliveredNs > 0ULL && now > tm.lastDeliveredNs) {
        const uint64_t missed = (now - tm.lastDeliveredNs) / tm.intervalNs;
        if (missed > 1ULL)
            tm.overruns += static_cast<int>(missed - 1ULL);
    }
    tm.lastDeliveredNs = now;
    if (tm.intervalNs > 0ULL) {
        do {
            tm.nextFireNs += tm.intervalNs;
        } while (tm.nextFireNs <= now);
    } else {
        tm.nextFireNs = 0ULL;
    }
    if (tm.notify == SIGEV_SIGNAL && tm.signo > 0 && tm.signo != sig) {
        auto& transport = victorios::libc::detail::syscallTransport();
        const int64_t tid
            = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
            static_cast<uint64_t>(tid), static_cast<uint64_t>(tm.signo), 0ULL);
    }
}

/// @brief Advance expired local timers of one clock domain after a signal fired. @param domain Input. @param sig Input.
/// @satisfies POSIX-2024-FS-001-26
void advanceExpiredTimers(size_t domain, int sig) noexcept
{
    const uint64_t now = timerNowNs(domainToClock(domain));
    bool changed       = false;
    for (size_t i = 0U; i < kMaxLocalTimers; ++i) {
        auto& tm = g_localTimers[i];
        if (!tm.used || timerDomainOf(tm.clockid) != domain || tm.nextFireNs == 0ULL || tm.nextFireNs > now)
            continue;
        expireOneLocalTimer(tm, now, sig);
        changed = true;
    }
    if (changed)
        armEarliestItimerImpl();
}

} // namespace

namespace victorios::libc {

/// @brief Re-arm POSIX timers after signal `sig` was delivered (see `Signal.cpp` trampoline). @param sig Input.
/// @satisfies POSIX-2024-FS-001-26
void timerSignalHook(int sig) noexcept
{
    for (size_t domain = 0U; domain < 3U; ++domain)
        advanceExpiredTimers(domain, sig);
}

} // namespace victorios::libc

namespace {

/// @brief Find the earliest active signal-notifying timer in `domain`. @param domain Input. @param interval Input.
/// @param soonestSig Input. @return Result. @satisfies POSIX-2024-FS-001-26
uint64_t findSoonestDomainTimer(size_t domain, uint64_t& interval, int& soonestSig) noexcept
{
    uint64_t soonest = UINT64_MAX;
    interval         = 0ULL;
    soonestSig       = SIGALRM;
    for (size_t i = 0U; i < kMaxLocalTimers; ++i) {
        const auto& tm = g_localTimers[i];
        if (!tm.used || tm.notify == SIGEV_THREAD || timerDomainOf(tm.clockid) != domain || tm.nextFireNs == 0ULL
            || tm.nextFireNs >= soonest) {
            continue;
        }
        soonest  = tm.nextFireNs;
        interval = tm.intervalNs;
        if (tm.signo > 0)
            soonestSig = tm.signo;
    }
    return soonest;
}

/// @brief Arm or disarm the kernel interval timer for each domain's earliest active `LocalPosixTimer`. @satisfies
/// POSIX-2024-FS-001-26
void armEarliestItimerImpl() noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    for (size_t domain = 0U; domain < 3U; ++domain) {
        const uint64_t now     = timerNowNs(domainToClock(domain));
        uint64_t interval      = 0ULL;
        int soonestSig         = SIGALRM;
        const uint64_t soonest = findSoonestDomainTimer(domain, interval, soonestSig);
        if (soonest == UINT64_MAX) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetItimer),
                static_cast<uint64_t>(domain) << 56U, 0ULL, 0ULL);
            continue;
        }
        const uint64_t deltaNs  = soonest > now ? (soonest - now) : kNsPerTick;
        const uint64_t valTicks = ((deltaNs + kNsPerTick - 1ULL) / kNsPerTick)
            | (static_cast<uint64_t>(static_cast<uint8_t>(soonestSig)) << 48U) | (static_cast<uint64_t>(domain) << 56U);
        const uint64_t intTicks = interval == 0ULL ? 0ULL : ((interval + kNsPerTick - 1ULL) / kNsPerTick);
        (void)transport.syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::SetItimer), valTicks, intTicks, 0ULL);
    }
}

} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal timer helper definitions.
namespace victorios::libc::time_internal {
/// @brief Convert a timeval to kernel ticks. @satisfies POSIX-2024-FS-001-26
uint64_t timevalToTicks(const struct timeval& tv, bool& valid) noexcept
{
    return timevalToTicksImpl(tv, valid);
}
/// @brief Convert kernel ticks to a timeval. @satisfies POSIX-2024-FS-001-26
void ticksToTimeval(uint64_t ticks, struct timeval& tv) noexcept
{
    ticksToTimevalImpl(ticks, tv);
}
/// @brief Arm the earliest active local interval timer. @satisfies POSIX-2024-FS-001-26
void armEarliestItimer() noexcept
{
    armEarliestItimerImpl();
}
/// @brief Clear all local POSIX timer entries after fork. @satisfies POSIX-2024-FS-001-26
void clearLocalTimersForFork() noexcept
{
    for (size_t i = 0U; i < kMaxLocalTimers; ++i)
        g_localTimers[i] = LocalPosixTimer {};
}
} // namespace victorios::libc::time_internal
#pragma GCC visibility pop

extern "C" {

/// @brief Fill `ts` with current calendar time for `base` (`TIME_UTC`). @satisfies POSIX-2024-FS-001-26
int timespec_get(struct timespec* ts, int base)
{
    if (ts == nullptr || base != TIME_UTC)
        return 0;
    return clock_gettime(CLOCK_REALTIME, ts) == 0 ? base : 0;
}

/// @brief Read `CLOCK_REALTIME` into `tp` via vDSO, syscall, or tick fallback. @satisfies POSIX-2024-FS-001-26
static void readRealtimeClock(struct timespec* tp) noexcept
{
    victorios::abi::VdsoSnapshot snap {};
    const auto* vdso = __builtin_bit_cast(
        const volatile victorios::abi::VdsoClockData*, static_cast<uintptr_t>(victorios::mm::kUserVdsoPageAddr));
    int64_t wallSec  = 0LL;
    int64_t wallNsec = 0LL;
    if (victorios::abi::readVdsoSnapshot(vdso, snap)
        && victorios::abi::computeRealtimeTimespec(snap, wallSec, wallNsec)) {
        tp->tv_sec  = static_cast<time_t>(wallSec);
        tp->tv_nsec = static_cast<long>(wallNsec);
        return;
    }
    if (victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::WallClock), 0ULL,
            __builtin_bit_cast(uint64_t, &wallSec), __builtin_bit_cast(uint64_t, &wallNsec))
        == 0LL) {
        tp->tv_sec  = static_cast<time_t>(wallSec);
        tp->tv_nsec = static_cast<long>(wallNsec);
        return;
    }
    const int64_t ticks = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    const uint64_t us = ticks > 0LL ? static_cast<uint64_t>(ticks) * kUsPerTick : 0ULL;
    tp->tv_sec        = static_cast<time_t>(us / 1000000ULL) + 1700000000LL;
    tp->tv_nsec       = static_cast<long>((us % 1000000ULL) * 1000ULL);
}

/// @brief Read `CLOCK_MONOTONIC` into `tp` via vDSO or tick fallback. @satisfies POSIX-2024-FS-001-27
static void readMonotonicClock(struct timespec* tp) noexcept
{
    victorios::abi::VdsoSnapshot snap {};
    const auto* vdso = __builtin_bit_cast(
        const volatile victorios::abi::VdsoClockData*, static_cast<uintptr_t>(victorios::mm::kUserVdsoPageAddr));
    int64_t monoSec  = 0LL;
    int64_t monoNsec = 0LL;
    if (victorios::abi::readVdsoSnapshot(vdso, snap)
        && victorios::abi::computeMonotonicTimespec(snap, monoSec, monoNsec)) {
        tp->tv_sec  = static_cast<time_t>(monoSec);
        tp->tv_nsec = static_cast<long>(monoNsec);
        return;
    }
    const uint64_t ns = nowMonotonicNs();
    tp->tv_sec        = static_cast<time_t>(ns / kNsPerSec);
    tp->tv_nsec       = static_cast<long>(ns % kNsPerSec);
}

/// @brief Re-evaluate absolute `CLOCK_REALTIME` timers after `clock_settime`. @satisfies POSIX-2024-FS-001-27
static void rearmRealtimeTimersAfterSet(uint64_t newRealNs) noexcept
{
    const uint64_t monoNow = nowMonotonicNs();
    bool changed           = false;
    for (size_t i = 0U; i < kMaxLocalTimers; ++i) {
        auto& tm = g_localTimers[i];
        if (!tm.used || tm.clockid != CLOCK_REALTIME || tm.absRealNs == 0ULL)
            continue;
        const uint64_t delta = tm.absRealNs > newRealNs ? (tm.absRealNs - newRealNs) : 0ULL;
        tm.nextFireNs        = monoNow + (delta == 0ULL ? 1ULL : delta);
        changed              = true;
    }
    if (changed)
        armEarliestItimerImpl();
}

/// @brief Read current time from clock `clk_id` into `tp`. @satisfies POSIX-2024-FS-001-27
int clock_gettime(clockid_t clk_id, struct timespec* tp)
{
    if (!tp) {
        errno = EINVAL;
        return -1;
    }
    if (clk_id == CLOCK_REALTIME || clk_id == CLOCK_REALTIME_COARSE) {
        readRealtimeClock(tp);
        return 0;
    }
    if (clk_id == CLOCK_MONOTONIC || clk_id == CLOCK_MONOTONIC_COARSE || clk_id == CLOCK_MONOTONIC_RAW
        || clk_id == CLOCK_BOOTTIME) {
        readMonotonicClock(tp);
        return 0;
    }
    if (clk_id == CLOCK_PROCESS_CPUTIME_ID || clk_id == CLOCK_THREAD_CPUTIME_ID) {
        uint64_t cpuTicks[2] { 0ULL, 0ULL };
        const uint64_t mode = (clk_id == CLOCK_PROCESS_CPUTIME_ID) ? 1ULL : 0ULL;
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), __builtin_bit_cast(uint64_t, &cpuTicks[0]),
            mode, 0ULL);
        const uint64_t ns = (cpuTicks[0] + cpuTicks[1]) * kNsPerTick;
        tp->tv_sec        = static_cast<time_t>(ns / kNsPerSec);
        tp->tv_nsec       = static_cast<long>(ns % kNsPerSec);
        return 0;
    }
    errno = EINVAL;
    return -1;
}

/// @brief Set current time for `clk_id`. @satisfies POSIX-2024-FS-001-27
int clock_settime(clockid_t clk_id, const struct timespec* tp)
{
    if (clk_id != CLOCK_REALTIME || !tp || tp->tv_sec < 0 || tp->tv_nsec < 0
        || tp->tv_nsec >= static_cast<long>(kNsPerSec)) {
        errno = EINVAL;
        return -1;
    }
    int64_t rc = 0LL;
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep {};
        rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetWallClock,
            static_cast<uint64_t>(tp->tv_sec), static_cast<uint64_t>(tp->tv_nsec), 0ULL, rep);
    }
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    rearmRealtimeTimersAfterSet(static_cast<uint64_t>(tp->tv_sec) * kNsPerSec + static_cast<uint64_t>(tp->tv_nsec));
    return 0;
}

/// @brief Query resolution of `clk_id`. @satisfies POSIX-2024-FS-001-27
int clock_getres(clockid_t clk_id, struct timespec* res)
{
    if (clk_id != CLOCK_REALTIME && clk_id != CLOCK_REALTIME_COARSE && clk_id != CLOCK_MONOTONIC
        && clk_id != CLOCK_MONOTONIC_COARSE && clk_id != CLOCK_MONOTONIC_RAW && clk_id != CLOCK_BOOTTIME
        && clk_id != CLOCK_PROCESS_CPUTIME_ID && clk_id != CLOCK_THREAD_CPUTIME_ID) {
        errno = EINVAL;
        return -1;
    }
    if (res) {
        res->tv_sec  = 0;
        res->tv_nsec = static_cast<long>(kNsPerTick);
    }
    return 0;
}

/// @brief Read current wall-clock time into `tv`. @satisfies POSIX-2024-FS-001-27
int gettimeofday(struct timeval* tv, struct timezone* tz)
{
    if (tv) {
        struct timespec ts {};
        if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
            return -1;
        tv->tv_sec  = ts.tv_sec;
        tv->tv_usec = static_cast<suseconds_t>(ts.tv_nsec / 1000L);
    }
    if (tz) {
        tz->tz_minuteswest = 0;
        tz->tz_dsttime     = 0;
    }
    return 0;
}

/// @brief Set current wall-clock time from `tv`. @satisfies POSIX-2024-FS-001-27
int settimeofday(const struct timeval* tv, const struct timezone* tz)
{
    (void)tz;
    if (!tv || tv->tv_sec < 0 || tv->tv_usec < 0 || tv->tv_usec >= 1000000L) {
        errno = EINVAL;
        return -1;
    }
    struct timespec ts {};
    ts.tv_sec  = tv->tv_sec;
    ts.tv_nsec = static_cast<long>(tv->tv_usec) * 1000L;
    return clock_settime(CLOCK_REALTIME, &ts);
}

/// @brief Return current epoch seconds and optionally store into `tloc`. @satisfies POSIX-2024-FS-001-27
time_t time(time_t* tloc)
{
    struct timespec ts {};
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
        return static_cast<time_t>(-1);
    if (tloc)
        *tloc = ts.tv_sec;
    return ts.tv_sec;
}

/// @brief Read processor time consumed by the calling process. @satisfies POSIX-2024-FS-001-27
clock_t clock(void)
{
    uint64_t cpuTicks[2] { 0ULL, 0ULL };
    const int64_t total = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), __builtin_bit_cast(uint64_t, &cpuTicks[0]),
        1ULL, 0ULL);
    const clock_t cpu = static_cast<clock_t>(cpuTicks[0] + cpuTicks[1]);
    // Kernel ticks are 10 ms; CLOCKS_PER_SEC is 1000000, so scale by 100.
    const clock_t scaled = (total > 0LL) ? static_cast<clock_t>(total) * (static_cast<clock_t>(CLOCKS_PER_SEC) / 100)
                                         : (cpu > 0 ? cpu * (static_cast<clock_t>(CLOCKS_PER_SEC) / 100) : 0);
    return scaled > 0 ? scaled : static_cast<clock_t>(-1);
}

/// @brief Get the `CPU`-time clock identifier of a process. @satisfies POSIX-2024-FS-001-27
int clock_getcpuclockid(pid_t pid, clockid_t* clk_id)
{
    if (clk_id == nullptr)
        return EINVAL;
    if (pid != 0 && kill(pid, 0) != 0)
        return errno == EPERM ? EPERM : ESRCH;
    *clk_id = CLOCK_PROCESS_CPUTIME_ID;
    return 0;
}

/// @brief Query process and child `CPU` times and elapsed clock ticks. @satisfies POSIX-2024-FS-001-28
clock_t times(struct tms* buf)
{
    uint64_t cpuTicks[2] { 0ULL, 0ULL };
    // Mode 1: process-wide user and system CPU tick sums (POSIX times()).
    const int64_t ticks = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks),
        buf ? __builtin_bit_cast(uint64_t, &cpuTicks[0]) : 0ULL, 1ULL, 0ULL);
    if (buf) {
        memset(buf, 0, sizeof(*buf));
        buf->tms_utime = static_cast<clock_t>(cpuTicks[0]);
        buf->tms_stime = static_cast<clock_t>(cpuTicks[1]);
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::GetRusage, static_cast<uint64_t>(-1LL), 0ULL, 0ULL, rep);
        if (rc == 0LL) {
            buf->tms_cutime = static_cast<clock_t>(rep.regs[1]);
            buf->tms_cstime = static_cast<clock_t>(rep.regs[2]);
        }
    }
    return static_cast<clock_t>(ticks > 0LL ? ticks : 0LL);
}

/// @brief Validate whether `clockid` is supported by `timer_create`. @satisfies POSIX-2024-FS-001-28
static bool isTimerClockSupported(clockid_t clockid) noexcept
{
    return clockid == CLOCK_REALTIME || clockid == CLOCK_MONOTONIC || clockid == CLOCK_BOOTTIME
        || clockid == CLOCK_PROCESS_CPUTIME_ID || clockid == CLOCK_THREAD_CPUTIME_ID;
}

/// @brief Spawn a detached notification thread for a `SIGEV_THREAD` POSIX timer. @satisfies POSIX-2024-FS-001-28
static int spawnSigevThreadTimer(size_t slot, const LocalPosixTimer& tm, uint64_t valNs) noexcept
{
    if (valNs == 0ULL || tm.notifyFn == nullptr)
        return 0;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* args = static_cast<SigevThreadArgs*>(malloc(sizeof(SigevThreadArgs)));
    if (!args) {
        errno = EAGAIN;
        return -1;
    }
    args->slot       = slot;
    args->gen        = tm.threadGen;
    args->initialNs  = valNs;
    args->intervalNs = tm.intervalNs;
    args->fn         = tm.notifyFn;
    args->sival      = tm.sival;
    pthread_t tid {};
    pthread_attr_t attr {};
    (void)pthread_attr_init(&attr);
    (void)pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    const int rc = pthread_create(&tid, &attr, runSigevThreadTimer, args);
    (void)pthread_attr_destroy(&attr);
    if (rc != 0) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(args);
        errno = rc;
        return -1;
    }
    return 0;
}

/// @brief Validate non-negative normalised timespec values. @satisfies POSIX-2024-FS-001-28
static bool isValidTimespec(const struct timespec* ts) noexcept
{
    return ts != nullptr && ts->tv_sec >= 0 && ts->tv_nsec >= 0 && ts->tv_nsec < 1000000000L;
}

/// @brief Create a per-process POSIX interval timer. @satisfies POSIX-2024-FS-001-28
int timer_create(clockid_t clockid, struct sigevent* sevp, timer_t* timerid)
{
    if (!timerid || !isTimerClockSupported(clockid)) {
        errno = EINVAL;
        return -1;
    }
    for (size_t i = 0U; i < kMaxLocalTimers; ++i) {
        if (!g_localTimers[i].used) {
            auto& tm   = g_localTimers[i];
            tm.used    = true;
            tm.clockid = clockid;
            tm.notify  = sevp ? sevp->sigev_notify : SIGEV_SIGNAL;
            tm.signo   = sevp ? sevp->sigev_signo : SIGALRM;
            if (sevp)
                tm.sival = sevp->sigev_value;
            tm.nextFireNs      = 0ULL;
            tm.intervalNs      = 0ULL;
            tm.overruns        = 0;
            tm.lastDeliveredNs = 0ULL;
            tm.notifyFn        = sevp ? sevp->sigev_notify_function : nullptr;
            ++tm.threadGen;
            *timerid = __builtin_bit_cast(timer_t, static_cast<uintptr_t>(i + 1U));
            return 0;
        }
    }
    errno = EAGAIN;
    return -1;
}

/// @brief Populate `oldValue` from a `LocalPosixTimer` before re-arming. @satisfies POSIX-2024-FS-001-28
static void fillOldTimerSpec(const LocalPosixTimer& tm, uint64_t now, struct itimerspec* oldValue) noexcept
{
    if (oldValue == nullptr)
        return;
    memset(oldValue, 0, sizeof(*oldValue));
    if (tm.nextFireNs > now) {
        const uint64_t rem         = tm.nextFireNs - now;
        oldValue->it_value.tv_sec  = static_cast<time_t>(rem / kNsPerSec);
        oldValue->it_value.tv_nsec = static_cast<long>(rem % kNsPerSec);
    }
    oldValue->it_interval.tv_sec  = static_cast<time_t>(tm.intervalNs / kNsPerSec);
    oldValue->it_interval.tv_nsec = static_cast<long>(tm.intervalNs % kNsPerSec);
}

/// @brief Arm or disarm POSIX timer `timerid`. @satisfies POSIX-2024-FS-001-28
int timer_settime(timer_t timerid, int flags, const struct itimerspec* new_value, struct itimerspec* old_value)
{
    const size_t idx = __builtin_bit_cast(size_t, timerid);
    if (idx == 0U || idx > kMaxLocalTimers || !g_localTimers[idx - 1U].used || !new_value) {
        errno = EINVAL;
        return -1;
    }
    if (!isValidTimespec(&new_value->it_value) || !isValidTimespec(&new_value->it_interval)) {
        errno = EINVAL;
        return -1;
    }
    auto& tm = g_localTimers[idx - 1U];
    ++tm.threadGen;
    const uint64_t now = timerNowNs(tm.clockid);
    fillOldTimerSpec(tm, now, old_value);
    const uint64_t valNs = static_cast<uint64_t>(new_value->it_value.tv_sec) * kNsPerSec
        + static_cast<uint64_t>(new_value->it_value.tv_nsec);
    tm.intervalNs = static_cast<uint64_t>(new_value->it_interval.tv_sec) * kNsPerSec
        + static_cast<uint64_t>(new_value->it_interval.tv_nsec);
    if (valNs == 0ULL) {
        tm.nextFireNs = 0ULL;
        tm.absRealNs  = 0ULL;
    } else if ((flags & TIMER_ABSTIME) != 0) {
        struct timespec clkNowTs {};
        (void)clock_gettime(tm.clockid, &clkNowTs);
        const uint64_t clkNow
            = static_cast<uint64_t>(clkNowTs.tv_sec) * kNsPerSec + static_cast<uint64_t>(clkNowTs.tv_nsec);
        tm.nextFireNs = now + (valNs > clkNow ? (valNs - clkNow) : kNsPerTick);
        tm.absRealNs  = (tm.clockid == CLOCK_REALTIME) ? valNs : 0ULL;
    } else {
        tm.nextFireNs = now + valNs;
        tm.absRealNs  = 0ULL;
    }
    if (tm.notify == SIGEV_THREAD)
        return spawnSigevThreadTimer(idx - 1U, tm, valNs);
    armEarliestItimerImpl();
    return 0;
}

/// @brief Query remaining time on POSIX timer `timerid`. @satisfies POSIX-2024-FS-001-28
int timer_gettime(timer_t timerid, struct itimerspec* curr_value)
{
    const size_t idx = __builtin_bit_cast(size_t, timerid);
    if (idx == 0U || idx > kMaxLocalTimers || !g_localTimers[idx - 1U].used || !curr_value) {
        errno = EINVAL;
        return -1;
    }
    auto& tm = g_localTimers[idx - 1U];
    memset(curr_value, 0, sizeof(*curr_value));
    const uint64_t now = timerNowNs(tm.clockid);
    // Advance past expirations whose signal was never delivered (for example
    // a blocked or handler-less signal), so the remaining time is current.
    while (tm.nextFireNs != 0ULL && tm.nextFireNs <= now) {
        if (tm.intervalNs > 0ULL)
            tm.nextFireNs += tm.intervalNs;
        else
            tm.nextFireNs = 0ULL;
    }
    if (tm.nextFireNs > now) {
        const uint64_t rem           = tm.nextFireNs - now;
        curr_value->it_value.tv_sec  = static_cast<time_t>(rem / kNsPerSec);
        curr_value->it_value.tv_nsec = static_cast<long>(rem % kNsPerSec);
    }
    curr_value->it_interval.tv_sec  = static_cast<time_t>(tm.intervalNs / kNsPerSec);
    curr_value->it_interval.tv_nsec = static_cast<long>(tm.intervalNs % kNsPerSec);
    return 0;
}

/// @brief Delete POSIX timer `timerid`. @satisfies POSIX-2024-FS-001-28
int timer_delete(timer_t timerid)
{
    const size_t idx = __builtin_bit_cast(size_t, timerid);
    if (idx == 0U || idx > kMaxLocalTimers || !g_localTimers[idx - 1U].used) {
        errno = EINVAL;
        return -1;
    }
    g_localTimers[idx - 1U].used       = false;
    g_localTimers[idx - 1U].nextFireNs = 0ULL;
    ++g_localTimers[idx - 1U].threadGen;
    armEarliestItimerImpl();
    return 0;
}

/// @brief Query overrun count for POSIX timer `timerid`, resetting it to zero. @satisfies POSIX-2024-FS-001-28
int timer_getoverrun(timer_t timerid)
{
    const size_t idx = __builtin_bit_cast(size_t, timerid);
    if (idx == 0U || idx > kMaxLocalTimers || !g_localTimers[idx - 1U].used) {
        errno = EINVAL;
        return -1;
    }
    auto& tm = g_localTimers[idx - 1U];
    // A blocked notification signal never runs the delivery hook, so count
    // expirations missed since the pending one right here.
    const uint64_t now = timerNowNs(tm.clockid);
    if (tm.intervalNs > 0ULL && tm.nextFireNs != 0ULL && tm.nextFireNs <= now) {
        const uint64_t missed = (now - tm.nextFireNs) / tm.intervalNs + 1ULL;
        if (missed > 1ULL)
            tm.overruns += static_cast<int>(missed - 1ULL);
        do {
            tm.nextFireNs += tm.intervalNs;
        } while (tm.nextFireNs <= now);
    }
    const int ov = tm.overruns;
    tm.overruns  = 0;
    return ov;
}

} // extern "C"
