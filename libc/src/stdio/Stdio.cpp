#include "victorios/libc/PrintfScanf.hpp"
#include "victorios/libc/StdioCore.hpp"

#include "../ipc/IpcClient.hpp"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

/// @brief Opaque `FILE` wrapper matching `victorios::libc::FileStream`.
/// @satisfies POSIX-2024-C17-001-113
struct __victorios_file {
    /// @brief Underlying stream control block.
    victorios::libc::FileStream stream;
};

static_assert(offsetof(__victorios_file, stream) == 0U, "FILE must embed FileStream at offset 0");

namespace {

/// @brief Concrete descriptor I/O backend delegating to `IpcClient` under `IpcLockGuard`.
/// @satisfies POSIX-2024-C17-001-113
class LibcFileIoBackend {
public:
    /// @brief Read up to `count` bytes from `fd` into `dst`. @param fd Input. @param dst Input. @param count Input.
    /// @param outErrno Input. @return Result.
    int64_t readFd(int fd, void* dst, size_t count, int& outErrno) noexcept
    {
        const ssize_t rc = ::read(fd, dst, count);
        if (rc < 0)
            outErrno = errno;
        return static_cast<int64_t>(rc);
    }

    /// @brief Write up to `count` bytes from `src` to `fd`. @param fd Input. @param src Input. @param count Input.
    /// @param outErrno Input. @return Result.
    int64_t writeFd(int fd, const void* src, size_t count, int& outErrno) noexcept
    {
        const ssize_t rc = ::write(fd, src, count);
        if (rc < 0)
            outErrno = errno;
        return static_cast<int64_t>(rc);
    }

    /// @brief Reposition `fd` offset. @param fd Input. @param offset Input. @param whence Input. @param outErrno Input.
    /// @return Result.
    int64_t seekFd(int fd, int64_t offset, int whence, int& outErrno) noexcept
    {
        const off_t rc = ::lseek(fd, static_cast<off_t>(offset), whence);
        if (rc < 0)
            outErrno = errno;
        return static_cast<int64_t>(rc);
    }

    /// @brief Close `fd`. @param fd Input. @param outErrno Input. @return Result.
    int closeFd(int fd, int& outErrno) noexcept
    {
        const int rc = ::close(fd);
        if (rc < 0)
            outErrno = errno;
        return rc;
    }
};

/// @brief Static read buffer for `stdin`.
uint8_t g_stdinBuf[victorios::libc::kStdioBufBytes] {};

/// @brief Static write buffer for `stdout`.
uint8_t g_stdoutBuf[victorios::libc::kStdioBufBytes] {};

/// @brief Global `LibcFileIoBackend` instance.
LibcFileIoBackend g_fileIo {};

/// @brief Global `StreamOps` engine.
// misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
victorios::libc::StreamOps<LibcFileIoBackend> g_streamOps { g_fileIo, &realloc, &free };

/// @brief Standard input stream control block.
__victorios_file g_stdinFile {
    victorios::libc::FileStream {
        0,
        true,
        false,
        false,
        false,
        false,
        false,
        victorios::libc::BufferMode::Line,
        g_stdinBuf,
        sizeof(g_stdinBuf),
        0U,
        0U,
        0U,
        false,
        0U,
        nullptr,
    },
};

/// @brief Standard output stream control block.
__victorios_file g_stdoutFile {
    victorios::libc::FileStream {
        1,
        false,
        true,
        false,
        false,
        false,
        false,
        victorios::libc::BufferMode::Line,
        g_stdoutBuf,
        sizeof(g_stdoutBuf),
        0U,
        0U,
        0U,
        false,
        0U,
        &g_stdinFile.stream,
    },
};

/// @brief Standard error stream control block.
__victorios_file g_stderrFile {
    victorios::libc::FileStream {
        2,
        false,
        true,
        false,
        false,
        false,
        false,
        victorios::libc::BufferMode::Unbuffered,
        nullptr,
        0U,
        0U,
        0U,
        0U,
        false,
        0U,
        &g_stdoutFile.stream,
    },
};

/// @brief Head of the linked list of active streams for `fflush(NULL)`.
victorios::libc::FileStream* g_streamHead = &g_stderrFile.stream;

/// @brief Thread ID owning the `g_streamHead` futex lock, or zero when unlocked.
uint32_t g_streamListLockOwner = 0U;

/// @brief Count of threads waiting on `g_streamListLockOwner`.
uint32_t g_streamListLockWaiters = 0U;

/// @brief Reentrant recursion depth held by `g_streamListLockOwner`.
uint32_t g_streamListLockDepth = 0U;

/// @brief Return the calling thread ID (`TID`) for stream futex locking. @return Result.
/// @satisfies POSIX-2024-C17-001-113
uint32_t stdioSelfTid() noexcept
{
    const int64_t tidRaw = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    return tidRaw > 0LL ? static_cast<uint32_t>(tidRaw) : 1U;
}

/// @brief Reentrant `TID`-keyed futex guard serialising `g_streamHead` mutations and traversal.
/// @satisfies POSIX-2024-C17-001-113
class StreamListLockGuard {
public:
    /// @brief Acquire the global stream list lock for the calling thread.
    StreamListLockGuard() noexcept
    {
        const uint32_t myTid = stdioSelfTid();
        for (;;) {
            if (__atomic_load_n(&g_streamListLockOwner, __ATOMIC_RELAXED) == myTid) {
                g_streamListLockDepth = g_streamListLockDepth + 1U;
                return;
            }
            uint32_t expected = 0U;
            if (__atomic_compare_exchange_n(
                    &g_streamListLockOwner, &expected, myTid, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
                g_streamListLockDepth = 1U;
                return;
            }
            __atomic_fetch_add(&g_streamListLockWaiters, 1U, __ATOMIC_SEQ_CST);
            (void)victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                __builtin_bit_cast(uint64_t, &g_streamListLockOwner), static_cast<uint64_t>(expected), ~0ULL);
            __atomic_fetch_sub(&g_streamListLockWaiters, 1U, __ATOMIC_SEQ_CST);
        }
    }

    /// @brief Release one recursion level of the global stream list lock.
    ~StreamListLockGuard() noexcept
    {
        if (g_streamListLockDepth == 0U)
            return;
        g_streamListLockDepth = g_streamListLockDepth - 1U;
        if (g_streamListLockDepth == 0U) {
            __atomic_store_n(&g_streamListLockOwner, 0U, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&g_streamListLockWaiters, __ATOMIC_SEQ_CST) > 0U) {
                (void)victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
                    __builtin_bit_cast(uint64_t, &g_streamListLockOwner), 1ULL, 0ULL);
            }
        }
    }

    /// @brief Deleted copy constructor preventing lock duplication.
    StreamListLockGuard(const StreamListLockGuard&) = delete;

    /// @brief Deleted copy assignment preventing lock duplication.
    StreamListLockGuard& operator=(const StreamListLockGuard&) = delete;
};

/// @brief Recursive `FILE` stream lock guard delegating to `flockfile` and `funlockfile`.
/// @satisfies POSIX-2024-C17-001-113
class StreamLockGuard {
public:
    /// @brief Lock `stream` when non-null. @param stream Input.
    explicit StreamLockGuard(FILE* stream) noexcept
        : stream_(stream)
    {
        if (stream_ != nullptr)
            flockfile(stream_);
    }

    /// @brief Unlock `stream` when non-null.
    ~StreamLockGuard() noexcept
    {
        if (stream_ != nullptr)
            funlockfile(stream_);
    }

    /// @brief Deleted copy constructor preventing lock duplication.
    StreamLockGuard(const StreamLockGuard&) = delete;

    /// @brief Deleted copy assignment preventing lock duplication.
    StreamLockGuard& operator=(const StreamLockGuard&) = delete;

private:
    /// @brief Locked stream pointer, or `nullptr`.
    FILE* stream_;
};

/// @brief Register an allocated `FileStream` in the process-wide stream list. @param s Input.
/// @satisfies POSIX-2024-C17-001-113
void registerStream(victorios::libc::FileStream* s) noexcept
{
    StreamListLockGuard guard;
    s->next      = g_streamHead;
    g_streamHead = s;
}

/// @brief Unregister `s` from the process-wide stream list before freeing. @param s Input.
/// @satisfies POSIX-2024-C17-001-113
void unregisterStream(victorios::libc::FileStream* s) noexcept
{
    StreamListLockGuard guard;
    victorios::libc::FileStream** cur = &g_streamHead;
    while (*cur != nullptr) {
        if (*cur == s) {
            *cur    = s->next;
            s->next = nullptr;
            return;
        }
        cur = &((*cur)->next);
    }
}

/// @brief Allocate and initialise a `FILE` wrapper around open descriptor `fd`. @param fd Input. @param readable Input.
/// @param writable Input. @param append Input. @return Result.
/// @satisfies POSIX-2024-C17-001-113
FILE* createStreamForFd(int fd, bool readable, bool writable, bool append) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* file = static_cast<FILE*>(malloc(sizeof(__victorios_file)));
    if (file == nullptr)
        return nullptr;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* buf    = static_cast<uint8_t*>(malloc(victorios::libc::kStdioBufBytes));
    file->stream = victorios::libc::FileStream {
        fd,
        readable,
        writable,
        append,
        false,
        false,
        buf != nullptr,
        buf != nullptr ? victorios::libc::BufferMode::Full : victorios::libc::BufferMode::Unbuffered,
        buf,
        buf != nullptr ? victorios::libc::kStdioBufBytes : 0U,
        0U,
        0U,
        0U,
        false,
        0U,
        nullptr,
    };
    registerStream(&file->stream);
    return file;
}

/// @brief Configuration for creating a memory-backed `FILE` stream.
/// @satisfies POSIX-2024-C17-001-113
struct MemStreamSpec {
    /// @brief Backing buffer pointer.
    uint8_t* mem;
    /// @brief Allocated byte capacity.
    size_t cap;
    /// @brief True to allow backing-buffer growth on write.
    bool grow;
    /// @brief True when the stream permits reading.
    bool readable;
    /// @brief True when the stream permits writing.
    bool writable;
    /// @brief True when writes always go to the end.
    bool append;
    /// @brief Initial logical content length.
    size_t initialLen;
    /// @brief Initial cursor offset.
    int64_t initialPos;
    /// @brief Optional `open_memstream` buffer output pointer.
    char** outPtr;
    /// @brief Optional `open_memstream` size output pointer.
    size_t* outSize;
};

/// @brief Create a memory-backed `FILE` for `fmemopen` / `open_memstream`. @param spec Input. @return Result.
/// @satisfies POSIX-2024-C17-001-113
FILE* createMemStream(const MemStreamSpec& spec) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* file = static_cast<FILE*>(malloc(sizeof(__victorios_file)));
    if (file == nullptr)
        return nullptr;
    victorios::libc::FileStream st {};
    st.fd         = -1;
    st.readable   = spec.readable;
    st.writable   = spec.writable;
    st.append     = spec.append;
    st.mode       = victorios::libc::BufferMode::Unbuffered;
    st.mem        = spec.mem;
    st.memCap     = spec.cap;
    st.memLen     = spec.initialLen;
    st.memPos     = spec.initialPos;
    st.memGrow    = spec.grow;
    st.memOutPtr  = spec.outPtr;
    st.memOutSize = spec.outSize;
    file->stream  = st;
    registerStream(&file->stream);
    return file;
}

/// @brief Compute initial logical length and cursor offset for `fmemopen`. @param spec Input.
/// @satisfies POSIX-2024-C17-001-166
void initFmemopenCursor(MemStreamSpec& spec) noexcept
{
    spec.initialLen = spec.cap;
    spec.initialPos = 0LL;
    if (spec.writable && !spec.append) {
        spec.initialLen = 0U;
        if (spec.cap != 0U && spec.mem != nullptr)
            spec.mem[0] = 0U;
    } else if (spec.append && spec.mem != nullptr) {
        size_t n = 0U;
        while (n < spec.cap && spec.mem[n] != 0U)
            ++n;
        spec.initialLen = n;
        spec.initialPos = static_cast<int64_t>(n);
    }
}

} // namespace

extern "C" {

/// @brief Return the internal stream control block of `stream`.
/// @satisfies POSIX-2024-C17-001-168
void* __victorios_file_stream(FILE* stream)
{
    return stream != nullptr ? static_cast<void*>(&stream->stream) : nullptr;
}

/// @brief Standard input stream pointer.
FILE* stdin = &g_stdinFile;
/// @brief Standard output stream pointer.
FILE* stdout = &g_stdoutFile;
/// @brief Standard error stream pointer.
FILE* stderr = &g_stderrFile;

} // extern "C"

/// @brief Flush all open writable `stdio` streams on normal process exit.
/// @satisfies POSIX-2024-C17-001-166
extern "C" void __victorios_stdio_flush_all(void)
{
    (void)fflush(nullptr);
}

/// @brief Open file `pathname` with `mode` and return a buffered stream.
/// @satisfies POSIX-2024-C17-001-166
extern "C" FILE* fopen(const char* pathname, const char* mode)
{
    int flags     = 0;
    bool readable = false;
    bool writable = false;
    bool append   = false;
    if (!victorios::libc::parseOpenMode(mode, flags, readable, writable, append)) {
        errno = EINVAL;
        return nullptr;
    }
    int err = 0;
    int fd  = -1;
    {
        victorios::libc::detail::IpcLockGuard lock;
        fd = victorios::libc::detail::ipcClient().openPath(pathname, flags, 0666U, err);
    }
    if (fd < 0) {
        errno = err;
        return nullptr;
    }
    FILE* f = createStreamForFd(fd, readable, writable, append);
    if (f == nullptr) {
        int closeErr = 0;
        (void)g_fileIo.closeFd(fd, closeErr);
        errno = ENOMEM;
    }
    return f;
}

/// @brief Create a temporary file that is unlinked on close.
/// @satisfies POSIX-2024-C17-001-166
extern "C" FILE* tmpfile(void)
{
    char path[]  = "/tmp/posixXXXXXX";
    const int fd = mkstemp(path);
    if (fd < 0)
        return nullptr;
    (void)unlink(path);
    FILE* f = fdopen(fd, "w+");
    if (f == nullptr)
        (void)close(fd);
    return f;
}

/// @brief Open a stream backed by a memory buffer.
/// @satisfies POSIX-2024-C17-001-166
extern "C" FILE* fmemopen(void* buf, size_t size, const char* mode)
{
    if (mode == nullptr || (buf == nullptr && size == 0U)) {
        errno = EINVAL;
        return nullptr;
    }
    int flags     = 0;
    bool readable = false;
    bool writable = false;
    bool append   = false;
    if (!victorios::libc::parseOpenMode(mode, flags, readable, writable, append)) {
        errno = EINVAL;
        return nullptr;
    }
    auto* mem           = static_cast<uint8_t*>(buf);
    const bool memOwned = (mem == nullptr);
    if (memOwned) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        mem = static_cast<uint8_t*>(malloc(size != 0U ? size : 4096U));
        if (mem == nullptr) {
            errno = ENOMEM;
            return nullptr;
        }
    }
    MemStreamSpec spec { mem, size, buf == nullptr, readable, writable, append, size, 0LL, nullptr, nullptr };
    initFmemopenCursor(spec);
    FILE* f = createMemStream(spec);
    if (f == nullptr) {
        if (memOwned) {
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            free(mem);
        }
        errno = ENOMEM;
        return nullptr;
    }
    f->stream.memOwned = memOwned;
    return f;
}

/// @brief Open a stream backed by a dynamically sized memory buffer.
/// @satisfies POSIX-2024-C17-001-166
extern "C" FILE* open_memstream(char** bufp, size_t* sizep)
{
    if (bufp == nullptr || sizep == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* mem = static_cast<uint8_t*>(malloc(128U));
    if (mem == nullptr) {
        errno = ENOMEM;
        return nullptr;
    }
    mem[0]  = 0U;
    FILE* f = createMemStream(MemStreamSpec { mem, 128U, true, true, true, false, 0U, 0LL, bufp, sizep });
    if (f == nullptr) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(mem);
        errno = ENOMEM;
        return nullptr;
    }
    *bufp  = static_cast<char*>(static_cast<void*>(mem));
    *sizep = 0U;
    return f;
}

/// @brief Associate a buffered `FILE` stream with an existing descriptor `fd`.
/// @satisfies POSIX-2024-C17-001-166
extern "C" FILE* fdopen(int fd, const char* mode)
{
    int flags     = 0;
    bool readable = false;
    bool writable = false;
    bool append   = false;
    if (fd < 0 || !victorios::libc::parseOpenMode(mode, flags, readable, writable, append)) {
        errno = EINVAL;
        return nullptr;
    }
    if (append) {
        // An "a" stream must append at the fd level, not just logically.
        const int cur = fcntl(fd, F_GETFL);
        if (cur >= 0)
            (void)fcntl(fd, F_SETFL, cur | O_APPEND);
    }
    FILE* f = createStreamForFd(fd, readable, writable, append);
    if (f == nullptr)
        errno = ENOMEM;
    return f;
}

/// @brief Reopen `stream` with a new file `pathname` and `mode`.
/// @satisfies POSIX-2024-C17-001-166
extern "C" FILE* freopen(const char* pathname, const char* mode, FILE* stream)
{
    if (stream == nullptr || pathname == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    StreamLockGuard streamGuard(stream);
    int err = 0;
    (void)g_streamOps.close(&stream->stream, err);
    int flags     = 0;
    bool readable = false;
    bool writable = false;
    bool append   = false;
    if (!victorios::libc::parseOpenMode(mode, flags, readable, writable, append)) {
        errno = EINVAL;
        return nullptr;
    }
    int fd = -1;
    {
        victorios::libc::detail::IpcLockGuard lock;
        fd = victorios::libc::detail::ipcClient().openPath(pathname, flags, 0666U, err);
    }
    if (fd < 0) {
        errno = err;
        return nullptr;
    }
    stream->stream.fd       = fd;
    stream->stream.readable = readable;
    stream->stream.writable = writable;
    stream->stream.append   = append;
    stream->stream.eof      = false;
    stream->stream.error    = false;
    return stream;
}

/// @brief Flush and close `stream`.
/// @satisfies POSIX-2024-C17-001-166
extern "C" int fclose(FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return EOF;
    }
    const bool isStdStream = (stream == stdin || stream == stdout || stream == stderr);
    if (!isStdStream)
        unregisterStream(&stream->stream);
    int err = 0;
    int rc  = 0;
    {
        StreamLockGuard streamGuard(stream);
        rc = g_streamOps.close(&stream->stream, err);
    }
    if (rc != 0)
        errno = err;
    if (!isStdStream) {
        if (stream->stream.ownsBuffer && stream->stream.buf != nullptr)
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            free(stream->stream.buf);
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(stream);
    }
    return rc == 0 ? 0 : EOF;
}

namespace victorios::libc::detail {

/// @brief Reset all registered `FILE` stream locks after `fork` in the child process.
/// @satisfies POSIX-2024-C17-001-167
void resetStdioLocks() noexcept
{
    g_streamListLockDepth = 0U;
    __atomic_store_n(&g_streamListLockWaiters, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&g_streamListLockOwner, 0U, __ATOMIC_RELEASE);
    for (auto* cur = g_streamHead; cur != nullptr; cur = cur->next) {
        cur->lockDepth = 0U;
        __atomic_store_n(&cur->lockWaiters, 0U, __ATOMIC_RELEASE);
        __atomic_store_n(&cur->lockOwner, 0U, __ATOMIC_RELEASE);
    }
}

} // namespace victorios::libc::detail

/// @brief Lock `stream` for exclusive use by the current thread (recursive futex lock).
/// @satisfies POSIX-2024-C17-001-167
extern "C" void flockfile(FILE* stream)
{
    if (stream == nullptr)
        return;
    const uint32_t self = stdioSelfTid();
    for (;;) {
        if (__atomic_load_n(&stream->stream.lockOwner, __ATOMIC_RELAXED) == self) {
            stream->stream.lockDepth = stream->stream.lockDepth + 1U;
            return;
        }
        uint32_t expected = 0U;
        if (__atomic_compare_exchange_n(
                &stream->stream.lockOwner, &expected, self, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
            stream->stream.lockDepth = 1U;
            return;
        }
        __atomic_fetch_add(&stream->stream.lockWaiters, 1U, __ATOMIC_SEQ_CST);
        (void)victorios::libc::detail::syscallTransport().syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            __builtin_bit_cast(uint64_t, &stream->stream.lockOwner), static_cast<uint64_t>(expected), ~0ULL);
        __atomic_fetch_sub(&stream->stream.lockWaiters, 1U, __ATOMIC_SEQ_CST);
    }
}

/// @brief Try to lock `stream` without blocking.
/// @satisfies POSIX-2024-C17-001-167
extern "C" int ftrylockfile(FILE* stream)
{
    if (stream == nullptr)
        return 0;
    const uint32_t self = stdioSelfTid();
    if (__atomic_load_n(&stream->stream.lockOwner, __ATOMIC_RELAXED) == self) {
        stream->stream.lockDepth = stream->stream.lockDepth + 1U;
        return 0;
    }
    uint32_t expected = 0U;
    if (__atomic_compare_exchange_n(
            &stream->stream.lockOwner, &expected, self, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
        stream->stream.lockDepth = 1U;
        return 0;
    }
    return EBUSY;
}

/// @brief Unlock `stream` (decrements the recursive lock depth and wakes waiters).
/// @satisfies POSIX-2024-C17-001-167
extern "C" void funlockfile(FILE* stream)
{
    if (stream == nullptr)
        return;
    const uint32_t self = stdioSelfTid();
    if (__atomic_load_n(&stream->stream.lockOwner, __ATOMIC_RELAXED) != self || stream->stream.lockDepth == 0U)
        return;
    stream->stream.lockDepth = stream->stream.lockDepth - 1U;
    if (stream->stream.lockDepth == 0U) {
        __atomic_store_n(&stream->stream.lockOwner, 0U, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&stream->stream.lockWaiters, __ATOMIC_SEQ_CST) > 0U) {
            (void)victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
                __builtin_bit_cast(uint64_t, &stream->stream.lockOwner), 1ULL, 0ULL);
        }
    }
}

/// @brief Flush buffered output on `stream`, or all open streams when `stream` is `NULL`.
/// @satisfies POSIX-2024-C17-001-167
extern "C" int fflush(FILE* stream)
{
    int err = 0;
    if (stream == nullptr) {
        StreamListLockGuard listGuard;
        int rc = 0;
        for (auto* cur = g_streamHead; cur != nullptr; cur = cur->next) {
            StreamLockGuard streamGuard(static_cast<FILE*>(static_cast<void*>(cur)));
            if (cur->writable && cur->wLen > 0U && g_streamOps.flush(cur, err) != 0)
                rc = EOF;
        }
        if (rc != 0)
            errno = err;
        return rc;
    }
    StreamLockGuard streamGuard(stream);
    if (!stream->stream.writable)
        return 0;
    if (g_streamOps.flush(&stream->stream, err) != 0) {
        errno = err;
        return EOF;
    }
    return 0;
}

#pragma GCC visibility push(hidden)
/// @brief Internal stream operations bridge definitions.
namespace victorios::libc::stdio_internal {

/// @brief Read bytes from a locked stream. @param s Input. @param ptr Input. @param n Input. @param err Input. @return
/// Result.
/// @satisfies POSIX-2024-C17-001-167
size_t readBytes(victorios::libc::FileStream* s, void* ptr, size_t n, int& err) noexcept
{
    return g_streamOps.readBytes(s, ptr, n, err);
}
/// @brief Write bytes to a locked stream. @param s Input. @param ptr Input. @param n Input. @param err Input. @return
/// Result.
/// @satisfies POSIX-2024-C17-001-167
size_t writeBytes(victorios::libc::FileStream* s, const void* ptr, size_t n, int& err) noexcept
{
    return g_streamOps.writeBytes(s, ptr, n, err);
}
/// @brief Seek within a locked stream. @param s Input. @param offset Input. @param whence Input. @param err Input.
/// @return Result.
/// @satisfies POSIX-2024-C17-001-167
int seekStream(victorios::libc::FileStream* s, int64_t offset, int whence, int& err) noexcept
{
    return g_streamOps.seek(s, offset, whence, err);
}
/// @brief Report the current byte offset of a locked stream. @param s Input. @param err Input. @return Result.
/// @satisfies POSIX-2024-C17-001-167
int64_t tellStream(victorios::libc::FileStream* s, int& err) noexcept
{
    return g_streamOps.tell(s, err);
}
/// @brief Read one character from a locked stream. @param s Input. @param err Input. @return Result.
/// @satisfies POSIX-2024-C17-001-167
int getChar(victorios::libc::FileStream* s, int& err) noexcept
{
    return g_streamOps.getChar(s, err);
}
/// @brief Write one character to a locked stream. @param s Input. @param ch Input. @param err Input. @return Result.
/// @satisfies POSIX-2024-C17-001-168
int putChar(victorios::libc::FileStream* s, int ch, int& err) noexcept
{
    return g_streamOps.putChar(s, ch, err);
}
/// @brief Push one character back into a locked stream. @param s Input. @param ch Input. @return Result.
/// @satisfies POSIX-2024-C17-001-168
int ungetChar(victorios::libc::FileStream* s, int ch) noexcept
{
    return g_streamOps.ungetChar(s, ch);
}
/// @brief Read a bounded line from a locked stream. @param str Input. @param size Input. @param s Input. @param err
/// Input. @return Result.
/// @satisfies POSIX-2024-C17-001-168
char* getLineFixed(char* str, int size, victorios::libc::FileStream* s, int& err) noexcept
{
    return g_streamOps.getLineFixed(str, size, s, err);
}
/// @brief Write raw bytes to a file descriptor. @param fd Input. @param src Input. @param count Input. @param err
/// Input. @return Result.
/// @satisfies POSIX-2024-C17-001-168
int64_t writeFd(int fd, const void* src, size_t count, int& err) noexcept
{
    return g_fileIo.writeFd(fd, src, count, err);
}

/// @brief Read a delimited record from a locked stream. @param lineptr Input. @param n Input. @param delim Input.
/// @param s Input. @param err Input. @return Result.
/// @satisfies POSIX-2024-C17-001-168
int64_t getDelim(char** lineptr, size_t* n, int delim, victorios::libc::FileStream* s, int& err) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    return g_streamOps.getDelim({ lineptr, n }, delim, s, [](void* p, size_t sz) { return realloc(p, sz); }, err);
}

} // namespace victorios::libc::stdio_internal
#pragma GCC visibility pop
