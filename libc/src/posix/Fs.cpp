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

/// @brief Opaque `DIR` stream state backed by an open directory descriptor.
struct __victorios_dir {
    /// @brief Open directory file descriptor.
    int fd { -1 };
    /// @brief Snapshot array of directory entries read from `VFS`.
    struct dirent* entries { nullptr };
    /// @brief Number of cached directory entries in `entries`.
    size_t count { 0U };
    /// @brief Next unread index in `entries`.
    size_t pos { 0U };
    /// @brief True after `entries` holds cached directory records.
    bool loaded { false };
    /// @brief Most recent directory entry returned by `readdir`.
    struct dirent current { };
};

namespace {

/// @brief Resolve `relPath` relative to open directory `dirfd` into `outBuf`.
/// @param dirfd Base directory descriptor.
/// @param relPath Relative path string.
/// @param outBuf Destination path buffer.
/// @param outCap Byte capacity of `outBuf`.
/// @param requireDir True to require `dirfd` to be a directory and `relPath` non-empty.
/// @return Zero on success, or positive `errno` on failure.
int resolveDirFdPath(
    int dirfd, const char* relPath, char* outBuf, size_t outCap, bool requireDir = true) noexcept
{
    if (relPath == nullptr || outBuf == nullptr || outCap < 2U)
        return EINVAL;
    if (requireDir && relPath[0] == '\0')
        return ENOENT;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetFdPath,
        static_cast<uint64_t>(static_cast<int64_t>(dirfd)), requireDir ? 1ULL : 0ULL, 0ULL, rep);
    if (rc < 0LL)
        return victorios::libc::toErrno(rc);
    const size_t dirLen = static_cast<size_t>(rc);
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    if (dirLen == 0U || dirLen >= outCap || dirLen >= victorios::ipc::kIpcPathMax)
        return ENAMETOOLONG;
    char dirBuf[victorios::ipc::kIpcPathMax] { };
    for (size_t i = 0U; i < dirLen; ++i)
        dirBuf[i] = shared->path[i];
    dirBuf[dirLen] = '\0';
    if (!victorios::libc::joinDirAndRelative(dirBuf, relPath, outBuf, outCap))
        return ENAMETOOLONG;
    return 0;
}

/// @brief Populate `statbuf` from `posix.elf` reply registers and `StatExtMeta` payload.
/// @param rep Reply message returned by `Stat`, `Lstat`, or `Fstat`.
/// @param statbuf Output `struct stat` pointer.
void fillStatFromReply(const victorios::ipc::IpcMessage& rep, struct stat* statbuf) noexcept
{
    victorios::ipc::StatExtMeta extMeta { };
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    (void)victorios::libc::memCpy(&extMeta, shared->data, sizeof(extMeta));
    (void)victorios::libc::memSet(statbuf, 0, sizeof(*statbuf));

    const uint64_t packed = rep.regs[1];
    const uint64_t kind = packed & 0xFFULL;
    const uint64_t devKind = (packed >> 8U) & 0xFFULL;
    const mode_t permBits = static_cast<mode_t>((packed >> 16U) & 07777ULL);
    const uint64_t sizeBytes = rep.regs[2];
    const uint64_t inode = rep.regs[3];

    mode_t mode = permBits;
    if (kind == 1ULL) {
        mode |= S_IFREG;
    } else if (kind == 2ULL) {
        mode |= S_IFDIR;
    } else if (kind == 3ULL) {
        mode = S_IFCHR | (permBits != 0U ? permBits : 0666U);
        if (devKind == 1ULL)
            statbuf->st_rdev = 0x0501U;
        else if (devKind == 2ULL)
            statbuf->st_rdev = 0x0103U;
        else if (devKind == 3ULL)
            statbuf->st_rdev = 0x0105U;
    } else if (kind == 4ULL) {
        mode |= S_IFLNK;
    } else if (kind == 5ULL) {
        mode |= S_IFIFO;
    } else if (kind == 6ULL) {
        mode |= S_IFSOCK;
    } else if (kind == 7ULL) {
        mode |= S_IFSHM;
    } else if (kind == 8ULL) {
        mode |= S_IFSEM;
    } else if (kind == 9ULL) {
        mode |= S_IFMQ;
    } else {
        mode |= S_IFREG;
    }

    statbuf->st_dev = extMeta.dev != 0U ? static_cast<dev_t>(extMeta.dev) : 1;
    statbuf->st_ino = inode > 0ULL ? static_cast<ino_t>(inode) : 1;
    statbuf->st_nlink = extMeta.nlink != 0U ? static_cast<nlink_t>(extMeta.nlink) : 1;
    statbuf->st_mode = mode;
    statbuf->st_uid = static_cast<uid_t>(extMeta.uid);
    statbuf->st_gid = static_cast<gid_t>(extMeta.gid);
    statbuf->st_size = static_cast<off_t>(sizeBytes);
    statbuf->st_blksize = 4096;
    statbuf->st_blocks = static_cast<blkcnt_t>((sizeBytes + 511ULL) / 512ULL);
    statbuf->st_atim.tv_sec = static_cast<time_t>(extMeta.atimeSec);
    statbuf->st_mtim.tv_sec = static_cast<time_t>(extMeta.mtimeSec);
    statbuf->st_ctim.tv_sec = static_cast<time_t>(extMeta.ctimeSec);
}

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
static_assert(sizeof(Ext2StatFsWire) == 40U);

/// @brief Populate `statvfs` structure from `Ext2StatFsWire`.
/// @param wire Source wire filesystem statistics.
/// @param out Output `struct statvfs` pointer.
void fillStatvfsFromWire(const Ext2StatFsWire& wire, struct statvfs* out) noexcept
{
    (void)victorios::libc::memSet(out, 0, sizeof(*out));
    out->f_bsize = wire.blockSize;
    out->f_frsize = wire.blockSize;
    out->f_blocks = wire.totalBlocks;
    out->f_bfree = wire.freeBlocks;
    out->f_bavail = wire.freeBlocks;
    out->f_files = wire.totalInodes;
    out->f_ffree = wire.freeInodes;
    out->f_favail = wire.freeInodes;
    out->f_fsid = 0x45585432UL;
    out->f_namemax = NAME_MAX;
}

/// @brief Monotonic suffix counter for `mktemp` / `mkstemp` / `mkdtemp`.
uint32_t g_tempSeq = 1U;

/// @brief Validate that `tmpl` ends with six trailing `'X'` characters.
/// @param tmpl Candidate template path string.
/// @param outLen Receives total string length when valid.
/// @return True when `tmpl` ends with `"XXXXXX"`.
bool validateTempTemplate(const char* tmpl, size_t& outLen) noexcept
{
    outLen = 0U;
    if (tmpl == nullptr)
        return false;
    const size_t len = victorios::libc::strLen(tmpl);
    if (len < 6U || victorios::libc::strCmp(tmpl + len - 6U, "XXXXXX") != 0)
        return false;
    outLen = len;
    return true;
}

/// @brief Overwrite the last six characters of `tmpl` with `CSPRNG` alphanumeric bytes.
/// @param tmpl Validated template buffer of length `len >= 6`.
/// @param len Total length of `tmpl`.
void fillRandomTempSuffix(char* tmpl, size_t len) noexcept
{
    static constexpr char kAlphaNum[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    uint8_t rnd[6] { };
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetEntropy),
        reinterpret_cast<uint64_t>(rnd), sizeof(rnd), 0ULL);
    if (rc != 0LL) {
        uint32_t seq = g_tempSeq++;
        for (size_t i = 0U; i < 6U; ++i) {
            rnd[i] = static_cast<uint8_t>(seq & 0xFFU);
            seq = seq * 1103515245U + 12345U;
        }
    }
    for (size_t i = 0U; i < 6U; ++i)
        tmpl[len - 6U + i] = kAlphaNum[rnd[i] % 62U];
}

/// @brief Generate a unique path candidate in `tmpl` by replacing trailing `"XXXXXX"`.
/// @param tmpl Mutable template string ending in `"XXXXXX"`.
/// @return True when trailing `"XXXXXX"` was present and filled.
bool fillTempTemplate(char* tmpl) noexcept
{
    size_t len = 0U;
    if (!validateTempTemplate(tmpl, len))
        return false;
    fillRandomTempSuffix(tmpl, len);
    return true;
}

} // namespace

/// @brief Open or create a file at `pathname`.
/// @param pathname Target file path.
/// @param flags Open flags (`O_*`).
/// @return Non-negative file descriptor, or `-1`.
extern "C" int open(const char* pathname, int flags, ...)
{
    mode_t mode = 0;
    if ((flags & O_CREAT) != 0) {
        va_list ap;
        va_start(ap, flags);
        mode = static_cast<mode_t>(va_arg(ap, int));
        va_end(ap);
    }
    victorios::libc::detail::IpcLockGuard lock;
    int err = 0;
    const int fd = victorios::libc::detail::ipcClient().openPath(pathname, flags, mode, err);
    if (fd < 0) {
        errno = err;
        return -1;
    }
    return fd;
}

/// @brief Open or create a file relative to directory descriptor `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target relative or absolute path.
/// @param flags Open flags (`O_*`).
/// @return Non-negative file descriptor, or `-1`.
extern "C" int openat(int dirfd, const char* pathname, int flags, ...)
{
    mode_t mode = 0;
    if ((flags & O_CREAT) != 0) {
        va_list ap;
        va_start(ap, flags);
        mode = static_cast<mode_t>(va_arg(ap, int));
        va_end(ap);
    }
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return open(pathname, flags, mode);
    char resolved[victorios::ipc::kIpcPathMax] { };
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return open(resolved, flags, mode);
}

/// @brief Create and open a file with `O_CREAT | O_WRONLY | O_TRUNC`.
/// @param pathname Target file path.
/// @param mode File creation permission bits.
/// @return Non-negative file descriptor, or `-1`.
extern "C" int creat(const char* pathname, mode_t mode)
{
    return open(pathname, O_CREAT | O_WRONLY | O_TRUNC, mode);
}

/// @brief Read up to `count` bytes from `fd` into `buf`.
/// @param fd Open source file descriptor.
/// @param buf Destination buffer.
/// @param count Maximum bytes to read.
/// @return Bytes read, `0` at end of file, or `-1`.
extern "C" ssize_t read(int fd, void* buf, size_t count)
{
    if (buf == nullptr && count > 0U) {
        errno = EINVAL;
        return -1L;
    }
    if (count == 0U)
        return 0L;
    const size_t chunk = count < victorios::ipc::kIpcDataMax ? count : victorios::ipc::kIpcDataMax;
    auto& transport = victorios::libc::detail::syscallTransport();
    for (;;) {
        int64_t rc = 0LL;
        uint64_t retryMode = 0ULL;
        {
            victorios::libc::detail::IpcLockGuard lock;
            auto* shared = transport.sharedBuffer();
            victorios::ipc::IpcMessage rep { };
            rc = victorios::libc::detail::ipcClient().posixCall(
                victorios::ipc::PosixOp::Read, static_cast<uint64_t>(fd), static_cast<uint64_t>(chunk), 0ULL, rep);
            retryMode = rep.regs[1];
            if (rc >= 0LL) {
                const size_t n = static_cast<size_t>(rc) < chunk ? static_cast<size_t>(rc) : chunk;
                auto* dst = static_cast<uint8_t*>(buf);
                for (size_t i = 0U; i < n; ++i)
                    dst[i] = shared->data[i];
                return static_cast<ssize_t>(n);
            }
        }
        if (rc == victorios::abi::kErrAgain) {
            if (retryMode == 1ULL) {
                errno = EAGAIN;
                return -1L;
            }
            if (retryMode == 2ULL) {
                int waiter = 0;
                const int64_t waitRc = transport.syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                    reinterpret_cast<uint64_t>(&waiter), 0ULL, 1ULL);
                if (waitRc == victorios::abi::kErrIntr) {
                    pthread_testcancel();
                    errno = EINTR;
                    return -1L;
                }
                continue;
            }
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
            continue;
        }
        errno = victorios::libc::toErrno(rc);
        return -1L;
    }
}

/// @brief Read up to `count` bytes from `fd` at `offset` without moving file offset.
/// @param fd Open file descriptor.
/// @param buf Destination buffer.
/// @param count Maximum bytes to read.
/// @param offset File byte offset.
/// @return Bytes read, or `-1`.
extern "C" ssize_t pread(int fd, void* buf, size_t count, off_t offset)
{
    if (offset < 0) {
        errno = EINVAL;
        return -1L;
    }
    const off_t saved = lseek(fd, 0, SEEK_CUR);
    if (saved < 0)
        return -1L;
    if (lseek(fd, offset, SEEK_SET) < 0)
        return -1L;
    const ssize_t n = read(fd, buf, count);
    const int savedErr = errno;
    (void)lseek(fd, saved, SEEK_SET);
    if (n < 0)
        errno = savedErr;
    return n;
}

/// @brief Write up to `count` bytes to `fd` at `offset` without moving file offset.
/// @param fd Open file descriptor.
/// @param buf Source buffer.
/// @param count Byte count to write.
/// @param offset File byte offset.
/// @return Bytes written, or `-1`.
extern "C" ssize_t pwrite(int fd, const void* buf, size_t count, off_t offset)
{
    if (offset < 0) {
        errno = EINVAL;
        return -1L;
    }
    const off_t saved = lseek(fd, 0, SEEK_CUR);
    if (saved < 0)
        return -1L;
    if (lseek(fd, offset, SEEK_SET) < 0)
        return -1L;
    const ssize_t n = write(fd, buf, count);
    const int savedErr = errno;
    (void)lseek(fd, saved, SEEK_SET);
    if (n < 0)
        errno = savedErr;
    return n;
}

/// @brief Read from `fd` into multiple scatter-gather `iov` buffers.
/// @param fd Open file descriptor.
/// @param iov Array of `iovec` descriptors.
/// @param iovcnt Element count in `iov`.
/// @return Total bytes read, or `-1`.
extern "C" ssize_t readv(int fd, const struct iovec* iov, int iovcnt)
{
    if (iov == nullptr || iovcnt < 0) {
        errno = EINVAL;
        return -1L;
    }
    ssize_t total = 0;
    for (int i = 0; i < iovcnt; ++i) {
        if (iov[i].iov_len == 0U)
            continue;
        const ssize_t r = read(fd, iov[i].iov_base, iov[i].iov_len);
        if (r < 0)
            return total > 0 ? total : -1L;
        total += r;
        if (static_cast<size_t>(r) < iov[i].iov_len)
            break;
    }
    return total;
}

/// @brief Write to `fd` from multiple scatter-gather `iov` buffers.
/// @param fd Open file descriptor.
/// @param iov Array of `iovec` descriptors.
/// @param iovcnt Element count in `iov`.
/// @return Total bytes written, or `-1`.
extern "C" ssize_t writev(int fd, const struct iovec* iov, int iovcnt)
{
    if (iov == nullptr || iovcnt < 0) {
        errno = EINVAL;
        return -1L;
    }
    ssize_t total = 0;
    for (int i = 0; i < iovcnt; ++i) {
        if (iov[i].iov_len == 0U)
            continue;
        const ssize_t w = write(fd, iov[i].iov_base, iov[i].iov_len);
        if (w < 0)
            return total > 0 ? total : -1L;
        total += w;
        if (static_cast<size_t>(w) < iov[i].iov_len)
            break;
    }
    return total;
}

/// @brief Read from `fd` at `offset` into multiple `iov` buffers.
/// @param fd Open file descriptor.
/// @param iov Array of `iovec` descriptors.
/// @param iovcnt Element count in `iov`.
/// @param offset Starting file byte offset.
/// @return Total bytes read, or `-1`.
extern "C" ssize_t preadv(int fd, const struct iovec* iov, int iovcnt, off_t offset)
{
    const off_t saved = lseek(fd, 0, SEEK_CUR);
    if (saved < 0)
        return -1L;
    if (lseek(fd, offset, SEEK_SET) < 0)
        return -1L;
    const ssize_t n = readv(fd, iov, iovcnt);
    (void)lseek(fd, saved, SEEK_SET);
    return n;
}

/// @brief Write to `fd` at `offset` from multiple `iov` buffers.
/// @param fd Open file descriptor.
/// @param iov Array of `iovec` descriptors.
/// @param iovcnt Element count in `iov`.
/// @param offset Starting file byte offset.
/// @return Total bytes written, or `-1`.
extern "C" ssize_t pwritev(int fd, const struct iovec* iov, int iovcnt, off_t offset)
{
    const off_t saved = lseek(fd, 0, SEEK_CUR);
    if (saved < 0)
        return -1L;
    if (lseek(fd, offset, SEEK_SET) < 0)
        return -1L;
    const ssize_t n = writev(fd, iov, iovcnt);
    (void)lseek(fd, saved, SEEK_SET);
    return n;
}

/// @brief Reposition read/write file offset on `fd`.
/// @param fd Open file descriptor.
/// @param offset Signed byte offset.
/// @param whence Seek origin (`SEEK_SET`, `SEEK_CUR`, or `SEEK_END`).
/// @return Resulting file offset, or `-1`.
extern "C" off_t lseek(int fd, off_t offset, int whence)
{
    victorios::libc::detail::IpcLockGuard lock;
    int err = 0;
    const int64_t pos = victorios::libc::detail::ipcClient().seekFd(fd, static_cast<int64_t>(offset), whence, err);
    if (pos < 0LL) {
        errno = err;
        return -1;
    }
    return static_cast<off_t>(pos);
}

/// @brief Close open file descriptor `fd`.
/// @param fd File descriptor to close.
/// @return Zero on success, or `-1`.
extern "C" int close(int fd)
{
    victorios::libc::detail::IpcLockGuard lock;
    int err = 0;
    if (victorios::libc::detail::ipcClient().closeFd(fd, err) != 0) {
        errno = err;
        return -1;
    }
    return 0;
}

/// @brief Duplicate open file descriptor `oldfd` to lowest available slot.
/// @param oldfd Source file descriptor.
/// @return New file descriptor, or `-1`.
extern "C" int dup(int oldfd)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Dup, static_cast<uint64_t>(oldfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Duplicate open file descriptor `oldfd` onto `newfd`.
/// @param oldfd Source file descriptor.
/// @param newfd Target file descriptor slot.
/// @return `newfd` on success, or `-1`.
extern "C" int dup2(int oldfd, int newfd)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Dup2,
        static_cast<uint64_t>(oldfd), static_cast<uint64_t>(newfd), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return newfd;
}

/// @brief Perform descriptor control operation `cmd` on `fd`.
/// @param fd Open file descriptor.
/// @param cmd Control command (`F_*`).
/// @return Command-specific result, or `-1`.
extern "C" int fcntl(int fd, int cmd, ...)
{
    victorios::libc::detail::IpcLockGuard lock;
    if (cmd == F_DUPFD || cmd == F_DUPFD_CLOEXEC) {
        va_list ap;
        va_start(ap, cmd);
        const int minFd = va_arg(ap, int);
        va_end(ap);
        victorios::ipc::IpcMessage rep { };
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Dup,
            static_cast<uint64_t>(fd), static_cast<uint64_t>(minFd), 0ULL, rep);
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        if (cmd == F_DUPFD_CLOEXEC) {
            victorios::ipc::IpcMessage fRep { };
            (void)victorios::libc::detail::ipcClient().posixCall(
                victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(rc), 2ULL, 1ULL, fRep);
        }
        return static_cast<int>(rc);
    }
    if (cmd == F_GETFD || cmd == F_GETFL) {
        victorios::ipc::IpcMessage rep { };
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Fcntl,
            static_cast<uint64_t>(fd), cmd == F_GETFD ? 1ULL : 3ULL, 0ULL, rep);
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        return static_cast<int>(rc);
    }
    if (cmd == F_SETFD) {
        va_list ap;
        va_start(ap, cmd);
        const int val = va_arg(ap, int);
        va_end(ap);
        victorios::ipc::IpcMessage rep { };
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Fcntl,
            static_cast<uint64_t>(fd), 2ULL, (val & FD_CLOEXEC) != 0 ? 1ULL : 0ULL, rep);
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        return 0;
    }
    if (cmd == F_SETFL) {
        va_list ap;
        va_start(ap, cmd);
        const int val = va_arg(ap, int);
        va_end(ap);
        victorios::ipc::IpcMessage rep { };
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(fd), 4ULL, static_cast<uint64_t>(val), rep);
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        return 0;
    }
    if (cmd == F_GETLK || cmd == F_SETLK || cmd == F_SETLKW) {
        va_list ap;
        va_start(ap, cmd);
        struct flock* fl = va_arg(ap, struct flock*);
        va_end(ap);
        if (fl == nullptr) {
            errno = EINVAL;
            return -1;
        }
        static_assert(sizeof(struct flock) == sizeof(victorios::ipc::FlockWire),
            "struct flock must match FlockWire layout");
        struct stat st { };
        if (fstat(fd, &st) != 0)
            return -1;
        auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
        victorios::ipc::FcntlLockWire wire { };
        wire.dev = static_cast<uint64_t>(st.st_dev);
        wire.ino = static_cast<uint64_t>(st.st_ino);
        wire.cmd = cmd;
        (void)victorios::libc::memCpy(&wire.fl, fl, sizeof(wire.fl));
        (void)victorios::libc::memCpy(shared->data, &wire, sizeof(wire));
        victorios::ipc::IpcMessage rep { };
        int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::FcntlLock,
            static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
        if (cmd == F_SETLKW && rc == victorios::abi::kErrAgain) {
            for (int attempt = 0; attempt < 512; ++attempt) {
                victorios::ipc::FcntlLockWire cur { };
                (void)victorios::libc::memCpy(&cur, shared->data, sizeof(cur));
                if (cur.fl.l_pid == static_cast<int32_t>(getpid())) {
                    rc = victorios::abi::kErrDeadlk;
                    break;
                }
                (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::FcntlLock,
                    static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
                rc = static_cast<int64_t>(rep.regs[0]);
                if (rc != victorios::abi::kErrAgain)
                    break;
                for (int spin = 0; spin < 1000; ++spin)
                    (void)spin;
            }
        }
        if (rc < 0LL) {
            victorios::ipc::FcntlLockWire out { };
            (void)victorios::libc::memCpy(&out, shared->data, sizeof(out));
            (void)victorios::libc::memCpy(fl, &out.fl, sizeof(*fl));
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        if (cmd == F_GETLK) {
            victorios::ipc::FcntlLockWire out { };
            (void)victorios::libc::memCpy(&out, shared->data, sizeof(out));
            (void)victorios::libc::memCpy(fl, &out.fl, sizeof(*fl));
        }
        return 0;
    }
    errno = EINVAL;
    return -1;
}

/// @brief Create an anonymous unidirectional pipe pair with `flags`.
/// @param pipefd Two-element array receiving `[read_fd, write_fd]`.
/// @param flags Pipe flags (`O_CLOEXEC`, `O_NONBLOCK`).
/// @return Zero on success, or `-1`.
extern "C" int pipe2(int pipefd[2], int flags)
{
    if (pipefd == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Pipe, 0ULL, 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    pipefd[0] = static_cast<int>(rep.regs[1]);
    pipefd[1] = static_cast<int>(rep.regs[2]);
    if ((flags & O_CLOEXEC) != 0) {
        victorios::ipc::IpcMessage fRep { };
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(pipefd[0]), 2ULL, 1ULL, fRep);
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(pipefd[1]), 2ULL, 1ULL, fRep);
    }
    if ((flags & O_NONBLOCK) != 0) {
        victorios::ipc::IpcMessage fRep { };
        (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Fcntl,
            static_cast<uint64_t>(pipefd[0]), 4ULL, static_cast<uint64_t>(O_NONBLOCK), fRep);
        (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Fcntl,
            static_cast<uint64_t>(pipefd[1]), 4ULL, static_cast<uint64_t>(O_NONBLOCK), fRep);
    }
    return 0;
}

/// @brief Create an anonymous unidirectional pipe pair.
/// @param pipefd Two-element array receiving `[read_fd, write_fd]`.
/// @return Zero on success, or `-1`.
extern "C" int pipe(int pipefd[2])
{
    return pipe2(pipefd, 0);
}

/// @brief Wait for events on an array of file descriptors.
/// @param fds Array of `pollfd` entries.
/// @param nfds Number of entries in `fds`.
/// @param timeout Timeout in milliseconds (`-1` blocks indefinitely).
/// @return Number of ready descriptors, `0` on timeout, or `-1`.
extern "C" int poll(struct pollfd* fds, nfds_t nfds, int timeout)
{
    if (fds == nullptr && nfds > 0U) {
        errno = EINVAL;
        return -1;
    }
    auto& transport = victorios::libc::detail::syscallTransport();
    const int64_t startRaw = transport.syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    const uint64_t startTicks = startRaw > 0LL ? static_cast<uint64_t>(startRaw) : 0ULL;
    const uint64_t waitTicks = timeout > 0 ? static_cast<uint64_t>((timeout + 9) / 10) : 0ULL;
    uint64_t sigSeen = victorios::libc::sigDeliveredMask;

    for (;;) {
        int ready = 0;
        for (nfds_t i = 0U; i < nfds; ++i) {
            fds[i].revents = 0;
            if (fds[i].fd < 0)
                continue;
            short rev = 0;
            uint64_t pollKind = 0ULL;
            int64_t pollRc = 0LL;
            {
                victorios::libc::detail::IpcLockGuard lock;
                victorios::ipc::IpcMessage pRep { };
                pollRc = victorios::libc::detail::ipcClient().posixCall(
                    victorios::ipc::PosixOp::PollFd, static_cast<uint64_t>(fds[i].fd), 0ULL, 0ULL, pRep);
                pollKind = pRep.regs[1];
            }
            if (pollRc < 0LL) {
                rev = POLLNVAL;
            } else if (pollKind == 0x100ULL) {
                if ((fds[i].events & POLLOUT) != 0)
                    rev |= POLLOUT;
            } else if (pollKind == 0x101ULL) {
                if ((fds[i].events & POLLIN) != 0)
                    rev |= POLLIN;
                if ((fds[i].events & POLLOUT) != 0)
                    rev |= POLLOUT;
            } else {
                if ((pollKind & 0x01ULL) != 0ULL && (fds[i].events & POLLIN) != 0)
                    rev |= POLLIN;
                if ((pollKind & 0x04ULL) != 0ULL && (fds[i].events & POLLOUT) != 0)
                    rev |= POLLOUT;
                if ((pollKind & 0x08ULL) != 0ULL)
                    rev |= POLLERR;
                if ((pollKind & 0x10ULL) != 0ULL)
                    rev |= POLLHUP;
            }
            fds[i].revents = rev;
            if (rev != 0)
                ++ready;
        }
        if (ready > 0 || timeout == 0)
            return ready;
        if (timeout > 0) {
            const int64_t nowRaw = transport.syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
            const uint64_t nowTicks = nowRaw > 0LL ? static_cast<uint64_t>(nowRaw) : 0ULL;
            if ((nowTicks - startTicks) >= waitTicks)
                return 0;
        }
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
        // A caught signal without SA_RESTART interrupts the wait with EINTR.
        if (victorios::libc::sigCheckEintr(sigSeen)) {
            errno = EINTR;
            return -1;
        }
    }
}

/// @brief Monitor multiple descriptors with nanosecond timeout and atomic signal mask.
/// @param nfds One plus highest descriptor number in any set.
/// @param readfds Optional readable descriptor set.
/// @param writefds Optional writable descriptor set.
/// @param exceptfds Optional exception descriptor set.
/// @param timeout Optional nanosecond timeout.
/// @param sigmask Optional temporary signal mask.
/// @return Ready descriptor count, `0` on timeout, or `-1`.
extern "C" int pselect(int nfds, fd_set* __restrict readfds, fd_set* __restrict writefds,
    fd_set* __restrict exceptfds, const struct timespec* __restrict timeout,
    const sigset_t* __restrict sigmask)
{
    (void)sigmask;
    if (nfds < 0 || nfds > FD_SETSIZE) {
        errno = EINVAL;
        return -1;
    }
    struct pollfd pfds[64] { };
    nfds_t pcount = 0U;
    for (int fd = 0; fd < nfds && pcount < 64U; ++fd) {
        short ev = 0;
        if (readfds != nullptr && FD_ISSET(fd, readfds))
            ev |= POLLIN;
        if (writefds != nullptr && FD_ISSET(fd, writefds))
            ev |= POLLOUT;
        if (exceptfds != nullptr && FD_ISSET(fd, exceptfds))
            ev |= POLLPRI;
        if (ev != 0) {
            pfds[pcount].fd = fd;
            pfds[pcount].events = ev;
            pfds[pcount].revents = 0;
            ++pcount;
        }
    }
    int ms = -1;
    if (timeout != nullptr)
        ms = static_cast<int>(timeout->tv_sec * 1000L + (timeout->tv_nsec + 999999L) / 1000000L);
    const int rc = poll(pfds, pcount, ms);
    if (rc < 0)
        return -1;
    if (readfds != nullptr)
        FD_ZERO(readfds);
    if (writefds != nullptr)
        FD_ZERO(writefds);
    if (exceptfds != nullptr)
        FD_ZERO(exceptfds);
    int bits = 0;
    for (nfds_t i = 0U; i < pcount; ++i) {
        const short rev = pfds[i].revents;
        if (readfds != nullptr && (rev & (POLLIN | POLLHUP | POLLERR)) != 0) {
            FD_SET(pfds[i].fd, readfds);
            ++bits;
        }
        if (writefds != nullptr && (rev & POLLOUT) != 0) {
            FD_SET(pfds[i].fd, writefds);
            ++bits;
        }
        if (exceptfds != nullptr && (rev & (POLLPRI | POLLERR)) != 0) {
            FD_SET(pfds[i].fd, exceptfds);
            ++bits;
        }
    }
    return bits;
}

/// @brief Monitor multiple descriptors for readability, writability, or errors.
/// @param nfds One plus highest descriptor number in any set.
/// @param readfds Optional readable descriptor set.
/// @param writefds Optional writable descriptor set.
/// @param exceptfds Optional exception descriptor set.
/// @param timeout Optional relative timeout.
/// @return Ready descriptor count, `0` on timeout, or `-1`.
extern "C" int select(int nfds, fd_set* __restrict readfds, fd_set* __restrict writefds,
    fd_set* __restrict exceptfds, struct timeval* __restrict timeout)
{
    struct timespec ts { };
    if (timeout != nullptr) {
        ts.tv_sec = timeout->tv_sec;
        ts.tv_nsec = timeout->tv_usec * 1000L;
    }
    return pselect(nfds, readfds, writefds, exceptfds, timeout != nullptr ? &ts : nullptr, nullptr);
}

/// @brief Query file metadata relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param statbuf Output metadata structure.
/// @param flags Lookup flags (`AT_SYMLINK_NOFOLLOW`).
/// @return Zero on success, or `-1`.
extern "C" int fstatat(int dirfd, const char* pathname, struct stat* statbuf, int flags)
{
    if (statbuf == nullptr || pathname == nullptr || pathname[0] == '\0') {
        errno = (statbuf == nullptr) ? EINVAL : ENOENT;
        return -1;
    }
    char resolved[victorios::ipc::kIpcPathMax] { };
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(op, static_cast<uint64_t>(pathLen), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    fillStatFromReply(rep, statbuf);
    return 0;
}

/// @brief Query file metadata for `pathname` following trailing symbolic links.
/// @param pathname Target path.
/// @param statbuf Output metadata structure.
/// @return Zero on success, or `-1`.
extern "C" int stat(const char* pathname, struct stat* statbuf)
{
    return fstatat(AT_FDCWD, pathname, statbuf, 0);
}

/// @brief Query file metadata for `pathname` without following trailing symbolic links.
/// @param pathname Target path.
/// @param statbuf Output metadata structure.
/// @return Zero on success, or `-1`.
extern "C" int lstat(const char* pathname, struct stat* statbuf)
{
    return fstatat(AT_FDCWD, pathname, statbuf, AT_SYMLINK_NOFOLLOW);
}

/// @brief Query file metadata for open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param statbuf Output metadata structure.
/// @return Zero on success, or `-1`.
extern "C" int fstat(int fd, struct stat* statbuf)
{
    if (statbuf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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
/// @param path Target filesystem path.
/// @param buf Output `statvfs` structure.
/// @return Zero on success, or `-1`.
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::StatFs, 1ULL, static_cast<uint64_t>(len), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    Ext2StatFsWire wire { };
    (void)memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->data, sizeof(wire));
    fillStatvfsFromWire(wire, buf);
    return 0;
}

/// @brief Query filesystem statistics for open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param buf Output `statvfs` structure.
/// @return Zero on success, or `-1`.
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::StatFs, 0ULL, 0ULL, static_cast<uint64_t>(static_cast<int64_t>(fd)), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    Ext2StatFsWire wire { };
    (void)memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->data, sizeof(wire));
    fillStatvfsFromWire(wire, buf);
    return 0;
}

/// @brief Query filesystem statistics for `path` (Linux-compatible wrapper).
/// @param path Mounted filesystem path.
/// @param buf Output `statfs` structure.
/// @return Zero on success, or `-1`.
extern "C" int statfs(const char* path, struct statfs* buf)
{
    if (buf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    struct statvfs v { };
    if (statvfs(path, &v) != 0)
        return -1;
    (void)memset(buf, 0, sizeof(*buf));
    buf->f_type = 0L; // ext2 is reported as generic.
    buf->f_bsize = static_cast<long>(v.f_bsize);
    buf->f_blocks = static_cast<long>(v.f_blocks);
    buf->f_bfree = static_cast<long>(v.f_bfree);
    buf->f_bavail = static_cast<long>(v.f_bavail);
    buf->f_files = static_cast<long>(v.f_files);
    buf->f_ffree = static_cast<long>(v.f_ffree);
    buf->f_namelen = static_cast<long>(v.f_namemax);
    buf->f_frsize = static_cast<long>(v.f_frsize);
    return 0;
}

/// @brief Query filesystem statistics for open descriptor `fd` (Linux-compatible wrapper).
/// @param fd Open file descriptor.
/// @param buf Output `statfs` structure.
/// @return Zero on success, or `-1`.
extern "C" int fstatfs(int fd, struct statfs* buf)
{
    if (buf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    struct statvfs v { };
    if (fstatvfs(fd, &v) != 0)
        return -1;
    (void)memset(buf, 0, sizeof(*buf));
    buf->f_type = 0L;
    buf->f_bsize = static_cast<long>(v.f_bsize);
    buf->f_blocks = static_cast<long>(v.f_blocks);
    buf->f_bfree = static_cast<long>(v.f_bfree);
    buf->f_bavail = static_cast<long>(v.f_bavail);
    buf->f_files = static_cast<long>(v.f_files);
    buf->f_ffree = static_cast<long>(v.f_ffree);
    buf->f_namelen = static_cast<long>(v.f_namemax);
    buf->f_frsize = static_cast<long>(v.f_frsize);
    return 0;
}

/// @brief Open a directory stream from open descriptor `fd`.
/// @param fd Open directory descriptor.
/// @return Directory stream pointer, or `NULL`.
extern "C" DIR* fdopendir(int fd)
{
    if (fd < 0) {
        errno = EBADF;
        return nullptr;
    }
    auto* dir = static_cast<DIR*>(calloc(1U, sizeof(__victorios_dir)));
    if (dir == nullptr) {
        errno = ENOMEM;
        return nullptr;
    }
    dir->fd = fd;
    return dir;
}

/// @brief Open a directory stream for `name`.
/// @param name Directory path.
/// @return Directory stream pointer, or `NULL`.
extern "C" DIR* opendir(const char* name)
{
    const int fd = open(name, O_RDONLY | O_DIRECTORY);
    if (fd < 0)
        return nullptr;
    DIR* dir = fdopendir(fd);
    if (dir == nullptr)
        (void)close(fd);
    return dir;
}

/// @brief Read the next directory entry from `dirp`.
/// @param dirp Open directory stream.
/// @return Pointer to next `dirent`, or `NULL` at end or error.
extern "C" struct dirent* readdir(DIR* dirp)
{
    if (dirp == nullptr || dirp->fd < 0) {
        errno = EBADF;
        return nullptr;
    }
    if (!dirp->loaded) {
        size_t cap = 0U;
        for (;;) {
            struct dirent ent { };
            int64_t rc = 0LL;
            {
                victorios::libc::detail::IpcLockGuard lock;
                auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
                victorios::ipc::IpcMessage rep { };
                rc = victorios::libc::detail::ipcClient().posixCall(
                    victorios::ipc::PosixOp::GetDents, static_cast<uint64_t>(dirp->fd), 0ULL, 0ULL, rep);
                if (rc < 0LL) {
                    errno = victorios::libc::toErrno(rc);
                    return nullptr;
                }
                if (rc == 0LL)
                    break;
                ent.d_ino = static_cast<ino_t>(rep.regs[2] > 0ULL ? rep.regs[2] : 1ULL);
                const uint64_t kind = rep.regs[1] & 0xFFULL;
                if (kind == 2ULL)
                    ent.d_type = DT_DIR;
                else if (kind == 3ULL)
                    ent.d_type = DT_CHR;
                else if (kind == 4ULL)
                    ent.d_type = DT_LNK;
                else if (kind == 5ULL)
                    ent.d_type = DT_FIFO;
                else if (kind == 6ULL)
                    ent.d_type = DT_SOCK;
                else
                    ent.d_type = DT_REG;
                const size_t len
                    = static_cast<size_t>(rc) < NAME_MAX ? static_cast<size_t>(rc) : NAME_MAX;
                for (size_t i = 0U; i < len; ++i)
                    ent.d_name[i] = shared->path[i];
                ent.d_name[len] = '\0';
                ent.d_reclen = static_cast<unsigned short>(sizeof(struct dirent));
            }
            if (dirp->count == cap) {
                const size_t nextCap = cap == 0U ? 16U : (cap * 2U);
                auto* grown = static_cast<struct dirent*>(
                    realloc(dirp->entries, nextCap * sizeof(struct dirent)));
                if (grown == nullptr) {
                    errno = ENOMEM;
                    return nullptr;
                }
                dirp->entries = grown;
                cap = nextCap;
            }
            dirp->entries[dirp->count++] = ent;
        }
        dirp->loaded = true;
    }
    if (dirp->pos >= dirp->count)
        return nullptr;
    dirp->current = dirp->entries[dirp->pos++];
    return &dirp->current;
}

/// @brief Close directory stream `dirp`.
/// @param dirp Open directory stream.
/// @return Zero on success, or `-1`.
extern "C" int closedir(DIR* dirp)
{
    if (dirp == nullptr) {
        errno = EBADF;
        return -1;
    }
    const int rc = close(dirp->fd);
    free(dirp->entries);
    free(dirp);
    return rc;
}

/// @brief Reset directory stream `dirp` to the first entry.
/// @param dirp Open directory stream.
extern "C" void rewinddir(DIR* dirp)
{
    if (dirp != nullptr && dirp->fd >= 0) {
        (void)lseek(dirp->fd, 0, SEEK_SET);
        free(dirp->entries);
        dirp->entries = nullptr;
        dirp->count = 0U;
        dirp->pos = 0U;
        dirp->loaded = false;
    }
}

/// @brief Return underlying file descriptor of `dirp`.
/// @param dirp Open directory stream.
/// @return Directory descriptor, or `-1`.
extern "C" int dirfd(DIR* dirp)
{
    if (dirp == nullptr || dirp->fd < 0) {
        errno = EINVAL;
        return -1;
    }
    return dirp->fd;
}

/// @brief Compare two directory entries alphabetically for `scandir`.
/// @param a First `dirent` pointer address.
/// @param b Second `dirent` pointer address.
/// @return Lexicographic ordering result.
extern "C" int alphasort(const struct dirent** a, const struct dirent** b)
{
    return strcmp((*a)->d_name, (*b)->d_name);
}

/// @brief Scan directory `dirp` and collect filtered sorted entries.
/// @param dirp Directory path.
/// @param namelist Output array of allocated `dirent` pointers.
/// @param filter Optional predicate callback.
/// @param compar Optional sort comparator.
/// @return Number of collected entries, or `-1`.
extern "C" int scandir(const char* dirp, struct dirent*** namelist, int (*filter)(const struct dirent*),
    int (*compar)(const struct dirent**, const struct dirent**))
{
    DIR* dir = opendir(dirp);
    if (dir == nullptr)
        return -1;
    size_t cap = 16U;
    size_t count = 0U;
    auto** list = static_cast<struct dirent**>(malloc(cap * sizeof(struct dirent*)));
    if (list == nullptr) {
        (void)closedir(dir);
        errno = ENOMEM;
        return -1;
    }
    while (struct dirent* ent = readdir(dir)) {
        if (filter != nullptr && filter(ent) == 0)
            continue;
        auto* copy = static_cast<struct dirent*>(malloc(sizeof(struct dirent)));
        if (copy == nullptr) {
            for (size_t i = 0U; i < count; ++i)
                free(list[i]);
            free(list);
            (void)closedir(dir);
            errno = ENOMEM;
            return -1;
        }
        (void)memcpy(copy, ent, sizeof(struct dirent));
        if (count == cap) {
            cap *= 2U;
            auto** grown = static_cast<struct dirent**>(realloc(list, cap * sizeof(struct dirent*)));
            if (grown == nullptr) {
                free(copy);
                for (size_t i = 0U; i < count; ++i)
                    free(list[i]);
                free(list);
                (void)closedir(dir);
                errno = ENOMEM;
                return -1;
            }
            list = grown;
        }
        list[count++] = copy;
    }
    (void)closedir(dir);
    if (compar != nullptr && count > 1U) {
        qsort(list, count, sizeof(struct dirent*),
            reinterpret_cast<int (*)(const void*, const void*)>(compar));
    }
    *namelist = list;
    return static_cast<int>(count);
}

/// @brief Create a directory at `pathname`.
/// @param pathname New directory path.
/// @param mode Permission bits.
/// @return Zero on success, or `-1`.
extern "C" int mkdir(const char* pathname, mode_t mode)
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Mkdir, static_cast<uint64_t>(len), static_cast<uint64_t>(mode & 0777U), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a directory relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname New directory path.
/// @param mode Permission bits.
/// @return Zero on success, or `-1`.
extern "C" int mkdirat(int dirfd, const char* pathname, mode_t mode)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return mkdir(pathname, mode);
    char resolved[victorios::ipc::kIpcPathMax] { };
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return mkdir(resolved, mode);
}

/// @brief Create a named pipe node at `pathname`.
/// @param pathname New named pipe path.
/// @param mode Permission bits.
/// @return Zero on success, or `-1`.
extern "C" int mkfifo(const char* pathname, mode_t mode)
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Mkfifo, static_cast<uint64_t>(len), static_cast<uint64_t>(mode & 0777U), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a named pipe node relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname New named pipe path.
/// @param mode Permission bits.
/// @return Zero on success, or `-1`.
extern "C" int mkfifoat(int dirfd, const char* pathname, mode_t mode)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return mkfifo(pathname, mode);
    char resolved[victorios::ipc::kIpcPathMax] { };
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return mkfifo(resolved, mode);
}

/// @brief Create a special or regular filesystem node at `pathname`.
/// @param pathname Target path.
/// @param mode File type and permission bits.
/// @param dev Device number.
/// @return Zero on success, or `-1`.
extern "C" int mknod(const char* pathname, mode_t mode, dev_t dev)
{
    (void)dev;
    if (S_ISFIFO(mode))
        return mkfifo(pathname, mode & 0777U);
    if (S_ISREG(mode) || (mode & S_IFMT) == 0U) {
        const int fd = open(pathname, O_CREAT | O_EXCL | O_WRONLY, mode & 0777U);
        if (fd < 0)
            return -1;
        return close(fd);
    }
    errno = EPERM;
    return -1;
}

/// @brief Remove file or symbolic link at `pathname`.
/// @param pathname Target path.
/// @return Zero on success, or `-1`.
extern "C" int unlink(const char* pathname)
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Unlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Remove empty directory `pathname`.
/// @param pathname Target directory path.
/// @return Zero on success, or `-1`.
extern "C" int rmdir(const char* pathname)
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Rmdir, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Remove file, link, or directory relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param flags Removal flags (`AT_REMOVEDIR`).
/// @return Zero on success, or `-1`.
extern "C" int unlinkat(int dirfd, const char* pathname, int flags)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd != AT_FDCWD && pathname[0] != '/') {
        char resolved[victorios::ipc::kIpcPathMax] { };
        if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
            errno = err;
            return -1;
        }
        return (flags & AT_REMOVEDIR) != 0 ? rmdir(resolved) : unlink(resolved);
    }
    return (flags & AT_REMOVEDIR) != 0 ? rmdir(pathname) : unlink(pathname);
}

/// @brief Remove file or empty directory at `pathname`.
/// @param pathname Target path.
/// @return Zero on success, or `-1`.
extern "C" int remove(const char* pathname)
{
    if (unlink(pathname) == 0)
        return 0;
    if (errno == EISDIR || errno == EPERM)
        return rmdir(pathname);
    return -1;
}

/// @brief Rename or move `oldpath` to `newpath`.
/// @param oldpath Existing path.
/// @param newpath Destination path.
/// @return Zero on success, or `-1`.
extern "C" int rename(const char* oldpath, const char* newpath)
{
    if (oldpath == nullptr || newpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t oldLen = victorios::libc::detail::ipcClient().copyPath(oldpath);
    const size_t newLen = strlen(newpath);
    if (oldLen == 0U || newLen == 0U) {
        errno = ENOENT;
        return -1;
    }
    if (newLen + 1U > victorios::ipc::kIpcPathMax) {
        errno = ENAMETOOLONG;
        return -1;
    }
    (void)victorios::libc::detail::ipcClient().copyData(newpath, newLen + 1U);
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Rename, static_cast<uint64_t>(oldLen), static_cast<uint64_t>(newLen), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Rename or move path relative to directory descriptors.
/// @param olddirfd Source directory descriptor or `AT_FDCWD`.
/// @param oldpath Source path.
/// @param newdirfd Destination directory descriptor or `AT_FDCWD`.
/// @param newpath Destination path.
/// @return Zero on success, or `-1`.
extern "C" int renameat(int olddirfd, const char* oldpath, int newdirfd, const char* newpath)
{
    if (oldpath == nullptr || newpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    char oldBuf[victorios::ipc::kIpcPathMax] { };
    char newBuf[victorios::ipc::kIpcPathMax] { };
    const char* effOld = oldpath;
    const char* effNew = newpath;
    if (olddirfd != AT_FDCWD && oldpath[0] != '/') {
        if (const int err = resolveDirFdPath(olddirfd, oldpath, oldBuf, sizeof(oldBuf)); err != 0) {
            errno = err;
            return -1;
        }
        effOld = oldBuf;
    }
    if (newdirfd != AT_FDCWD && newpath[0] != '/') {
        if (const int err = resolveDirFdPath(newdirfd, newpath, newBuf, sizeof(newBuf)); err != 0) {
            errno = err;
            return -1;
        }
        effNew = newBuf;
    }
    return rename(effOld, effNew);
}

/// @brief Create a hard link from `newpath` to `oldpath`.
/// @param oldpath Existing file path.
/// @param newpath New link path.
/// @return Zero on success, or `-1`.
extern "C" int link(const char* oldpath, const char* newpath)
{
    if (oldpath == nullptr || newpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t oldLen = victorios::libc::detail::ipcClient().copyPath(oldpath);
    const size_t newLen = strlen(newpath);
    if (oldLen == 0U || newLen == 0U) {
        errno = ENOENT;
        return -1;
    }
    if (newLen + 1U > victorios::ipc::kIpcPathMax) {
        errno = ENAMETOOLONG;
        return -1;
    }
    (void)victorios::libc::detail::ipcClient().copyData(newpath, newLen + 1U);
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Link, static_cast<uint64_t>(oldLen), static_cast<uint64_t>(newLen), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a hard link relative to directory descriptors.
/// @param olddirfd Source directory descriptor or `AT_FDCWD`.
/// @param oldpath Existing file path.
/// @param newdirfd Destination directory descriptor or `AT_FDCWD`.
/// @param newpath New link path.
/// @param flags Lookup flags.
/// @return Zero on success, or `-1`.
extern "C" int linkat(int olddirfd, const char* oldpath, int newdirfd, const char* newpath, int flags)
{
    (void)flags;
    if (oldpath == nullptr || newpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    char oldBuf[victorios::ipc::kIpcPathMax] { };
    char newBuf[victorios::ipc::kIpcPathMax] { };
    const char* effOld = oldpath;
    const char* effNew = newpath;
    if (olddirfd != AT_FDCWD && oldpath[0] != '/') {
        if (const int err = resolveDirFdPath(olddirfd, oldpath, oldBuf, sizeof(oldBuf)); err != 0) {
            errno = err;
            return -1;
        }
        effOld = oldBuf;
    }
    if (newdirfd != AT_FDCWD && newpath[0] != '/') {
        if (const int err = resolveDirFdPath(newdirfd, newpath, newBuf, sizeof(newBuf)); err != 0) {
            errno = err;
            return -1;
        }
        effNew = newBuf;
    }
    return link(effOld, effNew);
}

/// @brief Create a symbolic link at `linkpath` pointing to `target`.
/// @param target Symbolic link target string.
/// @param linkpath New symbolic link path.
/// @return Zero on success, or `-1`.
extern "C" int symlink(const char* target, const char* linkpath)
{
    if (target == nullptr || linkpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t targetLen = victorios::libc::detail::ipcClient().copyPath(target);
    const size_t linkLen = strlen(linkpath);
    if (linkLen == 0U || targetLen == 0U) {
        errno = ENOENT;
        return -1;
    }
    if (linkLen + 1U > victorios::ipc::kIpcDataMax) {
        errno = ENAMETOOLONG;
        return -1;
    }
    (void)victorios::libc::detail::ipcClient().copyData(linkpath, linkLen + 1U);
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Symlink, static_cast<uint64_t>(targetLen), static_cast<uint64_t>(linkLen), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a symbolic link relative to `newdirfd`.
/// @param target Symbolic link target string.
/// @param newdirfd Destination directory descriptor or `AT_FDCWD`.
/// @param linkpath New symbolic link path.
/// @return Zero on success, or `-1`.
extern "C" int symlinkat(const char* target, int newdirfd, const char* linkpath)
{
    if (target == nullptr || linkpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (newdirfd == AT_FDCWD || linkpath[0] == '/')
        return symlink(target, linkpath);
    char resolved[victorios::ipc::kIpcPathMax] { };
    if (const int err = resolveDirFdPath(newdirfd, linkpath, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return symlink(target, resolved);
}

/// @brief Read symbolic link target of `pathname` into `buf`.
/// @param pathname Symbolic link path.
/// @param buf Destination buffer.
/// @param bufsiz Byte capacity of `buf`.
/// @return Target byte count excluding null terminator, or `-1`.
extern "C" ssize_t readlink(const char* pathname, char* buf, size_t bufsiz)
{
    if (pathname == nullptr || buf == nullptr || bufsiz == 0U) {
        errno = EINVAL;
        return -1L;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = victorios::libc::detail::ipcClient().copyPath(pathname);
    if (len == 0U) {
        errno = ENOENT;
        return -1L;
    }
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Readlink, static_cast<uint64_t>(len), static_cast<uint64_t>(bufsiz), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1L;
    }
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    const size_t maxCopy = bufsiz < victorios::ipc::kIpcDataMax ? bufsiz : victorios::ipc::kIpcDataMax;
    const size_t copy = static_cast<size_t>(rc) < maxCopy ? static_cast<size_t>(rc) : maxCopy;
    (void)memcpy(buf, shared->data, copy);
    return static_cast<ssize_t>(copy);
}

/// @brief Read symbolic link target relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Symbolic link path.
/// @param buf Destination buffer.
/// @param bufsiz Byte capacity of `buf`.
/// @return Target byte count excluding null terminator, or `-1`.
extern "C" ssize_t readlinkat(int dirfd, const char* pathname, char* buf, size_t bufsiz)
{
    if (pathname == nullptr || buf == nullptr) {
        errno = EINVAL;
        return -1L;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return readlink(pathname, buf, bufsiz);
    char resolved[victorios::ipc::kIpcPathMax] { };
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1L;
    }
    return readlink(resolved, buf, bufsiz);
}

/// @brief Update permission bits on `pathname`.
/// @param pathname Target path.
/// @param mode New permission bits.
/// @return Zero on success, or `-1`.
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Chmod, static_cast<uint64_t>(len), static_cast<uint64_t>(mode & 07777U), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update permission bits on open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param mode New permission bits.
/// @return Zero on success, or `-1`.
extern "C" int fchmod(int fd, mode_t mode)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fchmod, static_cast<uint64_t>(fd), static_cast<uint64_t>(mode & 07777U), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update permission bits relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param mode New permission bits.
/// @param flags Lookup flags.
/// @return Zero on success, or `-1`.
extern "C" int fchmodat(int dirfd, const char* pathname, mode_t mode, int flags)
{
    (void)flags;
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return chmod(pathname, mode);
    char resolved[victorios::ipc::kIpcPathMax] { };
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return chmod(resolved, mode);
}

/// @brief Update owner user and group IDs relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param owner New owner user ID, or `(uid_t)-1`.
/// @param group New owner group ID, or `(gid_t)-1`.
/// @param flags Lookup flags (`AT_SYMLINK_NOFOLLOW`).
/// @return Zero on success, or `-1`.
extern "C" int fchownat(int dirfd, const char* pathname, uid_t owner, gid_t group, int flags)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t packedUgid = (static_cast<uint64_t>(static_cast<uint32_t>(owner)) << 32U)
        | static_cast<uint64_t>(static_cast<uint32_t>(group));
    char resolved[victorios::ipc::kIpcPathMax] { };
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
    victorios::ipc::IpcMessage rep { };
    const uint64_t followFinal = (flags & AT_SYMLINK_NOFOLLOW) == 0 ? 1ULL : 0ULL;
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Chown, static_cast<uint64_t>(len), packedUgid, followFinal, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update owner user and group IDs on `pathname`.
/// @param pathname Target path.
/// @param owner New owner user ID, or `(uid_t)-1`.
/// @param group New owner group ID, or `(gid_t)-1`.
/// @return Zero on success, or `-1`.
extern "C" int chown(const char* pathname, uid_t owner, gid_t group)
{
    return fchownat(AT_FDCWD, pathname, owner, group, 0);
}

/// @brief Update owner user and group IDs without following symbolic links.
/// @param pathname Target path.
/// @param owner New owner user ID, or `(uid_t)-1`.
/// @param group New owner group ID, or `(gid_t)-1`.
/// @return Zero on success, or `-1`.
extern "C" int lchown(const char* pathname, uid_t owner, gid_t group)
{
    return fchownat(AT_FDCWD, pathname, owner, group, AT_SYMLINK_NOFOLLOW);
}

/// @brief Update owner user and group IDs on open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param owner New owner user ID, or `(uid_t)-1`.
/// @param group New owner group ID, or `(gid_t)-1`.
/// @return Zero on success, or `-1`.
extern "C" int fchown(int fd, uid_t owner, gid_t group)
{
    const uint64_t packedUgid = (static_cast<uint64_t>(static_cast<uint32_t>(owner)) << 32U)
        | static_cast<uint64_t>(static_cast<uint32_t>(group));
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fchown, static_cast<uint64_t>(fd), packedUgid, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update access and modification timestamps relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param times Two-element `[atime, mtime]` array, or `NULL` for current time.
/// @param flags Lookup flags (`AT_SYMLINK_NOFOLLOW`).
/// @return Zero on success, or `-1`.
extern "C" int utimensat(int dirfd, const char* pathname, const struct timespec times[2], int flags)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    char resolved[victorios::ipc::kIpcPathMax] { };
    const char* target = pathname;
    if (dirfd != AT_FDCWD && pathname[0] != '/') {
        if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
            errno = err;
            return -1;
        }
        target = resolved;
    }
    if (times != nullptr) {
        for (size_t i = 0U; i < 2U; ++i) {
            const long ns = times[i].tv_nsec;
            if (ns != UTIME_NOW && ns != UTIME_OMIT && (ns < 0L || ns >= 1000000000L)) {
                errno = EINVAL;
                return -1;
            }
        }
    }
    struct timespec nowTs { };
    (void)clock_gettime(CLOCK_REALTIME, &nowTs);

    const bool updateAtime = (times == nullptr || times[0].tv_nsec != UTIME_OMIT);
    const bool updateMtime = (times == nullptr || times[1].tv_nsec != UTIME_OMIT);
    victorios::ipc::UtimensPayload payload { };
    payload.atimeSec = (times == nullptr || times[0].tv_nsec == UTIME_NOW || times[0].tv_nsec == UTIME_OMIT)
        ? nowTs.tv_sec
        : static_cast<int64_t>(times[0].tv_sec);
    payload.mtimeSec = (times == nullptr || times[1].tv_nsec == UTIME_NOW || times[1].tv_nsec == UTIME_OMIT)
        ? nowTs.tv_sec
        : static_cast<int64_t>(times[1].tv_sec);
    payload.ctimeSec = nowTs.tv_sec;

    const uint64_t mask = (updateAtime ? 1ULL : 0ULL)
        | (updateMtime ? 2ULL : 0ULL)
        | ((flags & AT_SYMLINK_NOFOLLOW) == 0 ? 4ULL : 0ULL);

    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = victorios::libc::detail::ipcClient().copyPath(target);
    if (len == 0U) {
        errno = ENOENT;
        return -1;
    }
    (void)victorios::libc::detail::ipcClient().copyData(&payload, sizeof(payload));
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Utimens, static_cast<uint64_t>(len), mask, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update access and modification timestamps on open descriptor `fd`.
/// @param fd Open file descriptor.
/// @param times Two-element `[atime, mtime]` array, or `NULL` for current time.
/// @return Zero on success, or `-1`.
extern "C" int futimens(int fd, const struct timespec times[2])
{
    if (times != nullptr) {
        for (size_t i = 0U; i < 2U; ++i) {
            const long ns = times[i].tv_nsec;
            if (ns != UTIME_NOW && ns != UTIME_OMIT && (ns < 0L || ns >= 1000000000L)) {
                errno = EINVAL;
                return -1;
            }
        }
    }
    struct timespec nowTs { };
    (void)clock_gettime(CLOCK_REALTIME, &nowTs);

    const bool updateAtime = (times == nullptr || times[0].tv_nsec != UTIME_OMIT);
    const bool updateMtime = (times == nullptr || times[1].tv_nsec != UTIME_OMIT);
    victorios::ipc::UtimensPayload payload { };
    payload.atimeSec = (times == nullptr || times[0].tv_nsec == UTIME_NOW || times[0].tv_nsec == UTIME_OMIT)
        ? nowTs.tv_sec
        : static_cast<int64_t>(times[0].tv_sec);
    payload.mtimeSec = (times == nullptr || times[1].tv_nsec == UTIME_NOW || times[1].tv_nsec == UTIME_OMIT)
        ? nowTs.tv_sec
        : static_cast<int64_t>(times[1].tv_sec);
    payload.ctimeSec = nowTs.tv_sec;

    const uint64_t mask = (updateAtime ? 1ULL : 0ULL) | (updateMtime ? 2ULL : 0ULL) | 4ULL;

    victorios::libc::detail::IpcLockGuard lock;
    (void)victorios::libc::detail::ipcClient().copyData(&payload, sizeof(payload));
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Futimens, static_cast<uint64_t>(fd), mask, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Update access and modification timestamps on `filename`.
/// @param filename Target path.
/// @param times Two-element `[atime, mtime]` array, or `NULL`.
/// @return Zero on success, or `-1`.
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
/// @param filename Target path.
/// @param times Timestamp pair, or `NULL` for current time.
/// @return Zero on success, or `-1`.
extern "C" int utime(const char* filename, const struct utimbuf* times)
{
    if (times == nullptr)
        return utimensat(AT_FDCWD, filename, nullptr, 0);
    struct timespec ts[2] { { times->actime, 0L }, { times->modtime, 0L } };
    return utimensat(AT_FDCWD, filename, ts, 0);
}

/// @brief Truncate open file `fd` to `length` bytes.
/// @param fd Open writable file descriptor.
/// @param length New byte length.
/// @return Zero on success, or `-1`.
extern "C" int ftruncate(int fd, off_t length)
{
    if (length < 0) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Truncate, static_cast<uint64_t>(fd), static_cast<uint64_t>(length), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Truncate file `path` to `length` bytes.
/// @param path Target file path.
/// @param length New byte length.
/// @return Zero on success, or `-1`.
extern "C" int truncate(const char* path, off_t length)
{
    if (path == nullptr || length < 0) {
        errno = EINVAL;
        return -1;
    }
    const int fd = open(path, O_WRONLY);
    if (fd < 0)
        return -1;
    const int rc = ftruncate(fd, length);
    const int saved = errno;
    (void)close(fd);
    if (rc < 0)
        errno = saved;
    return rc;
}

/// @brief Check access permissions relative to `dirfd`.
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target path.
/// @param mode Access mask (`F_OK`, `R_OK`, `W_OK`, `X_OK`).
/// @param flags Lookup flags.
/// @return Zero when permitted, or `-1`.
extern "C" int faccessat(int dirfd, const char* pathname, int mode, int flags)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    struct stat st { };
    const int statFlags = (flags & AT_SYMLINK_NOFOLLOW) != 0 ? AT_SYMLINK_NOFOLLOW : 0;
    if (fstatat(dirfd, pathname, &st, statFlags) != 0)
        return -1;
    if (mode == F_OK)
        return 0;
    victorios::sys::ProcessCredentials creds { };
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep { };
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::GetCreds, 0ULL, 0ULL, 0ULL, rep);
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
        (void)victorios::libc::memCpy(&creds, shared->data, sizeof(creds));
    }
    if ((flags & AT_EACCESS) != 0) {
        // Effective identifiers already drive the check through checkFileAccess.
    } else {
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
/// @param pathname Target path.
/// @param mode Access mask (`F_OK`, `R_OK`, `W_OK`, `X_OK`).
/// @return Zero when permitted, or `-1`.
extern "C" int access(const char* pathname, int mode)
{
    return faccessat(AT_FDCWD, pathname, mode, 0);
}

/// @brief Set process file mode creation mask and return previous mask.
/// @param mask New creation mask.
/// @return Previous creation mask.
extern "C" mode_t umask(mode_t mask)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Umask, static_cast<uint64_t>(mask & 0777U), 1ULL, 0ULL, rep);
    return static_cast<mode_t>(rc >= 0LL ? rc : 0022LL);
}

/// @brief Copy current working directory path into `buf`.
/// @param buf Destination buffer.
/// @param size Byte capacity of `buf`.
/// @return `buf` on success, or `NULL`.
extern "C" char* getcwd(char* buf, size_t size)
{
    if (buf != nullptr && size == 0U) {
        errno = EINVAL;
        return nullptr;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetCwd, 0ULL, 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return nullptr;
    }
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    const size_t len = victorios::libc::strNlen(shared->path, victorios::ipc::kIpcPathMax);
    if (len >= victorios::ipc::kIpcPathMax) {
        errno = ENAMETOOLONG;
        return nullptr;
    }
    if (buf == nullptr) {
        const size_t allocSize = size > (len + 1U) ? size : (len + 1U);
        auto* out = static_cast<char*>(malloc(allocSize));
        if (out == nullptr) {
            errno = ENOMEM;
            return nullptr;
        }
        (void)memcpy(out, shared->path, len + 1U);
        return out;
    }
    if (len + 1U > size) {
        errno = ERANGE;
        return nullptr;
    }
    (void)memcpy(buf, shared->path, len + 1U);
    return buf;
}

/// @brief Change current working directory to `path`.
/// @param path Target directory path.
/// @return Zero on success, or `-1`.
extern "C" int chdir(const char* path)
{
    if (path == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    const size_t len = victorios::libc::detail::ipcClient().copyPath(path);
    if (len == 0U) {
        errno = ENOENT;
        return -1;
    }
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Chdir, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Change current working directory to open directory `fd`.
/// @param fd Open directory descriptor.
/// @return Zero on success, or `-1`.
extern "C" int fchdir(int fd)
{
    char resolved[victorios::ipc::kIpcPathMax] { };
    if (const int err = resolveDirFdPath(fd, "", resolved, sizeof(resolved), false); err != 0) {
        errno = err;
        return -1;
    }
    return chdir(resolved);
}

/// @brief Flush all dirty filesystem metadata and data to disk.
extern "C" void sync(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Sync, 0ULL, 0ULL, 0ULL, rep);
}

/// @brief Flush modified buffers for open descriptor `fd` to disk.
/// @param fd Open file descriptor.
/// @return Zero on success, or `-1` with `EBADF` for a closed descriptor.
extern "C" int fsync(int fd)
{
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    // fsync is only defined for regular files and shared memory objects.
    struct stat st { };
    if (fstat(fd, &st) != 0)
        return -1;
    if (!S_ISREG(st.st_mode) && !S_TYPEISSHM(&st)) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fsync, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Flush modified file data for open descriptor `fd` to disk.
/// @param fd Open file descriptor.
/// @return Zero on success, or `-1`.
extern "C" int fdatasync(int fd)
{
    return fsync(fd);
}

/// @brief Maximum file-backed `MAP_SHARED` regions tracked for `msync` write-back.
constexpr size_t kMaxSharedMapRegions = 8U;

/// @brief File-backed `MAP_SHARED` region record used by `msync` and `munmap`.
struct SharedMapRegion {
    /// @brief Base virtual address of the mapping.
    uint64_t addr { 0ULL };
    /// @brief Byte length of the mapping.
    uint64_t length { 0ULL };
    /// @brief Backing file descriptor.
    int fd { -1 };
    /// @brief Byte offset of the mapping inside the file.
    off_t offset { 0 };
    /// @brief Slot allocation flag.
    bool used { false };
};

/// @brief File-backed shared mapping registry for `msync` write-back.
static SharedMapRegion g_sharedMaps[kMaxSharedMapRegions] { };

/// @brief Maximum tracked `mmap` regions for `mlock` range validation.
constexpr size_t kMaxMapRegistry = 64U;

/// @brief Record of one `mmap` region used by `mlock` and `munlock` checks.
struct MapRegistryEntry {
    /// @brief Base virtual address of the mapping.
    uint64_t addr { 0ULL };
    /// @brief Byte length of the mapping.
    uint64_t length { 0ULL };
    /// @brief Slot allocation flag.
    bool used { false };
    /// @brief True when the range is locked by `mlock` or `mlockall`.
    bool locked { false };
};

/// @brief Process-local registry of active `mmap` regions.
static MapRegistryEntry g_mapRegistry[kMaxMapRegistry] { };

/// @brief Bytes currently locked with `mlock` or `mlockall`.
static uint64_t g_lockedBytes { 0ULL };

/// @brief Thread ID owning the `g_mapRegistry` futex lock, or zero when unlocked.
static uint32_t g_mapLockOwner { 0U };

/// @brief Count of threads waiting on `g_mapLockOwner`.
static uint32_t g_mapLockWaiters { 0U };

/// @brief Reentrant recursion depth held by `g_mapLockOwner`.
static uint32_t g_mapLockDepth { 0U };

/// @brief Reentrant `TID`-keyed futex guard serializing `g_mapRegistry`, `g_sharedMaps`, and `g_lockedBytes`.
class MapRegistryLockGuard {
public:
    /// @brief Acquire the `g_mapRegistry` lock for the calling thread.
    MapRegistryLockGuard() noexcept
    {
        const int64_t tidRaw = victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
        const uint32_t myTid = tidRaw > 0LL ? static_cast<uint32_t>(tidRaw) : 1U;
        for (;;) {
            if (__atomic_load_n(&g_mapLockOwner, __ATOMIC_RELAXED) == myTid) {
                g_mapLockDepth = g_mapLockDepth + 1U;
                return;
            }
            uint32_t expected = 0U;
            if (__atomic_compare_exchange_n(&g_mapLockOwner, &expected, myTid, false,
                    __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
                g_mapLockDepth = 1U;
                return;
            }
            __atomic_fetch_add(&g_mapLockWaiters, 1U, __ATOMIC_SEQ_CST);
            (void)victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                reinterpret_cast<uint64_t>(&g_mapLockOwner),
                static_cast<uint64_t>(expected), ~0ULL);
            __atomic_fetch_sub(&g_mapLockWaiters, 1U, __ATOMIC_SEQ_CST);
        }
    }

    /// @brief Release one recursion level of the `g_mapRegistry` lock.
    ~MapRegistryLockGuard() noexcept
    {
        if (g_mapLockDepth == 0U)
            return;
        g_mapLockDepth = g_mapLockDepth - 1U;
        if (g_mapLockDepth == 0U) {
            __atomic_store_n(&g_mapLockOwner, 0U, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&g_mapLockWaiters, __ATOMIC_SEQ_CST) > 0U) {
                (void)victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
                    reinterpret_cast<uint64_t>(&g_mapLockOwner), 1ULL, 0ULL);
            }
        }
    }

    /// @brief Deleted copy constructor preventing lock duplication.
    MapRegistryLockGuard(const MapRegistryLockGuard&) = delete;

    /// @brief Deleted copy assignment preventing lock duplication.
    MapRegistryLockGuard& operator=(const MapRegistryLockGuard&) = delete;
};

/// @brief Record a file-backed `MAP_SHARED` region for later `msync`.
/// @param addr Base virtual address of the mapping.
/// @param length Byte length of the mapping.
/// @param fd Backing file descriptor.
/// @param offset Byte offset inside the file.
static void trackSharedMap(uint64_t addr, uint64_t length, int fd, off_t offset) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < kMaxSharedMapRegions; ++i) {
        if (!g_sharedMaps[i].used) {
            g_sharedMaps[i] = SharedMapRegion { addr, length, fd, offset, true };
            return;
        }
    }
}

/// @brief Drop any tracked shared mapping covering `addr`.
/// @param addr Base virtual address being unmapped.
static void untrackSharedMap(uint64_t addr) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < kMaxSharedMapRegions; ++i) {
        if (g_sharedMaps[i].used && g_sharedMaps[i].addr == addr)
            g_sharedMaps[i] = SharedMapRegion { };
    }
}

/// @brief Copy a tracked shared mapping covering `addr` into `outRegion`.
/// @param addr Virtual address to look up.
/// @param outRegion Destination snapshot populated on match.
/// @return True when a tracked shared mapping covers `addr`.
static bool findSharedMap(uint64_t addr, SharedMapRegion& outRegion) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < kMaxSharedMapRegions; ++i) {
        if (g_sharedMaps[i].used && addr >= g_sharedMaps[i].addr
            && addr < g_sharedMaps[i].addr + g_sharedMaps[i].length) {
            outRegion = g_sharedMaps[i];
            return true;
        }
    }
    return false;
}

/// @brief Record a new mapping in the registry (forward declaration).
/// @param addr Base virtual address of the mapping.
/// @param length Byte length of the mapping.
static void trackMapping(uint64_t addr, uint64_t length) noexcept;

/// @brief Drop a mapping from the registry (forward declaration).
/// @param addr Base virtual address being unmapped.
static void untrackMapping(uint64_t addr) noexcept;

namespace victorios::libc::detail {

/// @brief Reset the `mmap` registry lock after `fork` in the child process.
void resetMapRegistryLock() noexcept
{
    g_mapLockDepth = 0U;
    __atomic_store_n(&g_mapLockWaiters, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&g_mapLockOwner, 0U, __ATOMIC_RELEASE);
}

/// @brief Record a raw `VmMap` region in the process mapping registry for `mlock` checks.
/// @param addr Base virtual address of the mapping.
/// @param len Byte length of the mapping.
void noteLibcMapping(uint64_t addr, uint64_t len) noexcept
{
    trackMapping(addr, (len + 4095ULL) & ~4095ULL);
}

/// @brief Remove a raw `VmMap` region from the process mapping registry on unmap.
/// @param addr Base virtual address being unmapped.
void unnoteLibcMapping(uint64_t addr) noexcept
{
    untrackMapping(addr);
}

} // namespace victorios::libc::detail

/// @brief Record a new mapping in the registry.
/// @param addr Base virtual address of the mapping.
/// @param length Byte length of the mapping.
static void trackMapping(uint64_t addr, uint64_t length) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < kMaxMapRegistry; ++i) {
        if (!g_mapRegistry[i].used) {
            g_mapRegistry[i] = MapRegistryEntry { addr, length, true };
            return;
        }
    }
}

/// @brief Drop the registry entry covering `addr`.
/// @param addr Base virtual address being unmapped.
static void untrackMapping(uint64_t addr) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < kMaxMapRegistry; ++i) {
        if (g_mapRegistry[i].used && g_mapRegistry[i].addr == addr)
            g_mapRegistry[i] = MapRegistryEntry { };
    }
}

/// @brief Check that `[addr, addr + len)` lies inside one mapped region.
/// @param addr Start virtual address.
/// @param len Byte length.
/// @return True when the whole range is mapped.
static bool isRangeMapped(uint64_t addr, uint64_t len) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < kMaxMapRegistry; ++i) {
        if (g_mapRegistry[i].used && addr >= g_mapRegistry[i].addr
            && addr + len <= g_mapRegistry[i].addr + g_mapRegistry[i].length)
            return true;
    }
    return false;
}

/// @brief Check whether `[addr, addr + len)` overlaps a locked range.
/// @param addr Start virtual address.
/// @param len Byte length.
/// @return True when any overlapping range is locked.
static bool isRangeLocked(uint64_t addr, uint64_t len) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < kMaxMapRegistry; ++i) {
        if (g_mapRegistry[i].used && g_mapRegistry[i].locked
            && addr < g_mapRegistry[i].addr + g_mapRegistry[i].length
            && addr + len > g_mapRegistry[i].addr)
            return true;
    }
    return false;
}

/// @brief Mark the registry entry covering `addr` as locked.
/// @param addr Base virtual address that was locked.
static void markLocked(uint64_t addr) noexcept
{
    MapRegistryLockGuard guard;
    for (size_t i = 0U; i < kMaxMapRegistry; ++i) {
        if (g_mapRegistry[i].used && addr >= g_mapRegistry[i].addr
            && addr < g_mapRegistry[i].addr + g_mapRegistry[i].length) {
            g_mapRegistry[i].locked = true;
            return;
        }
    }
}

/// @brief Enforce `RLIMIT_MEMLOCK` for a lock request of `len` bytes.
/// @param len Byte length being locked.
/// @return Zero when allowed, or the `errno` value to report.
static int checkMemlockLimit(uint64_t len) noexcept
{
    struct rlimit rlim { };
    if (getrlimit(RLIMIT_MEMLOCK, &rlim) != 0)
        return 0;
    if (rlim.rlim_cur == RLIM_INFINITY)
        return 0;
    if (g_lockedBytes + len <= static_cast<uint64_t>(rlim.rlim_cur))
        return 0;
    return geteuid() == 0U ? ENOMEM : EPERM;
}

/// @brief Map anonymous, file-backed, or shared memory object pages into the caller address space.
/// @param addr Optional address hint.
/// @param length Byte length to map.
/// @param prot Page protection mask (`PROT_*`).
/// @param flags Mapping flags (`MAP_*`).
/// @param fd Backing file or shared memory descriptor, or `-1` for anonymous mappings.
/// @param offset Byte offset within `fd`.
/// @return Mapped virtual address, or `MAP_FAILED` on error.
extern "C" void* mmap(void* addr, size_t length, int prot, int flags, int fd, off_t offset)
{
    if (length == 0U) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    bool isAnon = (flags & MAP_ANONYMOUS) != 0;
    if (!isAnon && fd < 0) {
        errno = EBADF;
        return MAP_FAILED;
    }
    // File-backed mappings require a page-aligned offset.
    constexpr uint64_t kPageSize = 4096ULL;
    if (!isAnon && (static_cast<uint64_t>(offset) % kPageSize) != 0ULL) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    if (!isAnon) {
        // Only regular files and shared memory objects can be mapped.
        struct stat st { };
        if (fstat(fd, &st) != 0)
            return MAP_FAILED;
        if (!S_ISREG(st.st_mode) && !S_TYPEISSHM(&st)) {
            if (S_ISCHR(st.st_mode)) {
                struct stat zst { };
                if (stat("/dev/zero", &zst) == 0 && st.st_rdev == zst.st_rdev)
                    isAnon = true;
            }
            if (!isAnon) {
                errno = ENODEV;
                return MAP_FAILED;
            }
        }
        if (isAnon) {
            // /dev/zero behaves as a private zero-filled anonymous mapping.
            fd = -1;
            offset = 0;
        } else {
            // Access-mode checks: writing a shared read-only mapping or reading a
            // write-only file mapping must fail with EACCES.
            const int fl = fcntl(fd, F_GETFL);
            const int accmode = fl >= 0 ? (fl & O_ACCMODE) : O_RDWR;
            if ((prot & PROT_WRITE) != 0 && (flags & MAP_SHARED) != 0 && accmode == O_RDONLY) {
                errno = EACCES;
                return MAP_FAILED;
            }
            if ((prot & PROT_READ) != 0 && accmode == O_WRONLY) {
                errno = EACCES;
                return MAP_FAILED;
            }
        }
    }
    // Shared mappings map capability-backed frames: shared memory objects via
    // ShmInfo, regular files via posix.elf-allocated shared regions (FileMmap).
    if (!isAnon && (flags & MAP_SHARED) != 0) {
        victorios::libc::detail::IpcLockGuard lock;
        constexpr uint64_t kClientSharedMapRecvSlot = 3ULL;
        victorios::ipc::IpcMessage rep { };
        uint64_t pageCount = 0ULL;
        uint64_t backingBytes = 0ULL;
        uint64_t fileSizeBytes = 0ULL;
        bool isShmFd = false;
        struct stat sharedSt { };
        const bool haveSt = fstat(fd, &sharedSt) == 0;
        isShmFd = haveSt && S_TYPEISSHM(&sharedSt);
        if (isShmFd) {
            const int64_t infoRc = victorios::libc::detail::ipcClient().posixCall(
                victorios::ipc::PosixOp::ShmInfo, static_cast<uint64_t>(static_cast<int64_t>(fd)),
                0ULL, 0ULL, rep);
            if (infoRc == 0LL && rep.regs[2] > 0ULL && rep.regs[1] != 0ULL) {
                pageCount = rep.regs[1];
                backingBytes = rep.regs[2];
                fileSizeBytes = rep.regs[2];
            }
        } else {
            victorios::ipc::IpcMessage frep { };
            const int64_t frc = victorios::libc::detail::ipcClient().posixCall(
                victorios::ipc::PosixOp::FileMmap, static_cast<uint64_t>(static_cast<int64_t>(fd)),
                static_cast<uint64_t>(offset), static_cast<uint64_t>(length), frep);
            if (frc == 0LL && frep.regs[2] > 0ULL && frep.regs[1] != 0ULL) {
                pageCount = frep.regs[1];
                backingBytes = frep.regs[2];
                fileSizeBytes = frep.regs[3];
                rep = frep;
                // The first shared mapping of a file updates its access time.
                (void)futimens(fd, nullptr);
            }
        }
        if (pageCount != 0ULL && backingBytes > 0ULL) {
            const bool hasCap = rep.transferCapSlot != victorios::ipc::kInvalidCapSlot;
            // Map only up to the end of the file rounded up to a page: pages
            // fully past the end of file stay unmapped so accesses raise SIGBUS.
            const uint64_t filePages = (fileSizeBytes + 4095ULL) & ~4095ULL;
            const uint64_t fileAvail = filePages > static_cast<uint64_t>(offset)
                ? filePages - static_cast<uint64_t>(offset)
                : 0ULL;
            const uint64_t backingAvail = backingBytes > static_cast<uint64_t>(offset)
                ? backingBytes - static_cast<uint64_t>(offset)
                : 0ULL;
            const uint64_t avail = fileAvail < backingAvail ? fileAvail : backingAvail;
            const uint64_t want = static_cast<uint64_t>(length) < avail
                ? static_cast<uint64_t>(length)
                : avail;
            if (want == 0ULL) {
                if (hasCap) {
                    (void)victorios::libc::detail::syscallTransport().syscall3(
                        static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke),
                        kClientSharedMapRecvSlot, 0ULL, 0ULL);
                }
                errno = EINVAL;
                return MAP_FAILED;
            }
            uint64_t protBits = 0ULL;
            if ((prot & PROT_READ) != 0)
                protBits |= 1ULL;
            if ((prot & PROT_WRITE) != 0)
                protBits |= 2ULL;
            // MAP_FIXED replaces any existing mapping at the target address.
            if ((flags & MAP_FIXED) != 0 && addr != nullptr) {
                (void)victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                    reinterpret_cast<uint64_t>(addr),
                    (static_cast<uint64_t>(length) + 4095ULL) & ~4095ULL, 0ULL);
            }
            // The full mapping length drives address-space limit accounting;
            // pages without a backing frame stay unmapped and fault SIGBUS.
            const uint64_t mapLen = (static_cast<uint64_t>(length) + 4095ULL) & ~4095ULL;
            const uint64_t pageOffset = static_cast<uint64_t>(offset) / 4096ULL;
            const int64_t shared = victorios::libc::detail::syscallTransport().syscall4(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared),
                addr != nullptr && (flags & MAP_FIXED) != 0
                    ? reinterpret_cast<uint64_t>(addr)
                    : 0ULL,
                kClientSharedMapRecvSlot, mapLen, protBits | (pageOffset << 32U));
            if (hasCap) {
                (void)victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke),
                    kClientSharedMapRecvSlot, 0ULL, 0ULL);
            }
            if (shared < 0LL) {
                errno = victorios::libc::toErrno(shared);
                return MAP_FAILED;
            }
            // Register the file-backed VMA when the mapping extends past the
            // end of file, so those accesses raise SIGBUS.
            if (mapLen > ((fileSizeBytes + 4095ULL) & ~4095ULL)) {
                (void)victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::VmSetFileVma),
                    shared, mapLen, fileSizeBytes);
            }
            trackSharedMap(static_cast<uint64_t>(shared), mapLen, fd, offset);
            trackMapping(static_cast<uint64_t>(shared), mapLen);
            return reinterpret_cast<void*>(static_cast<uintptr_t>(shared));
        }
    }
    uint64_t kernelProt = 0ULL;
    if ((prot & PROT_READ) != 0)
        kernelProt |= 1ULL;
    if ((prot & PROT_WRITE) != 0)
        kernelProt |= 2ULL;
    if ((prot & PROT_EXEC) != 0)
        kernelProt |= 4ULL;
    if ((kernelProt & 2ULL) != 0ULL && (kernelProt & 4ULL) != 0ULL)
        kernelProt &= ~4ULL;

    const uint64_t allocProt = isAnon ? kernelProt : (kernelProt | 2ULL);
    const uint64_t effectiveProt = (allocProt & 4ULL) != 0ULL ? (allocProt & ~2ULL) : allocProt;
    const bool isFixed = (flags & MAP_FIXED) != 0;
    if (isFixed) {
        const uint64_t a = reinterpret_cast<uint64_t>(addr);
        if (a == 0ULL || (a % kPageSize) != 0ULL) {
            errno = EINVAL;
            return MAP_FAILED;
        }
    }
    const uint64_t hintAddr = isFixed ? reinterpret_cast<uint64_t>(addr) : 0ULL;
    auto& transport = victorios::libc::detail::syscallTransport();
    // For file-backed mappings, only map pages covering the file size so
    // that accesses past EOF fault and the kernel delivers SIGBUS.
    uint64_t mapLen = static_cast<uint64_t>(length);
    if (!isAnon) {
        struct stat mapSt { };
        if (fstat(fd, &mapSt) == 0 && mapSt.st_size > 0) {
            const uint64_t filePages = (static_cast<uint64_t>(mapSt.st_size) + 4095ULL) & ~4095ULL;
            const uint64_t fileMappedLen = filePages > static_cast<uint64_t>(offset)
                ? filePages - static_cast<uint64_t>(offset)
                : 0ULL;
            if (fileMappedLen < mapLen)
                mapLen = fileMappedLen;
        }
    }
    const int64_t mapped = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap),
        hintAddr, mapLen, effectiveProt);
    if (mapped < 0LL) {
        errno = victorios::libc::toErrno(mapped);
        return MAP_FAILED;
    }

    if (!isAnon && (effectiveProt & 4ULL) == 0ULL) {
        const off_t savedOff = lseek(fd, 0, SEEK_CUR);
        if (savedOff < 0 || lseek(fd, offset, SEEK_SET) < 0) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                static_cast<uint64_t>(mapped), static_cast<uint64_t>(length), 0ULL);
            errno = EINVAL;
            return MAP_FAILED;
        }
        auto* dst = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(mapped));
        size_t total = 0U;
        while (total < mapLen) {
            const ssize_t got = read(fd, dst + total, mapLen - total);
            if (got <= 0)
                break;
            total += static_cast<size_t>(got);
        }
        (void)lseek(fd, savedOff, SEEK_SET);
        // Register file-backed VMA for SIGBUS past EOF. An empty file maps no
        // pages, so leave the VMA unregistered: accesses must raise SIGSEGV.
        struct stat vmaSt { };
        (void)fstat(fd, &vmaSt);
        if (vmaSt.st_size > 0) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmSetFileVma),
                static_cast<uint64_t>(mapped), static_cast<uint64_t>(length),
                static_cast<uint64_t>(vmaSt.st_size));
        }
        if ((flags & MAP_SHARED) != 0)
            trackSharedMap(static_cast<uint64_t>(mapped), static_cast<uint64_t>(length), fd, offset);
        // Restore the requested protection: the copy phase needed write access.
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect),
            static_cast<uint64_t>(mapped), static_cast<uint64_t>(length), kernelProt);
    }

    trackMapping(static_cast<uint64_t>(mapped),
        (static_cast<uint64_t>(length) + 4095ULL) & ~4095ULL);
    return reinterpret_cast<void*>(static_cast<uintptr_t>(mapped));
}

/// @brief Unmap `length` bytes starting at `addr`.
/// @param addr Base virtual address.
/// @param length Byte length to unmap.
/// @return Zero on success, or `-1`.
extern "C" int munmap(void* addr, size_t length)
{
    if (addr == nullptr || length == 0U || (reinterpret_cast<uintptr_t>(addr) % 4096U) != 0U) {
        errno = EINVAL;
        return -1;
    }
    untrackSharedMap(reinterpret_cast<uint64_t>(addr));
    untrackMapping(reinterpret_cast<uint64_t>(addr));
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), reinterpret_cast<uint64_t>(addr),
        static_cast<uint64_t>(length), 0ULL);
    if (rc < 0LL) {
        if (rc == victorios::abi::kErrInvalidArg)
            return 0;
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Lock pages into memory (no swap exists, so only accounting is enforced).
/// @param addr Page-aligned start address.
/// @param len Byte length to lock.
/// @return Zero on success, or `-1` with `errno` set.
extern "C" int mlock(const void* addr, size_t len)
{
    if (addr == nullptr || len == 0U) {
        errno = EINVAL;
        return -1;
    }
    // Locking rounds the range down to page boundaries.
    const uint64_t raw = reinterpret_cast<uint64_t>(addr);
    const uint64_t base = raw & ~4095ULL;
    const uint64_t span = (raw - base) + len;
    MapRegistryLockGuard guard;
    const int limitErr = checkMemlockLimit(span);
    if (limitErr != 0) {
        errno = limitErr;
        return -1;
    }
    if (!isRangeMapped(base, span)) {
        errno = ENOMEM;
        return -1;
    }
    g_lockedBytes += span;
    markLocked(base);
    return 0;
}

/// @brief Unlock pages previously locked with `mlock`.
/// @param addr Page-aligned start address.
/// @param len Byte length to unlock.
/// @return Zero on success, or `-1` with `errno` set.
extern "C" int munlock(const void* addr, size_t len)
{
    if (addr == nullptr || len == 0U) {
        errno = EINVAL;
        return -1;
    }
    const uint64_t raw = reinterpret_cast<uint64_t>(addr);
    const uint64_t base = raw & ~4095ULL;
    const uint64_t span = (raw - base) + len;
    MapRegistryLockGuard guard;
    if (!isRangeMapped(base, span)) {
        errno = ENOMEM;
        return -1;
    }
    if (g_lockedBytes >= span)
        g_lockedBytes -= span;
    else
        g_lockedBytes = 0ULL;
    for (size_t i = 0U; i < kMaxMapRegistry; ++i) {
        if (g_mapRegistry[i].used && base >= g_mapRegistry[i].addr
            && base < g_mapRegistry[i].addr + g_mapRegistry[i].length)
            g_mapRegistry[i].locked = false;
    }
    return 0;
}

/// @brief Lock all current and future mappings (no swap exists, so only accounting is enforced).
/// @param flags `MCL_CURRENT`, `MCL_FUTURE`, or `MCL_ONFAULT`; zero is invalid.
/// @return Zero on success, or `-1` with `errno` set.
extern "C" int mlockall(int flags)
{
    if (flags == 0 || (flags & ~(MCL_CURRENT | MCL_FUTURE | MCL_ONFAULT)) != 0) {
        errno = EINVAL;
        return -1;
    }
    if ((flags & MCL_CURRENT) != 0U) {
        MapRegistryLockGuard guard;
        uint64_t mapped = 0ULL;
        for (size_t i = 0U; i < kMaxMapRegistry; ++i) {
            if (g_mapRegistry[i].used)
                mapped += g_mapRegistry[i].length;
        }
        // The stack and executable are always mapped, so at least one page counts.
        if (mapped < 4096ULL)
            mapped = 4096ULL;
        const int limitErr = checkMemlockLimit(mapped);
        if (limitErr != 0) {
            errno = limitErr;
            return -1;
        }
        g_lockedBytes += mapped;
        for (size_t i = 0U; i < kMaxMapRegistry; ++i) {
            if (g_mapRegistry[i].used)
                g_mapRegistry[i].locked = true;
        }
    }
    if ((flags & MCL_FUTURE) != 0U) {
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::SetMlockFuture), 1ULL, 0ULL, 0ULL);
    }
    return 0;
}

/// @brief Unlock all locked mappings.
/// @return Zero on success, or `-1` with `errno` set.
extern "C" int munlockall(void)
{
    {
        MapRegistryLockGuard guard;
        g_lockedBytes = 0ULL;
        for (size_t i = 0U; i < kMaxMapRegistry; ++i)
            g_mapRegistry[i].locked = false;
    }
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SetMlockFuture), 0ULL, 0ULL, 0ULL);
    return 0;
}

/// @brief Update protection bits on mapped pages starting at `addr`.
/// @param addr Base virtual address.
/// @param length Byte length.
/// @param prot New protection mask.
/// @return Zero on success, or `-1`.
extern "C" int mprotect(void* addr, size_t length, int prot)
{
    if (addr == nullptr || length == 0U) {
        errno = EINVAL;
        return -1;
    }
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect),
        reinterpret_cast<uint64_t>(addr), static_cast<uint64_t>(length),
        static_cast<uint64_t>(prot));
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Synchronize a shared mapping region with its backing object.
/// @param addr Base virtual address of the mapped region.
/// @param length Byte length of the region.
/// @param flags `MS_SYNC` or `MS_ASYNC`.
/// @return Zero on success, or `-1`.
extern "C" int msync(void* addr, size_t length, int flags)
{
    if (addr == nullptr || length == 0U) {
        errno = EINVAL;
        return -1;
    }
    if (isRangeLocked(reinterpret_cast<uint64_t>(addr), length)) {
        errno = EBUSY;
        return -1;
    }
    SharedMapRegion region { };
    if (!findSharedMap(reinterpret_cast<uint64_t>(addr), region)) {
        // Private or anonymous mappings have no shared backing to flush.
        return 0;
    }
    if ((flags & MS_SYNC) != 0) {
        const uint64_t base = reinterpret_cast<uint64_t>(addr) - region.addr;
        const ssize_t wrote = pwrite(region.fd, addr, length, region.offset + static_cast<off_t>(base));
        if (wrote < 0)
            return -1;
    }
    return 0;
}

/// @brief Create or open a named POSIX shared memory object.
/// @param name Object name starting with `/`.
/// @param oflag Open flags (`O_CREAT`, `O_EXCL`, `O_RDWR`, ...).
/// @param mode Permission bits applied when creating the object.
/// @return New file descriptor, or `-1`.
extern "C" int shm_open(const char* name, int oflag, mode_t mode)
{
    if (name == nullptr || name[0] == '\0') {
        errno = EINVAL;
        return -1;
    }
    // Names without a leading slash are mapped into the root shm namespace.
    const bool addSlash = name[0] != '/';
    size_t len = 0U;
    while (name[len] != '\0' && len + (addSlash ? 1U : 0U) < victorios::ipc::kIpcPathMax - 1U)
        ++len;
    if (name[len] != '\0') {
        errno = ENAMETOOLONG;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    size_t w = 0U;
    if (addSlash)
        shared->path[w++] = '/';
    for (size_t i = 0U; i < len; ++i)
        shared->path[w++] = name[i];
    shared->path[w] = '\0';
    len = w;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ShmOpen, static_cast<uint64_t>(len),
        static_cast<uint64_t>(oflag), static_cast<uint64_t>(mode), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Remove a named POSIX shared memory object from the namespace.
/// @param name Object name starting with `/`.
/// @return Zero on success, or `-1`.
extern "C" int shm_unlink(const char* name)
{
    if (name == nullptr || name[0] == '\0') {
        errno = EINVAL;
        return -1;
    }
    // Names without a leading slash are mapped into the root shm namespace.
    const bool addSlash = name[0] != '/';
    size_t len = 0U;
    while (name[len] != '\0' && len + (addSlash ? 1U : 0U) < victorios::ipc::kIpcPathMax - 1U)
        ++len;
    if (name[len] != '\0') {
        errno = ENAMETOOLONG;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    size_t w = 0U;
    if (addSlash)
        shared->path[w++] = '/';
    for (size_t i = 0U; i < len; ++i)
        shared->path[w++] = name[i];
    shared->path[w] = '\0';
    len = w;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ShmUnlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Resolve canonical absolute path of `path` into `resolved_path`.
/// @param path Input relative or symbolic path.
/// @param resolved_path Optional destination buffer, or `NULL` to heap-allocate.
/// @return Resolved path string, or `NULL`.
extern "C" char* realpath(const char* path, char* resolved_path)
{
    if (path == nullptr || path[0] == '\0') {
        errno = (path == nullptr) ? EINVAL : ENOENT;
        return nullptr;
    }
    char cwd[victorios::ipc::kIpcPathMax] { };
    if (path[0] != '/' && getcwd(cwd, sizeof(cwd)) == nullptr)
        return nullptr;
    char norm[PATH_MAX] { };
    if (!victorios::libc::normalizePath(path, cwd, norm, sizeof(norm))) {
        errno = ENAMETOOLONG;
        return nullptr;
    }
    for (int hop = 0; hop < 8; ++hop) {
        struct stat lst { };
        if (lstat(norm, &lst) != 0)
            return nullptr;
        if (!S_ISLNK(lst.st_mode))
            break;
        char target[PATH_MAX] { };
        const ssize_t tlen = readlink(norm, target, sizeof(target) - 1U);
        if (tlen <= 0)
            return nullptr;
        target[tlen] = '\0';
        char baseDir[PATH_MAX] { };
        if (target[0] != '/') {
            (void)strcpy(baseDir, norm);
            char* lastSlash = strrchr(baseDir, '/');
            if (lastSlash != nullptr && lastSlash != baseDir)
                *lastSlash = '\0';
            else
                (void)strcpy(baseDir, "/");
        }
        char nextNorm[PATH_MAX] { };
        if (!victorios::libc::normalizePath(target, baseDir, nextNorm, sizeof(nextNorm))) {
            errno = ENAMETOOLONG;
            return nullptr;
        }
        (void)strcpy(norm, nextNorm);
    }
    struct stat st { };
    if (stat(norm, &st) != 0)
        return nullptr;
    char* out = resolved_path != nullptr ? resolved_path : static_cast<char*>(malloc(strlen(norm) + 1U));
    if (out == nullptr) {
        errno = ENOMEM;
        return nullptr;
    }
    (void)strcpy(out, norm);
    return out;
}

/// @brief Create and open a unique temporary file from `template_str`.
/// @param template_str Mutable path template ending in `"XXXXXX"`.
/// @return Open file descriptor, or `-1`.
extern "C" int mkstemp(char* template_str)
{
    size_t len = 0U;
    if (!validateTempTemplate(template_str, len)) {
        errno = EINVAL;
        return -1;
    }
    for (int attempt = 0; attempt < 64; ++attempt) {
        fillRandomTempSuffix(template_str, len);
        const int fd = open(template_str, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd >= 0)
            return fd;
        if (errno != EEXIST)
            return -1;
    }
    errno = EEXIST;
    return -1;
}

/// @brief Create a unique temporary directory from `template_str`.
/// @param template_str Mutable path template ending in `"XXXXXX"`.
/// @return `template_str` on success, or `NULL`.
extern "C" char* mkdtemp(char* template_str)
{
    size_t len = 0U;
    if (!validateTempTemplate(template_str, len)) {
        errno = EINVAL;
        return nullptr;
    }
    for (int attempt = 0; attempt < 64; ++attempt) {
        fillRandomTempSuffix(template_str, len);
        if (mkdir(template_str, 0700) == 0)
            return template_str;
        if (errno != EEXIST)
            return nullptr;
    }
    errno = EEXIST;
    return nullptr;
}

/// @brief Generate a unique temporary filename from `template_str`.
/// @param template_str Mutable path template ending in `"XXXXXX"`.
/// @return `template_str` pointer.
extern "C" char* mktemp(char* template_str)
{
    if (!fillTempTemplate(template_str) && template_str != nullptr) {
        errno = EINVAL;
        template_str[0] = '\0';
    }
    return template_str;
}

/// @brief Atomically duplicate `oldfd` onto `newfd` with `O_CLOEXEC`/`O_CLOFORK` flags.
/// @param oldfd Source open file descriptor.
/// @param newfd Target file descriptor (must differ from `oldfd`).
/// @param flags Combination of `O_CLOEXEC` and `O_CLOFORK`.
/// @return `newfd` on success, or `-1` with `errno` set.
extern "C" int dup3(int oldfd, int newfd, int flags)
{
    if (oldfd == newfd || (flags & ~(O_CLOEXEC | O_CLOFORK)) != 0) {
        errno = EINVAL;
        return -1;
    }
    const int rc = dup2(oldfd, newfd);
    if (rc < 0)
        return -1;
    int fdFlags = 0;
    if ((flags & O_CLOEXEC) != 0)
        fdFlags |= FD_CLOEXEC;
    if ((flags & O_CLOFORK) != 0)
        fdFlags |= FD_CLOFORK;
    if (fdFlags != 0)
        (void)fcntl(rc, F_SETFD, fdFlags);
    return rc;
}

/// @brief Close `fd` with `POSIX.1-2024` restart semantics.
/// @param fd Open file descriptor to close.
/// @param flag `0` or `POSIX_CLOSE_RESTART`.
/// @return Zero on success, or `-1` with `errno` set.
extern "C" int posix_close(int fd, int flag)
{
    (void)flag;
    return close(fd);
}

/// @brief Create a unique temporary file with open flags `flags`.
/// @param tmpl Mutable path template ending in `"XXXXXX"`.
/// @param flags Extra open flags (`O_CLOEXEC`, `O_CLOFORK`, `O_APPEND`).
/// @return Open file descriptor, or `-1` on failure.
extern "C" int mkostemp(char* tmpl, int flags)
{
    size_t len = 0U;
    if (!validateTempTemplate(tmpl, len)) {
        errno = EINVAL;
        return -1;
    }
    for (int attempt = 0; attempt < 64; ++attempt) {
        fillRandomTempSuffix(tmpl, len);
        const int fd = open(tmpl, O_RDWR | O_CREAT | O_EXCL | flags, 0600);
        if (fd >= 0)
            return fd;
        if (errno != EEXIST)
            return -1;
    }
    errno = EEXIST;
    return -1;
}

/// @brief Read raw directory entries from open directory descriptor `fildes`.
/// @param fildes Open directory file descriptor.
/// @param buf Destination buffer receiving `posix_dent` records.
/// @param nbyte Destination buffer size in bytes.
/// @param flags Reserved flags (`0`).
/// @return Bytes stored, `0` at end, or `-1` with `errno` set.
extern "C" ssize_t posix_getdents(int fildes, void* buf, size_t nbyte, int flags)
{
    if (fildes < 0 || buf == nullptr || flags != 0) {
        errno = EINVAL;
        return -1;
    }
    if (nbyte < sizeof(struct posix_dent)) {
        errno = EINVAL;
        return -1;
    }
    DIR* dirp = fdopendir(fildes);
    if (dirp == nullptr)
        return -1;
    struct dirent* ent = readdir(dirp);
    if (ent == nullptr)
        return 0;
    auto* out = static_cast<struct posix_dent*>(buf);
    out->d_ino = ent->d_ino;
    out->d_reclen = static_cast<unsigned short>(sizeof(struct posix_dent));
    out->d_type = ent->d_type;
    for (size_t i = 0U; i < sizeof(out->d_name); ++i)
        out->d_name[i] = ent->d_name[i];
    return static_cast<ssize_t>(sizeof(struct posix_dent));
}

/// @brief Send device control command `dcmd` to open descriptor `fildes`.
/// @param fildes Open device file descriptor.
/// @param dcmd Device-specific command identifier.
/// @param dev_data_ptr Optional input/output data buffer.
/// @param nbyte Byte size of `dev_data_ptr`.
/// @param dev_info_ptr Optional output receiving device status info.
/// @return Zero on success, or positive `errno`.
extern "C" int posix_devctl(int fildes, int dcmd, void* dev_data_ptr, size_t nbyte,
    int* dev_info_ptr)
{
    (void)dev_data_ptr;
    (void)nbyte;
    if (fildes < 0)
        return EBADF;
    if (dev_info_ptr != nullptr)
        *dev_info_ptr = 0;
    (void)dcmd;
    return ENOTTY;
}

/// @brief Wait for events on `fds` with nanosecond timeout and signal mask.
/// @param fds Array of `pollfd` entries.
/// @param nfds Number of entries in `fds`.
/// @param timeout_ts Optional timeout specification, or `NULL`.
/// @param sigmask Optional temporary signal mask, or `NULL`.
/// @return Number of ready descriptors, `0` on timeout, or `-1`.
extern "C" int ppoll(struct pollfd* fds, nfds_t nfds, const struct timespec* timeout_ts,
    const sigset_t* sigmask)
{
    int timeoutMs = -1;
    if (timeout_ts != nullptr) {
        if (timeout_ts->tv_sec < 0 || timeout_ts->tv_nsec < 0
            || timeout_ts->tv_nsec >= 1000000000L) {
            errno = EINVAL;
            return -1;
        }
        const int64_t ms = static_cast<int64_t>(timeout_ts->tv_sec) * 1000LL
            + static_cast<int64_t>(timeout_ts->tv_nsec) / 1000000LL;
        timeoutMs = ms > 0x7FFFFFFFLL ? 0x7FFFFFFF : static_cast<int>(ms);
    }
    sigset_t oldMask { };
    const bool swapMask = sigmask != nullptr;
    if (swapMask && sigprocmask(SIG_SETMASK, sigmask, &oldMask) != 0)
        return -1;
    const int rc = poll(fds, nfds, timeoutMs);
    if (swapMask) {
        const int savedErrno = errno;
        (void)sigprocmask(SIG_SETMASK, &oldMask, nullptr);
        errno = savedErrno;
    }
    return rc;
}
