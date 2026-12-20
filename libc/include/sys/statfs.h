#ifndef _VICTORIOS_SYS_STATFS_H
#define _VICTORIOS_SYS_STATFS_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Filesystem statistics structure (Linux-compatible subset).
struct statfs {
    /// @brief Filesystem type magic number.
    long f_type;
    /// @brief Optimal transfer block size.
    long f_bsize;
    /// @brief Total data blocks in the filesystem.
    long f_blocks;
    /// @brief Free blocks in the filesystem.
    long f_bfree;
    /// @brief Free blocks available to unprivileged users.
    long f_bavail;
    /// @brief Total file nodes in the filesystem.
    long f_files;
    /// @brief Free file nodes in the filesystem.
    long f_ffree;
    /// @brief Filesystem identifier.
    int f_fsid[2];
    /// @brief Maximum file name length.
    long f_namelen;
    /// @brief Fundamental file system block size.
    long f_frsize;
    /// @brief Mount flags.
    long f_flags;
    /// @brief Padding reserved for future use.
    long f_spare[4];
};

/// @brief Query filesystem statistics for `path`.
/// @param path Mounted filesystem path.
/// @param buf Output `statfs` structure.
/// @return Zero on success, or `-1`.
int statfs(const char* path, struct statfs* buf);

/// @brief Query filesystem statistics for open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param buf Output `statfs` structure.
/// @return Zero on success, or `-1`.
int fstatfs(int fd, struct statfs* buf);

#ifdef __cplusplus
}
#endif

#endif
