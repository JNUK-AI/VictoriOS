#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/libc/StringOps.hpp"
#include "victorios/sys/Credentials.hpp"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <paths.h>
#include <signal.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

/// @brief Reset POSIX timer state in the child after `fork` (defined in `TimeSysv.cpp`).
/// @satisfies POSIX-2024-FD-001-10
extern "C" void __victorios_timers_reset_fork(void) noexcept;

extern "C" {

/// @brief Shared flag tracking whether `SIGCHLD` disposition is `SIG_IGN`.
extern int __victorios_sigchld_ignored;

} // extern "C"

#pragma GCC visibility push(hidden)
/// @brief Internal process helpers shared across process translation units.
namespace victorios::libc::proc_internal {

/// @brief Convert kernel timer ticks into a POSIX timeval structure.
void ticksToTimeval(uint64_t ticks, struct timeval& tv) noexcept;
/// @brief Return the calling thread identifier.
uint64_t getSelfTid() noexcept;
/// @brief Apply a credential update via the POSIX server.
int applyCredChangeIpc(victorios::sys::CredChange change, uint32_t a, uint32_t b) noexcept;

} // namespace victorios::libc::proc_internal
#pragma GCC visibility pop

using namespace victorios::libc::proc_internal;

/// @brief Query parent process identifier of the calling process.
/// @satisfies POSIX-2024-FD-001-10
extern "C" pid_t getppid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetPpid, 0ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<pid_t>(rc) : 1;
}

/// @brief Query real user identifier.
/// @satisfies POSIX-2024-FD-001-10
extern "C" uid_t getuid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 1ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<uid_t>(rep.regs[2] & 0xFFFFFFFFULL) : 0U;
}

/// @brief Query effective user identifier.
/// @satisfies POSIX-2024-FD-001-10
extern "C" uid_t geteuid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 1ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<uid_t>(rep.regs[2] >> 32U) : 0U;
}

/// @brief Query real group identifier.
/// @satisfies POSIX-2024-FD-001-10
extern "C" gid_t getgid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 1ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<gid_t>(rep.regs[3] & 0xFFFFFFFFULL) : 0U;
}

/// @brief Query effective group identifier.
/// @satisfies POSIX-2024-FD-001-10
extern "C" gid_t getegid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 1ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<gid_t>(rep.regs[3] >> 32U) : 0U;
}

/// @brief Set user identifier of the calling process.
/// @satisfies POSIX-2024-FD-001-10
extern "C" int setuid(uid_t uid)
{
    return applyCredChangeIpc(victorios::sys::CredChange::SetUid, static_cast<uint32_t>(uid), 0U);
}

/// @brief Set effective user identifier.
/// @satisfies POSIX-2024-FD-001-10
extern "C" int seteuid(uid_t uid)
{
    return applyCredChangeIpc(victorios::sys::CredChange::SetEuid, static_cast<uint32_t>(uid), 0U);
}

/// @brief Set group identifier of the calling process.
/// @satisfies POSIX-2024-FD-001-10
extern "C" int setgid(gid_t gid)
{
    return applyCredChangeIpc(victorios::sys::CredChange::SetGid, static_cast<uint32_t>(gid), 0U);
}

/// @brief Set effective group identifier.
/// @satisfies POSIX-2024-FD-001-10
extern "C" int setegid(gid_t gid)
{
    return applyCredChangeIpc(victorios::sys::CredChange::SetEgid, static_cast<uint32_t>(gid), 0U);
}

/// @brief Query supplementary group IDs into `list`.
/// @satisfies POSIX-2024-FD-001-25
extern "C" int getgroups(int size, gid_t list[])
{
    if (size < 0) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetGroups, 0ULL, 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    constexpr size_t kMaxIpcGroups = victorios::ipc::kIpcDataMax / sizeof(gid_t) < victorios::sys::kMaxGroups
        ? (victorios::ipc::kIpcDataMax / sizeof(gid_t))
        : victorios::sys::kMaxGroups;
    const size_t rawCount          = rep.regs[0] > kMaxIpcGroups ? kMaxIpcGroups : static_cast<size_t>(rep.regs[0]);
    const int count                = static_cast<int>(rawCount);
    if (size == 0)
        return count;
    if (size < 0 || size < count) {
        errno = EINVAL;
        return -1;
    }
    if (list != nullptr && count > 0) {
        auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
        (void)victorios::libc::memCpy(list, shared->data, static_cast<size_t>(count) * sizeof(gid_t));
    }
    return count;
}

/// @brief Set supplementary group IDs from `list`.
/// @satisfies POSIX-2024-FD-001-25
extern "C" int setgroups(size_t size, const gid_t* list)
{
    if (size > victorios::sys::kMaxGroups) {
        errno = EINVAL;
        return -1;
    }
    if (size > 0U && list == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    if (size > 0U)
        (void)victorios::libc::memCpy(shared->data, list, size * sizeof(gid_t));
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SetGroups, static_cast<uint64_t>(size), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Query process group identifier of `pid`.
/// @satisfies POSIX-2024-FD-001-25
extern "C" pid_t getpgid(pid_t pid)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetPgid, static_cast<uint64_t>(static_cast<int64_t>(pid)), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<pid_t>(rc);
}

/// @brief Set process group identifier of `pid` to `pgid`.
/// @satisfies POSIX-2024-FD-001-25
extern "C" int setpgid(pid_t pid, pid_t pgid)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetPgid,
        static_cast<uint64_t>(static_cast<int64_t>(pid)), static_cast<uint64_t>(static_cast<int64_t>(pgid)), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Query process group identifier of the calling process.
/// @satisfies POSIX-2024-FD-001-25
extern "C" pid_t getpgrp(void)
{
    return getpgid(0);
}

/// @brief Set the process group ID of the calling process (`setpgrp`).
/// @satisfies POSIX-2024-FD-001-25
extern "C" pid_t setpgrp(void)
{
    return setpgid(0, 0) == 0 ? getpgrp() : static_cast<pid_t>(-1);
}

/// @brief Query session identifier of `pid`.
/// @satisfies POSIX-2024-FD-001-25
extern "C" pid_t getsid(pid_t pid)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetSid, static_cast<uint64_t>(static_cast<int64_t>(pid)), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<pid_t>(rc);
}

/// @brief Create a new session and set caller as session leader.
/// @satisfies POSIX-2024-FD-001-25
extern "C" pid_t setsid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetSid, 0ULL, 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<pid_t>(rc);
}

/// @brief Query soft and hard limits for `resource`.
/// @satisfies POSIX-2024-FD-001-25
extern "C" int getrlimit(int resource, struct rlimit* rlim)
{
    if (rlim == nullptr || resource < 0) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetRlimit, static_cast<uint64_t>(resource), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    rlim->rlim_cur = rep.regs[1];
    rlim->rlim_max = rep.regs[2];
    return 0;
}

/// @brief Set soft and hard limits for `resource`.
/// @satisfies POSIX-2024-FD-001-25
extern "C" int setrlimit(int resource, const struct rlimit* rlim)
{
    if (rlim == nullptr || resource < 0) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetRlimit,
        static_cast<uint64_t>(resource), static_cast<uint64_t>(rlim->rlim_cur), static_cast<uint64_t>(rlim->rlim_max),
        rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    // The kernel enforces RLIMIT_AS on VmMap directly; keep it in sync.
    if (resource == RLIMIT_AS) {
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::SetRlimitAs), static_cast<uint64_t>(rlim->rlim_cur),
            static_cast<uint64_t>(rlim->rlim_max), 0ULL);
    }
    // The kernel enforces RLIMIT_MEMLOCK for MCL_FUTURE mappings; keep it in sync.
    if (resource == RLIMIT_MEMLOCK) {
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::SetRlimitMemlock),
            static_cast<uint64_t>(rlim->rlim_cur), static_cast<uint64_t>(rlim->rlim_max), 0ULL);
    }
    return 0;
}

/// @brief Query resource usage statistics for `who`.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int getrusage(int who, struct rusage* usage)
{
    if (usage == nullptr || (who != RUSAGE_SELF && who != RUSAGE_CHILDREN)) {
        errno = EINVAL;
        return -1;
    }
    (void)memset(usage, 0, sizeof(*usage));
    if (who == RUSAGE_SELF) {
        uint64_t cpuTicks[2] { 0ULL, 0ULL };
        // Mode 1: process-wide user and system CPU tick sums.
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), __builtin_bit_cast(uint64_t, &cpuTicks[0]),
            1ULL, 0ULL);
        ticksToTimeval(cpuTicks[0], usage->ru_utime);
        ticksToTimeval(cpuTicks[1], usage->ru_stime);
    } else {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::GetRusage, static_cast<uint64_t>(static_cast<int64_t>(who)), 0ULL, 0ULL, rep);
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        ticksToTimeval(rep.regs[1], usage->ru_utime);
        ticksToTimeval(rep.regs[2], usage->ru_stime);
    }
    return 0;
}

/// @brief Query scheduling priority for `which` and `who`.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int getpriority(int which, id_t who)
{
    if (which != PRIO_PROCESS && which != PRIO_PGRP && which != PRIO_USER) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetPriority, static_cast<uint64_t>(which), static_cast<uint64_t>(who), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(static_cast<int64_t>(rep.regs[1]));
}

/// @brief Set scheduling priority for `which` and `who`.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int setpriority(int which, id_t who, int prio)
{
    if (which != PRIO_PROCESS && which != PRIO_PGRP && which != PRIO_USER) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetPriority,
        static_cast<uint64_t>(which), static_cast<uint64_t>(who), static_cast<uint64_t>(static_cast<int64_t>(prio)),
        rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Adjust calling process scheduling priority by `inc`.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int nice(int inc)
{
    errno         = 0;
    const int cur = getpriority(PRIO_PROCESS, 0U);
    if (errno != 0)
        return -1;
    if (setpriority(PRIO_PROCESS, 0U, cur + inc) != 0)
        return -1;
    return getpriority(PRIO_PROCESS, 0U);
}

/// @brief Populate `buf` with kernel and host identification strings.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int uname(struct utsname* buf)
{
    if (buf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    (void)memset(buf, 0, sizeof(*buf));
    (void)memcpy(buf->sysname, "victorios", 10U);
    (void)gethostname(buf->nodename, sizeof(buf->nodename));
    (void)memcpy(buf->release, "1.1.0", 6U);
    (void)memcpy(buf->version, "victorios C++23", 16U);
    (void)memcpy(buf->machine, "x86_64", 7U);
    (void)memcpy(buf->domainname, "localdomain", 12U);
    return 0;
}

/// @brief Copy system hostname into `name`.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int gethostname(char* name, size_t len)
{
    if (name == nullptr || len == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetHostname, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    const size_t hostLen = static_cast<size_t>(rep.regs[0]);
    auto* shared         = victorios::libc::detail::syscallTransport().sharedBuffer();
    if (hostLen >= len || hostLen >= victorios::ipc::kIpcPathMax) {
        errno = ENAMETOOLONG;
        return -1;
    }
    for (size_t i = 0U; i < hostLen; ++i)
        name[i] = shared->path[i];
    name[hostLen] = '\0';
    return 0;
}

/// @brief Set system hostname to `name`.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int sethostname(const char* name, size_t len)
{
    if (name == nullptr || len == 0U || len >= 64U) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    for (size_t i = 0U; i < len && i < victorios::ipc::kIpcPathMax - 1U; ++i)
        shared->path[i] = name[i];
    shared->path[len < victorios::ipc::kIpcPathMax - 1U ? len : victorios::ipc::kIpcPathMax - 1U] = '\0';
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SetHostname, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Return unique 32-bit host identifier.
/// @satisfies POSIX-2024-FD-001-26
extern "C" long gethostid(void)
{
    return 0x007F0101L;
}

/// @brief Copy calling user login name into `buf`.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int getlogin_r(char* buf, size_t bufsize)
{
    if (buf == nullptr || bufsize < 5U)
        return ERANGE;
    (void)memcpy(buf, "root", 5U);
    return 0;
}

/// @brief Change root directory of the calling process to `path`.
/// @satisfies POSIX-2024-FD-001-26
extern "C" int chroot(const char* path)
{
    if (path == nullptr) {
        errno = EINVAL;
        return -1;
    }
    size_t len = 0U;
    while (path[len] != '\0' && len < victorios::ipc::kIpcPathMax - 1U)
        ++len;
    if (path[len] != '\0') {
        errno = ENAMETOOLONG;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    for (size_t i = 0U; i < len; ++i)
        shared->path[i] = path[i];
    shared->path[len] = '\0';
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Chroot, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}
