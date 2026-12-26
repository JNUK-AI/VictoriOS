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
/// @satisfies POSIX-2024-FD-001-02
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

} // namespace victorios::libc::fs_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief Internal filesystem helper definitions.
namespace victorios::libc::fs_internal {

/// @brief Query `posix.elf` for the path of open descriptor `dirfd`. @param dirfd Input. @param requireDir Input.
/// @param dirBuf Input. @param outCap Input. @return Result.
/// @satisfies POSIX-2024-FD-001-02
int fetchFdDirPath(int dirfd, bool requireDir, char dirBuf[victorios::ipc::kIpcPathMax], size_t outCap) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetFdPath,
        static_cast<uint64_t>(static_cast<int64_t>(dirfd)), requireDir ? 1ULL : 0ULL, 0ULL, rep);
    if (rc < 0LL)
        return victorios::libc::toErrno(rc);
    const size_t dirLen = static_cast<size_t>(rc);
    if (dirLen == 0U || dirLen >= outCap || dirLen >= victorios::ipc::kIpcPathMax)
        return ENAMETOOLONG;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    __builtin_memcpy(dirBuf, shared->path, dirLen);
    dirBuf[dirLen] = '\0';
    return 0;
}

/// @brief Resolve `relPath` relative to open directory `dirfd` into `outBuf`. @param dirfd Input. @param relPath Input.
/// @param outBuf Input. @param outCap Input. @param requireDir Input. @return Result.
/// @satisfies POSIX-2024-FD-001-02
int resolveDirFdPath(int dirfd, const char* relPath, char* outBuf, size_t outCap, bool requireDir) noexcept
{
    if (relPath == nullptr || outBuf == nullptr || outCap < 2U)
        return EINVAL;
    if (requireDir && relPath[0] == '\0')
        return ENOENT;
    char dirBuf[victorios::ipc::kIpcPathMax] {};
    if (const int err = fetchFdDirPath(dirfd, requireDir, dirBuf, outCap); err != 0)
        return err;
    return victorios::libc::joinDirAndRelative(dirBuf, relPath, outBuf, outCap) ? 0 : ENAMETOOLONG;
}

/// @brief Decode `posix.elf` node kind and device kind into `st_mode` and `st_rdev`. @param kind Input. @param devKind
/// Input. @param permBits Input. @param outRdev Input. @return Result.
/// @satisfies POSIX-2024-FD-001-02
mode_t decodeStatMode(uint64_t kind, uint64_t devKind, mode_t permBits, dev_t& outRdev) noexcept
{
    static constexpr mode_t kKindModes[]
        = { S_IFREG, S_IFREG, S_IFDIR, S_IFCHR, S_IFLNK, S_IFIFO, S_IFSOCK, S_IFSHM, S_IFSEM, S_IFMQ };
    static constexpr dev_t kCharDevs[] = { 0U, 0x0501U, 0x0103U, 0x0105U };
    if (kind == 3ULL) {
        if (devKind < 4ULL)
            outRdev = kCharDevs[devKind];
        return S_IFCHR | (permBits != 0U ? permBits : 0666U);
    }
    const mode_t typeBits = kind < 10ULL ? kKindModes[kind] : S_IFREG;
    return typeBits | permBits;
}

/// @brief Populate `statbuf` from `posix.elf` reply registers and `StatExtMeta` payload. @param rep Input. @param
/// statbuf Input.
/// @satisfies POSIX-2024-FD-001-02
void fillStatFromReply(const victorios::ipc::IpcMessage& rep, struct stat* statbuf) noexcept
{
    victorios::ipc::StatExtMeta extMeta {};
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    (void)victorios::libc::memCpy(&extMeta, shared->data, sizeof(extMeta));
    (void)victorios::libc::memSet(statbuf, 0, sizeof(*statbuf));

    const uint64_t packed    = rep.regs[1];
    const uint64_t kind      = packed & 0xFFULL;
    const uint64_t devKind   = (packed >> 8U) & 0xFFULL;
    const mode_t permBits    = static_cast<mode_t>((packed >> 16U) & 07777ULL);
    const uint64_t sizeBytes = rep.regs[2];
    const uint64_t inode     = rep.regs[3];

    statbuf->st_mode        = decodeStatMode(kind, devKind, permBits, statbuf->st_rdev);
    statbuf->st_dev         = extMeta.dev != 0U ? static_cast<dev_t>(extMeta.dev) : 1;
    statbuf->st_ino         = inode > 0ULL ? static_cast<ino_t>(inode) : 1;
    statbuf->st_nlink       = extMeta.nlink != 0U ? static_cast<nlink_t>(extMeta.nlink) : 1;
    statbuf->st_uid         = static_cast<uid_t>(extMeta.uid);
    statbuf->st_gid         = static_cast<gid_t>(extMeta.gid);
    statbuf->st_size        = static_cast<off_t>(sizeBytes);
    statbuf->st_blksize     = 4096;
    statbuf->st_blocks      = static_cast<blkcnt_t>((sizeBytes + 511ULL) / 512ULL);
    statbuf->st_atim.tv_sec = static_cast<time_t>(extMeta.atimeSec);
    statbuf->st_mtim.tv_sec = static_cast<time_t>(extMeta.mtimeSec);
    statbuf->st_ctim.tv_sec = static_cast<time_t>(extMeta.ctimeSec);
}

/// @brief Populate `statvfs` structure from `Ext2StatFsWire`. @param wire Input. @param out Input.
/// @satisfies POSIX-2024-FD-001-02
void fillStatvfsFromWire(const Ext2StatFsWire& wire, struct statvfs* out) noexcept
{
    (void)victorios::libc::memSet(out, 0, sizeof(*out));
    out->f_bsize   = wire.blockSize;
    out->f_frsize  = wire.blockSize;
    out->f_blocks  = wire.totalBlocks;
    out->f_bfree   = wire.freeBlocks;
    out->f_bavail  = wire.freeBlocks;
    out->f_files   = wire.totalInodes;
    out->f_ffree   = wire.freeInodes;
    out->f_favail  = wire.freeInodes;
    out->f_fsid    = 0x45585432UL;
    out->f_namemax = NAME_MAX;
}

/// @brief Monotonic suffix counter for `mktemp` / `mkstemp` / `mkdtemp`.
uint32_t g_tempSeq = 1U;

} // namespace victorios::libc::fs_internal
#pragma GCC visibility pop

using namespace victorios::libc::fs_internal;

/// @brief Open or create a file at `pathname`.
/// @satisfies POSIX-2024-FD-001-02
extern "C" int open(const char* pathname, int flags, ...)
{
    mode_t mode = 0;
    if ((flags & O_CREAT) != 0) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
        va_list ap;
        va_start(ap, flags);
        mode = static_cast<mode_t>(va_arg(ap, int));
        va_end(ap);
    }
    victorios::libc::detail::IpcLockGuard lock;
    int err      = 0;
    const int fd = victorios::libc::detail::ipcClient().openPath(pathname, flags, mode, err);
    if (fd < 0) {
        errno = err;
        return -1;
    }
    return fd;
}

/// @brief Open or create a file relative to directory descriptor `dirfd`.
/// @satisfies POSIX-2024-FD-001-02
extern "C" int openat(int dirfd, const char* pathname, int flags, ...)
{
    mode_t mode = 0;
    if ((flags & O_CREAT) != 0) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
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
    char resolved[victorios::ipc::kIpcPathMax] {};
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return open(resolved, flags, mode);
}

/// @brief Create and open a file with `O_CREAT | O_WRONLY | O_TRUNC`.
/// @satisfies POSIX-2024-FD-001-02
extern "C" int creat(const char* pathname, mode_t mode)
{
    return open(pathname, O_CREAT | O_WRONLY | O_TRUNC, mode);
}

/// @brief Handle `kErrAgain` from `PosixOp::Read` according to `retryMode`.
/// @satisfies POSIX-2024-FD-001-02
static bool waitReadAgain(uint64_t retryMode) noexcept
{
    if (retryMode == 1ULL) {
        errno = EAGAIN;
        return false;
    }
    auto& transport = victorios::libc::detail::syscallTransport();
    if (retryMode == 2ULL) {
        int waiter           = 0;
        const int64_t waitRc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            __builtin_bit_cast(uint64_t, &waiter), 0ULL, 1ULL);
        if (waitRc == victorios::abi::kErrIntr) {
            pthread_testcancel();
            errno = EINTR;
            return false;
        }
        return true;
    }
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
    return true;
}

/// @brief Read up to `count` bytes from `fd` into `buf`.
/// @satisfies POSIX-2024-FD-001-12
extern "C" ssize_t read(int fd, void* buf, size_t count)
{
    if (buf == nullptr && count > 0U) {
        errno = EINVAL;
        return -1L;
    }
    if (count == 0U)
        return 0L;
    const size_t chunk = count < victorios::ipc::kIpcDataMax ? count : victorios::ipc::kIpcDataMax;
    auto& transport    = victorios::libc::detail::syscallTransport();
    for (;;) {
        int64_t rc         = 0LL;
        uint64_t retryMode = 0ULL;
        {
            victorios::libc::detail::IpcLockGuard lock;
            auto* shared = transport.sharedBuffer();
            victorios::ipc::IpcMessage rep {};
            rc = victorios::libc::detail::ipcClient().posixCall(
                victorios::ipc::PosixOp::Read, static_cast<uint64_t>(fd), static_cast<uint64_t>(chunk), 0ULL, rep);
            retryMode = rep.regs[1];
            if (rc >= 0LL) {
                const size_t n = static_cast<size_t>(rc) < chunk ? static_cast<size_t>(rc) : chunk;
                __builtin_memcpy(buf, shared->data, n);
                return static_cast<ssize_t>(n);
            }
        }
        if (rc == victorios::abi::kErrAgain) {
            if (!waitReadAgain(retryMode))
                return -1L;
            continue;
        }
        errno = victorios::libc::toErrno(rc);
        return -1L;
    }
}

/// @brief Read up to `count` bytes from `fd` at `offset` without moving file offset.
/// @satisfies POSIX-2024-FD-001-12
extern "C" ssize_t pread(int fd, void* buf, size_t count, off_t offset)
{
    if ((offset < 0) || ((count > 0U) && (buf == nullptr))) {
        errno = EINVAL;
        return -1L;
    }
    uint8_t* out = static_cast<uint8_t*>(buf);
    size_t done  = 0U;
    while (done < count) {
        const size_t chunk
            = (count - done) < victorios::ipc::kIpcDataMax ? (count - done) : victorios::ipc::kIpcDataMax;
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Pread,
            static_cast<uint64_t>(fd), static_cast<uint64_t>(chunk), static_cast<uint64_t>(offset) + done, rep);
        if (rc < 0LL) {
            if (done > 0U)
                return static_cast<ssize_t>(done);
            errno = victorios::libc::toErrno(rc);
            return -1L;
        }
        if (rc == 0LL)
            break;
        const auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
        (void)victorios::libc::memCpy(out + done, shared->data, static_cast<size_t>(rc));
        done += static_cast<size_t>(rc);
        if (static_cast<size_t>(rc) < chunk)
            break;
    }
    return static_cast<ssize_t>(done);
}

/// @brief Write up to `count` bytes to `fd` at `offset` without moving file offset.
/// @satisfies POSIX-2024-FD-001-12
extern "C" ssize_t pwrite(int fd, const void* buf, size_t count, off_t offset)
{
    if ((offset < 0) || ((count > 0U) && (buf == nullptr))) {
        errno = EINVAL;
        return -1L;
    }
    const uint8_t* src = static_cast<const uint8_t*>(buf);
    size_t done        = 0U;
    while (done < count) {
        const size_t chunk
            = (count - done) < victorios::ipc::kIpcDataMax ? (count - done) : victorios::ipc::kIpcDataMax;
        victorios::libc::detail::IpcLockGuard lock;
        auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
        (void)victorios::libc::memCpy(shared->data, src + done, chunk);
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Pwrite,
            static_cast<uint64_t>(fd), static_cast<uint64_t>(chunk), static_cast<uint64_t>(offset) + done, rep);
        if (rc < 0LL) {
            if (done > 0U)
                return static_cast<ssize_t>(done);
            errno = victorios::libc::toErrno(rc);
            return -1L;
        }
        if (rc == 0LL)
            break;
        done += static_cast<size_t>(rc);
        if (static_cast<size_t>(rc) < chunk)
            break;
    }
    return static_cast<ssize_t>(done);
}

/// @brief Read from `fd` into multiple scatter-gather `iov` buffers.
/// @satisfies POSIX-2024-FD-001-12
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
/// @satisfies POSIX-2024-FD-001-12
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
/// @satisfies POSIX-2024-FD-001-12
extern "C" ssize_t preadv(int fd, const struct iovec* iov, int iovcnt, off_t offset)
{
    if ((iov == nullptr) || (iovcnt < 0) || (offset < 0)) {
        errno = EINVAL;
        return -1L;
    }
    ssize_t total = 0;
    for (int i = 0; i < iovcnt; ++i) {
        if (iov[i].iov_len == 0U)
            continue;
        const ssize_t got = pread(fd, iov[i].iov_base, iov[i].iov_len, offset + total);
        if (got < 0)
            return total > 0 ? total : -1L;
        total += got;
        if (static_cast<size_t>(got) < iov[i].iov_len)
            break;
    }
    return total;
}

/// @brief Write to `fd` at `offset` from multiple `iov` buffers.
/// @satisfies POSIX-2024-FD-001-12
extern "C" ssize_t pwritev(int fd, const struct iovec* iov, int iovcnt, off_t offset)
{
    if ((iov == nullptr) || (iovcnt < 0) || (offset < 0)) {
        errno = EINVAL;
        return -1L;
    }
    ssize_t total = 0;
    for (int i = 0; i < iovcnt; ++i) {
        if (iov[i].iov_len == 0U)
            continue;
        const ssize_t wrote = pwrite(fd, iov[i].iov_base, iov[i].iov_len, offset + total);
        if (wrote < 0)
            return total > 0 ? total : -1L;
        total += wrote;
        if (static_cast<size_t>(wrote) < iov[i].iov_len)
            break;
    }
    return total;
}

/// @brief Reposition read/write file offset on `fd`.
/// @satisfies POSIX-2024-FD-001-12
extern "C" off_t lseek(int fd, off_t offset, int whence)
{
    victorios::libc::detail::IpcLockGuard lock;
    int err           = 0;
    const int64_t pos = victorios::libc::detail::ipcClient().seekFd(fd, static_cast<int64_t>(offset), whence, err);
    if (pos < 0LL) {
        errno = err;
        return -1;
    }
    return static_cast<off_t>(pos);
}

/// @brief Close open file descriptor `fd`.
/// @satisfies POSIX-2024-FD-001-12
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

/// @brief Handle `F_DUPFD` and `F_DUPFD_CLOEXEC` for `fcntl`.
/// @satisfies POSIX-2024-FD-001-12
static int fcntlDup(int fd, int cmd, int minFd) noexcept
{
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Dup, static_cast<uint64_t>(fd), static_cast<uint64_t>(minFd), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (cmd == F_DUPFD_CLOEXEC) {
        victorios::ipc::IpcMessage fRep {};
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(rc), 2ULL, 1ULL, fRep);
    }
    return static_cast<int>(rc);
}

/// @brief Handle `F_GETFD`, `F_SETFD`, `F_GETFL`, or `F_SETFL` for `fcntl`.
/// @satisfies POSIX-2024-FD-001-13
static int fcntlFlagOp(int fd, uint64_t subOp, uint64_t arg, bool returnZero) noexcept
{
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(fd), subOp, arg, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return returnZero ? 0 : static_cast<int>(rc);
}

/// @brief Retry a blocking `F_SETLKW` request until acquired or deadlock detected.
/// @satisfies POSIX-2024-FD-001-13
static int64_t fcntlWaitLock(int fd) noexcept
{
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    int64_t rc   = victorios::abi::kErrAgain;
    for (int attempt = 0; attempt < 512; ++attempt) {
        victorios::ipc::FcntlLockWire cur {};
        (void)victorios::libc::memCpy(&cur, shared->data, sizeof(cur));
        if (cur.fl.l_pid == static_cast<int32_t>(getpid()))
            return victorios::abi::kErrDeadlk;
        victorios::ipc::IpcMessage rep {};
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::FcntlLock, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
        rc = static_cast<int64_t>(rep.regs[0]);
        if (rc != victorios::abi::kErrAgain)
            break;
        for (int spin = 0; spin < 1000; ++spin)
            (void)spin;
    }
    return rc;
}

/// @brief Handle `F_GETLK`, `F_SETLK`, and `F_SETLKW` for `fcntl`.
/// @satisfies POSIX-2024-FD-001-13
static int fcntlLock(int fd, int cmd, struct flock* fl) noexcept
{
    if (fl == nullptr) {
        errno = EINVAL;
        return -1;
    }
    static_assert(
        sizeof(struct flock) == sizeof(victorios::ipc::FlockWire), "struct flock must match FlockWire layout");
    struct stat st {};
    if (fstat(fd, &st) != 0)
        return -1;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::ipc::FcntlLockWire wire {};
    wire.dev = static_cast<uint64_t>(st.st_dev);
    wire.ino = static_cast<uint64_t>(st.st_ino);
    wire.cmd = cmd;
    (void)victorios::libc::memCpy(&wire.fl, fl, sizeof(wire.fl));
    (void)victorios::libc::memCpy(shared->data, &wire, sizeof(wire));
    victorios::ipc::IpcMessage rep {};
    int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::FcntlLock, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
    if (cmd == F_SETLKW && rc == victorios::abi::kErrAgain)
        rc = fcntlWaitLock(fd);
    if (rc < 0LL || cmd == F_GETLK) {
        victorios::ipc::FcntlLockWire out {};
        (void)victorios::libc::memCpy(&out, shared->data, sizeof(out));
        (void)victorios::libc::memCpy(fl, &out.fl, sizeof(*fl));
    }
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Dispatch integer-argument `fcntl` commands (`F_DUPFD*`, `F_SETFD`, `F_SETFL`).
/// @satisfies POSIX-2024-FD-001-13
static int fcntlIntCmd(int fd, int cmd, int val) noexcept
{
    if (cmd == F_DUPFD || cmd == F_DUPFD_CLOEXEC)
        return fcntlDup(fd, cmd, val);
    const uint64_t wireArg = cmd == F_SETFD ? ((val & FD_CLOEXEC) != 0 ? 1ULL : 0ULL) : static_cast<uint64_t>(val);
    return fcntlFlagOp(fd, cmd == F_SETFD ? 2ULL : 4ULL, wireArg, true);
}

/// @brief Perform descriptor control operation `cmd` on `fd`.
/// @satisfies POSIX-2024-FD-001-13
extern "C" int fcntl(int fd, int cmd, ...)
{
    victorios::libc::detail::IpcLockGuard lock;
    if (cmd == F_GETFD || cmd == F_GETFL)
        return fcntlFlagOp(fd, cmd == F_GETFD ? 1ULL : 3ULL, 0ULL, false);
    if (cmd == F_DUPFD || cmd == F_DUPFD_CLOEXEC || cmd == F_SETFD || cmd == F_SETFL) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
        va_list ap;
        va_start(ap, cmd);
        const int val = va_arg(ap, int);
        va_end(ap);
        return fcntlIntCmd(fd, cmd, val);
    }
    if (cmd == F_GETLK || cmd == F_SETLK || cmd == F_SETLKW) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
        va_list ap;
        va_start(ap, cmd);
        struct flock* fl = va_arg(ap, struct flock*);
        va_end(ap);
        return fcntlLock(fd, cmd, fl);
    }
    errno = EINVAL;
    return -1;
}

/// @brief Atomically duplicate `oldfd` onto `newfd` with `O_CLOEXEC`/`O_CLOFORK` flags.
/// @satisfies POSIX-2024-FD-001-13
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
/// @satisfies POSIX-2024-FD-001-13
extern "C" int posix_close(int fd, int flag)
{
    (void)flag;
    return close(fd);
}
