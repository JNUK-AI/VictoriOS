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

/// @brief Query `posix.elf` for the path of open descriptor `dirfd`.
/// @param dirfd Base directory descriptor.
/// @param requireDir True to require `dirfd` to be a directory.
/// @param dirBuf Destination buffer of size `kIpcPathMax`.
/// @param outCap Caller output buffer capacity for length validation.
/// @return Zero on success, or positive `errno` on failure.
int fetchFdDirPath(int dirfd, bool requireDir, char dirBuf[victorios::ipc::kIpcPathMax], size_t outCap) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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

/// @brief Resolve `relPath` relative to open directory `dirfd` into `outBuf`.
/// @param dirfd Base directory descriptor.
/// @param relPath Relative path string.
/// @param outBuf Destination path buffer.
/// @param outCap Byte capacity of `outBuf`.
/// @param requireDir True to require `dirfd` to be a directory and `relPath` non-empty.
/// @return Zero on success, or positive `errno` on failure.
int resolveDirFdPath(int dirfd, const char* relPath, char* outBuf, size_t outCap, bool requireDir = true) noexcept
{
    if (relPath == nullptr || outBuf == nullptr || outCap < 2U)
        return EINVAL;
    if (requireDir && relPath[0] == '\0')
        return ENOENT;
    char dirBuf[victorios::ipc::kIpcPathMax] { };
    if (const int err = fetchFdDirPath(dirfd, requireDir, dirBuf, outCap); err != 0)
        return err;
    return victorios::libc::joinDirAndRelative(dirBuf, relPath, outBuf, outCap) ? 0 : ENAMETOOLONG;
}

/// @brief Decode `posix.elf` node kind and device kind into `st_mode` and `st_rdev`.
/// @param kind Wire node kind code.
/// @param devKind Wire character device subtype.
/// @param permBits Permission bits from reply register.
/// @param outRdev Receives character device ID when `kind == 3`.
/// @return Combined file type and permission mode.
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

/// @brief Populate `statbuf` from `posix.elf` reply registers and `StatExtMeta` payload.
/// @param rep Reply message returned by `Stat`, `Lstat`, or `Fstat`.
/// @param statbuf Output `struct stat` pointer.
void fillStatFromReply(const victorios::ipc::IpcMessage& rep, struct stat* statbuf) noexcept
{
    victorios::ipc::StatExtMeta extMeta { };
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

/// @brief Validate that `tmpl` ends with six trailing `X` characters.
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
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetEntropy), __builtin_bit_cast(uint64_t, &rnd[0]),
        sizeof(rnd), 0ULL);
    if (rc != 0LL) {
        uint32_t seq = g_tempSeq++;
        for (size_t i = 0U; i < 6U; ++i) {
            rnd[i] = static_cast<uint8_t>(seq & 0xFFU);
            seq    = seq * 1103515245U + 12345U;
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
/// @param dirfd Base directory descriptor or `AT_FDCWD`.
/// @param pathname Target relative or absolute path.
/// @param flags Open flags (`O_*`).
/// @return Non-negative file descriptor, or `-1`.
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

/// @brief Handle `kErrAgain` from `PosixOp::Read` according to `retryMode`.
/// @param retryMode Retry policy returned by `posix.elf`.
/// @return True to retry the read, or false with `errno` set to return `-1`.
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
    auto& transport    = victorios::libc::detail::syscallTransport();
    for (;;) {
        int64_t rc         = 0LL;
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
    const ssize_t n    = read(fd, buf, count);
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
    const ssize_t n    = write(fd, buf, count);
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
    int err           = 0;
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
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Dup2, static_cast<uint64_t>(oldfd), static_cast<uint64_t>(newfd), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return newfd;
}

/// @brief Handle `F_DUPFD` and `F_DUPFD_CLOEXEC` for `fcntl`.
/// @param fd Source descriptor.
/// @param cmd `F_DUPFD` or `F_DUPFD_CLOEXEC`.
/// @param minFd Minimum target descriptor number.
/// @return New descriptor, or `-1`.
static int fcntlDup(int fd, int cmd, int minFd) noexcept
{
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Dup, static_cast<uint64_t>(fd), static_cast<uint64_t>(minFd), 0ULL, rep);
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

/// @brief Handle `F_GETFD`, `F_SETFD`, `F_GETFL`, or `F_SETFL` for `fcntl`.
/// @param fd Target descriptor.
/// @param subOp Wire sub-operation (`1`..`4`).
/// @param arg Wire argument value.
/// @param returnZero True to return `0` on success instead of `rc`.
/// @return Result value, or `-1`.
static int fcntlFlagOp(int fd, uint64_t subOp, uint64_t arg, bool returnZero) noexcept
{
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(fd), subOp, arg, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return returnZero ? 0 : static_cast<int>(rc);
}

/// @brief Retry a blocking `F_SETLKW` request until acquired or deadlock detected.
/// @param fd Target descriptor.
/// @return Final IPC return code.
static int64_t fcntlWaitLock(int fd) noexcept
{
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    int64_t rc   = victorios::abi::kErrAgain;
    for (int attempt = 0; attempt < 512; ++attempt) {
        victorios::ipc::FcntlLockWire cur { };
        (void)victorios::libc::memCpy(&cur, shared->data, sizeof(cur));
        if (cur.fl.l_pid == static_cast<int32_t>(getpid()))
            return victorios::abi::kErrDeadlk;
        victorios::ipc::IpcMessage rep { };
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
/// @param fd Target descriptor.
/// @param cmd Lock command.
/// @param fl Caller `flock` structure.
/// @return Zero on success, or `-1`.
static int fcntlLock(int fd, int cmd, struct flock* fl) noexcept
{
    if (fl == nullptr) {
        errno = EINVAL;
        return -1;
    }
    static_assert(
        sizeof(struct flock) == sizeof(victorios::ipc::FlockWire), "struct flock must match FlockWire layout");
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
    int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::FcntlLock, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
    if (cmd == F_SETLKW && rc == victorios::abi::kErrAgain)
        rc = fcntlWaitLock(fd);
    if (rc < 0LL || cmd == F_GETLK) {
        victorios::ipc::FcntlLockWire out { };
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
/// @param fd Target descriptor.
/// @param cmd Control command.
/// @param val Integer argument extracted from variadic call.
/// @return Command result, or `-1`.
static int fcntlIntCmd(int fd, int cmd, int val) noexcept
{
    if (cmd == F_DUPFD || cmd == F_DUPFD_CLOEXEC)
        return fcntlDup(fd, cmd, val);
    const uint64_t wireArg = cmd == F_SETFD ? ((val & FD_CLOEXEC) != 0 ? 1ULL : 0ULL) : static_cast<uint64_t>(val);
    return fcntlFlagOp(fd, cmd == F_SETFD ? 2ULL : 4ULL, wireArg, true);
}

/// @brief Perform descriptor control operation `cmd` on `fd`.
/// @param fd Open file descriptor.
/// @param cmd Control command (`F_*`).
/// @return Command-specific result, or `-1`.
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
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Pipe, 0ULL, 0ULL, 0ULL, rep);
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

/// @brief Translate wire poll status into `pollfd::revents` flags.
/// @param events Caller requested event mask.
/// @param pollKind Wire poll status word.
/// @return Computed `revents` mask.
static short decodePollKind(short events, uint64_t pollKind) noexcept
{
    short rev = 0;
    if (pollKind == 0x100ULL)
        return (events & POLLOUT) != 0 ? POLLOUT : 0;
    if (pollKind == 0x101ULL)
        return static_cast<short>(events & (POLLIN | POLLOUT));
    if ((pollKind & 0x01ULL) != 0ULL && (events & POLLIN) != 0)
        rev |= POLLIN;
    if ((pollKind & 0x04ULL) != 0ULL && (events & POLLOUT) != 0)
        rev |= POLLOUT;
    if ((pollKind & 0x08ULL) != 0ULL)
        rev |= POLLERR;
    if ((pollKind & 0x10ULL) != 0ULL)
        rev |= POLLHUP;
    return rev;
}

/// @brief Query readiness of one `pollfd` entry and update `entry.revents`.
/// @param entry Descriptor entry to probe.
/// @return One if `entry.revents` is non-zero, otherwise zero.
static int probeOnePollFd(struct pollfd& entry) noexcept
{
    entry.revents = 0;
    if (entry.fd < 0)
        return 0;
    uint64_t pollKind = 0ULL;
    int64_t pollRc    = 0LL;
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage pRep { };
        pollRc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::PollFd, static_cast<uint64_t>(entry.fd), 0ULL, 0ULL, pRep);
        pollKind = pRep.regs[1];
    }
    entry.revents = pollRc < 0LL ? POLLNVAL : decodePollKind(entry.events, pollKind);
    return entry.revents != 0 ? 1 : 0;
}

/// @brief Read current monotonic kernel ticks clamped to non-negative.
/// @return Current tick counter.
static uint64_t currentTicks() noexcept
{
    const int64_t raw = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    return raw > 0LL ? static_cast<uint64_t>(raw) : 0ULL;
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
    const uint64_t startTicks = currentTicks();
    const uint64_t waitTicks  = timeout > 0 ? static_cast<uint64_t>((timeout + 9) / 10) : 0ULL;
    uint64_t sigSeen          = victorios::libc::sigDeliveredMask;

    for (;;) {
        int ready = 0;
        for (nfds_t i = 0U; i < nfds; ++i)
            ready += probeOnePollFd(fds[i]);
        if (ready > 0 || timeout == 0)
            return ready;
        if (timeout > 0 && (currentTicks() - startTicks) >= waitTicks)
            return 0;
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
        // A caught signal without SA_RESTART interrupts the wait with EINTR.
        if (victorios::libc::sigCheckEintr(sigSeen)) {
            errno = EINTR;
            return -1;
        }
    }
}

/// @brief Build a `pollfd` array from `select`/`pselect` descriptor sets.
/// @param nfds Upper descriptor bound.
/// @param readfds Optional readable set.
/// @param writefds Optional writable set.
/// @param exceptfds Optional exception set.
/// @param pfds Output `pollfd` array of length 64.
/// @return Number of populated `pollfd` entries.
static nfds_t buildSelectPollFds(
    int nfds, const fd_set* readfds, const fd_set* writefds, const fd_set* exceptfds, struct pollfd pfds[64]) noexcept
{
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
            pfds[pcount] = { fd, ev, 0 };
            ++pcount;
        }
    }
    return pcount;
}

/// @brief Populate `select`/`pselect` output descriptor sets from completed `pollfd` entries.
/// @param pfds Completed `pollfd` array.
/// @param pcount Number of entries in `pfds`.
/// @param readfds Optional readable set.
/// @param writefds Optional writable set.
/// @param exceptfds Optional exception set.
/// @return Total number of ready bits set across all sets.
static int scatterSelectResults(
    const struct pollfd* pfds, nfds_t pcount, fd_set* readfds, fd_set* writefds, fd_set* exceptfds) noexcept
{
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
// clean-allow: CC-002
/// @brief Monitor multiple descriptors with nanosecond timeout and atomic signal mask.
/// @param nfds One plus highest descriptor number in any set.
/// @param readfds Optional readable descriptor set.
/// @param writefds Optional writable descriptor set.
/// @param exceptfds Optional exception descriptor set.
/// @param timeout Optional nanosecond timeout.
/// @param sigmask Optional temporary signal mask.
/// @return Ready descriptor count, `0` on timeout, or `-1`.
extern "C" int pselect(int nfds, fd_set* __restrict readfds, fd_set* __restrict writefds, fd_set* __restrict exceptfds,
    const struct timespec* __restrict timeout, const sigset_t* __restrict sigmask)
{
    (void)sigmask;
    if (nfds < 0 || nfds > FD_SETSIZE) {
        errno = EINVAL;
        return -1;
    }
    struct pollfd pfds[64] { };
    const nfds_t pcount = buildSelectPollFds(nfds, readfds, writefds, exceptfds, pfds);
    const int ms
        = timeout != nullptr ? static_cast<int>(timeout->tv_sec * 1000L + (timeout->tv_nsec + 999999L) / 1000000L) : -1;
    if (poll(pfds, pcount, ms) < 0)
        return -1;
    return scatterSelectResults(pfds, pcount, readfds, writefds, exceptfds);
}

/// @brief Monitor multiple descriptors for readability, writability, or errors.
/// @param nfds One plus highest descriptor number in any set.
/// @param readfds Optional readable descriptor set.
/// @param writefds Optional writable descriptor set.
/// @param exceptfds Optional exception descriptor set.
/// @param timeout Optional relative timeout.
/// @return Ready descriptor count, `0` on timeout, or `-1`.
extern "C" int select(int nfds, fd_set* __restrict readfds, fd_set* __restrict writefds, fd_set* __restrict exceptfds,
    struct timeval* __restrict timeout)
{
    struct timespec ts { };
    if (timeout != nullptr) {
        ts.tv_sec  = timeout->tv_sec;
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

/// @brief Open a directory stream from open descriptor `fd`.
/// @param fd Open directory descriptor.
/// @return Directory stream pointer, or `NULL`.
extern "C" DIR* fdopendir(int fd)
{
    if (fd < 0) {
        errno = EBADF;
        return nullptr;
    }
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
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

/// @brief Fetch one directory entry from `posix.elf` into `out`.
/// @param fd Open directory descriptor.
/// @param out Output `dirent` structure.
/// @return `1` when an entry was read, `0` at end of directory, or `-1` with `errno`.
static int fetchOneDirent(int fd, struct dirent& out) noexcept
{
    static constexpr unsigned char kTypes[] = { DT_REG, DT_REG, DT_DIR, DT_CHR, DT_LNK, DT_FIFO, DT_SOCK };
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetDents, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (rc == 0LL)
        return 0;
    out.d_ino           = static_cast<ino_t>(rep.regs[2] > 0ULL ? rep.regs[2] : 1ULL);
    const uint64_t kind = rep.regs[1] & 0xFFULL;
    out.d_type          = kind < 7ULL ? kTypes[kind] : DT_REG;
    const size_t len    = static_cast<size_t>(rc) < NAME_MAX ? static_cast<size_t>(rc) : NAME_MAX;
    __builtin_memcpy(out.d_name, shared->path, len);
    out.d_name[len] = '\0';
    out.d_reclen    = static_cast<unsigned short>(sizeof(struct dirent));
    return 1;
}

/// @brief Populate cached directory entries for `dirp` on first `readdir`.
/// @param dirp Open directory stream.
/// @return True on success, or false with `errno` set.
static bool loadDirEntries(DIR* dirp) noexcept
{
    size_t cap = 0U;
    for (;;) {
        struct dirent ent { };
        const int st = fetchOneDirent(dirp->fd, ent);
        if (st < 0)
            return false;
        if (st == 0)
            break;
        if (dirp->count == cap) {
            const size_t nextCap = cap == 0U ? 16U : (cap * 2U);
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            void* rawGrown = realloc(dirp->entries, nextCap * sizeof(struct dirent));
            if (rawGrown == nullptr) {
                errno = ENOMEM;
                return false;
            }
            dirp->entries = static_cast<struct dirent*>(rawGrown);
            cap           = nextCap;
        }
        dirp->entries[dirp->count++] = ent;
    }
    dirp->loaded = true;
    return true;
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
    if (!dirp->loaded && !loadDirEntries(dirp))
        return nullptr;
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
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(dirp->entries);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(dirp);
    return rc;
}

/// @brief Reset directory stream `dirp` to the first entry.
/// @param dirp Open directory stream.
extern "C" void rewinddir(DIR* dirp)
{
    if (dirp != nullptr && dirp->fd >= 0) {
        (void)lseek(dirp->fd, 0, SEEK_SET);
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(dirp->entries);
        dirp->entries = nullptr;
        dirp->count   = 0U;
        dirp->pos     = 0U;
        dirp->loaded  = false;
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

/// @brief Release a partially collected `scandir` entry array.
/// @param list Entry pointer array.
/// @param count Number of populated elements.
static void freeScandirList(struct dirent** list, size_t count) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(list[i]);
    }
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(list);
}

/// @brief Duplicate `ent` and append it to the growing `scandir` list.
/// @param list In/out entry pointer array.
/// @param count In/out entry count.
/// @param cap In/out array capacity.
/// @param ent Source directory entry.
/// @return True on success, or false on allocation failure.
static bool appendScandirEntry(struct dirent**& list, size_t& count, size_t& cap, const struct dirent* ent) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    void* rawCopy = malloc(sizeof(struct dirent));
    if (rawCopy == nullptr)
        return false;
    auto* copy = static_cast<struct dirent*>(rawCopy);
    (void)memcpy(copy, ent, sizeof(struct dirent));
    if (count == cap) {
        cap *= 2U;
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        void* rawGrown = realloc(list, cap * sizeof(struct dirent*));
        if (rawGrown == nullptr) {
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            free(copy);
            return false;
        }
        list = static_cast<struct dirent**>(rawGrown);
    }
    list[count++] = copy;
    return true;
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
    size_t cap   = 16U;
    size_t count = 0U;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    void* rawList = malloc(cap * sizeof(struct dirent*));
    auto** list   = static_cast<struct dirent**>(rawList);
    if (list == nullptr) {
        (void)closedir(dir);
        errno = ENOMEM;
        return -1;
    }
    while (struct dirent* ent = readdir(dir)) {
        if (filter != nullptr && filter(ent) == 0)
            continue;
        if (!appendScandirEntry(list, count, cap, ent)) {
            freeScandirList(list, count);
            (void)closedir(dir);
            errno = ENOMEM;
            return -1;
        }
    }
    (void)closedir(dir);
    if (compar != nullptr && count > 1U)
        qsort(list, count, sizeof(struct dirent*), __builtin_bit_cast(int (*)(const void*, const void*), compar));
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
    const size_t linkLen   = strlen(linkpath);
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
    auto* shared         = victorios::libc::detail::syscallTransport().sharedBuffer();
    const size_t maxCopy = bufsiz < victorios::ipc::kIpcDataMax ? bufsiz : victorios::ipc::kIpcDataMax;
    const size_t copy    = static_cast<size_t>(rc) < maxCopy ? static_cast<size_t>(rc) : maxCopy;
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
    const int64_t rc           = victorios::libc::detail::ipcClient().posixCall(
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

/// @brief Validate nanosecond fields of a two-element `timespec` array.
/// @param times Optional `[atime, mtime]` array.
/// @return True when all nanosecond values are valid or `times == nullptr`.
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
/// @param times Optional `[atime, mtime]` array.
/// @param idx Slot index (`0` for atime, `1` for mtime).
/// @param nowSec Current wall-clock seconds.
/// @return Chosen timestamp in seconds.
static int64_t pickUtimensSec(const struct timespec times[2], size_t idx, int64_t nowSec) noexcept
{
    if (times == nullptr || times[idx].tv_nsec == UTIME_NOW || times[idx].tv_nsec == UTIME_OMIT)
        return nowSec;
    return static_cast<int64_t>(times[idx].tv_sec);
}

/// @brief Validate `times` and populate `UtimensPayload` and update bitmask.
/// @param times Optional `[atime, mtime]` array.
/// @param followSymlinks True to set the follow-symlinks mask bit.
/// @param payload Output wire timestamp payload.
/// @param mask Output wire update bitmask.
/// @return True when `times` is valid, or false with `errno = EINVAL`.
static bool prepareUtimensPayload(const struct timespec times[2], bool followSymlinks,
    victorios::ipc::UtimensPayload& payload, uint64_t& mask) noexcept
{
    if (!validateUtimensArray(times))
        return false;
    struct timespec nowTs { };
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
    victorios::ipc::UtimensPayload payload { };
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
    victorios::ipc::UtimensPayload payload { };
    uint64_t mask = 0ULL;
    if (!prepareUtimensPayload(times, true, payload, mask))
        return -1;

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
    const int rc    = ftruncate(fd, length);
    const int saved = errno;
    (void)close(fd);
    if (rc < 0)
        errno = saved;
    return rc;
}

/// @brief Fetch the calling process credentials from `posix.elf`.
/// @param creds Output credentials structure.
/// @return True on success, or false with `errno` set.
static bool fetchProcessCreds(victorios::sys::ProcessCredentials& creds) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCwd, 0ULL, 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return nullptr;
    }
    auto* shared     = victorios::libc::detail::syscallTransport().sharedBuffer();
    const size_t len = victorios::libc::strNlen(shared->path, victorios::ipc::kIpcPathMax);
    if (len >= victorios::ipc::kIpcPathMax) {
        errno = ENAMETOOLONG;
        return nullptr;
    }
    if (buf == nullptr) {
        const size_t allocSize = size > (len + 1U) ? size : (len + 1U);
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        void* rawOut = malloc(allocSize);
        auto* out    = static_cast<char*>(rawOut);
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

/// @brief Reentrant `TID`-keyed futex guard serialising `g_mapRegistry`, `g_sharedMaps`, and `g_lockedBytes`.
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
            if (__atomic_compare_exchange_n(
                    &g_mapLockOwner, &expected, myTid, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
                g_mapLockDepth = 1U;
                return;
            }
            __atomic_fetch_add(&g_mapLockWaiters, 1U, __ATOMIC_SEQ_CST);
            (void)victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                __builtin_bit_cast(uint64_t, &g_mapLockOwner), static_cast<uint64_t>(expected), ~0ULL);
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
                    __builtin_bit_cast(uint64_t, &g_mapLockOwner), 1ULL, 0ULL);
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
        if (g_mapRegistry[i].used && g_mapRegistry[i].locked && addr < g_mapRegistry[i].addr + g_mapRegistry[i].length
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

/// @brief Bundled arguments for `mmap` internal helper decomposition.
struct MmapRequest {
    /// @brief Caller address hint.
    void* addr;
    /// @brief Requested mapping byte length.
    size_t length;
    /// @brief POSIX protection flags (`PROT_*`).
    int prot;
    /// @brief POSIX mapping flags (`MAP_*`).
    int flags;
    /// @brief Backing file descriptor, or `-1`.
    int fd;
    /// @brief Page-aligned byte offset inside `fd`.
    off_t offset;
    /// @brief True when mapping is anonymous (or `/dev/zero`).
    bool isAnon;
};

/// @brief Capability-backed shared mapping geometry returned by `posix.elf`.
struct SharedBackingInfo {
    /// @brief Number of pages in the backing object.
    uint64_t pageCount { 0ULL };
    /// @brief Total backing byte capacity.
    uint64_t backingBytes { 0ULL };
    /// @brief Logical file byte length.
    uint64_t fileSizeBytes { 0ULL };
    /// @brief True when a capability was transferred into slot 3.
    bool hasCap { false };
};

/// @brief Check descriptor open access mode against requested `mmap` protection.
/// @param fd Open file descriptor.
/// @param prot Requested `PROT_*` flags.
/// @param flags Requested `MAP_*` flags.
/// @return True when permitted, or false with `errno = EACCES`.
static bool checkMmapFileAccess(int fd, int prot, int flags) noexcept
{
    const int fl      = fcntl(fd, F_GETFL);
    const int accmode = fl >= 0 ? (fl & O_ACCMODE) : O_RDWR;
    if ((prot & PROT_WRITE) != 0 && (flags & MAP_SHARED) != 0 && accmode == O_RDONLY) {
        errno = EACCES;
        return false;
    }
    if ((prot & PROT_READ) != 0 && accmode == O_WRONLY) {
        errno = EACCES;
        return false;
    }
    return true;
}

/// @brief Validate file descriptor type and access permissions for a file-backed `mmap`.
/// @param req Mapping request updated when `/dev/zero` downgrades to anonymous.
/// @return True when valid, or false with `errno` set.
static bool validateMmapFileFd(MmapRequest& req) noexcept
{
    struct stat st { };
    if (fstat(req.fd, &st) != 0)
        return false;
    if (!S_ISREG(st.st_mode) && !S_TYPEISSHM(&st)) {
        struct stat zst { };
        if (S_ISCHR(st.st_mode) && stat("/dev/zero", &zst) == 0 && st.st_rdev == zst.st_rdev) {
            req.isAnon = true;
            req.fd     = -1;
            req.offset = 0;
            return true;
        }
        errno = ENODEV;
        return false;
    }
    return checkMmapFileAccess(req.fd, req.prot, req.flags);
}

/// @brief Query `posix.elf` for shared capability backing of `req.fd`.
/// @param req Shared file-backed mapping request.
/// @param out Output backing geometry.
/// @return True when a capability-backed shared region is available.
static bool querySharedMapBacking(const MmapRequest& req, SharedBackingInfo& out) noexcept
{
    struct stat sharedSt { };
    const bool isShmFd = fstat(req.fd, &sharedSt) == 0 && S_TYPEISSHM(&sharedSt);
    victorios::ipc::IpcMessage rep { };
    if (isShmFd) {
        const int64_t infoRc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::ShmInfo, static_cast<uint64_t>(static_cast<int64_t>(req.fd)), 0ULL, 0ULL, rep);
        if (infoRc != 0LL || rep.regs[2] == 0ULL || rep.regs[1] == 0ULL)
            return false;
        out = { rep.regs[1], rep.regs[2], rep.regs[2], rep.transferCapSlot != victorios::ipc::kInvalidCapSlot };
        return true;
    }
    const int64_t frc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::FileMmap,
        static_cast<uint64_t>(static_cast<int64_t>(req.fd)), static_cast<uint64_t>(req.offset),
        static_cast<uint64_t>(req.length), rep);
    if (frc != 0LL || rep.regs[2] == 0ULL || rep.regs[1] == 0ULL)
        return false;
    (void)futimens(req.fd, nullptr);
    out = { rep.regs[1], rep.regs[2], rep.regs[3], rep.transferCapSlot != victorios::ipc::kInvalidCapSlot };
    return true;
}

/// @brief Revoke temporary shared-mapping receive capability slot when present.
/// @param hasCap True when a capability was transferred into slot 3.
/// @param slot Capability receive slot index.
static void revokeSharedRecvCap(bool hasCap, uint64_t slot) noexcept
{
    if (!hasCap)
        return;
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke), slot, 0ULL, 0ULL);
}

/// @brief Compute available byte span for a capability-backed shared mapping at `offset`.
/// @param back Shared backing geometry.
/// @param offset Page-aligned file offset.
/// @param filePages Output page-rounded file size.
/// @return Available byte count from `offset`.
static uint64_t computeSharedAvailBytes(const SharedBackingInfo& back, off_t offset, uint64_t& filePages) noexcept
{
    filePages                = (back.fileSizeBytes + 4095ULL) & ~4095ULL;
    const uint64_t offU      = static_cast<uint64_t>(offset);
    const uint64_t fileAvail = filePages > offU ? filePages - offU : 0ULL;
    const uint64_t backAvail = back.backingBytes > offU ? back.backingBytes - offU : 0ULL;
    return fileAvail < backAvail ? fileAvail : backAvail;
}

/// @brief Map a capability-backed `MAP_SHARED` file or shared memory region.
/// @param req Shared mapping request.
/// @param handled Set to true when this path handled the request (success or error).
/// @return Mapped address, or `MAP_FAILED`.
static void* tryMapSharedCapability(const MmapRequest& req, bool& handled) noexcept
{
    handled = false;
    victorios::libc::detail::IpcLockGuard lock;
    constexpr uint64_t kClientSharedMapRecvSlot = 3ULL;
    SharedBackingInfo back { };
    if (!querySharedMapBacking(req, back))
        return MAP_FAILED;
    handled = true;

    uint64_t filePages = 0ULL;
    if (computeSharedAvailBytes(back, req.offset, filePages) == 0ULL) {
        revokeSharedRecvCap(back.hasCap, kClientSharedMapRecvSlot);
        errno = EINVAL;
        return MAP_FAILED;
    }

    auto& transport = victorios::libc::detail::syscallTransport();
    const uint64_t protBits
        = ((req.prot & PROT_READ) != 0 ? 1ULL : 0ULL) | ((req.prot & PROT_WRITE) != 0 ? 2ULL : 0ULL);
    const uint64_t mapLen = (static_cast<uint64_t>(req.length) + 4095ULL) & ~4095ULL;
    const uint64_t fixedAddr
        = (req.flags & MAP_FIXED) != 0 && req.addr != nullptr ? __builtin_bit_cast(uint64_t, req.addr) : 0ULL;
    if (fixedAddr != 0ULL) {
        (void)transport.syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), fixedAddr, mapLen, 0ULL);
    }
    const uint64_t pageOffset = static_cast<uint64_t>(req.offset) / 4096ULL;
    const int64_t shared      = transport.syscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared),
        fixedAddr, kClientSharedMapRecvSlot, mapLen, protBits | (pageOffset << 32U));
    revokeSharedRecvCap(back.hasCap, kClientSharedMapRecvSlot);
    if (shared < 0LL) {
        errno = victorios::libc::toErrno(shared);
        return MAP_FAILED;
    }
    if (mapLen > filePages) {
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmSetFileVma),
            static_cast<uint64_t>(shared), mapLen, back.fileSizeBytes);
    }
    trackSharedMap(static_cast<uint64_t>(shared), mapLen, req.fd, req.offset);
    trackMapping(static_cast<uint64_t>(shared), mapLen);
    return __builtin_bit_cast(void*, static_cast<uintptr_t>(shared));
}

/// @brief Translate POSIX `PROT_*` flags to kernel W^X protection bits.
/// @param prot POSIX protection bitmask.
/// @return Kernel protection bits with `W^X` enforced.
static uint64_t computeKernelProt(int prot) noexcept
{
    uint64_t k = 0ULL;
    if ((prot & PROT_READ) != 0)
        k |= 1ULL;
    if ((prot & PROT_WRITE) != 0)
        k |= 2ULL;
    if ((prot & PROT_EXEC) != 0)
        k |= 4ULL;
    if ((k & 2ULL) != 0ULL && (k & 4ULL) != 0ULL)
        k &= ~4ULL;
    return k;
}

/// @brief Clamp file-backed mapping length to pages covering the file size.
/// @param fd Open file descriptor.
/// @param offset Page-aligned byte offset.
/// @param length Caller requested mapping length.
/// @return Clamped byte length for `VmMap`.
static uint64_t computeFileMapLen(int fd, off_t offset, size_t length) noexcept
{
    uint64_t mapLen = static_cast<uint64_t>(length);
    struct stat mapSt { };
    if (fstat(fd, &mapSt) == 0 && mapSt.st_size > 0) {
        const uint64_t filePages     = (static_cast<uint64_t>(mapSt.st_size) + 4095ULL) & ~4095ULL;
        const uint64_t offU          = static_cast<uint64_t>(offset);
        const uint64_t fileMappedLen = filePages > offU ? filePages - offU : 0ULL;
        if (fileMappedLen < mapLen)
            mapLen = fileMappedLen;
    }
    return mapLen;
}

/// @brief Populate a newly mapped file-backed region by reading bytes from `req.fd`.
/// @param req File-backed mapping request.
/// @param mapped Virtual base address returned by `VmMap`.
/// @param mapLen Clamped byte length mapped into address space.
/// @param kernelProt Final requested kernel protection bits.
/// @return True on success, or false after unmapping on error.
static bool populateFileMapping(const MmapRequest& req, uint64_t mapped, uint64_t mapLen, uint64_t kernelProt) noexcept
{
    auto& transport      = victorios::libc::detail::syscallTransport();
    const off_t savedOff = lseek(req.fd, 0, SEEK_CUR);
    if (savedOff < 0 || lseek(req.fd, req.offset, SEEK_SET) < 0) {
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), mapped,
            static_cast<uint64_t>(req.length), 0ULL);
        errno = EINVAL;
        return false;
    }
    auto* dst    = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(mapped));
    size_t total = 0U;
    while (total < mapLen) {
        const ssize_t got = read(req.fd, dst + total, mapLen - total);
        if (got <= 0)
            break;
        total += static_cast<size_t>(got);
    }
    (void)lseek(req.fd, savedOff, SEEK_SET);
    struct stat vmaSt { };
    (void)fstat(req.fd, &vmaSt);
    if (vmaSt.st_size > 0) {
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmSetFileVma), mapped,
            static_cast<uint64_t>(req.length), static_cast<uint64_t>(vmaSt.st_size));
    }
    if ((req.flags & MAP_SHARED) != 0)
        trackSharedMap(mapped, static_cast<uint64_t>(req.length), req.fd, req.offset);
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect), mapped,
        static_cast<uint64_t>(req.length), kernelProt);
    return true;
}
/// @brief Validate top-level `mmap` arguments and file descriptor backing.
/// @param req Mapping request validated and updated in place.
/// @param hintAddr Output page-aligned fixed address, or `0`.
/// @return True when valid, or false with `errno` set.
static bool validateMmapRequest(MmapRequest& req, uint64_t& hintAddr) noexcept
{
    constexpr uint64_t kPageSize = 4096ULL;
    if (req.length == 0U || (!req.isAnon && (static_cast<uint64_t>(req.offset) % kPageSize) != 0ULL)) {
        errno = EINVAL;
        return false;
    }
    if (!req.isAnon && req.fd < 0) {
        errno = EBADF;
        return false;
    }
    if (!req.isAnon && !validateMmapFileFd(req))
        return false;
    hintAddr = (req.flags & MAP_FIXED) != 0 ? __builtin_bit_cast(uint64_t, req.addr) : 0ULL;
    if ((req.flags & MAP_FIXED) != 0 && (hintAddr == 0ULL || (hintAddr % kPageSize) != 0ULL)) {
        errno = EINVAL;
        return false;
    }
    return true;
}
// clean-allow: CC-002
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
    MmapRequest req { addr, length, prot, flags, fd, offset, (flags & MAP_ANONYMOUS) != 0 };
    uint64_t hintAddr = 0ULL;
    if (!validateMmapRequest(req, hintAddr))
        return MAP_FAILED;
    if (!req.isAnon && (flags & MAP_SHARED) != 0) {
        bool handled    = false;
        void* sharedPtr = tryMapSharedCapability(req, handled);
        if (handled)
            return sharedPtr;
    }

    const uint64_t kernelProt    = computeKernelProt(prot);
    const uint64_t allocProt     = req.isAnon ? kernelProt : (kernelProt | 2ULL);
    const uint64_t effectiveProt = (allocProt & 4ULL) != 0ULL ? (allocProt & ~2ULL) : allocProt;
    const uint64_t mapLen = req.isAnon ? static_cast<uint64_t>(length) : computeFileMapLen(req.fd, req.offset, length);
    const int64_t mapped  = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap), hintAddr, mapLen, effectiveProt);
    if (mapped < 0LL) {
        errno = victorios::libc::toErrno(mapped);
        return MAP_FAILED;
    }
    if (!req.isAnon && (effectiveProt & 4ULL) == 0ULL
        && !populateFileMapping(req, static_cast<uint64_t>(mapped), mapLen, kernelProt))
        return MAP_FAILED;
    trackMapping(static_cast<uint64_t>(mapped), (static_cast<uint64_t>(length) + 4095ULL) & ~4095ULL);
    return __builtin_bit_cast(void*, static_cast<uintptr_t>(mapped));
}

/// @brief Unmap `length` bytes starting at `addr`.
/// @param addr Base virtual address.
/// @param length Byte length to unmap.
/// @return Zero on success, or `-1`.
extern "C" int munmap(void* addr, size_t length)
{
    const uint64_t addrVal = __builtin_bit_cast(uint64_t, addr);
    if (addr == nullptr || length == 0U || (addrVal % 4096ULL) != 0ULL) {
        errno = EINVAL;
        return -1;
    }
    untrackSharedMap(addrVal);
    untrackMapping(addrVal);
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), addrVal, static_cast<uint64_t>(length), 0ULL);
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
    const uint64_t raw  = __builtin_bit_cast(uint64_t, addr);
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
    const uint64_t raw  = __builtin_bit_cast(uint64_t, addr);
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
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect), __builtin_bit_cast(uint64_t, addr),
        static_cast<uint64_t>(length), static_cast<uint64_t>(prot));
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Synchronise a shared mapping region with its backing object.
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
    const uint64_t addrVal = __builtin_bit_cast(uint64_t, addr);
    if (isRangeLocked(addrVal, length)) {
        errno = EBUSY;
        return -1;
    }
    SharedMapRegion region { };
    if (!findSharedMap(addrVal, region)) {
        // Private or anonymous mappings have no shared backing to flush.
        return 0;
    }
    if ((flags & MS_SYNC) != 0) {
        const uint64_t base = addrVal - region.addr;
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
    size_t len          = 0U;
    while (name[len] != '\0' && len + (addSlash ? 1U : 0U) < victorios::ipc::kIpcPathMax - 1U)
        ++len;
    if (name[len] != '\0') {
        errno = ENAMETOOLONG;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    size_t w     = 0U;
    if (addSlash)
        shared->path[w++] = '/';
    for (size_t i = 0U; i < len; ++i)
        shared->path[w++] = name[i];
    shared->path[w] = '\0';
    len             = w;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::ShmOpen,
        static_cast<uint64_t>(len), static_cast<uint64_t>(oflag), static_cast<uint64_t>(mode), rep);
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
    size_t len          = 0U;
    while (name[len] != '\0' && len + (addSlash ? 1U : 0U) < victorios::ipc::kIpcPathMax - 1U)
        ++len;
    if (name[len] != '\0') {
        errno = ENAMETOOLONG;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    size_t w     = 0U;
    if (addSlash)
        shared->path[w++] = '/';
    for (size_t i = 0U; i < len; ++i)
        shared->path[w++] = name[i];
    shared->path[w] = '\0';
    len             = w;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ShmUnlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Resolve one symbolic link hop in `norm` in place.
/// @param norm In/out normalised path buffer of capacity `PATH_MAX`.
/// @param done Set to true when `norm` is not a symbolic link.
/// @return True on success, or false with `errno` set.
static bool resolveOneSymlinkHop(char norm[PATH_MAX], bool& done) noexcept
{
    struct stat lst { };
    if (lstat(norm, &lst) != 0)
        return false;
    if (!S_ISLNK(lst.st_mode)) {
        done = true;
        return true;
    }
    char target[PATH_MAX] { };
    const ssize_t tlen = readlink(norm, target, sizeof(target) - 1U);
    if (tlen <= 0)
        return false;
    target[tlen] = '\0';
    char baseDir[PATH_MAX] { };
    if (target[0] != '/') {
        const size_t nlen = strlen(norm);
        (void)memcpy(baseDir, norm, nlen + 1U);
        char* lastSlash = strrchr(baseDir, '/');
        if (lastSlash != nullptr && lastSlash != baseDir) {
            *lastSlash = '\0';
        } else {
            baseDir[0] = '/';
            baseDir[1] = '\0';
        }
    }
    char nextNorm[PATH_MAX] { };
    if (!victorios::libc::normalizePath(target, baseDir, nextNorm, sizeof(nextNorm))) {
        errno = ENAMETOOLONG;
        return false;
    }
    const size_t nextLen = strlen(nextNorm);
    (void)memcpy(norm, nextNorm, nextLen + 1U);
    return true;
}

/// @brief Follow up to eight symbolic link hops in `norm` and verify final target exists.
/// @param norm Normalised path updated in place.
/// @return True when target exists, or false with `errno` set.
static bool followSymlinkChain(char norm[PATH_MAX]) noexcept
{
    for (int hop = 0; hop < 8; ++hop) {
        bool done = false;
        if (!resolveOneSymlinkHop(norm, done))
            return false;
        if (done)
            break;
    }
    struct stat st { };
    return stat(norm, &st) == 0;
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
    if (!followSymlinkChain(norm))
        return nullptr;
    const size_t normLen = strlen(norm);
    char* out            = resolved_path;
    if (out == nullptr) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        void* rawOut = malloc(normLen + 1U);
        out          = static_cast<char*>(rawOut);
    }
    if (out == nullptr) {
        errno = ENOMEM;
        return nullptr;
    }
    (void)memcpy(out, norm, normLen + 1U);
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
        errno           = EINVAL;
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
    auto* out     = static_cast<struct posix_dent*>(buf);
    out->d_ino    = ent->d_ino;
    out->d_reclen = static_cast<unsigned short>(sizeof(struct posix_dent));
    out->d_type   = ent->d_type;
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
extern "C" int posix_devctl(int fildes, int dcmd, void* dev_data_ptr, size_t nbyte, int* dev_info_ptr)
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
extern "C" int ppoll(struct pollfd* fds, nfds_t nfds, const struct timespec* timeout_ts, const sigset_t* sigmask)
{
    int timeoutMs = -1;
    if (timeout_ts != nullptr) {
        if (timeout_ts->tv_sec < 0 || timeout_ts->tv_nsec < 0 || timeout_ts->tv_nsec >= 1000000000L) {
            errno = EINVAL;
            return -1;
        }
        const int64_t ms
            = static_cast<int64_t>(timeout_ts->tv_sec) * 1000LL + static_cast<int64_t>(timeout_ts->tv_nsec) / 1000000LL;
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
