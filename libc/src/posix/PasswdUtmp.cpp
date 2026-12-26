#include "../ipc/IpcClient.hpp"
#include "victorios/libc/PatternOps.hpp"
#include "victorios/libc/SyslogOps.hpp"

#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <getopt.h>
#include <glob.h>
#include <grp.h>
#include <libgen.h>
#include <limits.h>
#include <pwd.h>
#include <regex.h>
#include <sched.h>
#include <signal.h>
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

namespace {

/// @brief Active `/etc/passwd` enumeration stream.
FILE* g_pwFile = nullptr;
/// @brief Active `/etc/group` enumeration stream.
FILE* g_grFile = nullptr;

/// @brief Parse one colon-delimited `/etc/passwd` line into `pwd` and `buf`. @param line Input. @param pwd Input.
/// @param buf Input. @param buflen Input. @return Result.
/// @satisfies POSIX-2024-FS-001-11
bool parsePasswdLine(const char* line, struct passwd* pwd, char* buf, size_t buflen) noexcept
{
    if (line == nullptr || line[0] == '\0' || line[0] == '#')
        return false;
    const size_t n = strlen(line);
    if (n + 1U > buflen)
        return false;
    memcpy(buf, line, n + 1U);
    if (n > 0U && buf[n - 1U] == '\n')
        buf[n - 1U] = '\0';

    char* fields[7] {};
    char* cur = buf;
    for (int i = 0; i < 7; ++i) {
        fields[i] = cur;
        if (i < 6) {
            char* colon = strchr(cur, ':');
            if (colon == nullptr)
                return false;
            *colon = '\0';
            cur    = colon + 1;
        }
    }
    pwd->pw_name   = fields[0];
    pwd->pw_passwd = fields[1];
    pwd->pw_uid    = static_cast<uid_t>(strtoul(fields[2], nullptr, 10));
    pwd->pw_gid    = static_cast<gid_t>(strtoul(fields[3], nullptr, 10));
    pwd->pw_gecos  = fields[4];
    pwd->pw_dir    = fields[5];
    pwd->pw_shell  = fields[6];
    return true;
}

/// @brief Split a colon-delimited string into `count` mutable fields in place. @param buf Input. @param fields Input.
/// @param count Input. @return Result.
/// @satisfies POSIX-2024-FS-001-11
bool splitColonFields(char* buf, char** fields, int count) noexcept
{
    char* cur = buf;
    for (int i = 0; i < count; ++i) {
        fields[i] = cur;
        if (i + 1 < count) {
            char* colon = strchr(cur, ':');
            if (colon == nullptr)
                return false;
            *colon = '\0';
            cur    = colon + 1;
        }
    }
    return true;
}

/// @brief Parse one colon-delimited `/etc/group` line into `grp` and `buf`. @param line Input. @param grp Input. @param
/// buf Input. @param buflen Input. @return Result.
/// @satisfies POSIX-2024-FS-001-11
bool parseGroupLine(const char* line, struct group* grp, char* buf, size_t buflen) noexcept
{
    if (line == nullptr || line[0] == '\0' || line[0] == '#')
        return false;
    const size_t n = strlen(line);
    if (n + 1U + 16U * sizeof(char*) > buflen)
        return false;
    memcpy(buf, line, n + 1U);
    if (n > 0U && buf[n - 1U] == '\n')
        buf[n - 1U] = '\0';

    char* fields[4] {};
    if (!splitColonFields(buf, fields, 4))
        return false;
    const uintptr_t aligned
        = (__builtin_bit_cast(uintptr_t, buf + n + 1U) + sizeof(char*) - 1U) & ~(sizeof(char*) - 1U);
    auto** memArr   = __builtin_bit_cast(char**, aligned);
    size_t memCount = 0U;
    char* m         = fields[3];
    while (*m != '\0' && memCount < 15U) {
        memArr[memCount++] = m;
        char* comma        = strchr(m, ',');
        if (comma == nullptr)
            break;
        *comma = '\0';
        m      = comma + 1;
    }
    memArr[memCount] = nullptr;

    grp->gr_name   = fields[0];
    grp->gr_passwd = fields[1];
    grp->gr_gid    = static_cast<gid_t>(strtoul(fields[2], nullptr, 10));
    grp->gr_mem    = memArr;
    return true;
}

/// @brief Shared static `passwd` record storage for non-reentrant calls.
/// @satisfies POSIX-2024-FS-001-11
struct passwd g_pwStatic {};
/// @brief Shared static string buffer for non-reentrant `passwd` lookups.
char g_pwBuf[256] {};
/// @brief Shared static `group` record storage for non-reentrant calls.
/// @satisfies POSIX-2024-FS-001-11
struct group g_grStatic {};
/// @brief Shared static string buffer for non-reentrant `group` lookups.
char g_grBuf[256] {};

} // namespace

extern "C" {

/// @brief Reentrant lookup of user account by login `name`.
/// @satisfies POSIX-2024-FS-001-11
int getpwnam_r(const char* name, struct passwd* pwd, char* buf, size_t buflen, struct passwd** result)
{
    if (result != nullptr)
        *result = nullptr;
    if (name == nullptr || pwd == nullptr || buf == nullptr || result == nullptr)
        return EINVAL;
    FILE* f = fopen("/etc/passwd", "r");
    if (f != nullptr) {
        char line[256] {};
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (parsePasswdLine(line, pwd, buf, buflen) && strcmp(pwd->pw_name, name) == 0) {
                fclose(f);
                *result = pwd;
                return 0;
            }
        }
        fclose(f);
    }
    if (strcmp(name, "root") == 0) {
        if (!parsePasswdLine("root:x:0:0:root:/root:/bin/sh", pwd, buf, buflen))
            return ERANGE;
        *result = pwd;
        return 0;
    }
    return 0;
}

/// @brief Reentrant lookup of user account by numeric `uid`.
/// @satisfies POSIX-2024-FS-001-11
int getpwuid_r(uid_t uid, struct passwd* pwd, char* buf, size_t buflen, struct passwd** result)
{
    if (result != nullptr)
        *result = nullptr;
    if (pwd == nullptr || buf == nullptr || result == nullptr)
        return EINVAL;
    FILE* f = fopen("/etc/passwd", "r");
    if (f != nullptr) {
        char line[256] {};
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (parsePasswdLine(line, pwd, buf, buflen) && pwd->pw_uid == uid) {
                fclose(f);
                *result = pwd;
                return 0;
            }
        }
        fclose(f);
    }
    if (uid == 0U) {
        if (!parsePasswdLine("root:x:0:0:root:/root:/bin/sh", pwd, buf, buflen))
            return ERANGE;
        *result = pwd;
        return 0;
    }
    return 0;
}

/// @brief Look up user account by login `name`.
/// @satisfies POSIX-2024-FS-001-11
struct passwd* getpwnam(const char* name)
{
    struct passwd* res = nullptr;
    (void)getpwnam_r(name, &g_pwStatic, g_pwBuf, sizeof(g_pwBuf), &res);
    return res;
}

/// @brief Look up user account by numeric `uid`.
/// @satisfies POSIX-2024-FS-001-11
struct passwd* getpwuid(uid_t uid)
{
    struct passwd* res = nullptr;
    (void)getpwuid_r(uid, &g_pwStatic, g_pwBuf, sizeof(g_pwBuf), &res);
    return res;
}

/// @brief Rewind `/etc/passwd` enumeration cursor.
/// @satisfies POSIX-2024-FS-001-11
void setpwent(void)
{
    if (g_pwFile != nullptr)
        rewind(g_pwFile);
}

/// @brief Read next entry from `/etc/passwd`.
/// @satisfies POSIX-2024-FS-001-22
struct passwd* getpwent(void)
{
    if (g_pwFile == nullptr)
        g_pwFile = fopen("/etc/passwd", "r");
    if (g_pwFile == nullptr)
        return nullptr;
    char line[256] {};
    while (fgets(line, sizeof(line), g_pwFile) != nullptr) {
        if (parsePasswdLine(line, &g_pwStatic, g_pwBuf, sizeof(g_pwBuf)))
            return &g_pwStatic;
    }
    return nullptr;
}

/// @brief Close `/etc/passwd` enumeration stream.
/// @satisfies POSIX-2024-FS-001-22
void endpwent(void)
{
    if (g_pwFile != nullptr) {
        fclose(g_pwFile);
        g_pwFile = nullptr;
    }
}

/// @brief Reentrant lookup of group entry by `name`.
/// @satisfies POSIX-2024-FS-001-22
int getgrnam_r(const char* name, struct group* grp, char* buf, size_t buflen, struct group** result)
{
    if (result != nullptr)
        *result = nullptr;
    if (name == nullptr || grp == nullptr || buf == nullptr || result == nullptr)
        return EINVAL;
    FILE* f = fopen("/etc/group", "r");
    if (f != nullptr) {
        char line[256] {};
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (parseGroupLine(line, grp, buf, buflen) && strcmp(grp->gr_name, name) == 0) {
                fclose(f);
                *result = grp;
                return 0;
            }
        }
        fclose(f);
    }
    if (strcmp(name, "root") == 0) {
        if (!parseGroupLine("root:x:0:", grp, buf, buflen))
            return ERANGE;
        *result = grp;
        return 0;
    }
    return 0;
}

/// @brief Reentrant lookup of group entry by numeric `gid`.
/// @satisfies POSIX-2024-FS-001-22
int getgrgid_r(gid_t gid, struct group* grp, char* buf, size_t buflen, struct group** result)
{
    if (result != nullptr)
        *result = nullptr;
    if (grp == nullptr || buf == nullptr || result == nullptr)
        return EINVAL;
    FILE* f = fopen("/etc/group", "r");
    if (f != nullptr) {
        char line[256] {};
        while (fgets(line, sizeof(line), f) != nullptr) {
            if (parseGroupLine(line, grp, buf, buflen) && grp->gr_gid == gid) {
                fclose(f);
                *result = grp;
                return 0;
            }
        }
        fclose(f);
    }
    if (gid == 0U) {
        if (!parseGroupLine("root:x:0:", grp, buf, buflen))
            return ERANGE;
        *result = grp;
        return 0;
    }
    return 0;
}

/// @brief Look up group entry by `name`.
/// @satisfies POSIX-2024-FS-001-22
struct group* getgrnam(const char* name)
{
    struct group* res = nullptr;
    (void)getgrnam_r(name, &g_grStatic, g_grBuf, sizeof(g_grBuf), &res);
    return res;
}

/// @brief Look up group entry by numeric `gid`.
/// @satisfies POSIX-2024-FS-001-22
struct group* getgrgid(gid_t gid)
{
    struct group* res = nullptr;
    (void)getgrgid_r(gid, &g_grStatic, g_grBuf, sizeof(g_grBuf), &res);
    return res;
}

/// @brief Rewind `/etc/group` enumeration cursor.
/// @satisfies POSIX-2024-FS-001-22
void setgrent(void)
{
    if (g_grFile != nullptr)
        rewind(g_grFile);
}

/// @brief Read next entry from `/etc/group`.
/// @satisfies POSIX-2024-FS-001-22
struct group* getgrent(void)
{
    if (g_grFile == nullptr)
        g_grFile = fopen("/etc/group", "r");
    if (g_grFile == nullptr)
        return nullptr;
    char line[256] {};
    while (fgets(line, sizeof(line), g_grFile) != nullptr) {
        if (parseGroupLine(line, &g_grStatic, g_grBuf, sizeof(g_grBuf)))
            return &g_grStatic;
    }
    return nullptr;
}

/// @brief Close `/etc/group` enumeration stream.
/// @satisfies POSIX-2024-FS-001-22
void endgrent(void)
{
    if (g_grFile != nullptr) {
        fclose(g_grFile);
        g_grFile = nullptr;
    }
}

/// @brief Invoke a compatibility system call by numeric identifier.
/// @satisfies POSIX-2024-FS-001-22
long syscall(long number, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list args;
    va_start(args, number);
    long result = -1L;
    switch (number) {
    case SYS_read: {
        const int fd       = va_arg(args, int);
        void* const buf    = va_arg(args, void*);
        const size_t count = va_arg(args, size_t);
        result             = static_cast<long>(read(fd, buf, count));
        break;
    }
    default:
        errno  = ENOSYS;
        result = -1L;
        break;
    }
    va_end(args);
    return result;
}

/// @brief Query the `SCHED_RR` round-robin quantum for a process.
/// @satisfies POSIX-2024-FS-001-23
int sched_rr_get_interval(pid_t pid, struct timespec* tp)
{
    if (tp == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (pid != 0 && kill(pid, 0) != 0)
        return -1;
    tp->tv_sec  = 0;
    tp->tv_nsec = 100000000L;
    return 0;
}

/// @brief Yield processor to another runnable thread.
/// @satisfies POSIX-2024-FS-001-23
int sched_yield(void)
{
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
    return 0;
}

/// @brief Validate a scheduling policy and priority pair against POSIX ranges.
/// @satisfies POSIX-2024-FS-001-23
bool schedPolicyPrioValid(int policy, int prio) noexcept
{
    if (policy == SCHED_FIFO || policy == SCHED_RR || policy == SCHED_SPORADIC)
        return prio >= sched_get_priority_min(policy) && prio <= sched_get_priority_max(policy);
    if (policy == SCHED_OTHER)
        return prio == 0;
    if (policy == SCHED_BATCH)
        return prio >= 0 && prio <= 99;
    return false;
}

/// @brief Test whether a `timespec` holds non-negative normalised fields.
/// @satisfies POSIX-2024-FS-001-23
bool schedTimespecValid(const struct timespec& ts) noexcept
{
    return ts.tv_sec >= 0 && ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000L;
}

/// @brief Test whether `policy` is a privileged real-time scheduling policy.
/// @satisfies POSIX-2024-FS-001-23
bool schedPolicyIsRealtime(int policy) noexcept
{
    return policy == SCHED_FIFO || policy == SCHED_RR || policy == SCHED_SPORADIC;
}

/// @brief Test whether all sporadic-server fields in `param` are zero.
/// @satisfies POSIX-2024-FS-001-23
bool schedSporadicAllZero(const struct sched_param& param) noexcept
{
    return param.sched_ss_low_priority == 0 && param.sched_ss_high_priority == 0
        && param.sched_ss_repl_period.tv_sec == 0 && param.sched_ss_repl_period.tv_nsec == 0
        && param.sched_ss_init_budget.tv_sec == 0 && param.sched_ss_init_budget.tv_nsec == 0
        && param.sched_ss_max_repl == 0;
}

/// @brief Validate sporadic-server fields of a `sched_param` for `SCHED_SPORADIC`.
/// @satisfies POSIX-2024-FS-001-23
bool schedSporadicParamValid(const struct sched_param& param) noexcept
{
    const int lo = sched_get_priority_min(SCHED_SPORADIC);
    const int hi = sched_get_priority_max(SCHED_SPORADIC);
    if (param.sched_ss_low_priority < lo || param.sched_ss_low_priority > hi)
        return false;
    if (param.sched_ss_high_priority < lo || param.sched_ss_high_priority > hi)
        return false;
    if (!schedTimespecValid(param.sched_ss_repl_period) || !schedTimespecValid(param.sched_ss_init_budget))
        return false;
    if (param.sched_ss_repl_period.tv_sec < param.sched_ss_init_budget.tv_sec
        || (param.sched_ss_repl_period.tv_sec == param.sched_ss_init_budget.tv_sec
            && param.sched_ss_repl_period.tv_nsec < param.sched_ss_init_budget.tv_nsec))
        return false;
    return param.sched_ss_max_repl >= 1 && param.sched_ss_max_repl <= SS_REPL_MAX;
}

/// @brief Check if the caller can query or change `pid`.
/// @satisfies POSIX-2024-FS-001-23
bool schedPidAllowed(pid_t pid) noexcept
{
    if (pid == 0 || pid == getpid())
        return true;
    if (geteuid() != 0) {
        errno = EPERM;
        return false;
    }
    return true;
}

/// @brief Validate target process ID existence and caller privilege for scheduling updates.
/// @satisfies POSIX-2024-FS-001-23
bool schedCanModify(pid_t pid, int policy) noexcept
{
    if ((pid != 0 && kill(pid, 0) != 0) || !schedPidAllowed(pid))
        return false;
    if (geteuid() != 0 && schedPolicyIsRealtime(policy)) {
        errno = EPERM;
        return false;
    }
    return true;
}

/// @brief Validate scheduling policy and parameter block for `sched_setscheduler`.
/// @satisfies POSIX-2024-FS-001-23
bool schedValidatePolicyParam(int policy, const struct sched_param* param) noexcept
{
    const int prio = (param != nullptr) ? param->sched_priority : 0;
    if (!schedPolicyPrioValid(policy, prio) && !(policy == SCHED_SPORADIC && prio == 0)) {
        errno = EINVAL;
        return false;
    }
    if (policy == SCHED_SPORADIC && param != nullptr && !schedSporadicAllZero(*param)
        && !schedSporadicParamValid(*param)) {
        errno = EINVAL;
        return false;
    }
    return true;
}

/// @brief Set scheduling policy and parameters for a process.
/// @satisfies POSIX-2024-FS-001-24
int sched_setscheduler(pid_t pid, int policy, const struct sched_param* param)
{
    if (!schedValidatePolicyParam(policy, param) || !schedCanModify(pid, policy))
        return -1;
    const int prio = (param != nullptr) ? param->sched_priority : 0;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetScheduler,
        static_cast<uint64_t>(pid), static_cast<uint64_t>(policy), static_cast<uint64_t>(prio), rep);
    if (rc < 0LL || rep.regs[0] != 0ULL) {
        errno = victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return -1;
    }
    return 0;
}

/// @brief Query scheduling policy for a process.
/// @satisfies POSIX-2024-FS-001-24
int sched_getscheduler(pid_t pid)
{
    if (pid != 0 && kill(pid, 0) != 0) {
        errno = ESRCH;
        return -1;
    }
    if (!schedPidAllowed(pid))
        return -1;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetScheduler, static_cast<uint64_t>(pid), 0ULL, 0ULL, rep);
    if (rc < 0LL || rep.regs[0] >= 0x8000000000000000ULL) {
        errno = victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return -1;
    }
    return static_cast<int>(static_cast<int64_t>(rep.regs[0]));
}

/// @brief Set scheduling parameters for a process.
/// @satisfies POSIX-2024-FS-001-24
int sched_setparam(pid_t pid, const struct sched_param* param)
{
    if (param == nullptr) {
        errno = EINVAL;
        return -1;
    }
    const int policy = sched_getscheduler(pid);
    if (policy < 0)
        return -1;
    if (!schedPolicyPrioValid(policy, param->sched_priority)
        || (policy == SCHED_SPORADIC && !schedSporadicParamValid(*param))) {
        errno = EINVAL;
        return -1;
    }
    if (!schedCanModify(pid, policy))
        return -1;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetParam,
        static_cast<uint64_t>(pid), static_cast<uint64_t>(param->sched_priority), 0ULL, rep);
    if (rc < 0LL || rep.regs[0] != 0ULL) {
        errno = victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return -1;
    }
    return 0;
}

/// @brief Query scheduling parameters for a process.
/// @satisfies POSIX-2024-FS-001-24
int sched_getparam(pid_t pid, struct sched_param* param)
{
    if (param == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (pid != 0 && kill(pid, 0) != 0)
        return -1;
    if (!schedPidAllowed(pid))
        return -1;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetParam, static_cast<uint64_t>(pid), 0ULL, 0ULL, rep);
    if (rc < 0LL || rep.regs[0] != 0ULL) {
        errno = victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return -1;
    }
    memset(param, 0, sizeof(*param));
    param->sched_priority = static_cast<int>(static_cast<int64_t>(rep.regs[1]));
    return 0;
}

/// @brief Query `CPU` affinity mask for process `pid`.
/// @satisfies POSIX-2024-FS-001-24
int sched_getaffinity(pid_t pid, size_t cpusetsize, cpu_set_t* mask)
{
    (void)pid;
    if (mask == nullptr || cpusetsize < sizeof(cpu_set_t)) {
        errno = EINVAL;
        return -1;
    }
    memset(mask, 0, cpusetsize);
    CPU_SET(0U, mask);
    return 0;
}

/// @brief Update `CPU` affinity mask for process `pid`.
/// @satisfies POSIX-2024-FS-001-24
int sched_setaffinity(pid_t pid, size_t cpusetsize, const cpu_set_t* mask)
{
    (void)pid;
    if (mask == nullptr || cpusetsize < sizeof(cpu_set_t)) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

/// @brief Query maximum priority value for `policy`.
/// @satisfies POSIX-2024-FS-001-24
int sched_get_priority_max(int policy)
{
    if (policy == SCHED_OTHER)
        return 0;
    if (policy == SCHED_FIFO || policy == SCHED_RR || policy == SCHED_SPORADIC)
        return 99;
    errno = EINVAL;
    return -1;
}

/// @brief Query minimum priority value for `policy`.
/// @satisfies POSIX-2024-FS-001-24
int sched_get_priority_min(int policy)
{
    if (policy == SCHED_OTHER)
        return 0;
    if (policy == SCHED_FIFO || policy == SCHED_RR || policy == SCHED_SPORADIC)
        return 1;
    errno = EINVAL;
    return -1;
}

} // extern "C"
