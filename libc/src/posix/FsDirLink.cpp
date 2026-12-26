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

/// @brief Opaque `DIR` stream state backed by an open directory descriptor.
/// @satisfies POSIX-2024-FD-001-07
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
    /// @satisfies POSIX-2024-FD-001-07
    struct dirent current {};
};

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
/// @brief Fill a trailing template suffix with random filename characters. @param tmpl Input. @return Result.
bool fillTempTemplate(char* tmpl) noexcept;

} // namespace victorios::libc::fs_internal
#pragma GCC visibility pop

using namespace victorios::libc::fs_internal;

/// @brief Open a directory stream from open descriptor `fd`.
/// @satisfies POSIX-2024-FD-001-07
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
/// @satisfies POSIX-2024-FD-001-07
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
/// @satisfies POSIX-2024-FD-001-07
static int fetchOneDirent(int fd, struct dirent& out) noexcept
{
    static constexpr unsigned char kTypes[] = { DT_REG, DT_REG, DT_DIR, DT_CHR, DT_LNK, DT_FIFO, DT_SOCK };
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies POSIX-2024-FD-001-07
static bool loadDirEntries(DIR* dirp) noexcept
{
    size_t cap = 0U;
    for (;;) {
        struct dirent ent {};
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
/// @satisfies POSIX-2024-FD-001-07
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
/// @satisfies POSIX-2024-FD-001-07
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
/// @satisfies POSIX-2024-FD-001-07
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
/// @satisfies POSIX-2024-FD-001-07
extern "C" int dirfd(DIR* dirp)
{
    if (dirp == nullptr || dirp->fd < 0) {
        errno = EINVAL;
        return -1;
    }
    return dirp->fd;
}

/// @brief Compare two directory entries alphabetically for `scandir`.
/// @satisfies POSIX-2024-FD-001-14
extern "C" int alphasort(const struct dirent** a, const struct dirent** b)
{
    return strcmp((*a)->d_name, (*b)->d_name);
}

/// @brief Release a partially collected `scandir` entry array.
/// @satisfies POSIX-2024-FD-001-14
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
/// @satisfies POSIX-2024-FD-001-14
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
/// @satisfies POSIX-2024-FD-001-14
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
/// @satisfies POSIX-2024-FD-001-14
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Mkdir, static_cast<uint64_t>(len), static_cast<uint64_t>(mode & 0777U), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a directory relative to `dirfd`.
/// @satisfies POSIX-2024-FD-001-14
extern "C" int mkdirat(int dirfd, const char* pathname, mode_t mode)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return mkdir(pathname, mode);
    char resolved[victorios::ipc::kIpcPathMax] {};
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return mkdir(resolved, mode);
}

/// @brief Create a named pipe node at `pathname`.
/// @satisfies POSIX-2024-FD-001-14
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Mkfifo, static_cast<uint64_t>(len), static_cast<uint64_t>(mode & 0777U), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a named pipe node relative to `dirfd`.
/// @satisfies POSIX-2024-FD-001-14
extern "C" int mkfifoat(int dirfd, const char* pathname, mode_t mode)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return mkfifo(pathname, mode);
    char resolved[victorios::ipc::kIpcPathMax] {};
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return mkfifo(resolved, mode);
}

/// @brief Create a special or regular filesystem node at `pathname`.
/// @satisfies POSIX-2024-FD-001-14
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
/// @satisfies POSIX-2024-FD-001-14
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Unlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Remove empty directory `pathname`.
/// @satisfies POSIX-2024-FD-001-15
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Rmdir, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Remove file, link, or directory relative to `dirfd`.
/// @satisfies POSIX-2024-FD-001-15
extern "C" int unlinkat(int dirfd, const char* pathname, int flags)
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (dirfd != AT_FDCWD && pathname[0] != '/') {
        char resolved[victorios::ipc::kIpcPathMax] {};
        if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
            errno = err;
            return -1;
        }
        return (flags & AT_REMOVEDIR) != 0 ? rmdir(resolved) : unlink(resolved);
    }
    return (flags & AT_REMOVEDIR) != 0 ? rmdir(pathname) : unlink(pathname);
}

/// @brief Remove file or empty directory at `pathname`.
/// @satisfies POSIX-2024-FD-001-15
extern "C" int remove(const char* pathname)
{
    if (unlink(pathname) == 0)
        return 0;
    if (errno == EISDIR || errno == EPERM)
        return rmdir(pathname);
    return -1;
}

/// @brief Rename or move `oldpath` to `newpath`.
/// @satisfies POSIX-2024-FD-001-15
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Rename, static_cast<uint64_t>(oldLen), static_cast<uint64_t>(newLen), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Rename or move path relative to directory descriptors.
/// @satisfies POSIX-2024-FD-001-15
extern "C" int renameat(int olddirfd, const char* oldpath, int newdirfd, const char* newpath)
{
    if (oldpath == nullptr || newpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    char oldBuf[victorios::ipc::kIpcPathMax] {};
    char newBuf[victorios::ipc::kIpcPathMax] {};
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
/// @satisfies POSIX-2024-FD-001-15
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Link, static_cast<uint64_t>(oldLen), static_cast<uint64_t>(newLen), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a hard link relative to directory descriptors.
/// @satisfies POSIX-2024-FD-001-15
extern "C" int linkat(int olddirfd, const char* oldpath, int newdirfd, const char* newpath, int flags)
{
    (void)flags;
    if (oldpath == nullptr || newpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    char oldBuf[victorios::ipc::kIpcPathMax] {};
    char newBuf[victorios::ipc::kIpcPathMax] {};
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
/// @satisfies POSIX-2024-FD-001-15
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Symlink, static_cast<uint64_t>(targetLen), static_cast<uint64_t>(linkLen), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a symbolic link relative to `newdirfd`.
/// @satisfies POSIX-2024-FD-001-15
extern "C" int symlinkat(const char* target, int newdirfd, const char* linkpath)
{
    if (target == nullptr || linkpath == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (newdirfd == AT_FDCWD || linkpath[0] == '/')
        return symlink(target, linkpath);
    char resolved[victorios::ipc::kIpcPathMax] {};
    if (const int err = resolveDirFdPath(newdirfd, linkpath, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1;
    }
    return symlink(target, resolved);
}

/// @brief Read symbolic link target of `pathname` into `buf`.
/// @satisfies POSIX-2024-FD-001-15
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
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies POSIX-2024-FD-001-16
extern "C" ssize_t readlinkat(int dirfd, const char* pathname, char* buf, size_t bufsiz)
{
    if (pathname == nullptr || buf == nullptr) {
        errno = EINVAL;
        return -1L;
    }
    if (dirfd == AT_FDCWD || pathname[0] == '/')
        return readlink(pathname, buf, bufsiz);
    char resolved[victorios::ipc::kIpcPathMax] {};
    if (const int err = resolveDirFdPath(dirfd, pathname, resolved, sizeof(resolved)); err != 0) {
        errno = err;
        return -1L;
    }
    return readlink(resolved, buf, bufsiz);
}

/// @brief Read raw directory entries from open directory descriptor `fildes`.
/// @satisfies POSIX-2024-FD-001-16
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
/// @satisfies POSIX-2024-FD-001-16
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
