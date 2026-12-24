#ifndef _VICTORIOS_TIME_H
#define _VICTORIOS_TIME_H

#include <features.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `ISO` C11/C17 `timespec_get` base for Coordinated Universal Time (`UTC`).
#define TIME_UTC 1

/// @brief Wall-clock real-time clock identifier.
#define CLOCK_REALTIME 0
/// @brief Monotonic elapsed clock identifier.
#define CLOCK_MONOTONIC 1
/// @brief Process CPU-time clock identifier.
#define CLOCK_PROCESS_CPUTIME_ID 2
/// @brief Thread CPU-time clock identifier.
#define CLOCK_THREAD_CPUTIME_ID 3
/// @brief Raw monotonic clock identifier.
#define CLOCK_MONOTONIC_RAW 4
/// @brief Coarse real-time clock identifier.
#define CLOCK_REALTIME_COARSE 5
/// @brief Coarse monotonic clock identifier.
#define CLOCK_MONOTONIC_COARSE 6
/// @brief Monotonic boot-time clock identifier.
#define CLOCK_BOOTTIME 7
/// @brief Absolute timer expiration flag.
#define TIMER_ABSTIME 1

/// @brief Per-process POSIX interval timer handle type.
typedef void* timer_t;
#ifndef _VICTORIOS_LOCALE_T_DEFINED
/// @brief Guard preventing duplicate `locale_t` definitions.
#define _VICTORIOS_LOCALE_T_DEFINED 1
/// @brief Opaque thread-local locale object handle.
typedef void* locale_t;
#endif
/// @brief Processor time type.
typedef long clock_t;
/// @brief Number of clock ticks per second.
#define CLOCKS_PER_SEC 1000000

/// @brief High-resolution seconds and nanoseconds timestamp.
struct timespec {
    /// @brief Whole seconds count.
    time_t tv_sec;
    /// @brief Nanosecond fractional part (`0` to `999999999`).
    long tv_nsec;
};

/// @brief Broken-down calendar time fields.
struct tm {
    /// @brief Seconds after the minute (`0-60`).
    int tm_sec;
    /// @brief Minutes after the hour (`0-59`).
    int tm_min;
    /// @brief Hours since midnight (`0-23`).
    int tm_hour;
    /// @brief Day of the month (`1-31`).
    int tm_mday;
    /// @brief Months since January (`0-11`).
    int tm_mon;
    /// @brief Years since `1900`.
    int tm_year;
    /// @brief Days since Sunday (`0-6`).
    int tm_wday;
    /// @brief Days since January 1 (`0-365`).
    int tm_yday;
    /// @brief Daylight saving time indicator.
    int tm_isdst;
    /// @brief Offset east of Coordinated Universal Time (`UTC`) in seconds.
    long tm_gmtoff;
    /// @brief Timezone abbreviation string.
    const char* tm_zone;
};

/// @brief Interval and initial expiration specification for POSIX timers.
struct itimerspec {
    /// @brief Periodic timer reload interval.
    struct timespec it_interval;
    /// @brief Initial timer expiration.
    struct timespec it_value;
};

struct sigevent;

/// @brief Standard and daylight timezone names.
extern char* tzname[2];
/// @brief Seconds west of Coordinated Universal Time (`UTC`).
extern long timezone;
/// @brief Non-zero when daylight saving time applies.
extern int daylight;

/// @brief Read current time from `clk_id` into `tp`.
/// @param clk_id Clock identifier (`CLOCK_*`).
/// @param tp Output timestamp structure.
/// @return Zero on success, or `-1`.
int clock_gettime(clockid_t clk_id, struct timespec* tp);

/// @brief Get the `CPU`-time clock identifier of a process.
/// @param pid Target process id, or zero for the calling process.
/// @param clk_id Output clock identifier.
/// @return Zero on success, or an `errno` code.
int clock_getcpuclockid(pid_t pid, clockid_t* clk_id);

/// @brief Set current time for `clk_id`.
/// @param clk_id Clock identifier.
/// @param tp New timestamp value.
/// @return Zero on success, or `-1`.
int clock_settime(clockid_t clk_id, const struct timespec* tp);

/// @brief Query resolution of `clk_id`.
/// @param clk_id Clock identifier.
/// @param res Optional output resolution structure.
/// @return Zero on success, or `-1`.
int clock_getres(clockid_t clk_id, struct timespec* res);

/// @brief Sleep for at least `req` elapsed time.
/// @param req Requested sleep duration.
/// @param rem Optional remaining duration output when interrupted.
/// @return Zero on success, or `-1`.
int nanosleep(const struct timespec* req, struct timespec* rem);

/// @brief Sleep on a specific clock with absolute or relative time.
/// @param clockId Clock identifier (`CLOCK_REALTIME`, `CLOCK_MONOTONIC`).
/// @param flags Zero for relative, `TIMER_ABSTIME` for absolute.
/// @param req Requested sleep duration or absolute time.
/// @param rem Optional remaining duration output on signal interruption.
/// @return Zero on success, or a positive error number.
int clock_nanosleep(clockid_t clockId, int flags, const struct timespec* req,
    struct timespec* rem);

/// @brief Return current epoch seconds and optionally store into `tloc`.
/// @param tloc Optional output pointer.
/// @return Current Unix epoch seconds.
time_t time(time_t* tloc);

/// @brief Convert epoch seconds `*timep` to `UTC` `struct tm` into `result`.
/// @param timep Input epoch seconds pointer.
/// @param result Output calendar time structure.
/// @return `result` on success, or `NULL`.
struct tm* gmtime_r(const time_t* timep, struct tm* result);

/// @brief Convert epoch seconds `*timep` to `UTC` `struct tm` using static buffer.
/// @param timep Input epoch seconds pointer.
/// @return Pointer to static `struct tm`.
struct tm* gmtime(const time_t* timep);

/// @brief Convert epoch seconds `*timep` to local `struct tm` into `result`.
/// @param timep Input epoch seconds pointer.
/// @param result Output calendar time structure.
/// @return `result` on success, or `NULL`.
struct tm* localtime_r(const time_t* timep, struct tm* result);

/// @brief Convert epoch seconds `*timep` to local `struct tm` using static buffer.
/// @param timep Input epoch seconds pointer.
/// @return Pointer to static `struct tm`.
struct tm* localtime(const time_t* timep);

/// @brief Normalise `tm` and convert to Unix epoch seconds.
/// @param tm Calendar time structure.
/// @return Unix epoch seconds, or `-1`.
time_t mktime(struct tm* tm);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Format broken-down time `tm` into `buf`.
/// @param tm Input calendar time.
/// @param buf Output buffer of at least `26` bytes.
/// @return `buf` on success, or `NULL`.
char* asctime_r(const struct tm* tm, char* buf);
#endif

/// @brief Format broken-down time `tm` into a static buffer.
/// @param tm Input calendar time.
/// @return Pointer to static formatted string.
char* asctime(const struct tm* tm);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Format epoch seconds `*timep` into `buf`.
/// @param timep Input epoch seconds pointer.
/// @param buf Output buffer of at least `26` bytes.
/// @return `buf` on success, or `NULL`.
char* ctime_r(const time_t* timep, char* buf);
#endif

/// @brief Fill `ts` with current calendar time for `base` (`TIME_UTC`).
/// @param ts Output `timespec` structure.
/// @param base Time base constant (`TIME_UTC`).
/// @return `base` on success, or `0` on failure.
int timespec_get(struct timespec* ts, int base);

/// @brief Format epoch seconds `*timep` into a static buffer.
/// @param timep Input epoch seconds pointer.
/// @return Pointer to static formatted string.
char* ctime(const time_t* timep);

/// @brief Format `tm` according to `format` into `s` (up to `max` bytes).
/// @param s Destination buffer.
/// @param max Byte capacity of `s`.
/// @param format Format string.
/// @param tm Input calendar time.
/// @return Bytes written excluding null terminator, or `0`.
size_t strftime(char* s, size_t max, const char* format, const struct tm* tm);

/// @brief Format `tm` using locale `locale` into `s` (up to `max` bytes).
/// @param s Destination buffer.
/// @param max Byte capacity of `s`.
/// @param format Format string.
/// @param tm Input calendar time.
/// @param locale Locale handle (currently ignored; uses active format).
/// @return Bytes written excluding null terminator, or `0`.
size_t strftime_l(char* s, size_t max, const char* format, const struct tm* tm, locale_t locale);

/// @brief Parse date and time string `s` according to `format` into `tm`.
/// @param s Input date-time string.
/// @param format `strptime` format specification string.
/// @param tm Output `tm` structure.
/// @return Pointer to first unparsed character in `s`, or `NULL` on failure.
char* strptime(const char* s, const char* format, struct tm* tm);

/// @brief Initialise timezone variables from environment.
void tzset(void);

/// @brief Compute difference in seconds between `time1` and `time0`.
/// @param time1 End epoch time.
/// @param time0 Start epoch time.
/// @return Elapsed seconds as `double`.
double difftime(time_t time1, time_t time0);

/// @brief Create a per-process POSIX interval timer.
/// @param clockid Clock identifier.
/// @param sevp Optional signal notification specification.
/// @param timerid Output timer handle pointer.
/// @return Zero on success, or `-1`.
int timer_create(clockid_t clockid, struct sigevent* sevp, timer_t* timerid);

/// @brief Arm or disarm POSIX timer `timerid`.
/// @param timerid Target timer handle.
/// @param flags Timer flags (`TIMER_ABSTIME`).
/// @param new_value New expiration and interval specification.
/// @param old_value Optional previous specification output.
/// @return Zero on success, or `-1`.
int timer_settime(timer_t timerid, int flags, const struct itimerspec* new_value, struct itimerspec* old_value);

/// @brief Query remaining time on POSIX timer `timerid`.
/// @param timerid Target timer handle.
/// @param curr_value Output specification structure.
/// @return Zero on success, or `-1`.
int timer_gettime(timer_t timerid, struct itimerspec* curr_value);

/// @brief Delete POSIX timer `timerid`.
/// @param timerid Target timer handle.
/// @return Zero on success, or `-1`.
int timer_delete(timer_t timerid);

/// @brief Query overrun count for POSIX timer `timerid`.
/// @param timerid Target timer handle.
/// @return Overrun count, or `-1`.
int timer_getoverrun(timer_t timerid);

/// @brief Get the processor time used by the process.
/// @return Processor time in `CLOCKS_PER_SEC` units, or `(clock_t)-1`.
clock_t clock(void);
/// @brief Parse a date string into a `tm` using `getdate` rules.
/// @param string Input date string.
/// @return Pointer to a static `tm`, or `NULL` with `getdate_err` set.
struct tm* getdate(const char* string);
/// @brief Error variable set by `getdate`.
extern int getdate_err;

#ifdef __cplusplus
}
#endif

#endif
