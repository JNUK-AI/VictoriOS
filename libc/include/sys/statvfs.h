#ifndef _VICTORIOS_SYS_STATVFS_H
#define _VICTORIOS_SYS_STATVFS_H

#include <sys/types.h>
/// @brief Filesystem block count type.
typedef unsigned long fsblkcnt_t;
/// @brief Filesystem file count type.
typedef unsigned long fsfilcnt_t;

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Virtual File System (`VFS`) capacity and statistics structure.
struct statvfs {
    /// @brief Filesystem block size in bytes.
    unsigned long f_bsize;
    /// @brief Fundamental filesystem block size in bytes.
    unsigned long f_frsize;
    /// @brief Total data blocks on filesystem.
    unsigned long f_blocks;
    /// @brief Free blocks available on filesystem.
    unsigned long f_bfree;
    /// @brief Free blocks available to unprivileged users.
    unsigned long f_bavail;
    /// @brief Total file serial numbers.
    unsigned long f_files;
    /// @brief Free file serial numbers.
    unsigned long f_ffree;
    /// @brief Free file serial numbers for unprivileged users.
    unsigned long f_favail;
    /// @brief Filesystem identifier.
    unsigned long f_fsid;
    /// @brief Mount flags.
    unsigned long f_flag;
    /// @brief Maximum filename length.
    unsigned long f_namemax;
};

/// @brief Query filesystem statistics for the filesystem containing `path`.
/// @param path Target filesystem path.
/// @param buf Output `statvfs` structure.
/// @return Zero on success, or `-1`.
int statvfs(const char* path, struct statvfs* buf);

/// @brief Query filesystem statistics for open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param buf Output `statvfs` structure.
/// @return Zero on success, or `-1`.
int fstatvfs(int fd, struct statvfs* buf);

/// @brief `statvfs` mount flag bits.
#define ST_RDONLY 0x1
#define ST_NOSUID 0x2
#define ST_NOEXEC 0x8
#define ST_NODEV 0x4
#define ST_SYNCHRONOUS 0x10
#define ST_MANDLOCK 0x40

#ifdef __cplusplus
}
#endif

#endif
