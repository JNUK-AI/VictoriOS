#ifndef _VICTORIOS_SYS_STAT_H
#define _VICTORIOS_SYS_STAT_H

#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief File type bitmask inside `st_mode`.
#define S_IFMT 0170000
/// @brief Named pipe file type bits.
#define S_IFIFO 0010000
/// @brief Character special device type bits.
#define S_IFCHR 0020000
/// @brief Directory file type bits.
#define S_IFDIR 0040000
/// @brief Block special device type bits.
#define S_IFBLK 0060000
/// @brief Regular file type bits.
#define S_IFREG 0100000
/// @brief Symbolic link file type bits.
#define S_IFLNK 0120000
/// @brief Socket file type bits.
#define S_IFSOCK 0140000
/// @brief Shared memory object file type bits.
#define S_IFSHM 0160000
/// @brief Named semaphore file type bits.
#define S_IFSEM 0150000
/// @brief POSIX message queue file type bits.
#define S_IFMQ 0170000

/// @brief Test whether mode represents a named pipe.
#define S_ISFIFO(m) (((m) & S_IFMT) == S_IFIFO)
/// @brief Test whether mode represents a character device.
#define S_ISCHR(m) (((m) & S_IFMT) == S_IFCHR)
/// @brief Test whether mode represents a directory.
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
/// @brief Test whether mode represents a block device.
#define S_ISBLK(m) (((m) & S_IFMT) == S_IFBLK)
/// @brief Test whether mode represents a regular file.
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
/// @brief Test for a POSIX message queue file type.
#define S_TYPEISMQ(buf) (((buf)->st_mode & S_IFMT) == S_IFMQ)
/// @brief Test for a POSIX semaphore file type.
#define S_TYPEISSEM(buf) (((buf)->st_mode & S_IFMT) == S_IFSEM)
/// @brief Test for a shared memory object file type.
#define S_TYPEISSHM(buf) (((buf)->st_mode & S_IFMT) == S_IFSHM)
/// @brief Test whether mode represents a symbolic link.
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)
/// @brief Test whether mode represents a socket.
#define S_ISSOCK(m) (((m) & S_IFMT) == S_IFSOCK)

/// @brief Special nanosecond value setting timestamp to current time.
#define UTIME_NOW ((1L << 30) - 1L)
/// @brief Special nanosecond value leaving timestamp unchanged.
#define UTIME_OMIT ((1L << 30) - 2L)

/// @brief Owner read permission bit.
#define S_IRUSR 0400
/// @brief Owner write permission bit.
#define S_IWUSR 0200
/// @brief Owner execute permission bit.
#define S_IXUSR 0100
/// @brief Owner read, write, and execute mask.
#define S_IRWXU 0700
/// @brief Group read permission bit.
#define S_IRGRP 0040
/// @brief Group write permission bit.
#define S_IWGRP 0020
/// @brief Group execute permission bit.
#define S_IXGRP 0010
/// @brief Group read, write, and execute mask.
#define S_IRWXG 0070
/// @brief Other read permission bit.
#define S_IROTH 0004
/// @brief Other write permission bit.
#define S_IWOTH 0002
/// @brief Other execute permission bit.
#define S_IXOTH 0001
/// @brief Other read, write, and execute mask.
#define S_IRWXO 0007
/// @brief Set-user-ID execution bit.
#define S_ISUID 04000
/// @brief Set-group-ID execution bit.
#define S_ISGID 02000
/// @brief Sticky directory deletion bit.
#define S_ISVTX 01000

/// @brief POSIX file status metadata structure.
struct stat {
    /// @brief Device ID containing file.
    dev_t st_dev;
    /// @brief Inode number.
    ino_t st_ino;
    /// @brief Hard link count.
    nlink_t st_nlink;
    /// @brief File mode and permissions.
    mode_t st_mode;
    /// @brief Owner user ID.
    uid_t st_uid;
    /// @brief Owner group ID.
    gid_t st_gid;
    /// @brief Device ID if special file.
    dev_t st_rdev;
    /// @brief Total file size in bytes.
    off_t st_size;
    /// @brief Preferred I/O block size.
    blksize_t st_blksize;
    /// @brief Allocated 512-byte blocks.
    blkcnt_t st_blocks;
    /// @brief Last access timestamp.
    struct timespec st_atim;
    /// @brief Last modification timestamp.
    struct timespec st_mtim;
    /// @brief Last status change timestamp.
    struct timespec st_ctim;
};

/// @brief Last access time in seconds compatibility alias.
#define st_atime st_atim.tv_sec
/// @brief Last modification time in seconds compatibility alias.
#define st_mtime st_mtim.tv_sec
/// @brief Last status change time in seconds compatibility alias.
#define st_ctime st_ctim.tv_sec

/// @brief Query file metadata for `pathname` following trailing symbolic links.
/// @param pathname Target path.
/// @param statbuf Output metadata structure.
/// @return Zero on success, or `-1`.
int stat(const char* pathname, struct stat* statbuf);

/// @brief Query file metadata for open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param statbuf Output metadata structure.
/// @return Zero on success, or `-1`.
int fstat(int fd, struct stat* statbuf);

/// @brief Query file metadata for `pathname` without following trailing symbolic links.
/// @param pathname Target path.
/// @param statbuf Output metadata structure.
/// @return Zero on success, or `-1`.
int lstat(const char* pathname, struct stat* statbuf);

/// @brief Query file metadata relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param statbuf Output metadata structure.
/// @param flags Lookup flags (`AT_SYMLINK_NOFOLLOW`, `AT_EMPTY_PATH`).
/// @return Zero on success, or `-1`.
int fstatat(int dirfd, const char* pathname, struct stat* statbuf, int flags);

/// @brief Update permission bits on `pathname`.
/// @param pathname Target path.
/// @param mode New permission bits.
/// @return Zero on success, or `-1`.
int chmod(const char* pathname, mode_t mode);

/// @brief Update permission bits on open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param mode New permission bits.
/// @return Zero on success, or `-1`.
int fchmod(int fd, mode_t mode);

/// @brief Update permission bits relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param mode New permission bits.
/// @param flags Lookup flags.
/// @return Zero on success, or `-1`.
int fchmodat(int dirfd, const char* pathname, mode_t mode, int flags);

/// @brief Create a directory at `pathname`.
/// @param pathname New directory path.
/// @param mode Permission bits.
/// @return Zero on success, or `-1`.
int mkdir(const char* pathname, mode_t mode);

/// @brief Create a directory relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname New directory path.
/// @param mode Permission bits.
/// @return Zero on success, or `-1`.
int mkdirat(int dirfd, const char* pathname, mode_t mode);

/// @brief Create a named pipe node at `pathname`.
/// @param pathname New named pipe path.
/// @param mode Permission bits.
/// @return Zero on success, or `-1`.
int mkfifo(const char* pathname, mode_t mode);

/// @brief Create a named pipe node relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname New named pipe path.
/// @param mode Permission bits.
/// @return Zero on success, or `-1`.
int mkfifoat(int dirfd, const char* pathname, mode_t mode);

/// @brief Create a special or regular filesystem node at `pathname`.
/// @param pathname Target path.
/// @param mode File type and permission bits.
/// @param dev Device number for device nodes.
/// @return Zero on success, or `-1`.
int mknod(const char* pathname, mode_t mode, dev_t dev);

/// @brief Set process file mode creation mask and return previous mask.
/// @param mask New creation mask.
/// @return Previous creation mask.
mode_t umask(mode_t mask);

/// @brief Update access and modification timestamps relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param times Two-element `[atime, mtime]` array, or `NULL` for current time.
/// @param flags Lookup flags (`AT_SYMLINK_NOFOLLOW`).
/// @return Zero on success, or `-1`.
int utimensat(int dirfd, const char* pathname, const struct timespec times[2], int flags);

/// @brief Update access and modification timestamps on open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param times Two-element `[atime, mtime]` array, or `NULL` for current time.
/// @return Zero on success, or `-1`.
int futimens(int fd, const struct timespec times[2]);

/// @brief Create a special file relative to a directory descriptor.
/// @param dirfd Directory descriptor, or `AT_FDCWD`.
/// @param path Path of the new node.
/// @param mode File type and permissions.
/// @param dev Device number for device nodes.
/// @return Zero on success, or `-1` with `errno` set.
int mknodat(int dirfd, const char* path, mode_t mode, dev_t dev);
#ifdef __cplusplus
}
#endif

#endif
