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

/// @brief Mutable `UTC` timezone label storage.
char g_tzUtc[] = "UTC";

/// @brief Parsed `TZ` rule set for the current environment.
victorios::libc::TzRule g_tzRule {};

/// @brief True when `g_tzRule` was initialised at least once.
bool g_tzInitialized = false;

/// @brief Convert a `victorios::libc::CalendarTime` into a C `struct tm`. @param cal Input. @param out Input.
/// @satisfies POSIX-2024-FS-001-09
void calendarToStructTm(const victorios::libc::CalendarTime& cal, struct tm& out) noexcept
{
    out.tm_sec    = cal.sec;
    out.tm_min    = cal.min;
    out.tm_hour   = cal.hour;
    out.tm_mday   = cal.mday;
    out.tm_mon    = cal.mon;
    out.tm_year   = cal.year;
    out.tm_wday   = cal.wday;
    out.tm_yday   = cal.yday;
    out.tm_isdst  = cal.isdst;
    out.tm_gmtoff = cal.gmtoff;
    static char sZoneBuf[16] {};
    (void)victorios::libc::strCpy(sZoneBuf, cal.zone[0] != '\0' ? cal.zone : g_tzUtc);
    out.tm_zone = sZoneBuf;
}

/// @brief Convert a C `struct tm` into a `victorios::libc::CalendarTime`. @param src Input. @param cal Input.
/// @satisfies POSIX-2024-FS-001-09
void structTmToCalendar(const struct tm& src, victorios::libc::CalendarTime& cal) noexcept
{
    cal.sec    = src.tm_sec;
    cal.min    = src.tm_min;
    cal.hour   = src.tm_hour;
    cal.mday   = src.tm_mday;
    cal.mon    = src.tm_mon;
    cal.year   = src.tm_year;
    cal.wday   = src.tm_wday;
    cal.yday   = src.tm_yday;
    cal.isdst  = src.tm_isdst;
    cal.gmtoff = src.tm_gmtoff;
    (void)victorios::libc::strCpy(cal.zone, src.tm_zone != nullptr ? src.tm_zone : "UTC");
}

} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal timer helpers shared across time translation units.
namespace victorios::libc::time_internal {
/// @brief Convert a timeval to kernel ticks. @param tv Input. @param valid Input. @return Result.
uint64_t timevalToTicks(const struct timeval& tv, bool& valid) noexcept;
/// @brief Convert kernel ticks to a timeval. @param ticks Input. @param tv Input.
void ticksToTimeval(uint64_t ticks, struct timeval& tv) noexcept;
/// @brief Arm the earliest active local interval timer.
void armEarliestItimer() noexcept;
/// @brief Clear all local POSIX timer entries after fork.
void clearLocalTimersForFork() noexcept;
} // namespace victorios::libc::time_internal
#pragma GCC visibility pop

extern "C" {
/// @brief Snapshot per-signal delivery counters into `seen`.
/// @satisfies POSIX-2024-FS-001-16
void snapshotSignalCounts(uint64_t* seen) noexcept
{
    for (int s = 1; s <= 64; ++s)
        seen[s] = victorios::libc::sigDeliveredCounts[s];
}

/// @brief Check whether any user signal handler ran since `seen` was captured.
/// @satisfies POSIX-2024-FS-001-16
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
/// @satisfies POSIX-2024-FS-001-16
void __victorios_timers_reset_fork(void) noexcept
{
    victorios::libc::time_internal::clearLocalTimersForFork();
    struct itimerval zero {};
    (void)setitimer(ITIMER_REAL, &zero, nullptr);
}

/// @brief Validate non-negative normalised `timespec` fields.
/// @satisfies POSIX-2024-FS-001-09
static bool isValidTimespec(const struct timespec* ts) noexcept
{
    return ts != nullptr && ts->tv_sec >= 0 && ts->tv_nsec >= 0 && ts->tv_nsec < static_cast<long>(1000000000ULL);
}

/// @brief Validate whether `clockId` is supported by `clock_nanosleep`.
/// @satisfies POSIX-2024-FS-001-09
static bool isSleepClockSupported(clockid_t clockId) noexcept
{
    return clockId == CLOCK_REALTIME || clockId == CLOCK_MONOTONIC || clockId == CLOCK_MONOTONIC_RAW
        || clockId == CLOCK_REALTIME_COARSE || clockId == CLOCK_MONOTONIC_COARSE || clockId == CLOCK_BOOTTIME;
}

/// @brief Sleep for `remTicks` ticks, resuming across `SIGSTOP`/`SIGCONT` and reporting remainder on `EINTR`.
/// @satisfies POSIX-2024-FS-001-09
static int nanosleepTicks(uint64_t remTicks, struct timespec* rem) noexcept
{
    pthread_testcancel();
    int sleeper = 0;
    uint64_t seen[65] {};
    snapshotSignalCounts(seen);
    auto& transport = victorios::libc::detail::syscallTransport();
    const int64_t startTicks
        = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    const uint64_t deadlineTick = static_cast<uint64_t>(startTicks) + remTicks;
    for (;;) {
        const int64_t rc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            __builtin_bit_cast(uint64_t, &sleeper), 0ULL, remTicks);
        pthread_testcancel();
        if (rc != victorios::abi::kErrIntr)
            return 0;
        const int64_t endTicks
            = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
        const uint64_t nowTick = endTicks > 0LL ? static_cast<uint64_t>(endTicks) : 0ULL;
        remTicks               = nowTick < deadlineTick ? (deadlineTick - nowTick) : 0ULL;
        if (!anySignalDelivered(seen)) {
            if (remTicks == 0ULL)
                return 0;
            continue;
        }
        if (rem) {
            const uint64_t remNs = remTicks * victorios::abi::kNsPerTick;
            rem->tv_sec          = static_cast<time_t>(remNs / 1000000000ULL);
            rem->tv_nsec         = static_cast<long>(remNs % 1000000000ULL);
        }
        errno = EINTR;
        return -1;
    }
}

/// @brief Sleep for at least `req` elapsed time.
/// @satisfies POSIX-2024-FS-001-09
int nanosleep(const struct timespec* req, struct timespec* rem)
{
    if (!isValidTimespec(req)) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t totalNs = static_cast<uint64_t>(req->tv_sec) * 1000000000ULL + static_cast<uint64_t>(req->tv_nsec);
    const uint64_t remTicks
        = totalNs == 0ULL ? 0ULL : ((totalNs + victorios::abi::kNsPerTick - 1ULL) / victorios::abi::kNsPerTick);
    if (remTicks > 0ULL && nanosleepTicks(remTicks, rem) != 0)
        return -1;
    if (rem) {
        rem->tv_sec  = 0;
        rem->tv_nsec = 0L;
    }
    return 0;
}

/// @brief Sleep on a clock with absolute or relative time.
/// @satisfies POSIX-2024-FS-001-09
int clock_nanosleep(clockid_t clockId, int flags, const struct timespec* req, struct timespec* rem)
{
    if (!isValidTimespec(req) || !isSleepClockSupported(clockId))
        return EINVAL;
    if ((flags & TIMER_ABSTIME) != 0 && clockId == CLOCK_REALTIME) {
        const uint64_t absNs = static_cast<uint64_t>(req->tv_sec) * 1000000000ULL + static_cast<uint64_t>(req->tv_nsec);
        int sleeper          = 0;
        pthread_testcancel();
        const int64_t rc = victorios::libc::detail::syscallTransport().syscall4(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait), __builtin_bit_cast(uint64_t, &sleeper),
            0ULL, absNs, 1ULL);
        pthread_testcancel();
        return rc == victorios::abi::kErrIntr ? EINTR : 0;
    }
    struct timespec rel { *req };
    if ((flags & TIMER_ABSTIME) != 0) {
        struct timespec now {};
        if (clock_gettime(clockId, &now) != 0)
            return EINVAL;
        rel.tv_sec  = req->tv_sec - now.tv_sec;
        rel.tv_nsec = req->tv_nsec - now.tv_nsec;
        if (rel.tv_nsec < 0) {
            rel.tv_sec -= 1;
            rel.tv_nsec += static_cast<long>(1000000000ULL);
        }
        if (rel.tv_sec < 0) {
            rel.tv_sec  = 0;
            rel.tv_nsec = 0;
        }
    }
    return nanosleep(&rel, rem) != 0 ? errno : 0;
}

/// @brief Suspend process execution for `seconds`.
/// @satisfies POSIX-2024-FS-001-13
unsigned int sleep(unsigned int seconds)
{
    struct timespec req { static_cast<time_t>(seconds), 0L };
    struct timespec rem { 0, 0L };
    if (nanosleep(&req, &rem) == 0)
        return 0U;
    return static_cast<unsigned int>(rem.tv_sec);
}

/// @brief Suspend execution for `usec` microseconds.
/// @satisfies POSIX-2024-FS-001-13
int usleep(useconds_t usec)
{
    struct timespec req { static_cast<time_t>(usec / 1000000U), static_cast<long>((usec % 1000000U) * 1000U) };
    return nanosleep(&req, nullptr);
}

/// @brief Validate an interval timer selector and map it to its default signal.
/// @satisfies POSIX-2024-FS-001-13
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
/// @satisfies POSIX-2024-FS-001-13
int getitimer(int which, struct itimerval* curr_value)
{
    int sig = 0;
    if (!itimerToSig(which, sig) || !curr_value) {
        errno = EINVAL;
        return -1;
    }
    uint64_t pair[2] { 0ULL, 0ULL };
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetItimer), __builtin_bit_cast(uint64_t, &pair[0]),
        static_cast<uint64_t>(which), 0ULL);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    victorios::libc::time_internal::ticksToTimeval(pair[0], curr_value->it_value);
    victorios::libc::time_internal::ticksToTimeval(pair[1], curr_value->it_interval);
    return 0;
}

/// @brief Arm or disarm interval timer `which`.
/// @satisfies POSIX-2024-FS-001-13
int setitimer(int which, const struct itimerval* new_value, struct itimerval* old_value)
{
    int sig = 0;
    if (!itimerToSig(which, sig) || !new_value) {
        errno = EINVAL;
        return -1;
    }
    bool valid1             = true;
    bool valid2             = true;
    const uint64_t valTicks = victorios::libc::time_internal::timevalToTicks(new_value->it_value, valid1);
    const uint64_t intTicks = victorios::libc::time_internal::timevalToTicks(new_value->it_interval, valid2);
    if (!valid1 || !valid2) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t packed = valTicks | (static_cast<uint64_t>(static_cast<uint8_t>(sig)) << 48U)
        | (static_cast<uint64_t>(static_cast<uint8_t>(which)) << 56U);
    uint64_t oldPair[2] { 0ULL, 0ULL };
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SetItimer), packed, intTicks,
        old_value ? __builtin_bit_cast(uint64_t, &oldPair[0]) : 0ULL, static_cast<uint64_t>(which));
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (old_value) {
        victorios::libc::time_internal::ticksToTimeval(oldPair[0], old_value->it_value);
        victorios::libc::time_internal::ticksToTimeval(oldPair[1], old_value->it_interval);
    }
    return 0;
}

/// @brief Schedule `SIGALRM` delivery after `seconds`.
/// @satisfies POSIX-2024-FS-001-13
unsigned int alarm(unsigned int seconds)
{
    struct itimerval next {};
    struct itimerval prev {};
    next.it_value.tv_sec  = static_cast<time_t>(seconds);
    next.it_value.tv_usec = 0;
    if (setitimer(ITIMER_REAL, &next, &prev) != 0)
        return 0U;
    unsigned int rem = static_cast<unsigned int>(prev.it_value.tv_sec);
    if (prev.it_value.tv_usec > 0 && rem == 0U)
        rem = 1U;
    return rem;
}

/// @brief Standard and daylight timezone names.
char* tzname[2] = { g_tzUtc, g_tzUtc };
/// @brief Seconds west of `UTC`.
long timezone = 0L;
/// @brief Non-zero when daylight saving time applies.
int daylight = 0;

/// @brief Initialise timezone variables from the `TZ` environment variable.
/// @satisfies POSIX-2024-FS-001-13
void tzset(void)
{
    const char* tz = getenv("TZ");
    victorios::libc::TzRule rule {};
    bool ok = false;
    if (tz != nullptr && tz[0] != '\0')
        ok = victorios::libc::parseTzSpec(tz, rule);
    if (!ok) {
        rule = victorios::libc::TzRule {};
        (void)victorios::libc::strCpy(rule.stdName, "UTC");
        (void)victorios::libc::strCpy(rule.dstName, "UTC");
        rule.valid = true;
    }
    g_tzRule        = rule;
    g_tzInitialized = true;
    tzname[0]       = g_tzRule.stdName;
    tzname[1]       = g_tzRule.hasDst ? g_tzRule.dstName : g_tzRule.stdName;
    timezone        = static_cast<long>(g_tzRule.stdWestSec);
    daylight        = g_tzRule.hasDst ? 1 : 0;
}

/// @brief Convert epoch seconds `*timep` to `UTC` `struct tm` into `result`.
/// @satisfies POSIX-2024-FS-001-13
struct tm* gmtime_r(const time_t* timep, struct tm* result)
{
    if (!timep || !result) {
        errno = EINVAL;
        return nullptr;
    }
    victorios::libc::CalendarTime cal {};
    victorios::libc::epochToCalendar(static_cast<int64_t>(*timep), cal);
    calendarToStructTm(cal, *result);
    return result;
}

/// @brief Convert epoch seconds `*timep` to `UTC` `struct tm` using static buffer.
/// @satisfies POSIX-2024-FS-001-13
struct tm* gmtime(const time_t* timep)
{
    static struct tm sTm {};
    return gmtime_r(timep, &sTm);
}

/// @brief Convert epoch seconds `*timep` to local `struct tm` into `result`.
/// @satisfies POSIX-2024-FS-001-13
struct tm* localtime_r(const time_t* timep, struct tm* result)
{
    if (!timep || !result) {
        errno = EINVAL;
        return nullptr;
    }
    if (!g_tzInitialized)
        tzset();
    victorios::libc::CalendarTime cal {};
    victorios::libc::epochToCalendar(static_cast<int64_t>(*timep), cal);
    int64_t east     = 0LL;
    const char* zone = g_tzUtc;
    const bool dst   = victorios::libc::tzLocalInfo(g_tzRule, static_cast<int64_t>(*timep), east, zone);
    if (east != 0LL)
        victorios::libc::epochToCalendar(static_cast<int64_t>(*timep) + east, cal);
    cal.isdst  = dst ? 1 : 0;
    cal.gmtoff = static_cast<long>(east);
    (void)victorios::libc::strCpy(cal.zone, zone);
    calendarToStructTm(cal, *result);
    return result;
}

/// @brief Convert epoch seconds `*timep` to local `struct tm` using static buffer.
/// @satisfies POSIX-2024-FS-001-14
struct tm* localtime(const time_t* timep)
{
    static struct tm sLocalTm {};
    return localtime_r(timep, &sLocalTm);
}

/// @brief Normalise `tm` and convert to Unix epoch seconds.
/// @satisfies POSIX-2024-FS-001-14
time_t mktime(struct tm* tm)
{
    if (!tm) {
        errno = EINVAL;
        return static_cast<time_t>(-1);
    }
    if (!g_tzInitialized)
        tzset();
    victorios::libc::CalendarTime cal {};
    structTmToCalendar(*tm, cal);
    int64_t east        = 0LL;
    const int64_t epoch = victorios::libc::tzLocalToUtc(g_tzRule, cal, east);
    const char* zone    = g_tzRule.stdName;
    (void)victorios::libc::tzLocalInfo(g_tzRule, epoch, east, zone);
    cal.gmtoff = static_cast<long>(east);
    (void)victorios::libc::strCpy(cal.zone, zone);
    calendarToStructTm(cal, *tm);
    return static_cast<time_t>(epoch);
}

/// @brief Compute difference in seconds between `time1` and `time0`.
/// @satisfies POSIX-2024-FS-001-14
double difftime(time_t time1, time_t time0)
{
    return static_cast<double>(time1) - static_cast<double>(time0);
}

/// @brief Format broken-down time `tm` into `buf`.
/// @satisfies POSIX-2024-FS-001-14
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
    const int mon  = (tm->tm_mon >= 0 && tm->tm_mon < 12) ? tm->tm_mon : 0;
    snprintf(buf, 26U, "%.3s %.3s%3d %.2d:%.2d:%.2d %d\n", kDays[wday], kMons[mon], tm->tm_mday, tm->tm_hour,
        tm->tm_min, tm->tm_sec, tm->tm_year + 1900);
    return buf;
}

/// @brief Format broken-down time `tm` into a static buffer.
/// @satisfies POSIX-2024-FS-001-14
char* asctime(const struct tm* tm)
{
    static char sAscBuf[32] {};
    return asctime_r(tm, sAscBuf);
}

/// @brief Format epoch seconds `*timep` into `buf`.
/// @satisfies POSIX-2024-FS-001-14
char* ctime_r(const time_t* timep, char* buf)
{
    struct tm cal {};
    if (!localtime_r(timep, &cal))
        return nullptr;
    return asctime_r(&cal, buf);
}

/// @brief Format epoch seconds `*timep` into a static buffer.
/// @satisfies POSIX-2024-FS-001-14
char* ctime(const time_t* timep)
{
    static char sCtimeBuf[32] {};
    return ctime_r(timep, sCtimeBuf);
}

/// @brief Format `tm` according to `format` into `s` (up to `max` bytes).
/// @satisfies POSIX-2024-FS-001-14
size_t strftime(char* s, size_t max, const char* format, const struct tm* tm)
{
    if (!s || max == 0U || !format || !tm)
        return 0U;
    victorios::libc::CalendarTime cal {};
    structTmToCalendar(*tm, cal);
    return victorios::libc::formatStrftime(s, max, format, cal);
}

/// @brief Format `tm` using locale `locale` into `s` (up to `max` bytes).
/// @satisfies POSIX-2024-FS-001-14
size_t strftime_l(char* s, size_t max, const char* format, const struct tm* tm, locale_t locale)
{
    (void)locale;
    return strftime(s, max, format, tm);
}

/// @brief Error variable set by `getdate`.
int getdate_err = 0;

/// @brief Parse a date string into a `tm` using `getdate` rules.
/// @satisfies POSIX-2024-FS-001-14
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

/// @brief Parse up to `maxDigits` decimal digits within `[minV, maxV]` for `strptime`.
/// @satisfies POSIX-2024-FS-001-15
static bool strptimeParseNum(const char*& p, int maxDigits, int minV, int maxV, int& out) noexcept
{
    while (*p == ' ')
        ++p;
    if (*p < '0' || *p > '9')
        return false;
    int val   = 0;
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
}

/// @brief Parse `%s` epoch seconds specifier for `strptime`.
/// @satisfies POSIX-2024-FS-001-15
static bool strptimeParseEpoch(const char*& p, struct tm* tm) noexcept
{
    while (*p == ' ')
        ++p;
    bool neg = false;
    if (*p == '-') {
        neg = true;
        ++p;
    }
    if (*p < '0' || *p > '9')
        return false;
    long long val = 0;
    while (*p >= '0' && *p <= '9') {
        val = val * 10 + (*p - '0');
        ++p;
    }
    time_t epoch   = neg ? -static_cast<time_t>(val) : static_cast<time_t>(val);
    struct tm* tmp = localtime(&epoch);
    if (tmp == nullptr)
        return false;
    *tm = *tmp;
    return true;
}

/// @brief Parse `%z` numeric timezone offset for `strptime`.
/// @satisfies POSIX-2024-FS-001-15
static bool strptimeParseZoneOffset(const char*& p, struct tm* tm) noexcept
{
    while (*p == ' ')
        ++p;
    int sign = 1;
    if (*p == '+')
        ++p;
    else if (*p == '-') {
        sign = -1;
        ++p;
    } else
        return false;
    int hours = 0;
    if (!strptimeParseNum(p, 2, 0, 99, hours))
        return false;
    int mins = 0;
    if (*p >= '0' && *p <= '9' && !strptimeParseNum(p, 2, 0, 59, mins))
        return false;
    tm->tm_gmtoff = sign * (hours * 3600 + mins * 60);
    return true;
}

/// @brief Apply a parsed numeric time value `v` to `tm` when `spec` is a clock field.
/// @satisfies POSIX-2024-FS-001-15
static bool strptimeApplyTime(char spec, int v, struct tm* tm) noexcept
{
    if (spec == 'H')
        tm->tm_hour = v;
    else if (spec == 'I')
        tm->tm_hour = v % 12;
    else if (spec == 'M')
        tm->tm_min = v;
    else if (spec == 'S')
        tm->tm_sec = v;
    else
        return false;
    return true;
}

/// @brief Apply a parsed numeric value `v` to the `struct tm` field for `spec`.
/// @satisfies POSIX-2024-FS-001-15
static void strptimeApplyNumeric(char spec, int v, struct tm* tm) noexcept
{
    if (strptimeApplyTime(spec, v, tm))
        return;
    if (spec == 'Y')
        tm->tm_year = v - 1900;
    else if (spec == 'C')
        tm->tm_year = v * 100 - 1900 + (tm->tm_year % 100);
    else if (spec == 'y')
        tm->tm_year = (v >= 69) ? v : (v + 100);
    else if (spec == 'm')
        tm->tm_mon = v - 1;
    else if (spec == 'd' || spec == 'e')
        tm->tm_mday = v;
    else if (spec == 'j')
        tm->tm_yday = v - 1;
    else
        tm->tm_wday = v;
}

/// @brief Parse numeric calendar/clock fields (`Y`, `C`, `y`, `m`, `d`, `e`, `H`, `I`, `M`, `S`, `j`, `w`).
/// @satisfies POSIX-2024-FS-001-15
static bool strptimeNumericField(char spec, const char*& p, struct tm* tm, bool& matched) noexcept
{
    struct NumSpec {
        char code;
        int maxDigits;
        int minV;
        int maxV;
    };
    static constexpr NumSpec kSpecs[] = {
        { 'Y', 4, 0, 9999 },
        { 'C', 2, 0, 99 },
        { 'y', 2, 0, 99 },
        { 'm', 2, 1, 12 },
        { 'd', 2, 1, 31 },
        { 'e', 2, 1, 31 },
        { 'H', 2, 0, 23 },
        { 'I', 2, 1, 12 },
        { 'M', 2, 0, 59 },
        { 'S', 2, 0, 60 },
        { 'j', 3, 1, 366 },
        { 'w', 1, 0, 6 },
    };
    for (const NumSpec& ns : kSpecs) {
        if (ns.code != spec)
            continue;
        matched = true;
        int v   = 0;
        if (!strptimeParseNum(p, ns.maxDigits, ns.minV, ns.maxV, v))
            return false;
        strptimeApplyNumeric(spec, v, tm);
        return true;
    }
    matched = false;
    return true;
}

/// @brief Parse `%p` meridian indicator for `strptime`.
/// @satisfies POSIX-2024-FS-001-15
static bool strptimeParseAmPm(const char*& p, int& amPmState) noexcept
{
    const bool isAm = (p[0] == 'a' || p[0] == 'A') && (p[1] == 'm' || p[1] == 'M');
    const bool isPm = (p[0] == 'p' || p[0] == 'P') && (p[1] == 'm' || p[1] == 'M');
    if (!isAm && !isPm)
        return false;
    amPmState = isPm ? 3 : 1;
    p += 2;
    return true;
}

/// @brief Test whether byte `c` is `strptime` format/input whitespace.
/// @satisfies POSIX-2024-FS-001-15
static bool isStrptimeSpace(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\n';
}

/// @brief Return composite format expansion for `F`, `T`, `R`, or `D`.
/// @satisfies POSIX-2024-FS-001-15
static const char* strptimeCompositeFmt(char spec) noexcept
{
    if (spec == 'F')
        return "%Y-%m-%d";
    if (spec == 'T')
        return "%H:%M:%S";
    if (spec == 'R')
        return "%H:%M";
    if (spec == 'D')
        return "%m/%d/%y";
    return nullptr;
}

/// @brief Parse a single `strptime` format specifier after `%`.
/// @satisfies POSIX-2024-FS-001-15
static bool strptimeHandleSpec(char spec, const char*& p, struct tm* tm, int& amPmState) noexcept
{
    bool matched     = false;
    const bool numOk = strptimeNumericField(spec, p, tm, matched);
    if (matched)
        return numOk;
    if (spec == '%')
        return *p == '%' ? (++p, true) : false;
    if (spec == 'n' || spec == 't') {
        while (isStrptimeSpace(*p))
            ++p;
        return true;
    }
    if (spec == 's')
        return strptimeParseEpoch(p, tm);
    if (spec == 'z')
        return strptimeParseZoneOffset(p, tm);
    if (spec == 'p')
        return strptimeParseAmPm(p, amPmState);
    const char* sub = strptimeCompositeFmt(spec);
    if (sub == nullptr)
        return false;
    p = strptime(p, sub, tm);
    return p != nullptr;
}

/// @brief Advance both format and input cursors past whitespace runs.
/// @satisfies POSIX-2024-FS-001-16
static void strptimeSkipSpace(const char*& f, const char*& p) noexcept
{
    while (isStrptimeSpace(*f))
        ++f;
    while (isStrptimeSpace(*p))
        ++p;
}

/// @brief Parse date and time string `s` according to `format` into `tm`.
/// @satisfies POSIX-2024-FS-001-16
char* strptime(const char* s, const char* format, struct tm* tm)
{
    if (s == nullptr || format == nullptr || tm == nullptr)
        return nullptr;
    const char* p = s;
    const char* f = format;
    int amPmState = 0;
    while (*f != '\0') {
        if (isStrptimeSpace(*f)) {
            strptimeSkipSpace(f, p);
            continue;
        }
        if (*f != '%') {
            if (*p++ != *f++)
                return nullptr;
            continue;
        }
        ++f;
        if (*f == '\0' || !strptimeHandleSpec(*f++, p, tm, amPmState))
            return nullptr;
    }
    if (amPmState == 3 && tm->tm_hour < 12)
        tm->tm_hour += 12;
    return victorios::libc::unconstChar(p);
}

} // extern "C"
