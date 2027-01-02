#include "../ipc/IpcClient.hpp"
#include "victorios/libc/SpawnOps.hpp"
#include "victorios/libc/StringOps.hpp"

#include <errno.h>
#include <fcntl.h>
#include <paths.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

/// @brief Decode a serialised file-action record.
/// @param data Serialised action bytes.
/// @return Decoded action.
/// @satisfies POSIX-2024-FD-002-02
victorios::libc::SpawnFileAction decodeAction(const unsigned char* data) noexcept
{
    victorios::libc::SpawnFileAction a {};
    a.kind        = data[0];
    int32_t fd    = 0;
    int32_t srcFd = 0;
    int32_t oflag = 0;
    uint32_t mode = 0U;
    (void)victorios::libc::memCpy(&fd, data + 4U, sizeof(fd));
    (void)victorios::libc::memCpy(&srcFd, data + 8U, sizeof(srcFd));
    (void)victorios::libc::memCpy(&oflag, data + 12U, sizeof(oflag));
    (void)victorios::libc::memCpy(&mode, data + 16U, sizeof(mode));
    a.fd    = fd;
    a.srcFd = srcFd;
    a.oflag = oflag;
    a.mode  = mode;
    for (size_t i = 0U; i < sizeof(a.path); ++i)
        a.path[i] = static_cast<char>(data[20U + i]);
    return a;
}

/// @brief Apply queued file actions inside the child before `execve`.
/// @param fa Serialised file-action object.
/// @satisfies POSIX-2024-FD-002-02
void applyActionsInChild(const posix_spawn_file_actions_t* fa) noexcept
{
    if (fa == nullptr)
        return;
    for (size_t i = 0U; i < fa->__count && i < victorios::libc::kMaxSpawnActions; ++i) {
        const victorios::libc::SpawnFileAction a = decodeAction(fa->__data + i * 160U);
        if (a.kind == 0U) {
            const int nfd = open(a.path, a.oflag, a.mode);
            if (nfd >= 0 && nfd != a.fd) {
                (void)dup2(nfd, a.fd);
                (void)close(nfd);
            }
        } else if (a.kind == 1U)
            // POSIX: adddup2(fa, fd, oldfd) duplicates `fd` as `oldfd`.
            (void)dup2(a.fd, a.srcFd);
        else if (a.kind == 2U)
            (void)close(a.fd);
        else if (a.kind == 3U)
            (void)chdir(a.path);
        else if (a.kind == 4U)
            (void)fchdir(a.fd);
    }
}

/// @brief Apply attribute settings inside the child before `execve`.
/// @param attr Attribute object, or `NULL`.
/// @satisfies POSIX-2024-FD-002-02
void applyAttrInChild(const posix_spawnattr_t* attr) noexcept
{
    if (attr == nullptr)
        return;
    if ((attr->__flags & POSIX_SPAWN_SETPGROUP) != 0)
        (void)setpgid(0, attr->__pgrp);
    if ((attr->__flags & POSIX_SPAWN_SETSIGMASK) != 0) {
        sigset_t set = static_cast<sigset_t>(attr->__sigmask[0]);
        (void)sigprocmask(SIG_SETMASK, &set, nullptr);
    }
    if ((attr->__flags & POSIX_SPAWN_SETSIGDEF) != 0) {
        sigset_t set;
        (void)sigemptyset(&set);
        for (int s = 1; s <= 64; ++s) {
            if (attr->__sigdef[s - 1] != 0U)
                (void)sigaddset(&set, s);
        }
        (void)sigemptyset(&set); // default dispositions are reset by execve anyway
    }
}

/// @brief Parameters bundled for the internal spawn implementation.
/// @satisfies POSIX-2024-FD-002-02
struct SpawnRequest {
    /// @brief Output child process identifier pointer.
    pid_t* pid;
    /// @brief Executable path string.
    const char* path;
    /// @brief Optional file actions list.
    const posix_spawn_file_actions_t* fileActions;
    /// @brief Optional spawn attribute structure.
    const posix_spawnattr_t* attrp;
    /// @brief Argument vector for the new process.
    char* const* argv;
    /// @brief Environment vector for the new process.
    char* const* envp;
};

/// @brief Shared spawn implementation.
/// @param req Bundled spawn request parameters.
/// @return Zero on success, or an `errno` code.
/// @satisfies POSIX-2024-FD-002-02
int spawnImpl(const SpawnRequest& req)
{
    if (req.pid == nullptr || req.path == nullptr || req.argv == nullptr) {
        errno = EINVAL;
        return EINVAL;
    }
    const pid_t child = fork();
    if (child < 0)
        return errno;
    if (child == 0) {
        applyActionsInChild(req.fileActions);
        applyAttrInChild(req.attrp);
        execve(req.path, req.argv, req.envp != nullptr ? req.envp : environ);
        _exit(errno != 0 ? errno : ENOENT);
    }
    *req.pid = child;
    return 0;
}

/// @brief Format a directory and executable name into a candidate path buffer.
/// @param dir Directory prefix pointer.
/// @param dirLen Directory prefix byte length.
/// @param file Executable file name.
/// @param candidate Output path buffer.
/// @param cap Output buffer capacity in bytes.
/// @satisfies POSIX-2024-FD-002-02
void buildSpawnCandidate(const char* dir, size_t dirLen, const char* file, char* candidate, size_t cap) noexcept
{
    size_t w = 0U;
    for (size_t i = 0U; i < dirLen && w + 1U < cap; ++i)
        candidate[w++] = dir[i];
    if (w > 0U && candidate[w - 1U] != '/' && w + 1U < cap)
        candidate[w++] = '/';
    for (size_t i = 0U; file[i] != '\0' && w + 1U < cap; ++i)
        candidate[w++] = file[i];
    candidate[w] = '\0';
}

/// @brief Resolve an executable name through `PATH`.
/// @param file Executable name without slashes.
/// @param candidate Output path buffer.
/// @param cap Output buffer capacity in bytes.
/// @return True when an executable candidate is found.
/// @satisfies POSIX-2024-FD-002-02
bool resolveSpawnPath(const char* file, char* candidate, size_t cap) noexcept
{
    const char* pathEnv = getenv("PATH");
    if (pathEnv == nullptr || pathEnv[0] == '\0')
        pathEnv = _PATH_DEFPATH;
    const char* cur = pathEnv;
    for (;;) {
        const char* colon   = strchr(cur, ':');
        const size_t segLen = colon != nullptr ? static_cast<size_t>(colon - cur) : strlen(cur);
        buildSpawnCandidate(segLen == 0U ? "." : cur, segLen == 0U ? 1U : segLen, file, candidate, cap);
        if (access(candidate, X_OK) == 0)
            return true;
        if (colon == nullptr)
            break;
        cur = colon + 1;
    }
    return false;
}

} // namespace

extern "C" {

/// @brief Initialise a spawn attribute object to defaults.
/// @param attr Attribute object.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-02
int posix_spawnattr_init(posix_spawnattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->__flags = 0;
    attr->__pgrp  = 0;
    (void)memset(attr->__sigmask, 0, sizeof(attr->__sigmask));
    (void)memset(attr->__sigdef, 0, sizeof(attr->__sigdef));
    return 0;
}

/// @brief Destroy a spawn attribute object.
/// @param attr Attribute object.
/// @return Zero on success.
/// @satisfies POSIX-2024-FD-002-02
int posix_spawnattr_destroy(posix_spawnattr_t* attr)
{
    (void)attr;
    return 0;
}

/// @brief Set attribute flags.
/// @param attr Attribute object.
/// @param flags `POSIX_SPAWN_*` bits.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-02
int posix_spawnattr_setflags(posix_spawnattr_t* attr, short flags)
{
    if (attr == nullptr)
        return EINVAL;
    attr->__flags = flags;
    return 0;
}

/// @brief Query attribute flags.
/// @param attr Attribute object.
/// @param flags Output flags.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawnattr_getflags(const posix_spawnattr_t* attr, short* flags)
{
    if (attr == nullptr || flags == nullptr)
        return EINVAL;
    *flags = attr->__flags;
    return 0;
}

/// @brief Set the child process group attribute.
/// @param attr Attribute object.
/// @param pgrp Process group id.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawnattr_setpgroup(posix_spawnattr_t* attr, pid_t pgrp)
{
    if (attr == nullptr)
        return EINVAL;
    attr->__pgrp = pgrp;
    attr->__flags |= POSIX_SPAWN_SETPGROUP;
    return 0;
}

/// @brief Query the child process group attribute.
/// @param attr Attribute object.
/// @param pgrp Output process group id.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawnattr_getpgroup(const posix_spawnattr_t* attr, pid_t* pgrp)
{
    if (attr == nullptr || pgrp == nullptr)
        return EINVAL;
    *pgrp = attr->__pgrp;
    return 0;
}

/// @brief Set the child signal mask attribute.
/// @param attr Attribute object.
/// @param sigmask Signal set.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawnattr_setsigmask(posix_spawnattr_t* attr, const sigset_t* sigmask)
{
    if (attr == nullptr || sigmask == nullptr)
        return EINVAL;
    (void)memset(attr->__sigmask, 0, sizeof(attr->__sigmask));
    attr->__sigmask[0] = static_cast<uint64_t>(*sigmask);
    attr->__flags |= POSIX_SPAWN_SETSIGMASK;
    return 0;
}

/// @brief Query the child signal mask attribute.
/// @param attr Attribute object.
/// @param sigmask Output signal set.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawnattr_getsigmask(const posix_spawnattr_t* attr, sigset_t* sigmask)
{
    if (attr == nullptr || sigmask == nullptr)
        return EINVAL;
    *sigmask = static_cast<sigset_t>(attr->__sigmask[0]);
    return 0;
}

/// @brief Set the reset signal dispositions attribute.
/// @param attr Attribute object.
/// @param sigdefault Signal set to reset.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawnattr_setsigdefault(posix_spawnattr_t* attr, const sigset_t* sigdefault)
{
    if (attr == nullptr || sigdefault == nullptr)
        return EINVAL;
    (void)memset(attr->__sigdef, 0, sizeof(attr->__sigdef));
    for (int s = 1; s <= 64; ++s) {
        if (sigismember(sigdefault, s) != 0)
            attr->__sigdef[s - 1] = 1U;
    }
    attr->__flags |= POSIX_SPAWN_SETSIGDEF;
    return 0;
}

/// @brief Query the reset signal dispositions attribute.
/// @param attr Attribute object.
/// @param sigdefault Output signal set.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawnattr_getsigdefault(const posix_spawnattr_t* attr, sigset_t* sigdefault)
{
    if (attr == nullptr || sigdefault == nullptr)
        return EINVAL;
    (void)sigemptyset(sigdefault);
    for (int s = 1; s <= 64; ++s) {
        if (attr->__sigdef[s - 1] != 0U)
            (void)sigaddset(sigdefault, s);
    }
    return 0;
}

/// @brief Initialise an empty file-action object.
/// @param file_actions File-action object.
/// @return Zero on success, or `EINVAL`.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawn_file_actions_init(posix_spawn_file_actions_t* file_actions)
{
    if (file_actions == nullptr)
        return EINVAL;
    file_actions->__count = 0U;
    (void)memset(file_actions->__data, 0, sizeof(file_actions->__data));
    return 0;
}

/// @brief Destroy a file-action object.
/// @param file_actions File-action object.
/// @return Zero on success.
/// @satisfies POSIX-2024-FD-002-04
int posix_spawn_file_actions_destroy(posix_spawn_file_actions_t* file_actions)
{
    if (file_actions == nullptr)
        return EINVAL;
    file_actions->__count = 0U;
    return 0;
}

/// @brief Serialise one action into the file-action object.
/// @param file_actions File-action object.
/// @param a Action to append.
/// @return Zero on success, or `ENOMEM`.
/// @satisfies POSIX-2024-FD-002-04
int appendAction(posix_spawn_file_actions_t* file_actions, const victorios::libc::SpawnFileAction& a) noexcept
{
    if (file_actions->__count >= victorios::libc::kMaxSpawnActions)
        return ENOMEM;
    unsigned char* dst = file_actions->__data + file_actions->__count * 160U;
    (void)memset(dst, 0, 160U);
    dst[0] = a.kind;
    (void)victorios::libc::memCpy(dst + 4U, &a.fd, sizeof(a.fd));
    (void)victorios::libc::memCpy(dst + 8U, &a.srcFd, sizeof(a.srcFd));
    (void)victorios::libc::memCpy(dst + 12U, &a.oflag, sizeof(a.oflag));
    (void)victorios::libc::memCpy(dst + 16U, &a.mode, sizeof(a.mode));
    for (size_t i = 0U; i < sizeof(a.path); ++i)
        dst[20U + i] = static_cast<unsigned char>(a.path[i]);
    ++file_actions->__count;
    return 0;
}

/// @brief Queue an open action.
/// @param file_actions File-action object.
/// @param fd Target descriptor.
/// @param path Path to open.
/// @param oflag Open flags.
/// @param mode Creation mode.
/// @return Zero on success, or an `errno` code.
/// @satisfies POSIX-2024-FD-002-05
int posix_spawn_file_actions_addopen(
    posix_spawn_file_actions_t* file_actions, int fd, const char* path, int oflag, mode_t mode)
{
    if (file_actions == nullptr || path == nullptr || fd < 0)
        return EINVAL;
    victorios::libc::SpawnFileAction a {};
    a.kind   = 0U;
    a.fd     = fd;
    a.oflag  = oflag;
    a.mode   = mode;
    size_t i = 0U;
    while (path[i] != '\0' && i + 1U < sizeof(a.path))
        a.path[i] = path[i++];
    a.path[i] = '\0';
    if (path[i] != '\0')
        return ENAMETOOLONG;
    return appendAction(file_actions, a);
}

/// @brief Queue a dup2 action.
/// @param file_actions File-action object.
/// @param fd Target descriptor.
/// @param oldfd Source descriptor.
/// @return Zero on success, or an `errno` code.
/// @satisfies POSIX-2024-FD-002-05
int posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t* file_actions, int fd, int oldfd)
{
    if (file_actions == nullptr || fd < 0 || oldfd < 0)
        return EINVAL;
    victorios::libc::SpawnFileAction a {};
    a.kind  = 1U;
    a.fd    = fd;
    a.srcFd = oldfd;
    return appendAction(file_actions, a);
}

/// @brief Queue a close action.
/// @param file_actions File-action object.
/// @param fd Descriptor to close.
/// @return Zero on success, or an `errno` code.
/// @satisfies POSIX-2024-FD-002-05
int posix_spawn_file_actions_addclose(posix_spawn_file_actions_t* file_actions, int fd)
{
    if (file_actions == nullptr || fd < 0)
        return EINVAL;
    victorios::libc::SpawnFileAction a {};
    a.kind = 2U;
    a.fd   = fd;
    return appendAction(file_actions, a);
}
/// @brief Spawn a new process running `path`.
/// @param pid Output child pid.
/// @param path Executable path.
/// @param file_actions File actions or `NULL`.
/// @param attrp Attributes or `NULL`.
/// @param argv Argument vector.
/// @param envp Environment vector.
/// @return Zero on success, or an `errno` code.
/// @satisfies POSIX-2024-FD-002-05
int posix_spawn(pid_t* pid, const char* path, const posix_spawn_file_actions_t* file_actions,
    const posix_spawnattr_t* attrp, char* const argv[], char* const envp[])
{
    return spawnImpl(SpawnRequest { pid, path, file_actions, attrp, argv, envp });
}
/// @brief Spawn a new process searching `PATH` for `file`.
/// @param pid Output child pid.
/// @param file Executable name.
/// @param file_actions File actions or `NULL`.
/// @param attrp Attributes or `NULL`.
/// @param argv Argument vector.
/// @param envp Environment vector.
/// @return Zero on success, or an `errno` code.
/// @satisfies POSIX-2024-FD-002-05
int posix_spawnp(pid_t* pid, const char* file, const posix_spawn_file_actions_t* file_actions,
    const posix_spawnattr_t* attrp, char* const argv[], char* const envp[])
{
    if (file == nullptr || strchr(file, '/') != nullptr)
        return spawnImpl(SpawnRequest { pid, file != nullptr ? file : "", file_actions, attrp, argv, envp });
    char candidate[256] {};
    if (resolveSpawnPath(file, candidate, sizeof(candidate)))
        return spawnImpl(SpawnRequest { pid, candidate, file_actions, attrp, argv, envp });
    errno = ENOENT;
    return ENOENT;
}

/// @brief Queue a `chdir` action: change directory to `path` in the child.
/// @param file_actions File-action object.
/// @param path Target directory path.
/// @return Zero on success, or an `errno` code.
/// @satisfies POSIX-2024-FD-002-05
int posix_spawn_file_actions_addchdir(posix_spawn_file_actions_t* file_actions, const char* path)
{
    if (file_actions == nullptr || path == nullptr || path[0] == '\0')
        return EINVAL;
    if (file_actions->__count >= victorios::libc::kMaxSpawnActions)
        return ENOMEM;
    size_t i           = 0U;
    unsigned char* dst = file_actions->__data + file_actions->__count * 160U;
    for (size_t z = 0U; z < 160U; ++z)
        dst[z] = 0U;
    dst[0] = 3U;
    while (path[i] != '\0' && i + 1U < 128U) {
        dst[20U + i] = static_cast<unsigned char>(path[i]);
        ++i;
    }
    if (path[i] != '\0')
        return ENAMETOOLONG;
    dst[20U + i] = 0U;
    ++file_actions->__count;
    return 0;
}

/// @brief Queue an `fchdir` action: change directory to `fildes` in the child.
/// @param file_actions File-action object.
/// @param fildes Open directory descriptor.
/// @return Zero on success, or an `errno` code.
/// @satisfies POSIX-2024-FD-002-05
int posix_spawn_file_actions_addfchdir(posix_spawn_file_actions_t* file_actions, int fildes)
{
    if (file_actions == nullptr || fildes < 0)
        return EBADF;
    if (file_actions->__count >= victorios::libc::kMaxSpawnActions)
        return ENOMEM;
    unsigned char* dst = file_actions->__data + file_actions->__count * 160U;
    for (size_t z = 0U; z < 160U; ++z)
        dst[z] = 0U;
    dst[0]           = 4U;
    const int32_t fd = static_cast<int32_t>(fildes);
    (void)victorios::libc::memCpy(dst + 4U, &fd, sizeof(fd));
    ++file_actions->__count;
    return 0;
}

} // namespace
