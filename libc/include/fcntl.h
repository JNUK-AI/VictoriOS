#ifndef _VICTORIOS_FCNTL_H
#define _VICTORIOS_FCNTL_H
#include <sys/stat.h>

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Open for reading only.
#define O_RDONLY 0x0000
/// @brief Open for writing only.
#define O_WRONLY 0x0001
/// @brief Open for reading and writing.
#define O_RDWR 0x0002
/// @brief Access mode mask.
#define O_ACCMODE 0x0003
/// @brief Create file if missing.
#define O_CREAT 0x0040
/// @brief Fail if file already exists with `O_CREAT`.
#define O_EXCL 0x0080
/// @brief Do not assign controlling terminal.
#define O_NOCTTY 0x0100
/// @brief Truncate file length to zero on open.
#define O_TRUNC 0x0200
/// @brief Append writes to the end of file.
#define O_APPEND 0x0400
/// @brief Enable non-blocking input/output mode.
#define O_NONBLOCK 0x0800
/// @brief Non-blocking input/output mode compatibility alias.
#define O_NDELAY O_NONBLOCK

/// @brief `posix_fadvise` advice: normal access (no advice).
#define POSIX_FADV_NORMAL 0
/// @brief `posix_fadvise` advice: the application accesses the data sequentially soon.
#define POSIX_FADV_SEQUENTIAL 1
/// @brief `posix_fadvise` advice: the application accesses the data randomly.
#define POSIX_FADV_RANDOM 2
/// @brief `posix_fadvise` advice: the application does not access the data again.
#define POSIX_FADV_NOREUSE 3
/// @brief `posix_fadvise` advice: the application accesses the data once.
#define POSIX_FADV_WILLNEED 4
/// @brief `posix_fadvise` advice: the application does not need the data soon.
#define POSIX_FADV_DONTNEED 5

/// @brief `posix_madvise` advice: normal behaviour.
#define POSIX_MADV_NORMAL 0
/// @brief `posix_madvise` advice: expect random access.
#define POSIX_MADV_RANDOM 1
/// @brief `posix_madvise` advice: expect sequential access.
#define POSIX_MADV_SEQUENTIAL 2
/// @brief `posix_madvise` advice: the application needs the pages soon.
#define POSIX_MADV_WILLNEED 3
/// @brief `posix_madvise` advice: the application does not need the pages.
#define POSIX_MADV_DONTNEED 4
/// @brief Require target to be a directory.
#define O_DIRECTORY 0x10000
/// @brief Do not follow trailing symbolic links.
#define O_NOFOLLOW 0x20000
/// @brief Set close-on-exec flag atomically on open.
#define O_CLOEXEC 0x80000
/// @brief Set close-on-fork flag atomically on open.
#define O_CLOFORK 04000000

/// @brief Duplicate file descriptor to lowest slot `>= arg`.
#define F_DUPFD 0
/// @brief Get file descriptor flags.
#define F_GETFD 1
/// @brief Set file descriptor flags.
#define F_SETFD 2
/// @brief Get file status flags.
#define F_GETFL 3
/// @brief Set file status flags.
#define F_SETFL 4
/// @brief Duplicate descriptor with close-on-exec flag set.
#define F_DUPFD_CLOEXEC 1030
/// @brief Duplicate descriptor with close-on-fork flag set.
#define F_DUPFD_CLOFORK 1031

/// @brief Close-on-exec descriptor flag bit.
#define FD_CLOEXEC 1
/// @brief Close-on-fork descriptor flag bit.
#define FD_CLOFORK 2

/// @brief Shared advisory read lock type.
#define F_RDLCK 0
/// @brief Exclusive advisory write lock type.
#define F_WRLCK 1
/// @brief Unlock advisory file lock type.
#define F_UNLCK 2
/// @brief Query advisory file lock status command.
#define F_GETLK 5
/// @brief Acquire or release advisory file lock without blocking.
#define F_SETLK 6
/// @brief Acquire or release advisory file lock and wait when blocked.
#define F_SETLKW 7
/// @brief `fcntl` command: set the process or process group to receive `SIGIO`.
#define F_SETOWN 8
/// @brief `fcntl` command: get the process or process group receiving `SIGIO`.
#define F_GETOWN 9
/// @brief `fcntl` command: set the signal sent on I/O readiness.
#define F_SETSIG 10
/// @brief `fcntl` command: get the signal sent on I/O readiness.
#define F_GETSIG 11

/// @brief Advisory byte-range file lock descriptor for `fcntl`.
struct flock {
    /// @brief Lock type (`F_RDLCK`, `F_WRLCK`, `F_UNLCK`).
    short l_type;
    /// @brief Offset reference (`SEEK_SET`, `SEEK_CUR`, `SEEK_END`).
    short l_whence;
    /// @brief Starting byte offset.
    off_t l_start;
    /// @brief Locked byte length (`0` for to end of file).
    off_t l_len;
    /// @brief Process `PID` holding conflicting lock.
    pid_t l_pid;
};

/// @brief Special directory descriptor referring to the current working directory.
#define AT_FDCWD (-100)
/// @brief Do not follow symbolic links in `*at` operations.
#define AT_SYMLINK_NOFOLLOW 0x100
/// @brief Remove a directory instead of a file in `unlinkat`.
#define AT_REMOVEDIR 0x200
/// @brief Follow symbolic links in `linkat`.
#define AT_SYMLINK_FOLLOW 0x400
/// @brief Check effective user and group IDs in `faccessat`.
#define AT_EACCESS 0x200

/// @brief Open or create a file at `pathname`.
/// @param pathname Target file path.
/// @param flags Open flags (`O_*`).
/// @return Non-negative file descriptor, or `-1`.
int open(const char* pathname, int flags, ...);

/// @brief Open or create a file relative to directory descriptor `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target relative or absolute path.
/// @param flags Open flags (`O_*`).
/// @return Non-negative file descriptor, or `-1`.
int openat(int dirfd, const char* pathname, int flags, ...);

/// @brief Create and open a file with `O_CREAT | O_WRONLY | O_TRUNC`.
/// @param pathname Target file path.
/// @param mode File creation permission bits.
/// @return Non-negative file descriptor, or `-1`.
int creat(const char* pathname, mode_t mode);

/// @brief Perform descriptor control operation `cmd` on `fd`.
/// @param fd Open file descriptor.
/// @param cmd Control command (`F_*`).
/// @return Command-specific result, or `-1`.
int fcntl(int fd, int cmd, ...);

/// @brief `lseek` and `fcntl` whence constants.
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

/// @brief Open flag: initialise terminal line discipline.
#define O_TTY_INIT 0x8000

/// @brief Synchronised I/O open flags.
#define O_DSYNC 0x1000
#define O_SYNC 0x101000

/// @brief Synchronised read open flag.
#define O_RSYNC 0x101000

/// @brief Open flags.
#define O_EXEC 0x20000
#define O_SEARCH 0x20000

/// @brief Give the kernel advice about a file data range.
/// @param fd Open file descriptor.
/// @param offset Start byte offset.
/// @param len Byte length, or zero for the rest of the file.
/// @param advice `POSIX_FADV_*` advice value.
/// @return Zero on success, or an `errno` code.
int posix_fadvise(int fd, off_t offset, off_t len, int advice);
/// @brief Preallocate storage for a file descriptor range.
/// @param fd Open file descriptor.
/// @param offset Start byte offset.
/// @param len Byte length to reserve.
/// @return Zero on success, or an `errno` code.
int posix_fallocate(int fd, off_t offset, off_t len);

#ifdef __cplusplus
}
#endif

#endif
