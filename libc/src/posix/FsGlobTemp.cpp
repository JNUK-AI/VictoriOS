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

namespace {
/// @brief Monotonic suffix counter for `mktemp` / `mkstemp` / `mkdtemp`.
uint32_t g_tempSeq = 1U;

/// @brief Validate that `tmpl` ends with six trailing `X` characters. @param tmpl Input. @param outLen Input. @return
/// Result.
/// @satisfies POSIX-2024-FD-001-09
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

/// @brief Overwrite the last six characters of `tmpl` with `CSPRNG` alphanumeric bytes. @param tmpl Input. @param len
/// Input.
/// @satisfies POSIX-2024-FD-001-09
void fillRandomTempSuffix(char* tmpl, size_t len) noexcept
{
    static constexpr char kAlphaNum[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    uint8_t rnd[6] {};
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

} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal template suffix helper definition.
namespace victorios::libc::fs_internal {
/// @brief Fill a trailing template suffix with random filename characters.
/// @satisfies POSIX-2024-FD-001-09
bool fillTempTemplate(char* tmpl) noexcept
{
    size_t len = 0U;
    if (!validateTempTemplate(tmpl, len))
        return false;
    fillRandomTempSuffix(tmpl, len);
    return true;
}
} // namespace victorios::libc::fs_internal
#pragma GCC visibility pop

namespace {

} // namespace

/// @brief Resolve one symbolic link hop in `norm` in place.
/// @satisfies POSIX-2024-FD-001-09
static bool resolveOneSymlinkHop(char norm[PATH_MAX], bool& done) noexcept
{
    struct stat lst {};
    if (lstat(norm, &lst) != 0)
        return false;
    if (!S_ISLNK(lst.st_mode)) {
        done = true;
        return true;
    }
    char target[PATH_MAX] {};
    const ssize_t tlen = readlink(norm, target, sizeof(target) - 1U);
    if (tlen <= 0)
        return false;
    target[tlen] = '\0';
    char baseDir[PATH_MAX] {};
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
    char nextNorm[PATH_MAX] {};
    if (!victorios::libc::normalizePath(target, baseDir, nextNorm, sizeof(nextNorm))) {
        errno = ENAMETOOLONG;
        return false;
    }
    const size_t nextLen = strlen(nextNorm);
    (void)memcpy(norm, nextNorm, nextLen + 1U);
    return true;
}

/// @brief Follow up to eight symbolic link hops in `norm` and verify final target exists.
/// @satisfies POSIX-2024-FD-001-09
static bool followSymlinkChain(char norm[PATH_MAX]) noexcept
{
    for (int hop = 0; hop < 8; ++hop) {
        bool done = false;
        if (!resolveOneSymlinkHop(norm, done))
            return false;
        if (done)
            break;
    }
    struct stat st {};
    return stat(norm, &st) == 0;
}

/// @brief Resolve canonical absolute path of `path` into `resolved_path`.
/// @satisfies POSIX-2024-FD-001-09
extern "C" char* realpath(const char* path, char* resolved_path)
{
    if (path == nullptr || path[0] == '\0') {
        errno = (path == nullptr) ? EINVAL : ENOENT;
        return nullptr;
    }
    char cwd[victorios::ipc::kIpcPathMax] {};
    if (path[0] != '/' && getcwd(cwd, sizeof(cwd)) == nullptr)
        return nullptr;
    char norm[PATH_MAX] {};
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
/// @satisfies POSIX-2024-FD-001-09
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
/// @satisfies POSIX-2024-FD-001-09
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
/// @satisfies POSIX-2024-FD-001-09
extern "C" char* mktemp(char* template_str)
{
    if (!fillTempTemplate(template_str) && template_str != nullptr) {
        errno           = EINVAL;
        template_str[0] = '\0';
    }
    return template_str;
}

/// @brief Create a unique temporary file with open flags `flags`.
/// @satisfies POSIX-2024-FD-001-09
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

/// @brief Copy current working directory path into `buf`.
/// @satisfies POSIX-2024-FD-001-17
extern "C" char* getcwd(char* buf, size_t size)
{
    if (buf != nullptr && size == 0U) {
        errno = EINVAL;
        return nullptr;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies POSIX-2024-FD-001-17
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Chdir, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Change current working directory to open directory `fd`.
/// @satisfies POSIX-2024-FD-001-17
extern "C" int fchdir(int fd)
{
    char resolved[victorios::ipc::kIpcPathMax] {};
    if (const int err = resolveDirFdPath(fd, "", resolved, sizeof(resolved), false); err != 0) {
        errno = err;
        return -1;
    }
    return chdir(resolved);
}

/// @brief Flush all dirty filesystem metadata and data to disk.
/// @satisfies POSIX-2024-FD-001-17
extern "C" void sync(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Sync, 0ULL, 0ULL, 0ULL, rep);
}

/// @brief Flush modified buffers for open descriptor `fd` to disk.
/// @satisfies POSIX-2024-FD-001-17
extern "C" int fsync(int fd)
{
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    // fsync is only defined for regular files and shared memory objects.
    struct stat st {};
    if (fstat(fd, &st) != 0)
        return -1;
    if (!S_ISREG(st.st_mode) && !S_TYPEISSHM(&st)) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fsync, static_cast<uint64_t>(fd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Flush modified file data for open descriptor `fd` to disk.
/// @satisfies POSIX-2024-FD-001-17
extern "C" int fdatasync(int fd)
{
    return fsync(fd);
}

/// @brief Create or open a named POSIX shared memory object.
/// @satisfies POSIX-2024-FD-001-17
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::ShmOpen,
        static_cast<uint64_t>(len), static_cast<uint64_t>(oflag), static_cast<uint64_t>(mode), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Remove a named POSIX shared memory object from the namespace.
/// @satisfies POSIX-2024-FD-001-17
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ShmUnlink, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}
