#ifndef _VICTORIOS_FTW_H
#define _VICTORIOS_FTW_H

#include <features.h>
#include <sys/stat.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `FTW_F` regular file type.
#define FTW_F 0
/// @brief `FTW_D` directory type.
#define FTW_D 1
/// @brief `FTW_DNR` unreadable directory type.
#define FTW_DNR 2
/// @brief `FTW_NS` stat-failed type.
#define FTW_NS 3
/// @brief `FTW_SL` symbolic link type.
#define FTW_SL 4
/// @brief `FTW_DP` depth-first directory type.
#define FTW_DP 5
/// @brief `FTW_SLN` dangling symbolic link type.
#define FTW_SLN 6

/// @brief `FTW_PHYS` flag: do not follow symbolic links.
#define FTW_PHYS 1
/// @brief `FTW_DEPTH` flag: report directories after their contents.
#define FTW_DEPTH 2
/// @brief `FTW_CHDIR` flag: change into each directory before reading it.
#define FTW_CHDIR 4
/// @brief `FTW_MOUNT` flag: stay on one filesystem.
#define FTW_MOUNT 8

/// @brief Information passed to the `nftw` callback (`struct FTW`).
struct FTW {
    /// @brief Offset of the base name within the path.
    int base;
    /// @brief Depth of the path (root call is zero).
    int level;
};

/// @brief Callback type for `ftw`.
typedef int (*ftw_fn)(const char* path, const struct stat* sb, int typeflag);

/// @brief Callback type for `nftw`.
typedef int (*nftw_fn)(const char* path, const struct stat* sb, int typeflag,
    struct FTW* ftwbuf);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Walk the file tree rooted at `path`.
/// @param path Root path.
/// @param fn Callback invoked for each entry.
/// @param nopenfd Maximum simultaneously open directories.
/// @return Zero on success, callback stop value, or `-1`.
int ftw(const char* path, ftw_fn fn, int nopenfd);
#endif

/// @brief Walk the file tree rooted at `path` with extended information.
/// @param path Root path.
/// @param fn Callback invoked for each entry.
/// @param nopenfd Maximum simultaneously open directories.
/// @param flags `FTW_PHYS`, `FTW_DEPTH`, or `FTW_CHDIR`.
/// @return Zero on success, callback stop value, or `-1`.
int nftw(const char* path, nftw_fn fn, int nopenfd, int flags);

#ifdef __cplusplus
}
#endif

#endif
