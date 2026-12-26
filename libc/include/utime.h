#ifndef _VICTORIOS_UTIME_H
#define _VICTORIOS_UTIME_H

#include <features.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Access and modification timestamps passed to `utime`.
struct utimbuf {
    /// @brief Access time in seconds since epoch.
    time_t actime;
    /// @brief Modification time in seconds since epoch.
    time_t modtime;
};

/// @brief Update access and modification timestamps on `filename`.
/// @param filename Target path.
/// @param times Timestamp pair, or `NULL` for current time.
/// @return Zero on success, or `-1`.
int utime(const char* filename, const struct utimbuf* times);
#endif

#ifdef __cplusplus
}
#endif

#endif
