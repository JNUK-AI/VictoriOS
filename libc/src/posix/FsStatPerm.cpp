#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/libc/StdlibOps.hpp"
#include "victorios/libc/StringOps.hpp"
#include "victorios/libc/TimeAndPath.hpp"
#include "victorios/sys/Credentials.hpp"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#pragma GCC visibility push(hidden)
/// @brief Internal filesystem helpers shared across POSIX filesystem units.
namespace victorios::libc::fs_internal {

/// @brief Wire layout matching `Ext2StatFs` returned by `PosixOp::StatFs`.
struct Ext2StatFsWire {
    /// @brief Filesystem block size in bytes.
    uint32_t blockSize;
    /// @brief Reserved alignment padding.
    uint32_t pad;
    /// @brief Total blocks on volume.
    uint64_t totalBlocks;
    /// @brief Unallocated free blocks on volume.
    uint64_t freeBlocks;
    /// @brief Total inode slots on volume.
    uint64_t totalInodes;
    /// @brief Unallocated free inodes on volume.
    uint64_t freeInodes;
};

/// @brief Resolve a directory-relative path against a directory descriptor.
int resolveDirFdPath(int dirfd, const char* relPath, char* outBuf, size_t outCap, bool requireDir = true) noexcept;
/// @brief Populate a stat structure from an IPC reply message.
void fillStatFromReply(const victorios::ipc::IpcMessage& rep, struct stat* statbuf) noexcept;
/// @brief Populate a statvfs structure from a wire record.
void fillStatvfsFromWire(const Ext2StatFsWire& wire, struct statvfs* out) noexcept;
/// @brief Fill a trailing template suffix with random filename characters.
bool fillTempTemplate(char* tmpl) noexcept;

} // namespace victorios::libc::fs_internal
#pragma GCC visibility pop

using namespace victorios::libc::fs_internal;

/// @brief Query file metadata relative to `dirfd`.
/// @satisfies POSIX-2024-FD-001-06
extern "C" int fstatat(int dirfd, const char* pathname, struct stat* statbuf, int flags)
{
    if (statbuf == nullptr || pathname == nullptr || pathname[0] == '\0') {
        errno = (statbuf == nullptr) ? EINVAL : ENOENT;
        return -1;
    }
    char resolved[victorios::ipc::kIpcPathMax] {};
    const char* effective = pathname;
    if (dirfd != AT_FDCWD && pathname[0] != '/') {
        if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
            errno = err;
            return -1;
        }
        effective = resolved;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t pathLen = victorios::libc::detail::ipcClient().copyPath(effective);
    if (pathLen == 0U) {
        errno = ENOENT;
        return -1;
    }
    const auto op = (flags & AT_SYMLINK_NOFOLLOW) != 0 ? victorios::ipc::PosixOp::Lstat : victorios::ipc::PosixOp::Stat;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(op, static_cast<uint64_t>(pathLen), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    fillStatFromReply(rep, statbuf);
    return 0;
}

/// @brief Query file metadata for `pathname` following trailing symbolic links.
/// @satisfies POSIX-2024-FD-001-06
extern "C" int stat(const char* pathname, struct stat* statbuf)
{
    return fstatat(AT_FDCWD, pathname, statbuf, 0);
}

/// @brief Query file metadata for `pathname` without following trailing symbolic links.
/// @satisfies POSIX-2024-FD-001-06
extern "C" int lstat(const char* pathname, struct stat* statbuf)
{
    return fstatat(AT_FDCWD, pathname, statbuf, AT_SYMLINK_NOFOLLOW);
}

/// @brief Query file metadata for open descriptor `fd`.
/// @satisfies POSIX-2024-FD-001-06
extern "C" int fstat(int fd, struct stat* statbuf)
{
    if (statbuf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fstat, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    fillStatFromReply(rep, statbuf);
    return 0;
}

/// @brief Query filesystem statistics for `path`.
/// @satisfies POSIX-2024-FD-001-06
extern "C" int statvfs(const char* path, struct statvfs* buf)
{
    if (path == nullptr || buf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = victorios::libc::detail::ipcClient().copyPath(path);
    if (len == 0U) {
        errno = ENOENT;
        return -1;
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::StatFs, 1ULL, static_cast<uint64_t>(len), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    Ext2StatFsWire wire {};
    (void)memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->data, sizeof(wire));
    fillStatvfsFromWire(wire, buf);
    return 0;
}

/// @brief Query filesystem statistics for open descriptor `fd`.
/// @satisfies POSIX-2024-FD-001-06
extern "C" int fstatvfs(int fd, struct statvfs* buf)
{
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    if (buf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::StatFs, 0ULL, 0ULL, static_cast<uint64_t>(static_cast<int64_t>(fd)), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    Ext2StatFsWire wire {};
    (void)memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->data, sizeof(wire));
    fillStatvfsFromWire(wire, buf);
    return 0;
}

/// @brief Query filesystem statistics for `path` (Linux-compatible wrapper).
/// @satisfies POSIX-2024-FD-001-06
extern "C" int statfs(const char* path, struct statfs* buf)
{
    if (buf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    struct statvfs v {};
    if (statvfs(path, &v) != 0)
        return -1;
    (void)memset(buf, 0, sizeof(*buf));
    buf->f_type    = 0L; // ext2 is reported as generic.
    buf->f_bsize   = static_cast<long>(v.f_bsize);
    buf->f_blocks  = static_cast<long>(v.f_blocks);
    buf->f_bfree   = static_cast<long>(v.f_bfree);
    buf->f_bavail  = static_cast<long>(v.f_bavail);
    buf->f_files   = static_cast<long>(v.f_files);
    buf->f_ffree   = static_cast<long>(v.f_ffree);
    buf->f_namelen = static_cast<long>(v.f_namemax);
    buf->f_frsize  = static_cast<long>(v.f_frsize);
    return 0;
}

/// @brief Query filesystem statistics for open descriptor `fd` (Linux-compatible wrapper).
/// @satisfies POSIX-2024-FD-001-06
extern "C" int fstatfs(int fd, struct statfs* buf)
{
    if (buf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    struct statvfs v {};
    if (fstatvfs(fd, &v) != 0)
        return -1;
    (void)memset(buf, 0, sizeof(*buf));
    buf->f_type    = 0L;
    buf->f_bsize   = static_cast<long>(v.f_bsize);
    buf->f_blocks  = static_cast<long>(v.f_blocks);
    buf->f_bfree   = static_cast<long>(v.f_bfree);
    buf->f_bavail  = static_cast<long>(v.f_bavail);
    buf->f_files   = static_cast<long>(v.f_files);
    buf->f_ffree   = static_cast<long>(v.f_ffree);
    buf->f_namelen = static_cast<long>(v.f_namemax);
    buf->f_frsize  = static_cast<long>(v.f_frsize);
    return 0;
}

/// @brief Update permission bits on `pathname`.
/// @satisfies POSIX-2024-FD-001-06
extern "C" int chmod(const char* pathname, mode_t mode)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = victorios::libc::detail::ipcClient().copyPath(pathname);
    if (len == 0U) {
        errno = ENOENT;
        return -1;
    }
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Chmod, static_cast<uint64_t>(len), static_cast<uint64_t>(mode & 07777U), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update permission bits on open descriptor `fd`.
/// @satisfies POSIX-2024-FD-001-06
extern "C" int fchmod(int fd, mode_t mode)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fchmod, static_cast<uint64_t>(fd), static_cast<uint64_t>(mode & 07777U), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update permission bits relative to `dirfd`.
/// @satisfies POSIX-2024-FD-001-20
extern "C" int fchmodat(int dirfd, const char* pathname, mode_t mode, int flags)
{
    (void)flags;
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return chmod(pathname, mode);
    char resolved[victorios::ipc::kIpcPathMax] {};
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return chmod(resolved, mode);
}

/// @brief Update owner user and group IDs relative to `dirfd`.
/// @satisfies POSIX-2024-FD-001-20
extern "C" int fchownat(int dirfd, const char* pathname, uid_t owner, gid_t group, int flags)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t packedUgid = (static_cast<uint64_t>(static_cast<uint32_t>(owner)) << 32U)
        | static_cast<uint64_t>(static_cast<uint32_t>(group));
    char resolved[victorios::ipc::kIpcPathMax] {};
    const char* target = pathname;
    if (dirfd != AT_FDCWD && pathname[0] != '/') {
        if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
            errno = err;
            return -1;
        }
        target = resolved;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = victorios::libc::detail::ipcClient().copyPath(target);
    if (len == 0U) {
        errno = ENOENT;
        return -1;
    }
    victorios::ipc::IpcMessage rep {};
    const uint64_t followFinal = (flags & AT_SYMLINK_NOFOLLOW) == 0 ? 1ULL : 0ULL;
    const int64_t rc           = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Chown, static_cast<uint64_t>(len), packedUgid, followFinal, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update owner user and group IDs on `pathname`.
/// @satisfies POSIX-2024-FD-001-20
extern "C" int chown(const char* pathname, uid_t owner, gid_t group)
{
    return fchownat(AT_FDCWD, pathname, owner, group, 0);
}

/// @brief Update owner user and group IDs without following symbolic links.
/// @satisfies POSIX-2024-FD-001-20
extern "C" int lchown(const char* pathname, uid_t owner, gid_t group)
{
    return fchownat(AT_FDCWD, pathname, owner, group, AT_SYMLINK_NOFOLLOW);
}

/// @brief Update owner user and group IDs on open descriptor `fd`.
/// @satisfies POSIX-2024-FD-001-20
extern "C" int fchown(int fd, uid_t owner, gid_t group)
{
    const uint64_t packedUgid = (static_cast<uint64_t>(static_cast<uint32_t>(owner)) << 32U)
        | static_cast<uint64_t>(static_cast<uint32_t>(group));
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fchown, static_cast<uint64_t>(fd), packedUgid, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Validate nanosecond fields of a two-element `timespec` array.
/// @satisfies POSIX-2024-FD-001-20
static bool validateUtimensArray(const struct timespec times[2]) noexcept
{
    if (times == nullptr)
        return true;
    for (size_t i = 0U; i < 2U; ++i) {
        const long ns = times[i].tv_nsec;
        if (ns != UTIME_NOW && ns != UTIME_OMIT && (ns < 0L || ns >= 1000000000L)) {
            errno = EINVAL;
            return false;
        }
    }
    return true;
}

/// @brief Select effective epoch seconds for one `utimensat`/`futimens` slot.
/// @satisfies POSIX-2024-FD-001-20
static int64_t pickUtimensSec(const struct timespec times[2], size_t idx, int64_t nowSec) noexcept
{
    if (times == nullptr || times[idx].tv_nsec == UTIME_NOW || times[idx].tv_nsec == UTIME_OMIT)
        return nowSec;
    return static_cast<int64_t>(times[idx].tv_sec);
}

/// @brief Validate `times` and populate `UtimensPayload` and update bitmask.
/// @satisfies POSIX-2024-FD-001-20
static bool prepareUtimensPayload(const struct timespec times[2], bool followSymlinks,
    victorios::ipc::UtimensPayload& payload, uint64_t& mask) noexcept
{
    if (!validateUtimensArray(times))
        return false;
    struct timespec nowTs {};
    (void)clock_gettime(CLOCK_REALTIME, &nowTs);
    payload.atimeSec       = pickUtimensSec(times, 0U, nowTs.tv_sec);
    payload.mtimeSec       = pickUtimensSec(times, 1U, nowTs.tv_sec);
    payload.ctimeSec       = nowTs.tv_sec;
    const bool updateAtime = (times == nullptr || times[0].tv_nsec != UTIME_OMIT);
    const bool updateMtime = (times == nullptr || times[1].tv_nsec != UTIME_OMIT);
    mask                   = (updateAtime ? 1ULL : 0ULL) | (updateMtime ? 2ULL : 0ULL) | (followSymlinks ? 4ULL : 0ULL);
    return true;
}

/// @brief Update access and modification timestamps relative to `dirfd`.
/// @satisfies POSIX-2024-FD-001-20
extern "C" int utimensat(int dirfd, const char* pathname, const struct timespec times[2], int flags)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    char resolved[victorios::ipc::kIpcPathMax] {};
    const char* target = pathname;
    if (dirfd != AT_FDCWD && pathname[0] != '/') {
        if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
            errno = err;
            return -1;
        }
        target = resolved;
    }
    victorios::ipc::UtimensPayload payload {};
    uint64_t mask = 0ULL;
    if (!prepareUtimensPayload(times, (flags & AT_SYMLINK_NOFOLLOW) == 0, payload, mask))
        return -1;

    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = victorios::libc::detail::ipcClient().copyPath(target);
    if (len == 0U) {
        errno = ENOENT;
        return -1;
    }
    (void)victorios::libc::detail::ipcClient().copyData(&payload, sizeof(payload));
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Utimens, static_cast<uint64_t>(len), mask, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update access and modification timestamps on open descriptor `fd`.
/// @satisfies POSIX-2024-FD-001-20
extern "C" int futimens(int fd, const struct timespec times[2])
{
    victorios::ipc::UtimensPayload payload {};
    uint64_t mask = 0ULL;
    if (!prepareUtimensPayload(times, true, payload, mask))
        return -1;

    victorios::libc::detail::IpcLockGuard lock;
    (void)victorios::libc::detail::ipcClient().copyData(&payload, sizeof(payload));
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Futimens, static_cast<uint64_t>(fd), mask, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update access and modification timestamps on `filename`.
/// @satisfies POSIX-2024-FD-001-21
extern "C" int utimes(const char* filename, const struct timeval times[2])
{
    if (times == nullptr)
        return utimensat(AT_FDCWD, filename, nullptr, 0);
    struct timespec ts[2] {
        { times[0].tv_sec, times[0].tv_usec * 1000L },
        { times[1].tv_sec, times[1].tv_usec * 1000L },
    };
    return utimensat(AT_FDCWD, filename, ts, 0);
}

/// @brief Update access and modification timestamps on `filename`.
/// @satisfies POSIX-2024-FD-001-21
extern "C" int utime(const char* filename, const struct utimbuf* times)
{
    if (times == nullptr)
        return utimensat(AT_FDCWD, filename, nullptr, 0);
    struct timespec ts[2] { { times->actime, 0L }, { times->modtime, 0L } };
    return utimensat(AT_FDCWD, filename, ts, 0);
}

/// @brief Truncate open file `fd` to `length` bytes.
/// @satisfies POSIX-2024-FD-001-21
extern "C" int ftruncate(int fd, off_t length)
{
    if (length < 0) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Truncate, static_cast<uint64_t>(fd), static_cast<uint64_t>(length), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Truncate file `path` to `length` bytes.
/// @satisfies POSIX-2024-FD-001-21
extern "C" int truncate(const char* path, off_t length)
{
    if (path == nullptr || length < 0) {
        errno = EINVAL;
        return -1;
    }
    const int fd = open(path, O_WRONLY);
    if (fd < 0)
        return -1;
    const int rc    = ftruncate(fd, length);
    const int saved = errno;
    (void)close(fd);
    if (rc < 0)
        errno = saved;
    return rc;
}

/// @brief Fetch the calling process credentials from `posix.elf`.
/// @satisfies POSIX-2024-FD-001-21
static bool fetchProcessCreds(victorios::sys::ProcessCredentials& creds) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 0ULL, 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return false;
    }
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    (void)victorios::libc::memCpy(&creds, shared->data, sizeof(creds));
    return true;
}

/// @brief Check access permissions relative to `dirfd`.
/// @satisfies POSIX-2024-FD-001-21
extern "C" int faccessat(int dirfd, const char* pathname, int mode, int flags)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    struct stat st {};
    const int statFlags = (flags & AT_SYMLINK_NOFOLLOW) != 0 ? AT_SYMLINK_NOFOLLOW : 0;
    if (fstatat(dirfd, pathname, &st, statFlags) != 0)
        return -1;
    if (mode == F_OK)
        return 0;
    victorios::sys::ProcessCredentials creds {};
    if (!fetchProcessCreds(creds))
        return -1;
    if ((flags & AT_EACCESS) == 0) {
        creds.euid = creds.uid;
        creds.egid = creds.gid;
    }
    uint32_t mask = 0U;
    if ((mode & R_OK) != 0)
        mask |= victorios::sys::kAccessRead;
    if ((mode & W_OK) != 0)
        mask |= victorios::sys::kAccessWrite;
    if ((mode & X_OK) != 0)
        mask |= victorios::sys::kAccessExec;
    if (!victorios::sys::checkFileAccess(
            creds, static_cast<uint32_t>(st.st_mode) & 07777U, st.st_uid, st.st_gid, mask)) {
        errno = EACCES;
        return -1;
    }
    return 0;
}

/// @brief Check caller access permissions on `pathname`.
/// @satisfies POSIX-2024-FD-001-21
extern "C" int access(const char* pathname, int mode)
{
    return faccessat(AT_FDCWD, pathname, mode, 0);
}

/// @brief Set process file mode creation mask and return previous mask.
/// @satisfies POSIX-2024-FD-001-21
extern "C" mode_t umask(mode_t mask)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Umask, static_cast<uint64_t>(mask & 0777U), 1ULL, 0ULL, rep);
    return static_cast<mode_t>(rc >= 0LL ? rc : 0022LL);
}

/// @brief Duplicate open file descriptor `oldfd` to lowest available slot.
/// @satisfies POSIX-2024-FD-001-21
extern "C" int dup(int oldfd)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Dup, static_cast<uint64_t>(oldfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Duplicate open file descriptor `oldfd` onto `newfd`.
/// @satisfies POSIX-2024-FD-001-21
extern "C" int dup2(int oldfd, int newfd)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Dup2, static_cast<uint64_t>(oldfd), static_cast<uint64_t>(newfd), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return newfd;
}

/// @brief Create an anonymous unidirectional pipe pair with `flags`.
/// @satisfies POSIX-2024-FD-001-22
extern "C" int pipe2(int pipefd[2], int flags)
{
    if (pipefd == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Pipe, 0ULL, 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    pipefd[0] = static_cast<int>(rep.regs[1]);
    pipefd[1] = static_cast<int>(rep.regs[2]);
    if ((flags & O_CLOEXEC) != 0) {
        victorios::ipc::IpcMessage fRep {};
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(pipefd[0]), 2ULL, 1ULL, fRep);
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(pipefd[1]), 2ULL, 1ULL, fRep);
    }
    if ((flags & O_NONBLOCK) != 0) {
        victorios::ipc::IpcMessage fRep {};
        (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Fcntl,
            static_cast<uint64_t>(pipefd[0]), 4ULL, static_cast<uint64_t>(O_NONBLOCK), fRep);
        (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Fcntl,
            static_cast<uint64_t>(pipefd[1]), 4ULL, static_cast<uint64_t>(O_NONBLOCK), fRep);
    }
    return 0;
}

/// @brief Create an anonymous unidirectional pipe pair.
/// @satisfies POSIX-2024-FD-001-22
extern "C" int pipe(int pipefd[2])
{
    return pipe2(pipefd, 0);
}
