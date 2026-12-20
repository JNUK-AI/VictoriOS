#ifndef _VICTORIOS_SYS_TIMES_H
#define _VICTORIOS_SYS_TIMES_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Process and child CPU time accounting structure.
struct tms {
    /// @brief User CPU time of calling process.
    clock_t tms_utime;
    /// @brief System CPU time of calling process.
    clock_t tms_stime;
    /// @brief User CPU time of reaped children.
    clock_t tms_cutime;
    /// @brief System CPU time of reaped children.
    clock_t tms_cstime;
};

/// @brief Query process and child CPU times plus monotonic clock ticks.
/// @param buf Output `tms` structure.
/// @return Elapsed clock ticks since an arbitrary past point, or `(clock_t)-1`.
clock_t times(struct tms* buf);

#ifdef __cplusplus
}
#endif

#endif
