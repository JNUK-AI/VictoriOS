#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "../ipc/IpcClient.hpp"
#include "victorios/elf/Elf64.hpp"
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
/// @satisfies VICTORIOS-CXXABI-001-03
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

#pragma GCC visibility push(hidden)
/// @brief Internal process helper definitions.
namespace victorios::libc::proc_internal {

/// @brief Convert microkernel tick count into `struct timeval` using the ABI tick rate. @param ticks Input. @param tv
/// Input.
/// @satisfies VICTORIOS-CXXABI-001-03
void ticksToTimeval(uint64_t ticks, struct timeval& tv) noexcept
{
    const uint64_t us = ticks * victorios::abi::kUsPerTick;
    tv.tv_sec         = static_cast<time_t>(us / 1000000ULL);
    tv.tv_usec        = static_cast<suseconds_t>(us % 1000000ULL);
}

/// @brief Query calling kernel thread identifier. @return Result.
/// @satisfies VICTORIOS-CXXABI-001-03
uint64_t getSelfTid() noexcept
{
    const int64_t tid = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    return tid > 0LL ? static_cast<uint64_t>(tid) : 1ULL;
}

/// @brief Apply a `setuid`-family transition through `posix.elf`. @param change Input. @param a Input. @param b Input.
/// @return Result.
/// @satisfies VICTORIOS-CXXABI-001-03
int applyCredChangeIpc(victorios::sys::CredChange change, uint32_t a, uint32_t b) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetCreds,
        static_cast<uint64_t>(change), static_cast<uint64_t>(a), static_cast<uint64_t>(b), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

} // namespace victorios::libc::proc_internal
#pragma GCC visibility pop

namespace {
using namespace victorios::libc::proc_internal;

/// @brief Reset per-process locks and register the child thread ID after `fork`. @param pidRc Input. @param bindToken
/// Input.
/// @satisfies VICTORIOS-CXXABI-001-03
void finishForkChild(int64_t pidRc, uint64_t bindToken) noexcept
{
    victorios::libc::detail::resetIpcLock();
    victorios::libc::detail::resetHeapLock();
    victorios::libc::detail::resetMapRegistryLock();
    victorios::libc::detail::resetStdioLocks();
    __victorios_timers_reset_fork();
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage tRep {};
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::RegisterTid, getSelfTid(), static_cast<uint64_t>(pidRc), bindToken, tRep);
    }
    victorios::libc::detail::runAtForkChild();
}

/// @brief Redirect `stdin`, `stdout`, and `stderr` to `/dev/null` for `daemon`. @return Result.
/// @satisfies VICTORIOS-CXXABI-001-03
int redirectStdioToDevNull() noexcept
{
    const int fd = open("/dev/null", O_RDWR);
    if (fd < 0)
        return -1;
    const bool dupOk = dup2(fd, STDIN_FILENO) >= 0 && dup2(fd, STDOUT_FILENO) >= 0 && dup2(fd, STDERR_FILENO) >= 0;
    const int saved  = errno;
    if (fd > STDERR_FILENO)
        close(fd);
    if (!dupOk) {
        errno = saved;
        return -1;
    }
    return 0;
}

/// @brief Notify `posix.elf` of an upcoming `execve` image replacement. @param pathname Input. @param selfTid Input.
/// @return Result.
/// @satisfies VICTORIOS-CXXABI-001-03
int sendExecNotify(const char* pathname, uint64_t selfTid) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t pathLen = victorios::libc::detail::ipcClient().copyPath(pathname);
    victorios::ipc::IpcMessage nRep {};
    const int64_t nRc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ExecNotify, static_cast<uint64_t>(pathLen), selfTid, 0ULL, nRep);
    if (nRc < 0LL) {
        errno = victorios::libc::toErrno(nRc);
        return -1;
    }
    return 0;
}

/// @brief Attempt kernel-cached fast `ExecImage` execution by path. @param pathname Input. @param selfTid Input. @param
/// argv Input. @param envp Input. @param notified Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-001-03
int tryFastKernelExec(
    const char* pathname, uint64_t selfTid, char* const argv[], char* const envp[], bool& notified) noexcept
{
    const int64_t probeRc = victorios::libc::detail::syscallTransport().syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::ExecImage), __builtin_bit_cast(uint64_t, pathname),
        UINT64_MAX - 2ULL, 0ULL, 0ULL);
    if (probeRc != 0LL)
        return 1;
    if (!notified) {
        if (sendExecNotify(pathname, selfTid) != 0)
            return -1;
        notified = true;
    }
    const int64_t fastRc = victorios::libc::detail::syscallTransport().syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::ExecImage), __builtin_bit_cast(uint64_t, pathname), 0ULL,
        __builtin_bit_cast(uint64_t, argv), __builtin_bit_cast(uint64_t, envp));
    if (fastRc == -ENOENT)
        return 1;
    errno = victorios::libc::toErrno(fastRc);
    return -1;
}

/// @brief Validate `pathname` metadata and size bounds before execution.
/// @satisfies VICTORIOS-CXXABI-001-03
/// @param pathname Target executable path string.
/// @param st Output file status record populated on success.
/// @return Zero on success, or `-1` with `errno` set.
int validateExecTarget(const char* pathname, struct stat& st) noexcept
{
    if (pathname == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (stat(pathname, &st) != 0)
        return -1;
    if (S_ISDIR(st.st_mode) || (st.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) == 0U) {
        errno = EACCES;
        return -1;
    }
    if (st.st_size < 2 || st.st_size > static_cast<off_t>(victorios::abi::kMaxExecImageBytes)) {
        errno = ENOEXEC;
        return -1;
    }
    return 0;
}

/// @brief Read the full executable image from `fd` into an anonymous `mmap` buffer. @param fd Input. @param probe
/// Input. @param probeGot Input. @param total Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-001-03
uint8_t* loadExecFileBuffer(int fd, const uint8_t probe[4], ssize_t probeGot, size_t total) noexcept
{
    void* elfBuf = mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (elfBuf == MAP_FAILED) {
        (void)close(fd);
        return nullptr;
    }
    auto* dst  = static_cast<uint8_t*>(elfBuf);
    size_t off = 0U;
    for (ssize_t i = 0; i < probeGot; ++i)
        dst[off++] = probe[i];
    while (off < total) {
        const ssize_t got = read(fd, dst + off, total - off);
        if (got <= 0) {
            const int saved = got < 0 ? errno : ENOEXEC;
            (void)close(fd);
            (void)munmap(elfBuf, total);
            errno = saved;
            return nullptr;
        }
        off += static_cast<size_t>(got);
    }
    (void)close(fd);
    return dst;
}

/// @brief Skip spaces and tabs in a mapped shebang line. @param dst Input. @param total Input. @param pos Input.
/// @satisfies POSIX-2024-FD-001-04
void skipShebangSpaces(const uint8_t* dst, size_t total, size_t& pos) noexcept
{
    while (pos < total && (dst[pos] == ' ' || dst[pos] == '\t'))
        ++pos;
}

/// @brief Test whether byte `c` ends an interpreter token on a shebang line. @param c Input. @return Result.
/// @satisfies POSIX-2024-FD-001-04
bool isShebangDelim(uint8_t c) noexcept
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/// @brief Parse the interpreter path and optional argument from a `#!` line. @param dst Input. @param total Input.
/// @param interp Input. @param optArg Input. @return Result.
/// @satisfies POSIX-2024-FD-001-04
size_t parseShebangFields(const uint8_t* dst, size_t total, char interp[128], char optArg[128]) noexcept
{
    size_t pos = 2U;
    skipShebangSpaces(dst, total, pos);
    size_t iLen = 0U;
    while (pos < total && iLen + 1U < 128U && !isShebangDelim(dst[pos]))
        interp[iLen++] = static_cast<char>(dst[pos++]);
    skipShebangSpaces(dst, total, pos);
    size_t oLen = 0U;
    while (pos < total && oLen + 1U < 128U && dst[pos] != '\n' && dst[pos] != '\r')
        optArg[oLen++] = static_cast<char>(dst[pos++]);
    while (oLen > 0U && (optArg[oLen - 1U] == ' ' || optArg[oLen - 1U] == '\t'))
        --oLen;
    optArg[oLen] = '\0';
    return iLen;
}

/// @brief Parse a `#!` shebang line and recursively invoke `execve` on the interpreter. @param dst Input. @param total
/// Input. @param pathname Input. @param argv Input. @param envp Input. @return Result.
/// @satisfies POSIX-2024-FD-001-04
int execShebangScript(uint8_t* dst, size_t total, const char* pathname, char* const argv[], char* const envp[]) noexcept
{
    char interp[128] {};
    char optArg[128] {};
    const size_t iLen = parseShebangFields(dst, total, interp, optArg);
    (void)munmap(dst, total);
    if (iLen == 0U || strcmp(interp, pathname) == 0) {
        errno = ENOEXEC;
        return -1;
    }
    char* newArgv[32] {};
    size_t outIdx     = 0U;
    newArgv[outIdx++] = interp;
    if (optArg[0] != '\0')
        newArgv[outIdx++] = optArg;
    newArgv[outIdx++] = victorios::libc::unconstChar(pathname);
    if (argv != nullptr) {
        for (size_t i = 1U; argv[i] != nullptr && outIdx + 1U < 32U; ++i)
            newArgv[outIdx++] = argv[i];
    }
    return execve(interp, newArgv, envp);
}

/// @brief Test whether a 4-byte buffer starts with the ELF magic signature. @param b Input. @return Result.
/// @satisfies POSIX-2024-FD-001-04
bool isElfMagic(const uint8_t* b) noexcept
{
    return b[0] == 0x7FU && b[1] == 'E' && b[2] == 'L' && b[3] == 'F';
}

/// @brief Open and header-probe state for `execve`.
/// @satisfies POSIX-2024-FD-001-04
struct ExecOpenState {
    /// @brief Calling kernel thread ID.
    uint64_t selfTid;
    /// @brief Initial 4-byte file header probe.
    uint8_t probe[4];
    /// @brief Number of bytes stored in `probe`.
    ssize_t probeGot;
    /// @brief True after sending `ExecNotify`.
    bool notified;
};

/// @brief Open `pathname` and probe its first 4 bytes, trying kernel fast-path for ELF. @param pathname Input. @param
/// argv Input. @param envp Input. @param state Input. @return Result.
/// @satisfies POSIX-2024-FD-001-04
int openAndProbeExec(const char* pathname, char* const argv[], char* const envp[], ExecOpenState& state) noexcept
{
    int fd = open(pathname, O_RDONLY);
    if (fd < 0)
        return -1;
    state.probeGot = read(fd, state.probe, sizeof(state.probe));
    if (state.probeGot < 2) {
        const int saved = state.probeGot < 0 ? errno : ENOEXEC;
        (void)close(fd);
        errno = saved;
        return -1;
    }
    if (state.probeGot == 4 && isElfMagic(state.probe) && pathname[0] == '/') {
        (void)close(fd);
        if (tryFastKernelExec(pathname, state.selfTid, argv, envp, state.notified) < 0)
            return -1;
        state.probeGot = 0;
        return open(pathname, O_RDONLY);
    }
    return fd;
}

/// @brief Format one `PATH` candidate executable path into `cand`. @param cur Input. @param segLen Input. @param file
/// Input. @param cand Input. @param cap Input.
/// @satisfies POSIX-2024-FD-001-04
void formatExecvpCandidate(const char* cur, size_t segLen, const char* file, char* cand, size_t cap) noexcept
{
    if (segLen == 0U) {
        (void)snprintf(cand, cap, "./%s", file);
        return;
    }
    const size_t copyLen = segLen < cap - 2U ? segLen : (cap - 2U);
    (void)memcpy(cand, cur, copyLen);
    cand[copyLen] = '\0';
    if (cand[copyLen - 1U] != '/')
        (void)strncat(cand, "/", cap - strlen(cand) - 1U);
    (void)strncat(cand, file, cap - strlen(cand) - 1U);
}

/// @brief Drain any kernel-reaped child TIDs and report them to `posix.elf`.
/// @satisfies POSIX-2024-FD-001-04
void drainKernelReapedTids() noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    int64_t kExit   = 0LL;
    for (;;) {
        const int64_t reapedTid = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::WaitTid),
            0ULL, __builtin_bit_cast(uint64_t, &kExit), 1ULL);
        if (reapedTid <= 0LL)
            break;
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rRep {};
        (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::ReportReaped,
            static_cast<uint64_t>(reapedTid), static_cast<uint64_t>(kExit), 0ULL, rRep);
    }
}

/// @brief Decode raw wait status word from `posix.elf` into POSIX wait status. @param rawReg Input. @return Result.
/// @satisfies POSIX-2024-FD-001-04
int decodeWaitStatus(uint64_t rawReg) noexcept
{
    const uint32_t raw = static_cast<uint32_t>(rawReg);
    if ((raw & 0x80000000U) != 0U)
        return static_cast<int>(raw & 0x7FFFFFFFU);
    const int rawExit = static_cast<int>(static_cast<int64_t>(rawReg));
    return (rawExit >= 128 && rawExit < 160) ? (rawExit - 128) : ((rawExit & 0xFF) << 8);
}

} // namespace

using namespace victorios::libc::proc_internal;

/// @brief Duplicate the calling process address space and descriptors.
/// @satisfies POSIX-2024-FD-001-23
extern "C" pid_t fork(void)
{
    victorios::libc::detail::runAtForkPrepare();
    (void)fflush(nullptr);
    int64_t pidRc      = 0LL;
    uint64_t bindToken = 0ULL;
    uint32_t childSlot = 0U;
    int64_t kernRc     = 0LL;
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep {};
        pidRc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Fork, 0ULL, 0ULL, 0ULL, rep);
        if (pidRc < 0LL) {
            victorios::libc::detail::runAtForkParent();
            errno = victorios::libc::toErrno(pidRc);
            return -1;
        }
        bindToken = rep.regs[1];
        kernRc    = victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::ForkProcess), __builtin_bit_cast(uint64_t, &childSlot),
            0ULL, 0ULL);
        if (kernRc < 0LL) {
            victorios::ipc::IpcMessage kRep {};
            (void)victorios::libc::detail::ipcClient().posixCall(
                victorios::ipc::PosixOp::Kill, static_cast<uint64_t>(pidRc), 9ULL, 0ULL, kRep);
        } else if (kernRc > 0LL) {
            victorios::ipc::IpcMessage tRep {};
            (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::RegisterTid,
                static_cast<uint64_t>(kernRc), static_cast<uint64_t>(pidRc), bindToken, tRep);
        } else {
            // Child returns 0 below and resets inherited locks.
        }
    }
    if (kernRc < 0LL) {
        victorios::libc::detail::runAtForkParent();
        errno = victorios::libc::toErrno(kernRc);
        return -1;
    }
    if (kernRc == 0LL) {
        finishForkChild(pidRc, bindToken);
        return 0;
    }
    victorios::libc::detail::runAtForkParent();
    return static_cast<pid_t>(pidRc);
}

/// @brief Create a child process sharing memory briefly until `execve` or `_exit`.
/// @satisfies POSIX-2024-FD-001-23
extern "C" pid_t vfork(void)
{
    return fork();
}

/// @brief Detach process from terminal: chdir, redirect standard descriptors, fork, setsid.
/// @satisfies POSIX-2024-FD-001-23
extern "C" int daemon(int nochdir, int noclose)
{
    if (nochdir == 0 && chdir("/") != 0)
        return -1;
    if (noclose == 0 && redirectStdioToDevNull() != 0)
        return -1;
    const pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid > 0)
        _exit(0);
    return setsid() < 0 ? -1 : 0;
}

/// @brief Replace the current process image with an explicit environment.
/// @satisfies POSIX-2024-FD-001-23
extern "C" int execle(const char* pathname, const char* arg, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, arg);
    size_t count = 0U;
    if (arg != nullptr)
        ++count;
    while (va_arg(ap, const char*) != nullptr)
        ++count;
    char** const envp = va_arg(ap, char**);
    va_end(ap);

    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    char** argv = static_cast<char**>(malloc((count + 1U) * sizeof(char*)));
    if (argv == nullptr) {
        errno = ENOMEM;
        return -1;
    }
    va_start(ap, arg);
    size_t i = 0U;
    for (const char* a = arg; a != nullptr; a = va_arg(ap, const char*))
        argv[i++] = victorios::libc::unconstChar(a);
    va_end(ap);
    argv[count]     = nullptr;
    const int rc    = execve(pathname, argv, envp);
    const int saved = errno;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(argv);
    errno = saved;
    return rc;
}

/// @brief Execute an already-mapped ELF buffer via `ExecImage`, unmapping on failure.
/// @satisfies POSIX-2024-FD-001-23
struct ExecBufferArgs {
    /// @brief Mapped executable image bytes.
    uint8_t* dst;
    /// @brief Byte length of the mapped image.
    size_t total;
    /// @brief Executable pathname.
    const char* pathname;
    /// @brief Argument vector.
    char* const* argv;
    /// @brief Environment vector.
    char* const* envp;
};

/// @brief Validate and execute a mapped ELF buffer via `ExecImage`.
/// @satisfies POSIX-2024-FD-001-23
static int execMappedElf(const ExecBufferArgs& args, const ExecOpenState& state) noexcept
{
    const victorios::types::Span<const uint8_t> image(args.dst, args.total);
    uint16_t objType = 0U;
    if (args.total < 64U || !isElfMagic(args.dst)
        || (victorios::elf::Elf64Parser::validate(image) != victorios::elf::ParseError::Ok)
        || (victorios::elf::Elf64Parser::readObjectType(image, objType) != victorios::elf::ParseError::Ok)
        || ((objType != victorios::elf::kObjectTypeExec) && (objType != victorios::elf::kObjectTypeDyn))) {
        (void)munmap(args.dst, args.total);
        errno = ENOEXEC;
        return -1;
    }
    if (!state.notified && sendExecNotify(args.pathname, state.selfTid) != 0) {
        (void)munmap(args.dst, args.total);
        return -1;
    }
    const int64_t execRc = victorios::libc::detail::syscallTransport().syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::ExecImage), __builtin_bit_cast(uint64_t, args.dst),
        static_cast<uint64_t>(args.total), __builtin_bit_cast(uint64_t, args.argv),
        __builtin_bit_cast(uint64_t, args.envp));
    (void)munmap(args.dst, args.total);
    errno = victorios::libc::toErrno(execRc);
    return -1;
}

/// @brief Replace the current process image with executable `pathname`.
/// @satisfies POSIX-2024-FD-001-23
extern "C" int execve(const char* pathname, char* const argv[], char* const envp[])
{
    struct stat st {};
    if (validateExecTarget(pathname, st) != 0)
        return -1;

    ExecOpenState state { getSelfTid(), {}, 0, false };
    if (pathname[0] == '/' && st.st_dev <= 1) {
        const int64_t probeRc = victorios::libc::detail::syscallTransport().syscall4(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::ExecImage), __builtin_bit_cast(uint64_t, pathname),
            UINT64_MAX - 2ULL, static_cast<uint64_t>(st.st_size), 0ULL);
        if (probeRc == 0LL && tryFastKernelExec(pathname, state.selfTid, argv, envp, state.notified) < 0)
            return -1;
    }
    const int fd = openAndProbeExec(pathname, argv, envp, state);
    if (fd < 0)
        return -1;
    const size_t total = static_cast<size_t>(st.st_size);
    uint8_t* dst       = loadExecFileBuffer(fd, state.probe, state.probeGot, total);
    if (dst == nullptr)
        return -1;
    if (total >= 2U && dst[0] == '#' && dst[1] == '!')
        return execShebangScript(dst, total, pathname, argv, envp);
    return execMappedElf(ExecBufferArgs { dst, total, pathname, argv, envp }, state);
}

/// @brief Replace process image using current `environ`.
/// @satisfies POSIX-2024-FD-001-23
extern "C" int execv(const char* pathname, char* const argv[])
{
    return execve(pathname, argv, environ);
}

/// @brief Replace process image searching `PATH` when `file` lacks `'/'`.
/// @satisfies POSIX-2024-FD-001-23
extern "C" int execvp(const char* file, char* const argv[])
{
    if (file == nullptr || file[0] == '\0') {
        errno = ENOENT;
        return -1;
    }
    if (strchr(file, '/') != nullptr)
        return execve(file, argv, environ);

    const char* pathEnv = getenv("PATH");
    if (pathEnv == nullptr || pathEnv[0] == '\0')
        pathEnv = _PATH_DEFPATH;

    char cand[PATH_MAX] {};
    int lastErr     = ENOENT;
    const char* cur = pathEnv;
    while (*cur != '\0') {
        const char* colon   = strchr(cur, ':');
        const size_t segLen = colon != nullptr ? static_cast<size_t>(colon - cur) : strlen(cur);
        formatExecvpCandidate(cur, segLen, file, cand, sizeof(cand));
        (void)execve(cand, argv, environ);
        if (errno == EACCES)
            lastErr = EACCES;
        if (colon == nullptr)
            break;
        cur = colon + 1;
    }
    errno = lastErr;
    return -1;
}

/// @brief Replace process image with variadic arguments.
/// @satisfies POSIX-2024-FD-001-23
extern "C" int execl(const char* pathname, const char* arg, ...)
{
    char* argv[64] {};
    argv[0]    = victorios::libc::unconstChar(arg);
    size_t idx = 1U;
    if (arg != nullptr) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
        va_list ap;
        va_start(ap, arg);
        while (idx + 1U < 64U) {
            char* next  = va_arg(ap, char*);
            argv[idx++] = next;
            if (next == nullptr)
                break;
        }
        va_end(ap);
    }
    argv[63] = nullptr;
    return execve(pathname, argv, environ);
}

/// @brief Replace process image searching `PATH` with variadic arguments.
/// @satisfies POSIX-2024-FD-001-24
extern "C" int execlp(const char* file, const char* arg, ...)
{
    char* argv[64] {};
    argv[0]    = victorios::libc::unconstChar(arg);
    size_t idx = 1U;
    if (arg != nullptr) {
        // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
        va_list ap;
        va_start(ap, arg);
        while (idx + 1U < 64U) {
            char* next  = va_arg(ap, char*);
            argv[idx++] = next;
            if (next == nullptr)
                break;
        }
        va_end(ap);
    }
    argv[63] = nullptr;
    return execvp(file, argv);
}

/// @brief Wait for child `pid` and optionally collect resource usage.
/// @satisfies POSIX-2024-FD-001-24
extern "C" pid_t wait4(pid_t pid, int* status, int options, struct rusage* rusage)
{
    if (rusage != nullptr)
        (void)memset(rusage, 0, sizeof(*rusage));
    auto& transport     = victorios::libc::detail::syscallTransport();
    uint32_t yieldSpins = 0U;

    for (;;) {
        drainKernelReapedTids();
        victorios::ipc::IpcMessage rep {};
        int64_t rc = 0LL;
        {
            victorios::libc::detail::IpcLockGuard lock;
            rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::WaitPid,
                static_cast<uint64_t>(static_cast<int64_t>(pid)), static_cast<uint64_t>(options), 0ULL, rep);
        }
        if (rc == victorios::abi::kErrAgain) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
            continue;
        }
        if (rc < 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        if (rc > 0LL) {
            if (__victorios_sigchld_ignored != 0)
                continue;
            if (rusage != nullptr) {
                ticksToTimeval(rep.regs[2], rusage->ru_utime);
                ticksToTimeval(rep.regs[3], rusage->ru_stime);
            }
            if (status != nullptr)
                *status = decodeWaitStatus(rep.regs[1]);
            return static_cast<pid_t>(rc);
        }
        if ((options & WNOHANG) != 0)
            return 0;
        if (yieldSpins < 16U) {
            ++yieldSpins;
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
            continue;
        }
        int waiter = 0;
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            __builtin_bit_cast(uint64_t, &waiter), 0ULL, 1ULL);
    }
}

/// @brief Wait for child process `pid` to change state.
/// @satisfies POSIX-2024-FD-001-24
extern "C" pid_t waitpid(pid_t pid, int* status, int options)
{
    return wait4(pid, status, options, nullptr);
}

/// @brief Wait for any child process to change state.
/// @satisfies POSIX-2024-FD-001-24
extern "C" pid_t wait(int* status)
{
    return wait4(-1, status, 0, nullptr);
}

/// @brief Wait for any child process and optionally collect resource usage.
/// @satisfies POSIX-2024-FD-001-24
extern "C" pid_t wait3(int* status, int options, struct rusage* rusage)
{
    return wait4(-1, status, options, rusage);
}

/// @brief Wait for a child matching `idtype` and `id` and fill `infop`.
/// @satisfies POSIX-2024-FD-001-24
extern "C" int waitid(idtype_t idtype, id_t id, siginfo_t* infop, int options)
{
    pid_t target = -1;
    if (idtype == P_PID)
        target = static_cast<pid_t>(id);
    else if (idtype == P_PGID)
        target = -static_cast<pid_t>(id);
    int status         = 0;
    const pid_t reaped = waitpid(target, &status, options);
    if (reaped < 0)
        return -1;
    if (infop != nullptr) {
        (void)memset(infop, 0, sizeof(*infop));
        if (reaped > 0) {
            infop->si_signo = SIGCHLD;
            infop->si_pid   = reaped;
            if (WIFSIGNALED(status)) {
                infop->si_code   = CLD_KILLED;
                infop->si_status = WTERMSIG(status);
            } else {
                infop->si_code   = CLD_EXITED;
                infop->si_status = WEXITSTATUS(status);
            }
        }
    }
    return 0;
}
