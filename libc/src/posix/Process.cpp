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
extern "C" void __victorios_timers_reset_fork(void) noexcept;

extern "C" {

/// @brief Shared flag tracking whether `SIGCHLD` disposition is `SIG_IGN`.
extern int __victorios_sigchld_ignored;

} // extern "C"

namespace {

/// @brief Convert microkernel tick count into `struct timeval` using the ABI tick rate.
/// @param ticks Kernel tick count.
/// @param tv Output `timeval` structure.
void ticksToTimeval(uint64_t ticks, struct timeval& tv) noexcept
{
    const uint64_t us = ticks * victorios::abi::kUsPerTick;
    tv.tv_sec         = static_cast<time_t>(us / 1000000ULL);
    tv.tv_usec        = static_cast<suseconds_t>(us % 1000000ULL);
}

/// @brief Query calling kernel thread identifier.
/// @return Positive kernel `TID`, or `1` on fallback.
uint64_t getSelfTid() noexcept
{
    const int64_t tid = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    return tid > 0LL ? static_cast<uint64_t>(tid) : 1ULL;
}

/// @brief Tracked child `PID` for open `popen()` stream slots.
struct PopenEntry {
    /// @brief Stream pointer returned by `popen`.
    FILE* stream { nullptr };
    /// @brief Spawned child process ID.
    pid_t pid { -1 };
};

/// @brief Maximum concurrent `popen` streams tracked by `libc`.
constexpr size_t kMaxPopenSlots = 16U;

/// @brief Active `popen` stream table.
PopenEntry g_popenTable[kMaxPopenSlots] { };

/// @brief Apply a `setuid`-family transition through `posix.elf`.
/// @param change Requested transition kind.
/// @param a First identifier argument.
/// @param b Second identifier argument for `setre*` calls.
/// @return Zero on success, or `-1` with `errno` set.
int applyCredChangeIpc(victorios::sys::CredChange change, uint32_t a, uint32_t b) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetCreds,
        static_cast<uint64_t>(change), static_cast<uint64_t>(a), static_cast<uint64_t>(b), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Reset per-process locks and register the child thread ID after `fork`.
/// @param pidRc Child POSIX process identifier.
/// @param bindToken Bind token returned by `PosixOp::Fork`.
void finishForkChild(int64_t pidRc, uint64_t bindToken) noexcept
{
    victorios::libc::detail::resetIpcLock();
    victorios::libc::detail::resetHeapLock();
    victorios::libc::detail::resetMapRegistryLock();
    victorios::libc::detail::resetStdioLocks();
    __victorios_timers_reset_fork();
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage tRep { };
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::RegisterTid, getSelfTid(), static_cast<uint64_t>(pidRc), bindToken, tRep);
    }
    victorios::libc::detail::runAtForkChild();
}

/// @brief Redirect `stdin`, `stdout`, and `stderr` to `/dev/null` for `daemon`.
/// @return Zero on success, or `-1` with `errno` set.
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

/// @brief Notify `posix.elf` of an upcoming `execve` image replacement.
/// @param pathname Target executable path.
/// @param selfTid Calling kernel thread identifier.
/// @return Zero on success, or `-1` with `errno` set.
int sendExecNotify(const char* pathname, uint64_t selfTid) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    const size_t pathLen = victorios::libc::detail::ipcClient().copyPath(pathname);
    victorios::ipc::IpcMessage nRep { };
    const int64_t nRc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::ExecNotify, static_cast<uint64_t>(pathLen), selfTid, 0ULL, nRep);
    if (nRc < 0LL) {
        errno = victorios::libc::toErrno(nRc);
        return -1;
    }
    return 0;
}

/// @brief Attempt kernel-cached fast `ExecImage` execution by path.
/// @param pathname Absolute executable path.
/// @param selfTid Calling kernel thread identifier.
/// @param argv Argument vector.
/// @param envp Environment vector.
/// @param notified Output flag set to true after sending `ExecNotify`.
/// @return `1` to fall back to reading the file, or `-1` on fatal error (`errno` set).
int tryFastKernelExec(
    const char* pathname, uint64_t selfTid, char* const argv[], char* const envp[], bool& notified) noexcept
{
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

/// @brief Validate `pathname` metadata before executing it.
/// @param pathname Executable path string.
/// @param st Output stat record.
/// @return Zero on valid executable, or `-1` with `errno` set.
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
    if (st.st_size < 2 || st.st_size > 4194304) {
        errno = ENOEXEC;
        return -1;
    }
    return 0;
}

/// @brief Read the full executable image from `fd` into an anonymous `mmap` buffer.
/// @param fd Open file descriptor (closed on return).
/// @param probe Initial bytes already read from `fd`.
/// @param probeGot Number of valid bytes in `probe`.
/// @param total Total byte size of the file.
/// @return Mapped buffer pointer, or `nullptr` with `errno` set.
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

/// @brief Skip spaces and tabs in a mapped shebang line.
/// @param dst Mapped file buffer.
/// @param total Buffer length.
/// @param pos Cursor advanced past horizontal whitespace.
void skipShebangSpaces(const uint8_t* dst, size_t total, size_t& pos) noexcept
{
    while (pos < total && (dst[pos] == ' ' || dst[pos] == '\t'))
        ++pos;
}

/// @brief Test whether byte `c` ends an interpreter token on a shebang line.
/// @param c Byte to classify.
/// @return True for space, tab, carriage return, or line feed.
bool isShebangDelim(uint8_t c) noexcept
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

/// @brief Parse the interpreter path and optional argument from a `#!` line.
/// @param dst Mapped file buffer starting with `#!`.
/// @param total Buffer length.
/// @param interp Output interpreter buffer (`128` bytes).
/// @param optArg Output optional argument buffer (`128` bytes).
/// @return Interpreter path length in bytes.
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

/// @brief Parse a `#!` shebang line and recursively invoke `execve` on the interpreter.
/// @param dst Mapped file bytes starting with `#!`.
/// @param total Byte length of `dst` (unmapped before returning or execing).
/// @param pathname Script pathname.
/// @param argv Original argument vector.
/// @param envp Environment vector.
/// @return Only returns `-1` on error.
int execShebangScript(uint8_t* dst, size_t total, const char* pathname, char* const argv[], char* const envp[]) noexcept
{
    char interp[128] { };
    char optArg[128] { };
    const size_t iLen = parseShebangFields(dst, total, interp, optArg);
    (void)munmap(dst, total);
    if (iLen == 0U || strcmp(interp, pathname) == 0) {
        errno = ENOEXEC;
        return -1;
    }
    char* newArgv[32] { };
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

/// @brief Test whether a 4-byte buffer starts with the ELF magic signature.
/// @param b Four-byte header buffer.
/// @return True when `b` equals `\x7fELF`.
bool isElfMagic(const uint8_t* b) noexcept
{
    return b[0] == 0x7FU && b[1] == 'E' && b[2] == 'L' && b[3] == 'F';
}

/// @brief Open and header-probe state for `execve`.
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

/// @brief Open `pathname` and probe its first 4 bytes, trying kernel fast-path for ELF.
/// @param pathname Executable path.
/// @param argv Argument vector.
/// @param envp Environment vector.
/// @param state Input/output open and probe state.
/// @return Open file descriptor, or `-1` on error.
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

/// @brief Format one `PATH` candidate executable path into `cand`.
/// @param cur Start of current `PATH` segment.
/// @param segLen Length of current `PATH` segment.
/// @param file Executable filename.
/// @param cand Destination path buffer.
/// @param cap Capacity of `cand` in bytes.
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
        victorios::ipc::IpcMessage rRep { };
        (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::ReportReaped,
            static_cast<uint64_t>(reapedTid), static_cast<uint64_t>(kExit), 0ULL, rRep);
    }
}

/// @brief Decode raw wait status word from `posix.elf` into POSIX wait status.
/// @param rawReg Raw status register value.
/// @return Decoded POSIX wait status integer.
int decodeWaitStatus(uint64_t rawReg) noexcept
{
    const uint32_t raw = static_cast<uint32_t>(rawReg);
    if ((raw & 0x80000000U) != 0U)
        return static_cast<int>(raw & 0x7FFFFFFFU);
    const int rawExit = static_cast<int>(static_cast<int64_t>(rawReg));
    return (rawExit >= 128 && rawExit < 160) ? (rawExit - 128) : ((rawExit & 0xFF) << 8);
}

/// @brief Record a `popen` stream and child process ID pair in `g_popenTable`.
/// @param stream Opened `FILE` stream.
/// @param pid Child process ID.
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

/// @brief Duplicate the calling process address space and descriptors.
/// @return Child `PID` to parent, `0` to child, or `-1` on error.
extern "C" pid_t fork(void)
{
    victorios::libc::detail::runAtForkPrepare();
    (void)fflush(nullptr);
    int64_t pidRc      = 0LL;
    uint64_t bindToken = 0ULL;
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep { };
        pidRc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Fork, 0ULL, 0ULL, 0ULL, rep);
        if (pidRc < 0LL) {
            victorios::libc::detail::runAtForkParent();
            errno = victorios::libc::toErrno(pidRc);
            return -1;
        }
        bindToken = rep.regs[1];
    }

    uint32_t childSlot   = 0U;
    const int64_t kernRc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::ForkProcess), __builtin_bit_cast(uint64_t, &childSlot),
        0ULL, 0ULL);
    if (kernRc < 0LL) {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage kRep { };
        (void)victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Kill, static_cast<uint64_t>(pidRc), 9ULL, 0ULL, kRep);
        victorios::libc::detail::runAtForkParent();
        errno = victorios::libc::toErrno(kernRc);
        return -1;
    }
    if (kernRc == 0LL) {
        finishForkChild(pidRc, bindToken);
        return 0;
    }
    {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage tRep { };
        (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::RegisterTid,
            static_cast<uint64_t>(kernRc), static_cast<uint64_t>(pidRc), bindToken, tRep);
    }
    victorios::libc::detail::runAtForkParent();
    return static_cast<pid_t>(pidRc);
}

/// @brief Create a child process sharing memory briefly until `execve` or `_exit`.
/// @return Child `PID` to parent, `0` to child, or `-1` on error.
extern "C" pid_t vfork(void)
{
    return fork();
}

/// @brief Detach process from terminal: chdir, redirect standard descriptors, fork, setsid.
/// @param nochdir Non-zero to keep the current working directory.
/// @param noclose Non-zero to keep standard descriptors open.
/// @return Zero in the daemon child, `-1` on error (no fork happens on early failure).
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
/// @param pathname Executable path.
/// @param arg First argument (argv[0]); further arguments follow, `NULL`-terminated.
/// @return Only returns `-1` on error; the last vararg is the `envp` vector.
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
/// @param dst Mapped ELF image buffer.
/// @param total Byte length of `dst`.
/// @param pathname Executable path.
/// @param argv Argument vector.
/// @param envp Environment vector.
/// @param state Exec open/notify state.
/// @return Only returns `-1` on error.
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
/// @param args Mapped image and exec arguments.
/// @param state Open/notify state.
/// @return Only returns `-1` on error.
static int execMappedElf(const ExecBufferArgs& args, const ExecOpenState& state) noexcept
{
    if (args.total < 64U || !isElfMagic(args.dst)) {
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
/// @param pathname Executable path.
/// @param argv Null-terminated argument vector.
/// @param envp Null-terminated environment vector.
/// @return Only returns `-1` on error.
extern "C" int execve(const char* pathname, char* const argv[], char* const envp[])
{
    struct stat st { };
    if (validateExecTarget(pathname, st) != 0)
        return -1;

    ExecOpenState state { getSelfTid(), { }, 0, false };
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
/// @param pathname Executable path.
/// @param argv Null-terminated argument vector.
/// @return Only returns `-1` on error.
extern "C" int execv(const char* pathname, char* const argv[])
{
    return execve(pathname, argv, environ);
}

/// @brief Replace process image searching `PATH` when `file` lacks `'/'`.
/// @param file Executable filename or path.
/// @param argv Null-terminated argument vector.
/// @return Only returns `-1` on error.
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

    char cand[PATH_MAX] { };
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
/// @param pathname Executable path.
/// @param arg First argument followed by `NULL`-terminated list.
/// @return Only returns `-1` on error.
extern "C" int execl(const char* pathname, const char* arg, ...)
{
    char* argv[64] { };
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
/// @param file Executable filename or path.
/// @param arg First argument followed by `NULL`-terminated list.
/// @return Only returns `-1` on error.
extern "C" int execlp(const char* file, const char* arg, ...)
{
    char* argv[64] { };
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
/// @param pid Target child `PID` selector.
/// @param status Optional output status pointer.
/// @param options Wait options (`WNOHANG`, `WUNTRACED`).
/// @param rusage Optional resource usage output pointer.
/// @return Reaped child process ID, `0` under `WNOHANG`, or `-1`.
extern "C" pid_t wait4(pid_t pid, int* status, int options, struct rusage* rusage)
{
    if (rusage != nullptr)
        (void)memset(rusage, 0, sizeof(*rusage));
    auto& transport     = victorios::libc::detail::syscallTransport();
    uint32_t yieldSpins = 0U;

    for (;;) {
        drainKernelReapedTids();
        victorios::ipc::IpcMessage rep { };
        int64_t rc = 0LL;
        {
            victorios::libc::detail::IpcLockGuard lock;
            rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::WaitPid,
                static_cast<uint64_t>(static_cast<int64_t>(pid)), static_cast<uint64_t>(options), 0ULL, rep);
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
/// @param pid Target child `PID` selector.
/// @param status Optional output status pointer.
/// @param options Wait options.
/// @return Reaped child process ID, `0` under `WNOHANG`, or `-1`.
extern "C" pid_t waitpid(pid_t pid, int* status, int options)
{
    return wait4(pid, status, options, nullptr);
}

/// @brief Wait for any child process to change state.
/// @param status Optional output status pointer.
/// @return Reaped child process ID, or `-1`.
extern "C" pid_t wait(int* status)
{
    return wait4(-1, status, 0, nullptr);
}

/// @brief Wait for any child process and optionally collect resource usage.
/// @param status Optional output status pointer.
/// @param options Wait options.
/// @param rusage Optional resource usage output pointer.
/// @return Reaped child process ID, or `-1`.
extern "C" pid_t wait3(int* status, int options, struct rusage* rusage)
{
    return wait4(-1, status, options, rusage);
}

/// @brief Wait for a child matching `idtype` and `id` and fill `infop`.
/// @param idtype Selector kind (`P_ALL`, `P_PID`, `P_PGID`).
/// @param id Process or group identifier.
/// @param infop Output signal info structure.
/// @param options Wait options.
/// @return Zero on success, or `-1`.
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

/// @brief Execute shell `command` via `/bin/sh -c`.
/// @param command Null-terminated shell command, or `NULL` to probe availability.
/// @return Wait status or `1` when probing with `NULL`.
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
/// @param fds Pipe file descriptor pair.
/// @param isRead True when parent reads from child stdout.
/// @param command Shell command string.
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
/// @param command Shell command string.
/// @param type Pipe direction (`"r"` or `"w"`).
/// @return Opened `FILE` stream, or `NULL`.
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
/// @param stream Pipe stream pointer.
/// @return Child exit status, or `-1`.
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

/// @brief Query parent process identifier of the calling process.
/// @return Parent process ID.
extern "C" pid_t getppid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetPpid, 0ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<pid_t>(rc) : 1;
}

/// @brief Query real user identifier.
/// @return Real user ID.
extern "C" uid_t getuid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 1ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<uid_t>(rep.regs[2] & 0xFFFFFFFFULL) : 0U;
}

/// @brief Query effective user identifier.
/// @return Effective user ID.
extern "C" uid_t geteuid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 1ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<uid_t>(rep.regs[2] >> 32U) : 0U;
}

/// @brief Query real group identifier.
/// @return Real group ID.
extern "C" gid_t getgid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 1ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<gid_t>(rep.regs[3] & 0xFFFFFFFFULL) : 0U;
}

/// @brief Query effective group identifier.
/// @return Effective group ID.
extern "C" gid_t getegid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetCreds, 1ULL, 0ULL, 0ULL, rep);
    return rc >= 0LL ? static_cast<gid_t>(rep.regs[3] >> 32U) : 0U;
}

/// @brief Set user identifier of the calling process.
/// @param uid New user ID.
/// @return Zero on success, or `-1`.
extern "C" int setuid(uid_t uid)
{
    return applyCredChangeIpc(victorios::sys::CredChange::SetUid, static_cast<uint32_t>(uid), 0U);
}

/// @brief Set effective user identifier.
/// @param uid New effective user ID.
/// @return Zero on success, or `-1`.
extern "C" int seteuid(uid_t uid)
{
    return applyCredChangeIpc(victorios::sys::CredChange::SetEuid, static_cast<uint32_t>(uid), 0U);
}

/// @brief Set group identifier of the calling process.
/// @param gid New group ID.
/// @return Zero on success, or `-1`.
extern "C" int setgid(gid_t gid)
{
    return applyCredChangeIpc(victorios::sys::CredChange::SetGid, static_cast<uint32_t>(gid), 0U);
}

/// @brief Set effective group identifier.
/// @param gid New effective group ID.
/// @return Zero on success, or `-1`.
extern "C" int setegid(gid_t gid)
{
    return applyCredChangeIpc(victorios::sys::CredChange::SetEgid, static_cast<uint32_t>(gid), 0U);
}

/// @brief Query supplementary group IDs into `list`.
/// @param size Slot capacity of `list`.
/// @param list Output group ID array.
/// @return Number of supplementary groups, or `-1`.
extern "C" int getgroups(int size, gid_t list[])
{
    if (size < 0) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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
/// @param size Number of entries in `list`.
/// @param list Input group ID array.
/// @return Zero on success, or `-1`.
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SetGroups, static_cast<uint64_t>(size), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Query process group identifier of `pid`.
/// @param pid Target process ID (`0` for caller).
/// @return Process group ID, or `-1`.
extern "C" pid_t getpgid(pid_t pid)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetPgid, static_cast<uint64_t>(static_cast<int64_t>(pid)), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<pid_t>(rc);
}

/// @brief Set process group identifier of `pid` to `pgid`.
/// @param pid Target process ID (`0` for caller).
/// @param pgid Target process group ID (`0` for `pid`).
/// @return Zero on success, or `-1`.
extern "C" int setpgid(pid_t pid, pid_t pgid)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetPgid,
        static_cast<uint64_t>(static_cast<int64_t>(pid)), static_cast<uint64_t>(static_cast<int64_t>(pgid)), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Query process group identifier of the calling process.
/// @return Caller process group ID.
extern "C" pid_t getpgrp(void)
{
    return getpgid(0);
}

/// @brief Set the process group ID of the calling process (`setpgrp`).
/// @return New process group ID, or `-1`.
extern "C" pid_t setpgrp(void)
{
    return setpgid(0, 0) == 0 ? getpgrp() : static_cast<pid_t>(-1);
}

/// @brief Query session identifier of `pid`.
/// @param pid Target process ID (`0` for caller).
/// @return Session ID, or `-1`.
extern "C" pid_t getsid(pid_t pid)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetSid, static_cast<uint64_t>(static_cast<int64_t>(pid)), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<pid_t>(rc);
}

/// @brief Create a new session and set caller as session leader.
/// @return New session ID, or `-1`.
extern "C" pid_t setsid(void)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc
        = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetSid, 0ULL, 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<pid_t>(rc);
}

/// @brief Query soft and hard limits for `resource`.
/// @param resource Resource identifier (`RLIMIT_*`).
/// @param rlim Output `rlimit` structure.
/// @return Zero on success, or `-1`.
extern "C" int getrlimit(int resource, struct rlimit* rlim)
{
    if (rlim == nullptr || resource < 0) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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
/// @param resource Resource identifier (`RLIMIT_*`).
/// @param rlim Input `rlimit` structure.
/// @return Zero on success, or `-1`.
extern "C" int setrlimit(int resource, const struct rlimit* rlim)
{
    if (rlim == nullptr || resource < 0) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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
/// @param who Usage target (`RUSAGE_SELF` or `RUSAGE_CHILDREN`).
/// @param usage Output `rusage` structure.
/// @return Zero on success, or `-1`.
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
        victorios::ipc::IpcMessage rep { };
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
/// @param which Selector kind (`PRIO_*`).
/// @param who Target identifier.
/// @return Priority value (`-20..19`), or `-1` on error.
extern "C" int getpriority(int which, id_t who)
{
    if (which != PRIO_PROCESS && which != PRIO_PGRP && which != PRIO_USER) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::GetPriority, static_cast<uint64_t>(which), static_cast<uint64_t>(who), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(static_cast<int64_t>(rep.regs[1]));
}

/// @brief Set scheduling priority for `which` and `who`.
/// @param which Selector kind (`PRIO_*`).
/// @param who Target identifier.
/// @param prio New priority value.
/// @return Zero on success, or `-1`.
extern "C" int setpriority(int which, id_t who, int prio)
{
    if (which != PRIO_PROCESS && which != PRIO_PGRP && which != PRIO_USER) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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
/// @param inc Priority increment.
/// @return New priority value, or `-1`.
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
/// @param buf Output `utsname` structure.
/// @return Zero on success, or `-1`.
extern "C" int uname(struct utsname* buf)
{
    if (buf == nullptr) {
        errno = EINVAL;
        return -1;
    }
    (void)memset(buf, 0, sizeof(*buf));
    (void)memcpy(buf->sysname, "victorios", 10U);
    (void)gethostname(buf->nodename, sizeof(buf->nodename));
    (void)memcpy(buf->release, "0.6.0", 6U);
    (void)memcpy(buf->version, "victorios C++23", 16U);
    (void)memcpy(buf->machine, "x86_64", 7U);
    (void)memcpy(buf->domainname, "localdomain", 12U);
    return 0;
}

/// @brief Copy system hostname into `name`.
/// @param name Destination buffer.
/// @param len Byte capacity of `name`.
/// @return Zero on success, or `-1`.
extern "C" int gethostname(char* name, size_t len)
{
    if (name == nullptr || len == 0U) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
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
/// @param name Source hostname string.
/// @param len Byte length of `name`.
/// @return Zero on success, or `-1`.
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SetHostname, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Return unique 32-bit host identifier.
/// @return Host identifier integer.
extern "C" long gethostid(void)
{
    return 0x007F0101L;
}

/// @brief Copy calling user login name into `buf`.
/// @param buf Destination buffer.
/// @param bufsize Byte capacity of `buf`.
/// @return Zero on success, or positive `errno`.
extern "C" int getlogin_r(char* buf, size_t bufsize)
{
    if (buf == nullptr || bufsize < 5U)
        return ERANGE;
    (void)memcpy(buf, "root", 5U);
    return 0;
}

/// @brief Change root directory of the calling process to `path`.
/// @param path Target directory path.
/// @return Zero on success, or `-1`.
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
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Chroot, static_cast<uint64_t>(len), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Return system memory page size in bytes.
/// @return Page size (`4096`).
extern "C" int getpagesize(void)
{
    return 4096;
}

namespace {

/// @brief Key-value entry mapping a `_SC_*` selector to its runtime value.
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
/// @param name Configuration parameter identifier (`_SC_*`).
/// @return Configuration value, or `-1`.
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
/// @param name `_CS_*` identifier.
/// @param buf Destination buffer.
/// @param len Byte capacity of `buf`.
/// @return Bytes written excluding null, or `0` when unknown.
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
/// @param name `_PC_*` identifier.
/// @return Configuration value, or `-1`.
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
/// @param path Target path.
/// @param name `_PC_*` identifier.
/// @return Configuration value, or `-1`.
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
/// @param fd Open file descriptor.
/// @param name `_PC_*` identifier.
/// @return Configuration value, or `-1`.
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
/// @param fd Open file descriptor.
/// @param offset Start byte offset.
/// @param len Byte length (`0` for to end).
/// @param advice `POSIX_FADV_*` advice code.
/// @return Zero on success, or an `errno` code.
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
/// @param addr Page-aligned start address.
/// @param len Byte length.
/// @param advice `POSIX_MADV_*` advice code.
/// @return Zero on success, or an `errno` code.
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

/// @brief Preallocate storage for `fd` up to `offset + len` bytes.
/// @param fd Open file descriptor.
/// @param offset Start byte offset.
/// @param len Byte length to reserve.
/// @return Zero on success, or an `errno` code.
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
    struct stat st { };
    if (fstat(fd, &st) != 0)
        return -1;
    const off_t target = offset + len;
    if (static_cast<off_t>(st.st_size) < target)
        return ftruncate(fd, target);
    return 0;
}

/// @brief Populate `info` with system uptime and memory statistics.
/// @param info Output `sysinfo` structure.
/// @return Zero on success, or `-1`.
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
