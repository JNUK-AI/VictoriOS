#include "../ipc/IpcClient.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/libc/TimeAndPath.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/sys/SignalState.hpp"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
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
/// @brief Maximum locally tracked System V shared memory attachments.
constexpr size_t kMaxLocalShm = 16U;
/// @brief Nanoseconds per microkernel timer tick, shared with the kernel ABI.
constexpr uint64_t kNsPerTick = victorios::abi::kNsPerTick;
/// @brief Microseconds per microkernel timer tick, shared with the kernel ABI.
constexpr uint64_t kUsPerTick = victorios::abi::kUsPerTick;
/// @brief Nanoseconds per second.
constexpr uint64_t kNsPerSec = 1000000000ULL;

/// @brief Local POSIX timer slot backed by kernel `ITIMER_REAL`.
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
    union sigval sival { };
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

/// @brief Startup payload for a detached `SIGEV_THREAD` timer worker.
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

/// @brief Local System V shared memory attachment record.
struct LocalShmAttach {
    /// @brief True when this slot tracks an active attachment.
    bool used { false };
    /// @brief Attached shared memory segment identifier.
    int shmid { -1 };
    /// @brief Mapped virtual base address in caller address space.
    void* addr { nullptr };
    /// @brief Mapped byte length.
    size_t size { 0U };
    /// @brief Local reference count for duplicate `shmat` calls.
    int refs { 0 };
};

/// @brief Per-process POSIX timer table.
LocalPosixTimer g_localTimers[kMaxLocalTimers] { };

/// @brief Sleep for the timer delay and invoke the `SIGEV_THREAD` callback.
/// @param rawArg Heap-allocated `SigevThreadArgs` pointer.
/// @return Always `nullptr`.
void* runSigevThreadTimer(void* rawArg)
{
    auto* args = static_cast<SigevThreadArgs*>(rawArg);
    const size_t slot = args->slot;
    const uint32_t gen = args->gen;
    uint64_t delayNs = args->initialNs;
    const uint64_t intervalNs = args->intervalNs;
    void (*fn)(union sigval) = args->fn;
    const union sigval sival = args->sival;
    free(args);

    for (;;) {
        struct timespec req { };
        req.tv_sec = static_cast<time_t>(delayNs / kNsPerSec);
        req.tv_nsec = static_cast<long>(delayNs % kNsPerSec);
        struct timespec rem { };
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
/// @brief Per-process System V shared memory attachment table.
LocalShmAttach g_localShm[kMaxLocalShm] { };
/// @brief Mutable `UTC` timezone label storage.
char g_tzUtc[] = "UTC";

/// @brief Parsed `TZ` rule set for the current environment.
victorios::libc::TzRule g_tzRule { };

/// @brief True when `g_tzRule` was initialised at least once.
bool g_tzInitialized = false;

/// @brief Return monotonic nanoseconds elapsed since boot from `vDSO` or kernel timer ticks.
/// @return Elapsed monotonic nanoseconds.
uint64_t nowMonotonicNs() noexcept
{
    victorios::abi::VdsoSnapshot snap { };
    const auto* vdso = reinterpret_cast<const volatile victorios::abi::VdsoClockData*>(
        victorios::mm::kUserVdsoPageAddr);
    int64_t sec = 0LL;
    int64_t nsec = 0LL;
    if (victorios::abi::readVdsoSnapshot(vdso, snap)
        && victorios::abi::computeMonotonicTimespec(snap, sec, nsec)) {
        return static_cast<uint64_t>(sec) * kNsPerSec + static_cast<uint64_t>(nsec);
    }
    const int64_t ticks = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    const uint64_t us = ticks > 0LL ? static_cast<uint64_t>(ticks) * kUsPerTick : 0ULL;
    return us * 1000ULL;
}

/// @brief Convert a `timeval` duration to 10-millisecond kernel ticks.
/// @param tv Input `timeval` duration.
/// @param valid Output flag set to false on negative or out-of-range fields.
/// @return Rounded-up tick count.
uint64_t timevalToTicks(const struct timeval& tv, bool& valid) noexcept
{
    if (tv.tv_sec < 0 || tv.tv_usec < 0 || tv.tv_usec >= 1000000L) {
        valid = false;
        return 0ULL;
    }
    valid = true;
    const uint64_t totalUs = static_cast<uint64_t>(tv.tv_sec) * 1000000ULL
        + static_cast<uint64_t>(tv.tv_usec);
    return totalUs == 0ULL ? 0ULL : ((totalUs + kUsPerTick - 1ULL) / kUsPerTick);
}

/// @brief Convert a 10-millisecond kernel tick count into a `timeval` duration.
/// @param ticks Input kernel tick count.
/// @param tv Output `timeval` structure.
void ticksToTimeval(uint64_t ticks, struct timeval& tv) noexcept
{
    const uint64_t totalUs = ticks * kUsPerTick;
    tv.tv_sec = static_cast<time_t>(totalUs / 1000000ULL);
    tv.tv_usec = static_cast<suseconds_t>(totalUs % 1000000ULL);
}

/// @brief Map a POSIX clock identifier to its kernel interval timer domain.
/// @param clockid Clock identifier (`CLOCK_*`).
/// @return `0` for wall clocks, `1` for `CLOCK_PROCESS_CPUTIME_ID`, `2` for `CLOCK_THREAD_CPUTIME_ID`.
size_t timerDomainOf(clockid_t clockid) noexcept
{
    if (clockid == CLOCK_PROCESS_CPUTIME_ID)
        return 1U;
    if (clockid == CLOCK_THREAD_CPUTIME_ID)
        return 2U;
    return 0U;
}

/// @brief Read the current time of a timer clock in nanoseconds.
/// @param clockid Clock identifier owned by the timer.
/// @return Nanoseconds on the requested clock domain.
uint64_t timerNowNs(clockid_t clockid) noexcept
{
    if (clockid == CLOCK_PROCESS_CPUTIME_ID || clockid == CLOCK_THREAD_CPUTIME_ID) {
        uint64_t cpuTicks[2] { 0ULL, 0ULL };
        const uint64_t mode = (clockid == CLOCK_PROCESS_CPUTIME_ID) ? 1ULL : 0ULL;
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks),
            reinterpret_cast<uint64_t>(cpuTicks), mode, 0ULL);
        return (cpuTicks[0] + cpuTicks[1]) * kNsPerTick;
    }
    return nowMonotonicNs();
}

/// @brief Arm or disarm the kernel interval timer for each domain's earliest active `LocalPosixTimer`.
void armEarliestItimer() noexcept;

/// @brief Advance expired local timers of one clock domain after a signal fired.
/// @param domain Clock domain index (`0` real, `1` process `CPU`, `2` thread `CPU`).
/// @param sig Signal number that triggered this hook.
void advanceExpiredTimers(size_t domain, int sig) noexcept
{
    const clockid_t domainClock = (domain == 1U) ? CLOCK_PROCESS_CPUTIME_ID
        : (domain == 2U)                         ? CLOCK_THREAD_CPUTIME_ID
                                                 : CLOCK_MONOTONIC;
    const uint64_t now = timerNowNs(domainClock);
    bool changed = false;
    for (size_t i = 0U; i < kMaxLocalTimers; ++i) {
        auto& tm = g_localTimers[i];
        if (!tm.used || timerDomainOf(tm.clockid) != domain || tm.nextFireNs == 0ULL
            || tm.nextFireNs > now)
            continue;
        // Count expirations since the last delivery for overrun reporting.
        if (tm.intervalNs > 0ULL && tm.lastDeliveredNs > 0ULL && now > tm.lastDeliveredNs) {
            const uint64_t missed = (now - tm.lastDeliveredNs) / tm.intervalNs;
            if (missed > 1ULL)
                tm.overruns += static_cast<int>(missed - 1ULL);
        }
        tm.lastDeliveredNs = now;
        if (tm.intervalNs > 0ULL) {
            // Periodic: catch up to the next future expiration.
            do {
                tm.nextFireNs += tm.intervalNs;
            } while (tm.nextFireNs <= now);
        } else {
            tm.nextFireNs = 0ULL; // One-shot disarmed.
        }
        changed = true;
        // Deliver the expiration signal for timers using a different signo.
        if (tm.notify == SIGEV_SIGNAL && tm.signo > 0 && tm.signo != sig) {
            auto& transport = victorios::libc::detail::syscallTransport();
            const int64_t tid = transport.syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
                static_cast<uint64_t>(tid), static_cast<uint64_t>(tm.signo), 0ULL);
        }
    }
    if (changed)
        armEarliestItimer();
}

} // namespace

namespace victorios::libc {

/// @brief Re-arm POSIX timers after signal `sig` was delivered (see `Signal.cpp` trampoline).
/// @param sig Delivered signal number.
void timerSignalHook(int sig) noexcept
{
    for (size_t domain = 0U; domain < 3U; ++domain)
        advanceExpiredTimers(domain, sig);
}

} // namespace victorios::libc

namespace {

/// @brief Arm or disarm the kernel interval timer for each domain's earliest active `LocalPosixTimer`.
void armEarliestItimer() noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    for (size_t domain = 0U; domain < 3U; ++domain) {
        const clockid_t domainClock = (domain == 1U) ? CLOCK_PROCESS_CPUTIME_ID
            : (domain == 2U)                         ? CLOCK_THREAD_CPUTIME_ID
                                                     : CLOCK_MONOTONIC;
        const uint64_t now = timerNowNs(domainClock);
        uint64_t soonest = UINT64_MAX;
        uint64_t interval = 0ULL;
        int soonestSig = SIGALRM;
        for (size_t i = 0U; i < kMaxLocalTimers; ++i) {
            if (g_localTimers[i].used && g_localTimers[i].notify != SIGEV_THREAD
                && timerDomainOf(g_localTimers[i].clockid) == domain
                && g_localTimers[i].nextFireNs > 0ULL && g_localTimers[i].nextFireNs < soonest) {
                soonest = g_localTimers[i].nextFireNs;
                interval = g_localTimers[i].intervalNs;
                if (g_localTimers[i].signo > 0)
                    soonestSig = g_localTimers[i].signo;
            }
        }
        if (soonest == UINT64_MAX) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetItimer),
                static_cast<uint64_t>(domain) << 56U, 0ULL, 0ULL);
            continue;
        }
        const uint64_t deltaNs = soonest > now ? (soonest - now) : kNsPerTick;
        const uint64_t valTicks = ((deltaNs + kNsPerTick - 1ULL) / kNsPerTick)
            | (static_cast<uint64_t>(static_cast<uint8_t>(soonestSig)) << 48U)
            | (static_cast<uint64_t>(domain) << 56U);
        const uint64_t intTicks = interval == 0ULL ? 0ULL : ((interval + kNsPerTick - 1ULL) / kNsPerTick);
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetItimer),
            valTicks, intTicks, 0ULL);
    }
}

/// @brief Convert a `victorios::libc::CalendarTime` into a C `struct tm`.
/// @param cal Source `CalendarTime` record.
/// @param out Destination `struct tm` record.
void calendarToStructTm(const victorios::libc::CalendarTime& cal, struct tm& out) noexcept
{
    out.tm_sec = cal.sec;
    out.tm_min = cal.min;
    out.tm_hour = cal.hour;
    out.tm_mday = cal.mday;
    out.tm_mon = cal.mon;
    out.tm_year = cal.year;
    out.tm_wday = cal.wday;
    out.tm_yday = cal.yday;
    out.tm_isdst = cal.isdst;
    out.tm_gmtoff = cal.gmtoff;
    static char sZoneBuf[16] { };
    (void)victorios::libc::strCpy(sZoneBuf, cal.zone[0] != '\0' ? cal.zone : g_tzUtc);
    out.tm_zone = sZoneBuf;
}

/// @brief Convert a C `struct tm` into a `victorios::libc::CalendarTime`.
/// @param src Source `struct tm` record.
/// @param cal Destination `CalendarTime` record.
void structTmToCalendar(const struct tm& src, victorios::libc::CalendarTime& cal) noexcept
{
    cal.sec = src.tm_sec;
    cal.min = src.tm_min;
    cal.hour = src.tm_hour;
    cal.mday = src.tm_mday;
    cal.mon = src.tm_mon;
    cal.year = src.tm_year;
    cal.wday = src.tm_wday;
    cal.yday = src.tm_yday;
    cal.isdst = src.tm_isdst;
    cal.gmtoff = src.tm_gmtoff;
    (void)victorios::libc::strCpy(cal.zone, src.tm_zone != nullptr ? src.tm_zone : "UTC");
}

} // namespace

extern "C" {

/// @brief Standard and daylight timezone names.
char* tzname[2] = { g_tzUtc, g_tzUtc };
/// @brief Seconds west of `UTC`.
long timezone = 0L;
/// @brief Non-zero when daylight saving time applies.
int daylight = 0;

/// @brief Initialise timezone variables from the `TZ` environment variable.
void tzset(void)
{
    const char* tz = getenv("TZ");
    victorios::libc::TzRule rule { };
    bool ok = false;
    if (tz != nullptr && tz[0] != '\0')
        ok = victorios::libc::parseTzSpec(tz, rule);
    if (!ok) {
        rule = victorios::libc::TzRule { };
        (void)victorios::libc::strCpy(rule.stdName, "UTC");
        (void)victorios::libc::strCpy(rule.dstName, "UTC");
        rule.valid = true;
    }
    g_tzRule = rule;
    g_tzInitialized = true;
    tzname[0] = g_tzRule.stdName;
    tzname[1] = g_tzRule.hasDst ? g_tzRule.dstName : g_tzRule.stdName;
    timezone = static_cast<long>(g_tzRule.stdWestSec);
    daylight = g_tzRule.hasDst ? 1 : 0;
}

/// @brief Fill `ts` with current calendar time for `base` (`TIME_UTC`).
/// @param ts Output `timespec` structure.
/// @param base Time base constant (`TIME_UTC`).
/// @return `base` on success, or `0` on failure.
int timespec_get(struct timespec* ts, int base)
{
    if (ts == nullptr || base != TIME_UTC)
        return 0;
    return clock_gettime(CLOCK_REALTIME, ts) == 0 ? base : 0;
}

/// @brief Read current time from clock `clk_id` into `tp`.
/// @param clk_id Clock identifier (`CLOCK_REALTIME`, `CLOCK_MONOTONIC`, or CPU clock).
/// @param tp Output `timespec` pointer.
/// @return Zero on success, or `-1` with `errno` set.
int clock_gettime(clockid_t clk_id, struct timespec* tp)
{
    if (!tp) {
        errno = EINVAL;
        return -1;
    }
    if (clk_id == CLOCK_REALTIME || clk_id == CLOCK_REALTIME_COARSE) {
        victorios::abi::VdsoSnapshot snap { };
        const auto* vdso = reinterpret_cast<const volatile victorios::abi::VdsoClockData*>(
            victorios::mm::kUserVdsoPageAddr);
        int64_t wallSec = 0LL;
        int64_t wallNsec = 0LL;
        if (victorios::abi::readVdsoSnapshot(vdso, snap)
            && victorios::abi::computeRealtimeTimespec(snap, wallSec, wallNsec)) {
            tp->tv_sec = static_cast<time_t>(wallSec);
            tp->tv_nsec = static_cast<long>(wallNsec);
            return 0;
        }
        if (victorios::libc::detail::syscallTransport().syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::WallClock),
                0ULL, reinterpret_cast<uint64_t>(&wallSec),
                reinterpret_cast<uint64_t>(&wallNsec))
            == 0LL) {
            tp->tv_sec = static_cast<time_t>(wallSec);
            tp->tv_nsec = static_cast<long>(wallNsec);
            return 0;
        }
        const int64_t ticks = victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
        const uint64_t us = ticks > 0LL ? static_cast<uint64_t>(ticks) * kUsPerTick : 0ULL;
        tp->tv_sec = static_cast<time_t>(us / 1000000ULL) + 1700000000LL;
        tp->tv_nsec = static_cast<long>((us % 1000000ULL) * 1000ULL);
        return 0;
    }
    if (clk_id == CLOCK_MONOTONIC || clk_id == CLOCK_MONOTONIC_COARSE
        || clk_id == CLOCK_MONOTONIC_RAW || clk_id == CLOCK_BOOTTIME) {
        victorios::abi::VdsoSnapshot snap { };
        const auto* vdso = reinterpret_cast<const volatile victorios::abi::VdsoClockData*>(
            victorios::mm::kUserVdsoPageAddr);
        int64_t monoSec = 0LL;
        int64_t monoNsec = 0LL;
        if (victorios::abi::readVdsoSnapshot(vdso, snap)
            && victorios::abi::computeMonotonicTimespec(snap, monoSec, monoNsec)) {
            tp->tv_sec = static_cast<time_t>(monoSec);
            tp->tv_nsec = static_cast<long>(monoNsec);
            return 0;
        }
        const uint64_t ns = nowMonotonicNs();
        tp->tv_sec = static_cast<time_t>(ns / kNsPerSec);
        tp->tv_nsec = static_cast<long>(ns % kNsPerSec);
        return 0;
    }
    if (clk_id == CLOCK_PROCESS_CPUTIME_ID || clk_id == CLOCK_THREAD_CPUTIME_ID) {
        uint64_t cpuTicks[2] { 0ULL, 0ULL };
        // Mode 1 sums user and system ticks across the whole thread group;
        // mode 0 returns the calling thread only.
        const uint64_t mode = (clk_id == CLOCK_PROCESS_CPUTIME_ID) ? 1ULL : 0ULL;
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks),
            reinterpret_cast<uint64_t>(cpuTicks), mode, 0ULL);
        const uint64_t ns = (cpuTicks[0] + cpuTicks[1]) * kNsPerTick;
        tp->tv_sec = static_cast<time_t>(ns / kNsPerSec);
        tp->tv_nsec = static_cast<long>(ns % kNsPerSec);
        return 0;
    }
    errno = EINVAL;
    return -1;
}

/// @brief Set current time for `clk_id`.
/// @param clk_id Clock identifier (`CLOCK_REALTIME`).
/// @param tp New timestamp value.
/// @return Zero on success, or `-1`.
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
        victorios::ipc::IpcMessage rep { };
        rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::SetWallClock, static_cast<uint64_t>(tp->tv_sec),
            static_cast<uint64_t>(tp->tv_nsec), 0ULL, rep);
    }
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    // Re-evaluate absolute CLOCK_REALTIME timer deadlines against the new
    // clock value; a deadline already in the past expires immediately.
    {
        const uint64_t newRealNs = static_cast<uint64_t>(tp->tv_sec) * kNsPerSec
            + static_cast<uint64_t>(tp->tv_nsec);
        const uint64_t monoNow = nowMonotonicNs();
        bool changed = false;
        for (size_t i = 0U; i < kMaxLocalTimers; ++i) {
            auto& tm = g_localTimers[i];
            if (!tm.used || tm.clockid != CLOCK_REALTIME || tm.absRealNs == 0ULL)
                continue;
            const uint64_t delta = tm.absRealNs > newRealNs ? (tm.absRealNs - newRealNs) : 0ULL;
            tm.nextFireNs = monoNow + (delta == 0ULL ? 1ULL : delta);
            changed = true;
        }
        if (changed)
            armEarliestItimer();
    }
    return 0;
}

/// @brief Query resolution of `clk_id`.
/// @param clk_id Clock identifier (`CLOCK_*`).
/// @param res Optional output resolution structure.
/// @return Zero on success, or `-1`.
int clock_getres(clockid_t clk_id, struct timespec* res)
{
    if (clk_id != CLOCK_REALTIME && clk_id != CLOCK_REALTIME_COARSE && clk_id != CLOCK_MONOTONIC
        && clk_id != CLOCK_MONOTONIC_COARSE && clk_id != CLOCK_MONOTONIC_RAW
        && clk_id != CLOCK_BOOTTIME && clk_id != CLOCK_PROCESS_CPUTIME_ID
        && clk_id != CLOCK_THREAD_CPUTIME_ID) {
        errno = EINVAL;
        return -1;
    }
    if (res) {
        res->tv_sec = 0;
        res->tv_nsec = static_cast<long>(kNsPerTick);
    }
    return 0;
}

/// @brief Read current wall-clock time into `tv`.
/// @param tv Output `timeval` pointer.
/// @param tz Optional timezone output pointer.
/// @return Zero on success, or `-1`.
int gettimeofday(struct timeval* tv, struct timezone* tz)
{
    if (tv) {
        struct timespec ts { };
        if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
            return -1;
        tv->tv_sec = ts.tv_sec;
        tv->tv_usec = static_cast<suseconds_t>(ts.tv_nsec / 1000L);
    }
    if (tz) {
        tz->tz_minuteswest = 0;
        tz->tz_dsttime = 0;
    }
    return 0;
}

/// @brief Set current wall-clock time from `tv`.
/// @param tv New `timeval` pointer.
/// @param tz Optional timezone input pointer.
/// @return Zero on success, or `-1`.
int settimeofday(const struct timeval* tv, const struct timezone* tz)
{
    (void)tz;
    if (!tv || tv->tv_sec < 0 || tv->tv_usec < 0 || tv->tv_usec >= 1000000L) {
        errno = EINVAL;
        return -1;
    }
    struct timespec ts { };
    ts.tv_sec = tv->tv_sec;
    ts.tv_nsec = static_cast<long>(tv->tv_usec) * 1000L;
    return clock_settime(CLOCK_REALTIME, &ts);
}

/// @brief Return current epoch seconds and optionally store into `tloc`.
/// @param tloc Optional output pointer.
/// @return Current Unix epoch seconds, or `-1` on error.
time_t time(time_t* tloc)
{
    struct timespec ts { };
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
        return static_cast<time_t>(-1);
    if (tloc)
        *tloc = ts.tv_sec;
    return ts.tv_sec;
}

/// @brief Read processor time consumed by the calling process.
/// @return CPU time in `CLOCKS_PER_SEC` units, or `(clock_t)-1`.
extern "C" clock_t clock(void)
{
    uint64_t cpuTicks[2] { 0ULL, 0ULL };
    const int64_t total = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks),
        reinterpret_cast<uint64_t>(cpuTicks), 1ULL, 0ULL);
    const clock_t cpu = static_cast<clock_t>(cpuTicks[0] + cpuTicks[1]);
    // Kernel ticks are 10 ms; CLOCKS_PER_SEC is 1000000, so scale by 100.
    const clock_t scaled = (total > 0LL)
        ? static_cast<clock_t>(total) * (static_cast<clock_t>(CLOCKS_PER_SEC) / 100)
        : (cpu > 0 ? cpu * (static_cast<clock_t>(CLOCKS_PER_SEC) / 100) : 0);
    return scaled > 0 ? scaled : static_cast<clock_t>(-1);
}

/// @brief Get the `CPU`-time clock identifier of a process.
/// @param pid Target process id, or zero for the calling process.
/// @param clk_id Output clock identifier.
/// @return Zero on success, or an `errno` code.
extern "C" int clock_getcpuclockid(pid_t pid, clockid_t* clk_id)
{
    if (clk_id == nullptr)
        return EINVAL;
    if (pid != 0 && kill(pid, 0) != 0)
        return errno == EPERM ? EPERM : ESRCH;
    *clk_id = CLOCK_PROCESS_CPUTIME_ID;
    return 0;
}

/// @brief Query process and child `CPU` times and elapsed clock ticks.
/// @param buf Optional output `tms` structure.
/// @return Elapsed clock ticks since boot.
clock_t times(struct tms* buf)
{
    uint64_t cpuTicks[2] { 0ULL, 0ULL };
    // Mode 1: process-wide user and system CPU tick sums (POSIX times()).
    const int64_t ticks = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks),
        buf ? reinterpret_cast<uint64_t>(cpuTicks) : 0ULL, 1ULL, 0ULL);
    if (buf) {
        memset(buf, 0, sizeof(*buf));
        buf->tms_utime = static_cast<clock_t>(cpuTicks[0]);
        buf->tms_stime = static_cast<clock_t>(cpuTicks[1]);
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep { };
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::GetRusage, static_cast<uint64_t>(-1LL), 0ULL, 0ULL, rep);
        if (rc == 0LL) {
            buf->tms_cutime = static_cast<clock_t>(rep.regs[1]);
            buf->tms_cstime = static_cast<clock_t>(rep.regs[2]);
        }
    }
    return static_cast<clock_t>(ticks > 0LL ? ticks : 0LL);
}

/// @brief Snapshot per-signal delivery counters into `seen`.
/// @param seen Output array of 65 counters.
void snapshotSignalCounts(uint64_t* seen) noexcept
{
    for (int s = 1; s <= 64; ++s)
        seen[s] = victorios::libc::sigDeliveredCounts[s];
}

/// @brief Check whether any user signal handler ran since `seen` was captured.
/// @param seen Previous counter snapshot.
/// @return True when at least one signal count changed.
bool anySignalDelivered(const uint64_t* seen) noexcept
{
    for (int s = 1; s <= 64; ++s) {
        if (s == victorios::sys::kSigNumCancel)
            continue;
        if (victorios::libc::sigDeliveredCounts[s] != seen[s])
            return true;
    }
    return false;
}

/// @brief Reset all process-local `POSIX` timers and disarm `ITIMER_REAL` in a forked child.
extern "C" void __victorios_timers_reset_fork(void) noexcept
{
    for (size_t i = 0U; i < kMaxLocalTimers; ++i)
        g_localTimers[i] = LocalPosixTimer { };
    struct itimerval zero { };
    (void)setitimer(ITIMER_REAL, &zero, nullptr);
}

/// @brief Sleep for at least `req` elapsed time.
/// @param req Requested sleep duration.
/// @param rem Optional remaining duration output on signal interruption.
/// @return Zero on success, or `-1`.
int nanosleep(const struct timespec* req, struct timespec* rem)
{
    if (!req || req->tv_sec < 0 || req->tv_nsec < 0
        || req->tv_nsec >= static_cast<long>(kNsPerSec)) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t totalNs = static_cast<uint64_t>(req->tv_sec) * kNsPerSec
        + static_cast<uint64_t>(req->tv_nsec);
    uint64_t remTicks = totalNs == 0ULL ? 0ULL : ((totalNs + kNsPerTick - 1ULL) / kNsPerTick);
    if (remTicks > 0ULL) {
        pthread_testcancel();
        int sleeper = 0;
        uint64_t seen[65] { };
        snapshotSignalCounts(seen);
        const int64_t startTicks = victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
        const uint64_t deadlineTick = static_cast<uint64_t>(startTicks) + remTicks;
        for (;;) {
            const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                reinterpret_cast<uint64_t>(&sleeper), 0ULL, remTicks);
            pthread_testcancel();
            if (rc != victorios::abi::kErrIntr)
                break;
            const int64_t endTicks = victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
            const uint64_t nowTick = endTicks > 0LL ? static_cast<uint64_t>(endTicks) : 0ULL;
            remTicks = nowTick < deadlineTick ? (deadlineTick - nowTick) : 0ULL;
            if (!anySignalDelivered(seen)) {
                // Interrupted by SIGSTOP/SIGCONT (no user handler): resume sleeping.
                if (remTicks == 0ULL)
                    break;
                continue;
            }
            const uint64_t remNs = remTicks * kNsPerTick;
            if (rem) {
                rem->tv_sec = static_cast<time_t>(remNs / kNsPerSec);
                rem->tv_nsec = static_cast<long>(remNs % kNsPerSec);
            }
            errno = EINTR;
            return -1;
        }
    }
    if (rem) {
        rem->tv_sec = 0;
        rem->tv_nsec = 0L;
    }
    return 0;
}

/// @brief Sleep on a clock with absolute or relative time.
/// @param clockId Clock identifier.
/// @param flags Zero for relative, `TIMER_ABSTIME` for absolute.
/// @param req Requested duration or absolute time.
/// @param rem Optional remaining duration on interruption.
/// @return Zero on success, or POSIX error code.
extern "C" int clock_nanosleep(clockid_t clockId, int flags, const struct timespec* req,
    struct timespec* rem)
{
    if (req == nullptr || req->tv_sec < 0 || req->tv_nsec < 0
        || req->tv_nsec >= static_cast<long>(kNsPerSec)) {
        return EINVAL;
    }
    if (clockId != CLOCK_REALTIME && clockId != CLOCK_MONOTONIC
        && clockId != CLOCK_MONOTONIC_RAW && clockId != CLOCK_REALTIME_COARSE
        && clockId != CLOCK_MONOTONIC_COARSE && clockId != CLOCK_BOOTTIME) {
        return EINVAL;
    }
    struct timespec rel { *req };
    if ((flags & TIMER_ABSTIME) != 0 && clockId == CLOCK_REALTIME) {
        // Absolute realtime sleep: the kernel tracks the deadline against
        // CLOCK_REALTIME and re-evaluates it when clock_settime changes the
        // clock. The remaining time is undefined for absolute sleeps.
        const uint64_t absNs = static_cast<uint64_t>(req->tv_sec) * kNsPerSec
            + static_cast<uint64_t>(req->tv_nsec);
        int sleeper = 0;
        pthread_testcancel();
        const int64_t rc = victorios::libc::detail::syscallTransport().syscall4(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            reinterpret_cast<uint64_t>(&sleeper), 0ULL, absNs, 1ULL);
        pthread_testcancel();
        if (rc == victorios::abi::kErrIntr)
            return EINTR;
        return 0;
    }
    if ((flags & TIMER_ABSTIME) != 0) {
        struct timespec now { };
        if (clock_gettime(clockId, &now) != 0)
            return EINVAL;
        rel.tv_sec = req->tv_sec - now.tv_sec;
        rel.tv_nsec = req->tv_nsec - now.tv_nsec;
        if (rel.tv_nsec < 0) {
            rel.tv_sec -= 1;
            rel.tv_nsec += static_cast<long>(kNsPerSec);
        }
        if (rel.tv_sec < 0) {
            rel.tv_sec = 0;
            rel.tv_nsec = 0;
        }
    }
    if (nanosleep(&rel, rem) != 0)
        return errno;
    return 0;
}

/// @brief Suspend process execution for `seconds`.
/// @param seconds Number of seconds to sleep.
/// @return Zero on completion, or unslept seconds on interruption.
unsigned int sleep(unsigned int seconds)
{
    struct timespec req { static_cast<time_t>(seconds), 0L };
    struct timespec rem { 0, 0L };
    if (nanosleep(&req, &rem) == 0)
        return 0U;
    return static_cast<unsigned int>(rem.tv_sec);
}

/// @brief Suspend execution for `usec` microseconds.
/// @param usec Microsecond duration (`< 1000000` or larger).
/// @return Zero on success, or `-1`.
int usleep(useconds_t usec)
{
    struct timespec req {
        static_cast<time_t>(usec / 1000000U),
        static_cast<long>((usec % 1000000U) * 1000U)
    };
    return nanosleep(&req, nullptr);
}

/// @brief Validate an interval timer selector and map it to its default signal.
/// @param which Timer identifier (`ITIMER_REAL`, `ITIMER_VIRTUAL`, or `ITIMER_PROF`).
/// @param sigOut Output default signal number for the timer.
/// @return True when `which` is valid.
bool itimerToSig(int which, int& sigOut) noexcept
{
    switch (which) {
    case ITIMER_REAL:
        sigOut = SIGALRM;
        return true;
    case ITIMER_VIRTUAL:
        sigOut = SIGVTALRM;
        return true;
    case ITIMER_PROF:
        sigOut = SIGPROF;
        return true;
    default:
        return false;
    }
}

/// @brief Query current value of interval timer `which`.
/// @param which Timer identifier (`ITIMER_REAL`, `ITIMER_VIRTUAL`, or `ITIMER_PROF`).
/// @param curr_value Output `itimerval` pointer.
/// @return Zero on success, or `-1`.
int getitimer(int which, struct itimerval* curr_value)
{
    int sig = 0;
    if (!itimerToSig(which, sig) || !curr_value) {
        errno = EINVAL;
        return -1;
    }
    uint64_t pair[2] { 0ULL, 0ULL };
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetItimer), reinterpret_cast<uint64_t>(pair),
        static_cast<uint64_t>(which), 0ULL);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    ticksToTimeval(pair[0], curr_value->it_value);
    ticksToTimeval(pair[1], curr_value->it_interval);
    return 0;
}

/// @brief Arm or disarm interval timer `which`.
/// @param which Timer identifier (`ITIMER_REAL`, `ITIMER_VIRTUAL`, or `ITIMER_PROF`).
/// @param new_value New timer specification.
/// @param old_value Optional previous specification output.
/// @return Zero on success, or `-1`.
int setitimer(int which, const struct itimerval* new_value, struct itimerval* old_value)
{
    int sig = 0;
    if (!itimerToSig(which, sig) || !new_value) {
        errno = EINVAL;
        return -1;
    }
    bool valid1 = true;
    bool valid2 = true;
    const uint64_t valTicks = timevalToTicks(new_value->it_value, valid1);
    const uint64_t intTicks = timevalToTicks(new_value->it_interval, valid2);
    if (!valid1 || !valid2) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t packed = valTicks
        | (static_cast<uint64_t>(static_cast<uint8_t>(sig)) << 48U)
        | (static_cast<uint64_t>(static_cast<uint8_t>(which)) << 56U);
    uint64_t oldPair[2] { 0ULL, 0ULL };
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SetItimer), packed, intTicks,
        old_value ? reinterpret_cast<uint64_t>(oldPair) : 0ULL, static_cast<uint64_t>(which));
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (old_value) {
        ticksToTimeval(oldPair[0], old_value->it_value);
        ticksToTimeval(oldPair[1], old_value->it_interval);
    }
    return 0;
}

/// @brief Schedule `SIGALRM` delivery after `seconds`.
/// @param seconds Delay in seconds, or `0` to cancel pending alarm.
/// @return Remaining seconds from any previously scheduled alarm.
unsigned int alarm(unsigned int seconds)
{
    struct itimerval next { };
    struct itimerval prev { };
    next.it_value.tv_sec = static_cast<time_t>(seconds);
    next.it_value.tv_usec = 0;
    if (setitimer(ITIMER_REAL, &next, &prev) != 0)
        return 0U;
    unsigned int rem = static_cast<unsigned int>(prev.it_value.tv_sec);
    if (prev.it_value.tv_usec > 0 && rem == 0U)
        rem = 1U;
    return rem;
}

/// @brief Create a per-process POSIX interval timer.
/// @param clockid Clock identifier (`CLOCK_REALTIME`, `CLOCK_MONOTONIC`, `CLOCK_BOOTTIME`, or a `CPU`-time clock).
/// @param sevp Optional signal notification specification.
/// @param timerid Output timer handle pointer.
/// @return Zero on success, or `-1`.
int timer_create(clockid_t clockid, struct sigevent* sevp, timer_t* timerid)
{
    if (!timerid
        || (clockid != CLOCK_REALTIME && clockid != CLOCK_MONOTONIC && clockid != CLOCK_BOOTTIME
            && clockid != CLOCK_PROCESS_CPUTIME_ID && clockid != CLOCK_THREAD_CPUTIME_ID)) {
        errno = EINVAL;
        return -1;
    }
    for (size_t i = 0U; i < kMaxLocalTimers; ++i) {
        if (!g_localTimers[i].used) {
            g_localTimers[i].used = true;
            g_localTimers[i].clockid = clockid;
            g_localTimers[i].notify = sevp ? sevp->sigev_notify : SIGEV_SIGNAL;
            g_localTimers[i].signo = sevp ? sevp->sigev_signo : SIGALRM;
            if (sevp)
                g_localTimers[i].sival = sevp->sigev_value;
            g_localTimers[i].nextFireNs = 0ULL;
            g_localTimers[i].intervalNs = 0ULL;
            g_localTimers[i].overruns = 0;
            g_localTimers[i].lastDeliveredNs = 0ULL;
            g_localTimers[i].notifyFn = sevp ? sevp->sigev_notify_function : nullptr;
            ++g_localTimers[i].threadGen;
            *timerid = reinterpret_cast<timer_t>(i + 1U);
            return 0;
        }
    }
    errno = EAGAIN;
    return -1;
}

/// @brief Arm or disarm POSIX timer `timerid`.
/// @param timerid Target timer handle.
/// @param flags Timer flags (`TIMER_ABSTIME`).
/// @param new_value New expiration and interval specification.
/// @param old_value Optional previous specification output.
/// @return Zero on success, or `-1`.
int timer_settime(
    timer_t timerid, int flags, const struct itimerspec* new_value, struct itimerspec* old_value)
{
    const size_t idx = reinterpret_cast<size_t>(timerid);
    if (idx == 0U || idx > kMaxLocalTimers || !g_localTimers[idx - 1U].used || !new_value) {
        errno = EINVAL;
        return -1;
    }
    if (new_value->it_value.tv_sec < 0
        || new_value->it_value.tv_nsec < 0
        || new_value->it_value.tv_nsec >= static_cast<long>(kNsPerSec)
        || new_value->it_interval.tv_sec < 0
        || new_value->it_interval.tv_nsec < 0
        || new_value->it_interval.tv_nsec >= static_cast<long>(kNsPerSec)) {
        errno = EINVAL;
        return -1;
    }
    auto& tm = g_localTimers[idx - 1U];
    ++tm.threadGen;
    const uint64_t now = timerNowNs(tm.clockid);
    if (old_value) {
        memset(old_value, 0, sizeof(*old_value));
        if (tm.nextFireNs > now) {
            const uint64_t rem = tm.nextFireNs - now;
            old_value->it_value.tv_sec = static_cast<time_t>(rem / kNsPerSec);
            old_value->it_value.tv_nsec = static_cast<long>(rem % kNsPerSec);
        }
        old_value->it_interval.tv_sec = static_cast<time_t>(tm.intervalNs / kNsPerSec);
        old_value->it_interval.tv_nsec = static_cast<long>(tm.intervalNs % kNsPerSec);
    }
    const uint64_t valNs = static_cast<uint64_t>(new_value->it_value.tv_sec) * kNsPerSec
        + static_cast<uint64_t>(new_value->it_value.tv_nsec);
    tm.intervalNs = static_cast<uint64_t>(new_value->it_interval.tv_sec) * kNsPerSec
        + static_cast<uint64_t>(new_value->it_interval.tv_nsec);
    if (valNs == 0ULL) {
        tm.nextFireNs = 0ULL;
        tm.absRealNs = 0ULL;
    } else if ((flags & TIMER_ABSTIME) != 0) {
        struct timespec clkNowTs { };
        (void)clock_gettime(tm.clockid, &clkNowTs);
        const uint64_t clkNow = static_cast<uint64_t>(clkNowTs.tv_sec) * kNsPerSec
            + static_cast<uint64_t>(clkNowTs.tv_nsec);
        // Deadlines are tracked on the domain (monotonic) base, so convert
        // the absolute value on the timer's own clock into a relative delta.
        const uint64_t delta = valNs > clkNow ? (valNs - clkNow) : kNsPerTick;
        tm.nextFireNs = now + delta;
        // Remember the absolute realtime deadline so clock_settime can
        // re-evaluate this timer against the new clock value.
        tm.absRealNs = (tm.clockid == CLOCK_REALTIME) ? valNs : 0ULL;
    } else {
        tm.nextFireNs = now + valNs;
        tm.absRealNs = 0ULL;
    }
    if (tm.notify == SIGEV_THREAD) {
        if (valNs > 0ULL && tm.notifyFn != nullptr) {
            auto* args = static_cast<SigevThreadArgs*>(malloc(sizeof(SigevThreadArgs)));
            if (!args) {
                errno = EAGAIN;
                return -1;
            }
            args->slot = idx - 1U;
            args->gen = tm.threadGen;
            args->initialNs = valNs;
            args->intervalNs = tm.intervalNs;
            args->fn = tm.notifyFn;
            args->sival = tm.sival;
            pthread_t tid { };
            pthread_attr_t attr { };
            (void)pthread_attr_init(&attr);
            (void)pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
            const int rc = pthread_create(&tid, &attr, runSigevThreadTimer, args);
            (void)pthread_attr_destroy(&attr);
            if (rc != 0) {
                free(args);
                errno = rc;
                return -1;
            }
        }
        return 0;
    }
    armEarliestItimer();
    return 0;
}

/// @brief Query remaining time on POSIX timer `timerid`.
/// @param timerid Target timer handle.
/// @param curr_value Output specification structure.
/// @return Zero on success, or `-1`.
int timer_gettime(timer_t timerid, struct itimerspec* curr_value)
{
    const size_t idx = reinterpret_cast<size_t>(timerid);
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
        const uint64_t rem = tm.nextFireNs - now;
        curr_value->it_value.tv_sec = static_cast<time_t>(rem / kNsPerSec);
        curr_value->it_value.tv_nsec = static_cast<long>(rem % kNsPerSec);
    }
    curr_value->it_interval.tv_sec = static_cast<time_t>(tm.intervalNs / kNsPerSec);
    curr_value->it_interval.tv_nsec = static_cast<long>(tm.intervalNs % kNsPerSec);
    return 0;
}

/// @brief Delete POSIX timer `timerid`.
/// @param timerid Target timer handle.
/// @return Zero on success, or `-1`.
int timer_delete(timer_t timerid)
{
    const size_t idx = reinterpret_cast<size_t>(timerid);
    if (idx == 0U || idx > kMaxLocalTimers || !g_localTimers[idx - 1U].used) {
        errno = EINVAL;
        return -1;
    }
    g_localTimers[idx - 1U].used = false;
    g_localTimers[idx - 1U].nextFireNs = 0ULL;
    ++g_localTimers[idx - 1U].threadGen;
    armEarliestItimer();
    return 0;
}

/// @brief Query overrun count for POSIX timer `timerid`, resetting it to zero.
/// @param timerid Target timer handle.
/// @return Overrun count (`0` when none), or `-1`.
int timer_getoverrun(timer_t timerid)
{
    const size_t idx = reinterpret_cast<size_t>(timerid);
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
    tm.overruns = 0;
    return ov;
}

/// @brief Convert epoch seconds `*timep` to `UTC` `struct tm` into `result`.
/// @param timep Input epoch seconds pointer.
/// @param result Output calendar time structure.
/// @return `result` on success, or `NULL`.
struct tm* gmtime_r(const time_t* timep, struct tm* result)
{
    if (!timep || !result) {
        errno = EINVAL;
        return nullptr;
    }
    victorios::libc::CalendarTime cal { };
    victorios::libc::epochToCalendar(static_cast<int64_t>(*timep), cal);
    calendarToStructTm(cal, *result);
    return result;
}

/// @brief Convert epoch seconds `*timep` to `UTC` `struct tm` using static buffer.
/// @param timep Input epoch seconds pointer.
/// @return Pointer to static `struct tm`, or `NULL`.
struct tm* gmtime(const time_t* timep)
{
    static struct tm sTm { };
    return gmtime_r(timep, &sTm);
}

/// @brief Convert epoch seconds `*timep` to local `struct tm` into `result`.
/// @param timep Input epoch seconds pointer.
/// @param result Output calendar time structure.
/// @return `result` on success, or `NULL`.
struct tm* localtime_r(const time_t* timep, struct tm* result)
{
    if (!timep || !result) {
        errno = EINVAL;
        return nullptr;
    }
    if (!g_tzInitialized)
        tzset();
    victorios::libc::CalendarTime cal { };
    victorios::libc::epochToCalendar(static_cast<int64_t>(*timep), cal);
    int64_t east = 0LL;
    const char* zone = g_tzUtc;
    const bool dst = victorios::libc::tzLocalInfo(
        g_tzRule, static_cast<int64_t>(*timep), east, zone);
    if (east != 0LL)
        victorios::libc::epochToCalendar(static_cast<int64_t>(*timep) + east, cal);
    cal.isdst = dst ? 1 : 0;
    cal.gmtoff = static_cast<long>(east);
    (void)victorios::libc::strCpy(cal.zone, zone);
    calendarToStructTm(cal, *result);
    return result;
}

/// @brief Convert epoch seconds `*timep` to local `struct tm` using static buffer.
/// @param timep Input epoch seconds pointer.
/// @return Pointer to static `struct tm`, or `NULL`.
struct tm* localtime(const time_t* timep)
{
    static struct tm sLocalTm { };
    return localtime_r(timep, &sLocalTm);
}

/// @brief Normalise `tm` and convert to Unix epoch seconds.
/// @param tm Calendar time structure.
/// @return Unix epoch seconds, or `-1`.
time_t mktime(struct tm* tm)
{
    if (!tm) {
        errno = EINVAL;
        return static_cast<time_t>(-1);
    }
    if (!g_tzInitialized)
        tzset();
    victorios::libc::CalendarTime cal { };
    structTmToCalendar(*tm, cal);
    int64_t east = 0LL;
    const int64_t epoch = victorios::libc::tzLocalToUtc(g_tzRule, cal, east);
    const char* zone = g_tzRule.stdName;
    (void)victorios::libc::tzLocalInfo(g_tzRule, epoch, east, zone);
    cal.gmtoff = static_cast<long>(east);
    (void)victorios::libc::strCpy(cal.zone, zone);
    calendarToStructTm(cal, *tm);
    return static_cast<time_t>(epoch);
}

/// @brief Compute difference in seconds between `time1` and `time0`.
/// @param time1 End epoch time.
/// @param time0 Start epoch time.
/// @return Elapsed seconds as `double`.
double difftime(time_t time1, time_t time0)
{
    return static_cast<double>(time1) - static_cast<double>(time0);
}

/// @brief Format broken-down time `tm` into `buf`.
/// @param tm Input calendar time.
/// @param buf Output buffer of at least `26` bytes.
/// @return `buf` on success, or `NULL`.
char* asctime_r(const struct tm* tm, char* buf)
{
    if (!tm || !buf) {
        errno = EINVAL;
        return nullptr;
    }
    constexpr const char* kDays[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    constexpr const char* kMons[12]
        = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    const int wday = (tm->tm_wday >= 0 && tm->tm_wday < 7) ? tm->tm_wday : 0;
    const int mon = (tm->tm_mon >= 0 && tm->tm_mon < 12) ? tm->tm_mon : 0;
    snprintf(buf, 26U, "%.3s %.3s%3d %.2d:%.2d:%.2d %d\n", kDays[wday], kMons[mon], tm->tm_mday,
        tm->tm_hour, tm->tm_min, tm->tm_sec, tm->tm_year + 1900);
    return buf;
}

/// @brief Format broken-down time `tm` into a static buffer.
/// @param tm Input calendar time.
/// @return Pointer to static formatted string, or `NULL`.
char* asctime(const struct tm* tm)
{
    static char sAscBuf[32] { };
    return asctime_r(tm, sAscBuf);
}

/// @brief Format epoch seconds `*timep` into `buf`.
/// @param timep Input epoch seconds pointer.
/// @param buf Output buffer of at least `26` bytes.
/// @return `buf` on success, or `NULL`.
char* ctime_r(const time_t* timep, char* buf)
{
    struct tm cal { };
    if (!localtime_r(timep, &cal))
        return nullptr;
    return asctime_r(&cal, buf);
}

/// @brief Format epoch seconds `*timep` into a static buffer.
/// @param timep Input epoch seconds pointer.
/// @return Pointer to static formatted string, or `NULL`.
char* ctime(const time_t* timep)
{
    static char sCtimeBuf[32] { };
    return ctime_r(timep, sCtimeBuf);
}

/// @brief Format `tm` according to `format` into `s` (up to `max` bytes).
/// @param s Destination buffer.
/// @param max Byte capacity of `s`.
/// @param format Format string.
/// @param tm Input calendar time.
/// @return Bytes written excluding null terminator, or `0`.
size_t strftime(char* s, size_t max, const char* format, const struct tm* tm)
{
    if (!s || max == 0U || !format || !tm)
        return 0U;
    victorios::libc::CalendarTime cal { };
    structTmToCalendar(*tm, cal);
    return victorios::libc::formatStrftime(s, max, format, cal);
}

/// @brief Format `tm` using locale `locale` into `s` (up to `max` bytes).
/// @param s Destination buffer.
/// @param max Byte capacity of `s`.
/// @param format Format string.
/// @param tm Input calendar time.
/// @param locale Locale handle (currently ignored; uses active format).
/// @return Bytes written excluding null terminator, or `0`.
size_t strftime_l(char* s, size_t max, const char* format, const struct tm* tm, locale_t locale)
{
    (void)locale;
    return strftime(s, max, format, tm);
}

/// @brief Error variable set by `getdate`.
int getdate_err = 0;

/// @brief Parse a date string into a `tm` using `getdate` rules.
/// @param string Input date string.
/// @return Pointer to a static `tm`, or `NULL` with `getdate_err` set.
struct tm* getdate(const char* string)
{
    (void)string;
    const char* mask = getenv("DATEMSK");
    if (mask == nullptr || mask[0] == '\0') {
        getdate_err = 1;
        return nullptr;
    }
    getdate_err = 7;
    return nullptr;
}

/// @brief Parse date and time string `s` according to `format` into `tm`.
/// @param s Input date-time string.
/// @param format `strptime` format specification string.
/// @param tm Output `tm` structure.
/// @return Pointer to first unparsed character in `s`, or `NULL` on failure.
char* strptime(const char* s, const char* format, struct tm* tm)
{
    if (s == nullptr || format == nullptr || tm == nullptr)
        return nullptr;
    auto parseNum = [](const char*& p, int maxDigits, int minV, int maxV, int& out) -> bool {
        while (*p == ' ')
            ++p;
        if (*p < '0' || *p > '9')
            return false;
        int val = 0;
        int count = 0;
        while (*p >= '0' && *p <= '9' && count < maxDigits) {
            val = val * 10 + (*p - '0');
            ++p;
            ++count;
        }
        if (val < minV || val > maxV)
            return false;
        out = val;
        return true;
    };

    const char* p = s;
    const char* f = format;
    bool isPm = false;
    bool hasAmPm = false;
    while (*f != '\0') {
        if (*f == ' ' || *f == '\t' || *f == '\n') {
            while (*f == ' ' || *f == '\t' || *f == '\n')
                ++f;
            while (*p == ' ' || *p == '\t' || *p == '\n')
                ++p;
            continue;
        }
        if (*f != '%') {
            if (*p != *f)
                return nullptr;
            ++p;
            ++f;
            continue;
        }
        ++f;
        if (*f == '\0')
            return nullptr;
        const char spec = *f++;
        int v = 0;
        switch (spec) {
        case '%':
            if (*p != '%')
                return nullptr;
            ++p;
            break;
        case 'n':
        case 't':
            while (*p == ' ' || *p == '\t' || *p == '\n')
                ++p;
            break;
        case 'Y':
            if (!parseNum(p, 4, 0, 9999, v))
                return nullptr;
            tm->tm_year = v - 1900;
            break;
        case 's': {
            while (*p == ' ')
                ++p;
            bool neg = false;
            if (*p == '-') {
                neg = true;
                ++p;
            }
            if (*p < '0' || *p > '9')
                return nullptr;
            long long val = 0;
            while (*p >= '0' && *p <= '9') {
                val = val * 10 + (*p - '0');
                ++p;
            }
            time_t epoch = neg ? -static_cast<time_t>(val) : static_cast<time_t>(val);
            struct tm* tmp = localtime(&epoch);
            if (tmp == nullptr)
                return nullptr;
            *tm = *tmp;
            break;
        }
        case 'C':
            if (!parseNum(p, 2, 0, 99, v))
                return nullptr;
            tm->tm_year = v * 100 - 1900 + (tm->tm_year % 100);
            break;
        case 'y':
            if (!parseNum(p, 2, 0, 99, v))
                return nullptr;
            tm->tm_year = (v >= 69) ? v : (v + 100);
            break;
        case 'm':
            if (!parseNum(p, 2, 1, 12, v))
                return nullptr;
            tm->tm_mon = v - 1;
            break;
        case 'd':
        case 'e':
            if (!parseNum(p, 2, 1, 31, v))
                return nullptr;
            tm->tm_mday = v;
            break;
        case 'H':
            if (!parseNum(p, 2, 0, 23, v))
                return nullptr;
            tm->tm_hour = v;
            break;
        case 'I':
            if (!parseNum(p, 2, 1, 12, v))
                return nullptr;
            tm->tm_hour = v % 12;
            break;
        case 'M':
            if (!parseNum(p, 2, 0, 59, v))
                return nullptr;
            tm->tm_min = v;
            break;
        case 'S':
            if (!parseNum(p, 2, 0, 60, v))
                return nullptr;
            tm->tm_sec = v;
            break;
        case 'j':
            if (!parseNum(p, 3, 1, 366, v))
                return nullptr;
            tm->tm_yday = v - 1;
            break;
        case 'w':
            if (!parseNum(p, 1, 0, 6, v))
                return nullptr;
            tm->tm_wday = v;
            break;
        case 'p':
            if ((p[0] == 'a' || p[0] == 'A') && (p[1] == 'm' || p[1] == 'M')) {
                isPm = false;
                hasAmPm = true;
                p += 2;
            } else if ((p[0] == 'p' || p[0] == 'P') && (p[1] == 'm' || p[1] == 'M')) {
                isPm = true;
                hasAmPm = true;
                p += 2;
            } else {
                return nullptr;
            }
            break;
        case 'F':
            p = strptime(p, "%Y-%m-%d", tm);
            if (p == nullptr)
                return nullptr;
            break;
        case 'T':
            p = strptime(p, "%H:%M:%S", tm);
            if (p == nullptr)
                return nullptr;
            break;
        case 'R':
            p = strptime(p, "%H:%M", tm);
            if (p == nullptr)
                return nullptr;
            break;
        case 'D':
            p = strptime(p, "%m/%d/%y", tm);
            if (p == nullptr)
                return nullptr;
            break;
        case 'z': {
            while (*p == ' ')
                ++p;
            int sign = 1;
            if (*p == '+')
                ++p;
            else if (*p == '-') {
                sign = -1;
                ++p;
            } else
                return nullptr;
            if (!parseNum(p, 2, 0, 99, v))
                return nullptr;
            int hours = v;
            int mins = 0;
            if (*p >= '0' && *p <= '9') {
                if (!parseNum(p, 2, 0, 59, v))
                    return nullptr;
                mins = v;
            }
            tm->tm_gmtoff = sign * (hours * 3600 + mins * 60);
            break;
        }
        default:
            return nullptr;
        }
    }
    if (hasAmPm && isPm && tm->tm_hour < 12)
        tm->tm_hour += 12;
    return const_cast<char*>(p);
}

/// @brief Obtain or create a System V message queue identifier.
/// @param key Queue key or `IPC_PRIVATE`.
/// @param msgflg Flags and permission bits.
/// @return Message queue ID, or `-1`.
int msgget(key_t key, int msgflg)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MsgGet, static_cast<uint64_t>(static_cast<int64_t>(key)),
        static_cast<uint64_t>(msgflg), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Control or query System V message queue `msqid`.
/// @param msqid Queue identifier.
/// @param cmd Control command (`IPC_STAT`, `IPC_SET`, `IPC_RMID`).
/// @param buf Optional status buffer.
/// @return Zero on success, or `-1`.
int msgctl(int msqid, int cmd, struct msqid_ds* buf)
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    uint64_t packed = 0ULL;
    if (cmd == IPC_SET) {
        if (!buf) {
            errno = EFAULT;
            return -1;
        }
        packed = static_cast<uint64_t>(buf->msg_perm.mode & 0777U)
            | (static_cast<uint64_t>(buf->msg_qbytes) << 16U);
    }
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MsgCtl, static_cast<uint64_t>(msqid), static_cast<uint64_t>(cmd),
        packed, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (cmd == IPC_STAT && buf) {
        memset(buf, 0, sizeof(*buf));
        buf->msg_perm.mode = static_cast<mode_t>(rep.regs[1] & 0777ULL);
        buf->msg_qnum = static_cast<msgqnum_t>((rep.regs[1] >> 16U) & 0xFFFFULL);
        buf->__msg_cbytes = static_cast<unsigned long>(rep.regs[1] >> 32U);
        buf->msg_lspid = static_cast<pid_t>(static_cast<int32_t>(rep.regs[2] & 0xFFFFFFFFULL));
        buf->msg_lrpid = static_cast<pid_t>(static_cast<int32_t>(rep.regs[2] >> 32U));
        buf->msg_stime = static_cast<time_t>(static_cast<int64_t>(rep.regs[3]));
        buf->msg_rtime = static_cast<time_t>(*reinterpret_cast<const int64_t*>(shared->data));
        buf->msg_ctime = static_cast<time_t>(*reinterpret_cast<const int64_t*>(shared->data + 8U));
        buf->msg_qbytes
            = static_cast<msglen_t>(*reinterpret_cast<const uint64_t*>(shared->data + 16U));
    }
    return 0;
}

/// @brief Send a message to System V queue `msqid`.
/// @param msqid Queue identifier.
/// @param msgp Pointer to message buffer starting with `long mtype`.
/// @param msgsz Payload byte size excluding `mtype`.
/// @param msgflg Send flags (`IPC_NOWAIT`).
/// @return Zero on success, or `-1`.
int msgsnd(int msqid, const void* msgp, size_t msgsz, int msgflg)
{
    (void)msgflg;
    if (!msgp) {
        errno = EFAULT;
        return -1;
    }
    if (msgsz > victorios::ipc::kIpcDataMax) {
        errno = EMSGSIZE;
        return -1;
    }
    const long mtype = *reinterpret_cast<const long*>(msgp);
    const auto* payload = reinterpret_cast<const uint8_t*>(msgp) + sizeof(long);
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    for (size_t i = 0U; i < msgsz; ++i)
        shared->data[i] = payload[i];
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MsgSnd, static_cast<uint64_t>(msqid),
        static_cast<uint64_t>(static_cast<int64_t>(mtype)), static_cast<uint64_t>(msgsz), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Receive a message from System V queue `msqid`.
/// @param msqid Queue identifier.
/// @param msgp Destination message buffer.
/// @param msgsz Maximum payload bytes excluding `mtype`.
/// @param msgtyp Message type selector.
/// @param msgflg Receive flags (`IPC_NOWAIT`).
/// @return Payload bytes received, or `-1`.
ssize_t msgrcv(int msqid, void* msgp, size_t msgsz, long msgtyp, int msgflg)
{
    if (!msgp) {
        errno = EFAULT;
        return -1;
    }
    if (msqid < 0) {
        errno = EINVAL;
        return -1;
    }
    const size_t reqMax = msgsz > victorios::ipc::kIpcDataMax ? victorios::ipc::kIpcDataMax : msgsz;
    const uint64_t packedId = static_cast<uint64_t>(static_cast<uint32_t>(msqid))
        | ((msgflg & MSG_NOERROR) != 0 ? (1ULL << 32U) : 0ULL);
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::MsgRcv, packedId,
        static_cast<uint64_t>(static_cast<int64_t>(msgtyp)), static_cast<uint64_t>(reqMax), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    *reinterpret_cast<long*>(msgp) = static_cast<long>(static_cast<int64_t>(rep.regs[1]));
    auto* payload = reinterpret_cast<uint8_t*>(msgp) + sizeof(long);
    const size_t n = static_cast<size_t>(rc) > reqMax ? reqMax : static_cast<size_t>(rc);
    for (size_t i = 0U; i < n; ++i)
        payload[i] = shared->data[i];
    return static_cast<ssize_t>(n);
}

/// @brief Obtain or create a System V semaphore set identifier.
/// @param key Semaphore key or `IPC_PRIVATE`.
/// @param nsems Semaphore count in set.
/// @param semflg Flags and permission bits.
/// @return Semaphore set ID, or `-1`.
int semget(key_t key, int nsems, int semflg)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SemGet, static_cast<uint64_t>(static_cast<int64_t>(key)),
        static_cast<uint64_t>(nsems), static_cast<uint64_t>(semflg), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Perform control operation `cmd` on semaphore set `semid`.
/// @param semid Semaphore set identifier.
/// @param semnum Target semaphore index.
/// @param cmd Control command (`IPC_RMID`, `GETVAL`, `SETVAL`, `IPC_STAT`, `IPC_SET`).
/// @return Command result or zero, or `-1`.
int semctl(int semid, int semnum, int cmd, ...)
{
    void* argPtr = nullptr;
    if (cmd == SETVAL || cmd == IPC_STAT || cmd == IPC_SET) {
        va_list args;
        va_start(args, cmd);
        argPtr = va_arg(args, void*);
        va_end(args);
    }
    victorios::libc::detail::IpcLockGuard lock;
    uint64_t argVal = 0ULL;
    if (cmd == SETVAL) {
        argVal = static_cast<uint64_t>(static_cast<int64_t>(reinterpret_cast<intptr_t>(argPtr)));
    } else if (cmd == IPC_SET && argPtr) {
        const auto* ds = reinterpret_cast<const struct semid_ds*>(argPtr);
        argVal = static_cast<uint64_t>(ds->sem_perm.mode & 0777U);
    }
    const uint64_t packedId = static_cast<uint64_t>(static_cast<uint32_t>(semid))
        | (static_cast<uint64_t>(static_cast<uint32_t>(semnum)) << 32U);
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SemCtl, packedId, static_cast<uint64_t>(cmd), argVal, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (cmd == IPC_STAT && argPtr) {
        auto* ds = reinterpret_cast<struct semid_ds*>(argPtr);
        memset(ds, 0, sizeof(*ds));
        ds->sem_perm.mode = static_cast<mode_t>(rep.regs[1] & 0777ULL);
        ds->sem_nsems = static_cast<unsigned long>(rep.regs[1] >> 16U);
        ds->sem_otime = static_cast<time_t>(static_cast<int64_t>(rep.regs[2]));
        ds->sem_ctime = static_cast<time_t>(static_cast<int64_t>(rep.regs[3]));
    }
    return static_cast<int>(rc);
}

/// @brief Perform atomic array of semaphore operations on `semid`.
/// @param semid Semaphore set identifier.
/// @param sops Operation array.
/// @param nsops Element count in `sops`.
/// @return Zero on success, or `-1`.
int semop(int semid, struct sembuf* sops, size_t nsops)
{
    if (!sops && nsops > 0U) {
        errno = EFAULT;
        return -1;
    }
    for (size_t i = 0U; i < nsops; ++i) {
        const uint64_t r2 = static_cast<uint64_t>(sops[i].sem_num)
            | (static_cast<uint64_t>(static_cast<uint16_t>(sops[i].sem_op)) << 16U);
        const uint64_t r3 = static_cast<uint64_t>(static_cast<uint16_t>(sops[i].sem_flg));
        for (;;) {
            int64_t rc = 0LL;
            {
                victorios::libc::detail::IpcLockGuard lock;
                victorios::ipc::IpcMessage rep { };
                rc = victorios::libc::detail::ipcClient().posixCall(
                    victorios::ipc::PosixOp::SemOp, static_cast<uint64_t>(semid), r2, r3, rep);
            }
            if (rc == 0LL)
                break;
            if (rc == victorios::abi::kErrAgain && (sops[i].sem_flg & IPC_NOWAIT) == 0) {
                (void)victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
                continue;
            }
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
    }
    return 0;
}

/// @brief Generate an interprocess communication key from a path and project id.
/// @param path Existing file path.
/// @param proj_id Project identifier byte.
/// @return The generated key, or `(key_t)-1` with `errno` set.
key_t ftok(const char* path, int proj_id)
{
    if (path == nullptr) {
        errno = EINVAL;
        return static_cast<key_t>(-1);
    }
    struct stat st { };
    if (stat(path, &st) != 0)
        return static_cast<key_t>(-1);
    const uint32_t key = (static_cast<uint32_t>(proj_id & 0xFFU) << 24U)
        | (static_cast<uint32_t>(st.st_dev & 0xFFULL) << 16U)
        | static_cast<uint32_t>(st.st_ino & 0xFFFFULL);
    return static_cast<key_t>(key);
}

/// @brief Obtain or create a System V shared memory segment identifier.
/// @param key Segment key or `IPC_PRIVATE`.
/// @param size Minimum byte size.
/// @param shmflg Flags and permission bits.
/// @return Shared memory ID, or `-1`.
int shmget(key_t key, size_t size, int shmflg)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ShmGet, static_cast<uint64_t>(static_cast<int64_t>(key)),
        static_cast<uint64_t>(size), static_cast<uint64_t>(shmflg), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Control or query System V shared memory segment `shmid`.
/// @param shmid Segment identifier.
/// @param cmd Control command (`IPC_STAT`, `IPC_SET`, `IPC_RMID`).
/// @param buf Optional status buffer.
/// @return Zero on success, or `-1`.
int shmctl(int shmid, int cmd, struct shmid_ds* buf)
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    uint64_t modeVal = 0ULL;
    if (cmd == IPC_SET) {
        if (!buf) {
            errno = EFAULT;
            return -1;
        }
        modeVal = static_cast<uint64_t>(buf->shm_perm.mode & 0777U);
    }
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ShmCtl, static_cast<uint64_t>(shmid), static_cast<uint64_t>(cmd),
        modeVal, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (cmd == IPC_STAT && buf) {
        memset(buf, 0, sizeof(*buf));
        buf->shm_perm.mode = static_cast<mode_t>(rep.regs[1] & 0777ULL);
        buf->shm_nattch = static_cast<shmatt_t>(rep.regs[1] >> 16U);
        buf->shm_segsz = static_cast<size_t>(rep.regs[2]);
        buf->shm_cpid = static_cast<pid_t>(static_cast<int32_t>(rep.regs[3] & 0xFFFFFFFFULL));
        buf->shm_lpid = static_cast<pid_t>(static_cast<int32_t>(rep.regs[3] >> 32U));
        buf->shm_atime = static_cast<time_t>(*reinterpret_cast<const int64_t*>(shared->data));
        buf->shm_dtime = static_cast<time_t>(*reinterpret_cast<const int64_t*>(shared->data + 8U));
        buf->shm_ctime = static_cast<time_t>(*reinterpret_cast<const int64_t*>(shared->data + 16U));
    }
    return static_cast<int>(rc);
}

/// @brief Attach System V shared memory segment `shmid` into caller address space.
/// @param shmid Segment identifier.
/// @param shmaddr Optional address hint (`NULL` for automatic).
/// @param shmflg Attach flags (`SHM_RDONLY`).
/// @return Mapped address, or `MAP_FAILED` on error.
void* shmat(int shmid, const void* shmaddr, int shmflg)
{
    (void)shmaddr;
    constexpr uint64_t kClientSharedMapRecvSlot = 3ULL;
    uint64_t segBytes = 0ULL;
    void* mapped = MAP_FAILED;
    size_t mapLen = 4096U;
    const int prot = (shmflg & SHM_RDONLY) != 0 ? PROT_READ : (PROT_READ | PROT_WRITE);
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep { };
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::ShmCtl, static_cast<uint64_t>(shmid), 100ULL, 0ULL, rep);
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return MAP_FAILED;
        }
        segBytes = rep.regs[2];
        mapLen = segBytes > 0ULL ? static_cast<size_t>(segBytes) : 4096U;
        const size_t mapPages = (mapLen + 4095ULL) / 4096ULL * 4096ULL;
        const bool hasCap = rep.transferCapSlot != victorios::ipc::kInvalidCapSlot;
        if (hasCap && segBytes > 0ULL) {
            const uint64_t protBits = (shmflg & SHM_RDONLY) != 0 ? 1ULL : 3ULL;
            const int64_t sharedAddr = victorios::libc::detail::syscallTransport().syscall4(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared), 0ULL,
                kClientSharedMapRecvSlot, static_cast<uint64_t>(mapPages), protBits);
            (void)victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke),
                kClientSharedMapRecvSlot, 0ULL, 0ULL);
            if (sharedAddr > 0LL)
                mapped = reinterpret_cast<void*>(static_cast<uintptr_t>(sharedAddr));
        } else if (hasCap) {
            (void)victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke),
                kClientSharedMapRecvSlot, 0ULL, 0ULL);
        }
    }
    for (size_t i = 0U; i < kMaxLocalShm; ++i) {
        if (g_localShm[i].used && g_localShm[i].shmid == shmid) {
            ++g_localShm[i].refs;
            return g_localShm[i].addr;
        }
    }
    if (mapped == MAP_FAILED)
        mapped = mmap(nullptr, mapLen, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapped == MAP_FAILED) {
        const int savedErr = errno;
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage dRep { };
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::ShmCtl, static_cast<uint64_t>(shmid), 101ULL, 0ULL, dRep);
        errno = savedErr;
        return MAP_FAILED;
    }
    for (size_t i = 0U; i < kMaxLocalShm; ++i) {
        if (!g_localShm[i].used) {
            g_localShm[i].used = true;
            g_localShm[i].shmid = shmid;
            g_localShm[i].addr = mapped;
            g_localShm[i].size = mapLen;
            g_localShm[i].refs = 1;
            break;
        }
    }
    return mapped;
}

/// @brief Detach shared memory segment at `shmaddr`.
/// @param shmaddr Mapped segment address.
/// @return Zero on success, or `-1`.
int shmdt(const void* shmaddr)
{
    for (size_t i = 0U; i < kMaxLocalShm; ++i) {
        if (g_localShm[i].used && g_localShm[i].addr == shmaddr) {
            {
                victorios::libc::detail::IpcLockGuard lock;
                victorios::ipc::IpcMessage dRep { };
                (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::ShmCtl,
                    static_cast<uint64_t>(g_localShm[i].shmid), 101ULL, 0ULL, dRep);
            }
            if (--g_localShm[i].refs <= 0) {
                (void)munmap(g_localShm[i].addr, g_localShm[i].size);
                g_localShm[i].used = false;
            }
            return 0;
        }
    }
    errno = EINVAL;
    return -1;
}

} // extern "C"
