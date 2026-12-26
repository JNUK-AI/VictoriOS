#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/libc/MadviseOps.hpp"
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
/// @satisfies VICTORIOS-CXXABI-004-02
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

namespace {

/// @brief Tracked child `PID` for open `popen()` stream slots.
/// @satisfies VICTORIOS-CXXABI-004-02
struct PopenEntry {
    /// @brief Stream pointer returned by `popen`.
    FILE* stream { nullptr };
    /// @brief Spawned child process ID.
    pid_t pid { -1 };
};

/// @brief Maximum concurrent `popen` streams tracked by `libc`.
constexpr size_t kMaxPopenSlots = 16U;

/// @brief Active `popen` stream table.
PopenEntry g_popenTable[kMaxPopenSlots] {};

/// @brief Record a `popen` stream and child process ID pair in `g_popenTable`. @param stream Input. @param pid Input.
/// @satisfies VICTORIOS-CXXABI-004-02
void registerPopenSlot(FILE* stream, pid_t pid) noexcept
{
    for (size_t i = 0U; i < kMaxPopenSlots; ++i) {
        if (g_popenTable[i].stream == nullptr) {
            g_popenTable[i].stream = stream;
            g_popenTable[i].pid    = pid;
            return;
        }
    }
}

} // namespace

using namespace victorios::libc::proc_internal;

/// @brief Execute shell `command` via `/bin/sh -c`.
/// @satisfies VICTORIOS-CXXABI-004-02
extern "C" int system(const char* command)
{
    if (command == nullptr)
        return 1;
    const pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        char* const argv[] = { victorios::libc::unconstChar("sh"), victorios::libc::unconstChar("-c"),
            victorios::libc::unconstChar(command), nullptr };
        (void)execve(_PATH_BSHELL, argv, environ);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0)
        return -1;
    return status;
}

/// @brief Child process body for `popen`: wire pipe end and exec `/bin/sh -c`.
/// @satisfies VICTORIOS-CXXABI-004-02
[[noreturn]] static void execPopenChild(const int fds[2], bool isRead, const char* command) noexcept
{
    (void)dup2(isRead ? fds[1] : fds[0], isRead ? STDOUT_FILENO : STDIN_FILENO);
    (void)close(fds[0]);
    (void)close(fds[1]);
    char* const argv[] = { victorios::libc::unconstChar("sh"), victorios::libc::unconstChar("-c"),
        victorios::libc::unconstChar(command), nullptr };
    (void)execve(_PATH_BSHELL, argv, environ);
    _exit(127);
}

/// @brief Open a pipe stream running shell `command` in `"r"` or `"w"` mode.
/// @satisfies VICTORIOS-CXXABI-004-02
extern "C" FILE* popen(const char* command, const char* type)
{
    if (command == nullptr || type == nullptr || (type[0] != 'r' && type[0] != 'w')) {
        errno = EINVAL;
        return nullptr;
    }
    int fds[2] { -1, -1 };
    if (pipe(fds) != 0)
        return nullptr;
    const pid_t pid = fork();
    if (pid < 0) {
        (void)close(fds[0]);
        (void)close(fds[1]);
        return nullptr;
    }
    const bool isRead = (type[0] == 'r');
    if (pid == 0)
        execPopenChild(fds, isRead, command);
    const int parentFd = isRead ? fds[0] : fds[1];
    (void)close(isRead ? fds[1] : fds[0]);
    FILE* stream = fdopen(parentFd, type);
    if (stream == nullptr) {
        (void)close(parentFd);
        return nullptr;
    }
    registerPopenSlot(stream, pid);
    return stream;
}

/// @brief Close a pipe stream opened by `popen` and return child wait status.
/// @satisfies VICTORIOS-CXXABI-004-02
extern "C" int pclose(FILE* stream)
{
    pid_t pid = -1;
    for (size_t i = 0U; i < kMaxPopenSlots; ++i) {
        if (g_popenTable[i].stream == stream) {
            pid                    = g_popenTable[i].pid;
            g_popenTable[i].stream = nullptr;
            g_popenTable[i].pid    = -1;
            break;
        }
    }
    (void)fclose(stream);
    if (pid < 0) {
        errno = ECHILD;
        return -1;
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0)
        return -1;
    return status;
}

/// @brief Return system memory page size in bytes.
/// @satisfies VICTORIOS-CXXABI-004-02
extern "C" int getpagesize(void)
{
    return 4096;
}

namespace {

/// @brief Key-value entry mapping a `_SC_*` selector to its runtime value.
/// @satisfies VICTORIOS-CXXABI-004-02
struct SysconfEntry {
    /// @brief `_SC_*` configuration identifier.
    int name;
    /// @brief Configured value returned by `sysconf`.
    long value;
};

/// @brief Static lookup table backing `sysconf`.
constexpr SysconfEntry kSysconfTable[] = {
    { _SC_PAGESIZE, 4096L },
    { _SC_CLK_TCK, 100L },
    { _SC_OPEN_MAX, OPEN_MAX },
    { _SC_NPROCESSORS_ONLN, 1L },
    { _SC_NPROCESSORS_CONF, 1L },
    { _SC_PHYS_PAGES, 65536L },
    { _SC_ARG_MAX, 65536L },
    { _SC_CHILD_MAX, 64L },
    { _SC_NGROUPS_MAX, NGROUPS_MAX },
    { _SC_LINE_MAX, 2048L },
    { _SC_GETPW_R_SIZE_MAX, 1024L },
    { _SC_GETGR_R_SIZE_MAX, 1024L },
    { _SC_HOST_NAME_MAX, 64L },
    { _SC_LOGIN_NAME_MAX, 32L },
    { _SC_SYMLOOP_MAX, 8L },
    { _SC_PATH_MAX, 256L },
    { _SC_NAME_MAX, 255L },
    { _SC_PIPE_BUF, 4096L },
    { _SC_ASYNC_IO, 202405L },
    { _SC_ASYNCHRONOUS_IO, 202405L },
    { _SC_SYNC_IO, 202405L },
    { _SC_JOB_CONTROL, 202405L },
    { _SC_SAVED_IDS, 202405L },
    { _SC_ADVISORY_INFO, 202405L },
    { _SC_BARRIERS, 202405L },
    { _SC_CLOCK_SELECTION, 202405L },
    { _SC_CPUTIME, 202405L },
    { _SC_FSYNC, 202405L },
    { _SC_IPV6, 202405L },
    { _SC_MAPPED_FILES, 202405L },
    { _SC_MEMLOCK, 202405L },
    { _SC_MEMLOCK_RANGE, 202405L },
    { _SC_MEMORY_PROTECTION, 202405L },
    { _SC_MESSAGE_PASSING, 202405L },
    { _SC_MONOTONIC_CLOCK, 202405L },
    { _SC_PRIORITIZED_IO, 202405L },
    { _SC_PRIORITY_SCHEDULING, 202405L },
    { _SC_RAW_SOCKETS, 202405L },
    { _SC_READER_WRITER_LOCKS, 202405L },
    { _SC_REALTIME_SIGNALS, 202405L },
    { _SC_REGEXP, 202405L },
    { _SC_SEMAPHORES, 202405L },
    { _SC_SHARED_MEMORY_OBJECTS, 202405L },
    { _SC_SHELL, 202405L },
    { _SC_SPAWN, 202405L },
    { _SC_SPIN_LOCKS, 202405L },
    { _SC_SYNCHRONIZED_IO, 202405L },
    { _SC_THREADS, 202405L },
    { _SC_THREAD_ATTR_STACKADDR, 202405L },
    { _SC_THREAD_ATTR_STACKSIZE, 202405L },
    { _SC_THREAD_CPUTIME, 202405L },
    { _SC_THREAD_PRIORITY_SCHEDULING, 202405L },
    { _SC_THREAD_PRIO_INHERIT, 202405L },
    { _SC_THREAD_PRIO_PROTECT, 202405L },
    { _SC_THREAD_PROCESS_SHARED, 202405L },
    { _SC_THREAD_SAFE_FUNCTIONS, 202405L },
    { _SC_THREAD_THREADS_MAX, 202405L },
    { _SC_TIMEOUTS, 202405L },
    { _SC_TIMERS, 202405L },
    { _SC_TYPED_MEMORY_OBJECTS, 202405L },
    { _SC_2_VERSION, 202405L },
    { _SC_XOPEN_REALTIME, 1L },
    { _SC_XOPEN_REALTIME_THREADS, 1L },
    { _SC_XOPEN_SHM, 1L },
    { _SC_XOPEN_UNIX, 1L },
    { _SC_XOPEN_ENH_I18N, 1L },
    { _SC_XOPEN_VERSION, 800L },
    { _SC_VERSION, 202405L },
    { _SC_STREAM_MAX, 32L },
    { _SC_TZNAME_MAX, 16L },
    { _SC_AIO_LISTIO_MAX, SEM_NSEMS_MAX },
    { _SC_AIO_MAX, SEM_NSEMS_MAX },
    { _SC_AIO_PRIO_DELTA_MAX, SEM_NSEMS_MAX },
    { _SC_DELAYTIMER_MAX, SEM_NSEMS_MAX },
    { _SC_MQ_OPEN_MAX, SEM_NSEMS_MAX },
    { _SC_MQ_PRIO_MAX, SEM_NSEMS_MAX },
    { _SC_RTSIG_MAX, SEM_NSEMS_MAX },
    { _SC_SEM_NSEMS_MAX, SEM_NSEMS_MAX },
    { _SC_SEM_VALUE_MAX, 64L },
    { _SC_TIMER_MAX, 64L },
    { _SC_IOV_MAX, 64L },
    { _SC_THREAD_DESTRUCTOR_ITERATIONS, 64L },
    { _SC_THREAD_KEYS_MAX, 64L },
    { _SC_ATEXIT_MAX, 64L },
    { _SC_BC_BASE_MAX, 64L },
    { _SC_BC_DIM_MAX, 64L },
    { _SC_BC_SCALE_MAX, 64L },
    { _SC_BC_STRING_MAX, 64L },
    { _SC_COLL_WEIGHTS_MAX, 64L },
    { _SC_EXPR_NEST_MAX, 64L },
    { _SC_RE_DUP_MAX, 64L },
    { _SC_SIGQUEUE_MAX, 128L },
    { _SC_THREAD_STACK_MIN, 16384L },
    { _SC_TRACE, 202405L },
    { _SC_TRACE_EVENT_FILTER, 202405L },
    { _SC_TRACE_EVENT_NAME_MAX, 202405L },
    { _SC_TRACE_INHERIT, 202405L },
    { _SC_TRACE_LOG, 202405L },
    { _SC_TRACE_NAME_MAX, 202405L },
    { _SC_TRACE_SYS_MAX, 202405L },
    { _SC_TRACE_USER_EVENT_MAX, 202405L },
    { _SC_XOPEN_CRYPT, 202405L },
    { _SC_SPORADIC_SERVER, 202405L },
    { _SC_THREAD_SPORADIC_SERVER, 202405L },
    { _SC_THREAD_ROBUST_PRIO_INHERIT, -1L },
    { _SC_THREAD_ROBUST_PRIO_PROTECT, -1L },
    { _SC_2_C_BIND, -1L },
    { _SC_2_C_DEV, -1L },
    { _SC_2_FORT_DEV, -1L },
    { _SC_2_FORT_RUN, -1L },
    { _SC_2_LOCALEDEF, -1L },
    { _SC_2_PBS, -1L },
    { _SC_2_PBS_ACCOUNTING, -1L },
    { _SC_2_PBS_CHECKPOINT, -1L },
    { _SC_2_PBS_LOCATE, -1L },
    { _SC_2_PBS_MESSAGE, -1L },
    { _SC_2_PBS_TRACK, -1L },
    { _SC_2_SW_DEV, -1L },
    { _SC_2_UPE, -1L },
    { _SC_2_CHAR_TERM, -1L },
    { _SC_XOPEN_STREAMS, -1L },
    { _SC_XOPEN_UUCP, -1L },
    { _SC_V7_ILP32_OFF32, -1L },
    { _SC_V7_ILP32_OFFBIG, -1L },
    { _SC_V7_LP64_OFF64, -1L },
    { _SC_V7_LPBIG_OFFBIG, -1L },
};

} // namespace

/// @brief Query runtime system configuration value for `name`.
/// @satisfies POSIX-2024-FD-001-11
extern "C" long sysconf(int name)
{
    for (const SysconfEntry& entry : kSysconfTable) {
        if (entry.name == name)
            return entry.value;
    }
    errno = EINVAL;
    return -1L;
}

/// @brief Query a system configuration string for `name`.
/// @satisfies POSIX-2024-FD-001-11
extern "C" size_t confstr(int name, char* buf, size_t len)
{
    const char* value = nullptr;
    switch (name) {
    case _CS_PATH:
        value = "/bin:/usr/bin";
        break;
    case _CS_NAME_MAX:
    case _CS_LINE_MAX:
        value = "255";
        break;
    case _CS_POSIX_VERSION:
        value = "202405";
        break;
    case _CS_V7_VERSION:
        value = "200809";
        break;
    default:
        errno = EINVAL;
        return 0U;
    }
    if (buf == nullptr || len == 0U)
        return victorios::libc::strLen(value) + 1U;
    const size_t vlen = victorios::libc::strLen(value);
    const size_t copy = vlen < len - 1U ? vlen : len - 1U;
    (void)victorios::libc::memCpy(buf, value, copy);
    buf[copy] = '\0';
    return copy + 1U;
}

/// @brief Shared pathconf/fpathconf value table for `_PC_*` identifiers.
/// @satisfies POSIX-2024-FD-001-11
static long posixPathConfValue(int name) noexcept
{
    switch (name) {
    case _PC_PATH_MAX:
        return 256L;
    case _PC_NAME_MAX:
        return 255L;
    case _PC_PIPE_BUF:
        return 4096L;
    case _PC_NO_TRUNC:
        return 1L;
    case _PC_ASYNC_IO:
    case _PC_SYNC_IO:
        return 0L;
    case _PC_LINK_MAX:
        return 8L;
    case _PC_FILESIZEBITS:
        return 64L;
    case _PC_VDISABLE:
        return 0L;
    case _PC_ARG_MAX:
        return 65536L;
    case _PC_OPEN_MAX:
        return OPEN_MAX;
    default:
        return -1L;
    }
}

/// @brief Query a path-dependent configuration value for `path`.
/// @satisfies POSIX-2024-FD-001-11
extern "C" long pathconf(const char* path, int name)
{
    if (path == nullptr) {
        errno = EINVAL;
        return -1L;
    }
    const long v = posixPathConfValue(name);
    if (v < 0L)
        errno = EINVAL;
    return v;
}

/// @brief Query a descriptor-dependent configuration value for `fd`.
/// @satisfies POSIX-2024-FD-001-11
extern "C" long fpathconf(int fd, int name)
{
    if (fd < 0) {
        errno = EBADF;
        return -1L;
    }
    const long v = posixPathConfValue(name);
    if (v < 0L)
        errno = EINVAL;
    return v;
}

/// @brief Advise the kernel about expected access patterns for `fd`.
/// @satisfies POSIX-2024-FD-001-11
extern "C" int posix_fadvise(int fd, off_t offset, off_t len, int advice)
{
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    if (offset < 0 || len < 0) {
        errno = EINVAL;
        return -1;
    }
    (void)len;
    switch (advice) {
    case POSIX_FADV_NORMAL:
    case POSIX_FADV_SEQUENTIAL:
    case POSIX_FADV_RANDOM:
    case POSIX_FADV_NOREUSE:
    case POSIX_FADV_WILLNEED:
    case POSIX_FADV_DONTNEED:
        return 0;
    default:
        errno = EINVAL;
        return -1;
    }
}

/// @brief Advise the kernel about memory usage for the address range.
/// @satisfies POSIX-2024-FD-001-11
extern "C" int posix_madvise(void* addr, size_t len, int advice)
{
    if (addr == nullptr && len > 0U) {
        errno = EINVAL;
        return -1;
    }
    switch (advice) {
    case POSIX_MADV_NORMAL:
    case POSIX_MADV_RANDOM:
    case POSIX_MADV_SEQUENTIAL:
    case POSIX_MADV_WILLNEED:
    case POSIX_MADV_DONTNEED:
        return 0;
    default:
        errno = EINVAL;
        return -1;
    }
}

/// @brief Validate and accept memory-access advice for a `4 kB`-aligned address range.
/// @satisfies VICTORIOS-CXXABI-004-02
/// @param addr Page-aligned starting virtual address.
/// @param len Byte length of the advised region.
/// @param advice `MADV_*` advice constant.
/// @return Zero on success, or `-1` with `errno` set to `EINVAL`.
extern "C" int madvise(void* addr, size_t len, int advice)
{
    if (!victorios::libc::isValidMadviseRequest(__builtin_bit_cast(uint64_t, addr), len, advice)) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

/// @brief Preallocate storage for `fd` up to `offset + len` bytes.
/// @satisfies POSIX-2024-FD-001-11
extern "C" int posix_fallocate(int fd, off_t offset, off_t len)
{
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    if (offset < 0 || len <= 0) {
        errno = EINVAL;
        return -1;
    }
    struct stat st {};
    if (fstat(fd, &st) != 0)
        return -1;
    const off_t target = offset + len;
    if (static_cast<off_t>(st.st_size) < target)
        return ftruncate(fd, target);
    return 0;
}

/// @brief Populate `info` with system uptime and memory statistics.
/// @satisfies POSIX-2024-FD-001-11
extern "C" int sysinfo(struct sysinfo* info)
{
    if (info == nullptr) {
        errno = EINVAL;
        return -1;
    }
    (void)memset(info, 0, sizeof(*info));
    const int64_t ticks = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    info->uptime = ticks > 0LL ? static_cast<long>(ticks / static_cast<int64_t>(victorios::abi::kTimerHz)) : 1L;
    uint64_t mem[2] { 0ULL, 0ULL };
    if (victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::MemInfo), __builtin_bit_cast(uint64_t, &mem[0]), 0ULL,
            0ULL)
        == 0LL) {
        info->totalram = static_cast<unsigned long>(mem[0]);
        info->freeram  = static_cast<unsigned long>(mem[1]);
    } else {
        info->totalram = 256UL * 1024UL * 1024UL;
        info->freeram  = 128UL * 1024UL * 1024UL;
    }
    info->procs    = 4U;
    info->mem_unit = 1U;
    return 0;
}
