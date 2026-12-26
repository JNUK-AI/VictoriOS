#ifndef _VICTORIOS_SYS_TIME_H
#define _VICTORIOS_SYS_TIME_H

#include <features.h>
#include <sys/select.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Microsecond-resolution seconds and microseconds timestamp.
struct timeval {
    /// @brief Whole seconds count.
    time_t tv_sec;
    /// @brief Fractional microseconds (`0..999999`).
    suseconds_t tv_usec;
};

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Real-time wall-clock interval timer identifier.
#define ITIMER_REAL 0
/// @brief Virtual user-time interval timer identifier.
#define ITIMER_VIRTUAL 1
/// @brief Profiling interval timer identifier.
#define ITIMER_PROF 2

/// @brief Legacy timezone structure for `gettimeofday`.
struct timezone {
    /// @brief Minutes west of Greenwich.
    int tz_minuteswest;
    /// @brief Type of daylight saving correction.
    int tz_dsttime;
};

/// @brief Interval timer reload and expiration specification.
struct itimerval {
    /// @brief Periodic reload interval.
    struct timeval it_interval;
    /// @brief Remaining time until next expiration.
    struct timeval it_value;
};

/// @brief Read current wall-clock time into `tv`.
/// @param tv Output `timeval` pointer.
/// @param tz Optional timezone output pointer.
/// @return Zero on success, or `-1`.
int gettimeofday(struct timeval* tv, struct timezone* tz);

/// @brief Set current wall-clock time from `tv`.
/// @param tv New `timeval` pointer.
/// @param tz Optional timezone input pointer.
/// @return Zero on success, or `-1`.
int settimeofday(const struct timeval* tv, const struct timezone* tz);

/// @brief Query current value of interval timer `which`.
/// @param which Timer identifier (`ITIMER_*`).
/// @param curr_value Output `itimerval` pointer.
/// @return Zero on success, or `-1`.
int getitimer(int which, struct itimerval* curr_value);

/// @brief Arm or disarm interval timer `which`.
/// @param which Timer identifier (`ITIMER_*`).
/// @param new_value New timer specification.
/// @param old_value Optional previous specification output.
/// @return Zero on success, or `-1`.
int setitimer(int which, const struct itimerval* new_value, struct itimerval* old_value);
/// @brief Update access and modification timestamps on `filename`.
/// @param filename Target path.
/// @param times Two-element `[atime, mtime]` array, or `NULL`.
/// @return Zero on success, or `-1`.
int utimes(const char* filename, const struct timeval times[2]);
#endif

#ifdef __cplusplus
}
#endif

#endif
