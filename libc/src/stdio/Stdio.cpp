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
struct __victorios_file {
    /// @brief Underlying stream control block.
    victorios::libc::FileStream stream;
};

static_assert(offsetof(__victorios_file, stream) == 0U, "FILE must embed FileStream at offset 0");

namespace {

/// @brief Concrete descriptor I/O backend delegating to `IpcClient` under `IpcLockGuard`.
class LibcFileIoBackend {
public:
    /// @brief Read up to `count` bytes from `fd` into `dst`.
    /// @param fd Open file descriptor.
    /// @param dst Destination buffer.
    /// @param count Requested byte count.
    /// @param outErrno Positive `errno` output on error.
    /// @return Bytes read, or `-1`.
    int64_t readFd(int fd, void* dst, size_t count, int& outErrno) noexcept
    {
        const ssize_t rc = ::read(fd, dst, count);
        if (rc < 0)
            outErrno = errno;
        return static_cast<int64_t>(rc);
    }

    /// @brief Write up to `count` bytes from `src` to `fd`.
    /// @param fd Open file descriptor.
    /// @param src Source buffer.
    /// @param count Byte count to write.
    /// @param outErrno Positive `errno` output on error.
    /// @return Bytes written, or `-1`.
    int64_t writeFd(int fd, const void* src, size_t count, int& outErrno) noexcept
    {
        const ssize_t rc = ::write(fd, src, count);
        if (rc < 0)
            outErrno = errno;
        return static_cast<int64_t>(rc);
    }

    /// @brief Reposition `fd` offset.
    /// @param fd Open file descriptor.
    /// @param offset Signed byte offset.
    /// @param whence Seek origin.
    /// @param outErrno Positive `errno` output on error.
    /// @return Resulting offset, or `-1`.
    int64_t seekFd(int fd, int64_t offset, int whence, int& outErrno) noexcept
    {
        const off_t rc = ::lseek(fd, static_cast<off_t>(offset), whence);
        if (rc < 0)
            outErrno = errno;
        return static_cast<int64_t>(rc);
    }

    /// @brief Close `fd`.
    /// @param fd Open file descriptor.
    /// @param outErrno Positive `errno` output on error.
    /// @return Zero on success, or `-1`.
    int closeFd(int fd, int& outErrno) noexcept
    {
        const int rc = ::close(fd);
        if (rc < 0)
            outErrno = errno;
        return rc;
    }
};

/// @brief Static read buffer for `stdin`.
uint8_t g_stdinBuf[victorios::libc::kStdioBufBytes] { };

/// @brief Static write buffer for `stdout`.
uint8_t g_stdoutBuf[victorios::libc::kStdioBufBytes] { };

/// @brief Global `LibcFileIoBackend` instance.
LibcFileIoBackend g_fileIo { };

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

/// @brief Return the calling thread ID (`TID`) for stream futex locking.
/// @return Non-zero thread identifier.
uint32_t stdioSelfTid() noexcept
{
    const int64_t tidRaw = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    return tidRaw > 0LL ? static_cast<uint32_t>(tidRaw) : 1U;
}

/// @brief Reentrant `TID`-keyed futex guard serialising `g_streamHead` mutations and traversal.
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
class StreamLockGuard {
public:
    /// @brief Lock `stream` when non-null.
    /// @param stream Target stream pointer.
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

/// @brief Register an allocated `FileStream` in the process-wide stream list.
/// @param s Stream pointer to insert.
void registerStream(victorios::libc::FileStream* s) noexcept
{
    StreamListLockGuard guard;
    s->next      = g_streamHead;
    g_streamHead = s;
}

/// @brief Unregister `s` from the process-wide stream list before freeing.
/// @param s Stream pointer to remove.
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

/// @brief Allocate and initialise a `FILE` wrapper around open descriptor `fd`.
/// @param fd Open descriptor.
/// @param readable True for read access.
/// @param writable True for write access.
/// @param append True for append mode.
/// @return Allocated `FILE*`, or `nullptr`.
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

/// @brief Create a memory-backed `FILE` for `fmemopen` / `open_memstream`.
/// @param spec Stream configuration parameters.
/// @return New `FILE`, or `NULL` on allocation failure.
FILE* createMemStream(const MemStreamSpec& spec) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* file = static_cast<FILE*>(malloc(sizeof(__victorios_file)));
    if (file == nullptr)
        return nullptr;
    victorios::libc::FileStream st { };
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

/// @brief Compute initial logical length and cursor offset for `fmemopen`.
/// @param spec Memory stream configuration updated in place.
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
/// @param stream Target stream, or `NULL`.
/// @return Internal `FileStream` pointer, or `NULL`.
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
extern "C" void __victorios_stdio_flush_all(void)
{
    (void)fflush(nullptr);
}

/// @brief Open file `pathname` with `mode` and return a buffered stream.
/// @param pathname Target file path.
/// @param mode Access mode string.
/// @return Opened `FILE` pointer, or `NULL`.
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
/// @return New stream, or `NULL` with `errno` set.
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
/// @param buf Buffer, or `NULL` for an internally allocated one.
/// @param size Buffer size in bytes.
/// @param mode Open mode (`r`, `w`, `a`, plus `+` and `b`).
/// @return New stream, or `NULL` with `errno` set.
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
/// @param bufp Output pointer receiving the buffer address.
/// @param sizep Output pointer receiving the buffer size.
/// @return New stream, or `NULL` with `errno` set.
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
/// @param fd Open file descriptor.
/// @param mode Access mode string.
/// @return Opened `FILE` pointer, or `NULL`.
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
/// @param pathname Target path, or `NULL`.
/// @param mode Access mode string.
/// @param stream Existing stream to reuse.
/// @return `stream` on success, or `NULL`.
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
/// @param stream Target stream.
/// @return Zero on success, or `EOF`.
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
/// @param stream Target stream.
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
/// @param stream Target stream.
/// @return Zero on success, or `EBUSY` when locked by another thread.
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
/// @param stream Target stream.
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
/// @param stream Target stream or `NULL`.
/// @return Zero on success, or `EOF`.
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

/// @brief Read `nmemb` items of `size` bytes from `stream` into `ptr`.
/// @param ptr Destination buffer.
/// @param size Item byte size.
/// @param nmemb Item count.
/// @param stream Source stream.
/// @return Item count actually read.
extern "C" size_t fread(void* ptr, size_t size, size_t nmemb, FILE* stream)
{
    if (size == 0U || nmemb == 0U || stream == nullptr)
        return 0U;
    StreamLockGuard streamGuard(stream);
    if (size > static_cast<size_t>(-1) / nmemb) {
        stream->stream.error = true;
        errno                = EOVERFLOW;
        return 0U;
    }
    int err            = 0;
    const size_t total = size * nmemb;
    const size_t got   = g_streamOps.readBytes(&stream->stream, ptr, total, err);
    if (got < total && err != 0)
        errno = err;
    return got / size;
}

/// @brief Write `nmemb` items of `size` bytes from `ptr` to `stream`.
/// @param ptr Source buffer.
/// @param size Item byte size.
/// @param nmemb Item count.
/// @param stream Destination stream.
/// @return Item count actually written.
extern "C" size_t fwrite(const void* ptr, size_t size, size_t nmemb, FILE* stream)
{
    if (size == 0U || nmemb == 0U || stream == nullptr)
        return 0U;
    StreamLockGuard streamGuard(stream);
    if (size > static_cast<size_t>(-1) / nmemb) {
        stream->stream.error = true;
        errno                = EOVERFLOW;
        return 0U;
    }
    int err            = 0;
    const size_t total = size * nmemb;
    const size_t sent  = g_streamOps.writeBytes(&stream->stream, ptr, total, err);
    if (sent < total && err != 0)
        errno = err;
    return sent / size;
}

/// @brief Reposition `stream` offset using `off_t`.
/// @param stream Target stream.
/// @param offset Signed byte offset.
/// @param whence Seek origin.
/// @return Zero on success, or `-1`.
extern "C" int fseeko(FILE* stream, off_t offset, int whence)
{
    if (stream == nullptr) {
        errno = EBADF;
        return -1;
    }
    StreamLockGuard streamGuard(stream);
    int err      = 0;
    const int rc = g_streamOps.seek(&stream->stream, static_cast<int64_t>(offset), whence, err);
    if (rc != 0)
        errno = err;
    return rc;
}

/// @brief Reposition `stream` offset.
/// @param stream Target stream.
/// @param offset Signed byte offset.
/// @param whence Seek origin.
/// @return Zero on success, or `-1`.
extern "C" int fseek(FILE* stream, long offset, int whence)
{
    return fseeko(stream, static_cast<off_t>(offset), whence);
}

/// @brief Query current file position of `stream` as `off_t`.
/// @param stream Target stream.
/// @return Current byte offset, or `-1`.
extern "C" off_t ftello(FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return -1;
    }
    StreamLockGuard streamGuard(stream);
    int err           = 0;
    const int64_t pos = g_streamOps.tell(&stream->stream, err);
    if (pos < 0LL) {
        errno = err;
        return -1;
    }
    return static_cast<off_t>(pos);
}

/// @brief Query current file position of `stream`.
/// @param stream Target stream.
/// @return Current byte offset, or `-1`.
extern "C" long ftell(FILE* stream)
{
    return static_cast<long>(ftello(stream));
}

/// @brief Reset `stream` position to the start and clear errors.
/// @param stream Target stream.
extern "C" void rewind(FILE* stream)
{
    if (stream != nullptr) {
        StreamLockGuard streamGuard(stream);
        (void)fseeko(stream, 0, SEEK_SET);
        stream->stream.error = false;
    }
}

/// @brief Read next byte from `stream` without external locking.
/// @param stream Source stream.
/// @return Unsigned byte `0..255`, or `EOF`.
extern "C" int getc_unlocked(FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return EOF;
    }
    int err      = 0;
    const int ch = g_streamOps.getChar(&stream->stream, err);
    if (ch < 0 && err != 0)
        errno = err;
    return ch;
}

/// @brief Read next byte from `stream`.
/// @param stream Source stream.
/// @return Unsigned byte `0..255`, or `EOF`.
extern "C" int fgetc(FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return EOF;
    }
    StreamLockGuard streamGuard(stream);
    return getc_unlocked(stream);
}

/// @brief Read next byte from `stream`.
/// @param stream Source stream.
/// @return Unsigned byte `0..255`, or `EOF`.
extern "C" int getc(FILE* stream)
{
    return fgetc(stream);
}

/// @brief Read next byte from `stdin`.
/// @return Unsigned byte `0..255`, or `EOF`.
extern "C" int getchar(void)
{
    return fgetc(stdin);
}

/// @brief Read next byte from `stdin` without external locking.
/// @return Unsigned byte `0..255`, or `EOF`.
extern "C" int getchar_unlocked(void)
{
    return getc_unlocked(stdin);
}

/// @brief Write byte `ch` to `stream` without external locking.
/// @param ch Byte value.
/// @param stream Destination stream.
/// @return Written byte `0..255`, or `EOF`.
extern "C" int putc_unlocked(int ch, FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return EOF;
    }
    int err       = 0;
    const int out = g_streamOps.putChar(&stream->stream, ch, err);
    if (out < 0 && err != 0)
        errno = err;
    return out;
}

/// @brief Write byte `ch` to `stream`.
/// @param ch Byte value.
/// @param stream Destination stream.
/// @return Written byte `0..255`, or `EOF`.
extern "C" int fputc(int ch, FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return EOF;
    }
    StreamLockGuard streamGuard(stream);
    return putc_unlocked(ch, stream);
}

/// @brief Write byte `ch` to `stream`.
/// @param ch Byte value.
/// @param stream Destination stream.
/// @return Written byte `0..255`, or `EOF`.
extern "C" int putc(int ch, FILE* stream)
{
    return fputc(ch, stream);
}

/// @brief Write byte `ch` to `stdout`.
/// @param ch Byte value.
/// @return Written byte `0..255`, or `EOF`.
extern "C" int putchar(int ch)
{
    return fputc(ch, stdout);
}

/// @brief Write byte `ch` to `stdout` without external locking.
/// @param ch Byte value.
/// @return Written byte `0..255`, or `EOF`.
extern "C" int putchar_unlocked(int ch)
{
    return putc_unlocked(ch, stdout);
}

/// @brief Write null-terminated string `str` to `stream`.
/// @param str Null-terminated string.
/// @param stream Destination stream.
/// @return Non-negative on success, or `EOF`.
extern "C" int fputs(const char* str, FILE* stream)
{
    if (str == nullptr || stream == nullptr)
        return EOF;
    StreamLockGuard streamGuard(stream);
    const size_t len = victorios::libc::strLen(str);
    return fwrite(str, 1U, len, stream) == len ? 0 : EOF;
}

/// @brief Write null-terminated string `str` followed by newline to `stdout`.
/// @param str Null-terminated string.
/// @return Non-negative on success, or `EOF`.
extern "C" int puts(const char* str)
{
    StreamLockGuard streamGuard(stdout);
    if (fputs(str, stdout) == EOF)
        return EOF;
    return putc_unlocked('\n', stdout) == EOF ? EOF : 0;
}

/// @brief Read at most `size - 1` characters up to newline into `str`.
/// @param str Destination buffer.
/// @param size Capacity of `str`.
/// @param stream Source stream.
/// @return `str` on success, or `NULL`.
extern "C" char* fgets(char* str, int size, FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return nullptr;
    }
    StreamLockGuard streamGuard(stream);
    int err   = 0;
    char* res = g_streamOps.getLineFixed(str, size, &stream->stream, err);
    if (res == nullptr && err != 0)
        errno = err;
    return res;
}

/// @brief Push byte `ch` back onto `stream`.
/// @param ch Byte value.
/// @param stream Target stream.
/// @return Pushed byte, or `EOF`.
extern "C" int ungetc(int ch, FILE* stream)
{
    if (stream == nullptr)
        return EOF;
    StreamLockGuard streamGuard(stream);
    return g_streamOps.ungetChar(&stream->stream, ch);
}

/// @brief Read a delimiter-terminated line into a heap buffer.
/// @param lineptr Pointer to buffer pointer.
/// @param n Pointer to buffer capacity.
/// @param delim Delimiter byte.
/// @param stream Source stream.
/// @return Bytes read, or `-1`.
extern "C" ssize_t getdelim(char** lineptr, size_t* n, int delim, FILE* stream)
{
    if (stream == nullptr) {
        errno = EINVAL;
        return -1L;
    }
    StreamLockGuard streamGuard(stream);
    int err          = 0;
    const int64_t rc = g_streamOps.getDelim(
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        { lineptr, n }, delim, &stream->stream, [](void* p, size_t sz) { return realloc(p, sz); }, err);
    if (rc < 0LL && err != 0)
        errno = err;
    return static_cast<ssize_t>(rc);
}

/// @brief Read a newline-terminated line into a heap buffer.
/// @param lineptr Pointer to buffer pointer.
/// @param n Pointer to buffer capacity.
/// @param stream Source stream.
/// @return Bytes read, or `-1`.
extern "C" ssize_t getline(char** lineptr, size_t* n, FILE* stream)
{
    return getdelim(lineptr, n, '\n', stream);
}

/// @brief Clear end-of-file and error flags on `stream`.
/// @param stream Target stream.
extern "C" void clearerr(FILE* stream)
{
    if (stream != nullptr) {
        StreamLockGuard streamGuard(stream);
        stream->stream.eof   = false;
        stream->stream.error = false;
    }
}

/// @brief Test end-of-file indicator on `stream`.
/// @param stream Target stream.
/// @return Non-zero when end of file is set.
extern "C" int feof(FILE* stream)
{
    if (stream == nullptr)
        return 0;
    StreamLockGuard streamGuard(stream);
    return stream->stream.eof ? 1 : 0;
}

/// @brief Test error indicator on `stream`.
/// @param stream Target stream.
/// @return Non-zero when error flag is set.
extern "C" int ferror(FILE* stream)
{
    if (stream == nullptr)
        return 0;
    StreamLockGuard streamGuard(stream);
    return stream->stream.error ? 1 : 0;
}

/// @brief Return underlying file descriptor of `stream`.
/// @param stream Target stream.
/// @return File descriptor, or `-1`.
extern "C" int fileno(FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return -1;
    }
    StreamLockGuard streamGuard(stream);
    if (stream->stream.fd < 0) {
        errno = EBADF;
        return -1;
    }
    return stream->stream.fd;
}

/// @brief Configure caller buffer on `stream`.
/// @param stream Target stream.
/// @param buf Caller buffer of `BUFSIZ` bytes, or `NULL`.
extern "C" void setbuf(FILE* stream, char* buf)
{
    (void)setvbuf(stream, buf, buf != nullptr ? _IOFBF : _IONBF, BUFSIZ);
}

/// @brief Release any owned buffer and reset cursor fields on `stream`.
/// @param stream Locked target stream.
static void resetStreamBuffer(FILE* stream) noexcept
{
    if (stream->stream.ownsBuffer && stream->stream.buf != nullptr) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(stream->stream.buf);
    }
    stream->stream.ownsBuffer = false;
    stream->stream.rPos       = 0U;
    stream->stream.rLen       = 0U;
    stream->stream.wLen       = 0U;
}

/// @brief Configure buffering mode and optional caller buffer on `stream`.
/// @param stream Target stream.
/// @param buf Caller buffer, or `NULL`.
/// @param mode Buffering mode.
/// @param size Buffer byte capacity.
/// @return Zero on success, or non-zero on failure.
extern "C" int setvbuf(FILE* stream, char* buf, int mode, size_t size)
{
    if (stream == nullptr || (mode != _IOFBF && mode != _IOLBF && mode != _IONBF))
        return -1;
    StreamLockGuard streamGuard(stream);
    (void)fflush(stream);
    resetStreamBuffer(stream);

    if (mode == _IONBF) {
        stream->stream.mode   = victorios::libc::BufferMode::Unbuffered;
        stream->stream.buf    = nullptr;
        stream->stream.bufCap = 0U;
        return 0;
    }

    stream->stream.mode = (mode == _IOLBF) ? victorios::libc::BufferMode::Line : victorios::libc::BufferMode::Full;
    if (buf != nullptr && size > 0U) {
        stream->stream.buf    = static_cast<uint8_t*>(static_cast<void*>(buf));
        stream->stream.bufCap = size;
    } else {
        const size_t cap = size > 0U ? size : victorios::libc::kStdioBufBytes;
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        auto* allocBuf = static_cast<uint8_t*>(malloc(cap));
        if (allocBuf == nullptr)
            return -1;
        stream->stream.buf        = allocBuf;
        stream->stream.bufCap     = cap;
        stream->stream.ownsBuffer = true;
    }
    return 0;
}

/// @brief Print diagnostic message for current `errno` to `stderr`.
/// @param s Optional prefix string.
extern "C" void perror(const char* s)
{
    const char* msg = strerror(errno);
    if (s != nullptr && s[0] != '\0')
        (void)fprintf(stderr, "%s: %s\n", s, msg);
    else
        (void)fprintf(stderr, "%s\n", msg);
}

/// @brief Format and write output to `stream` using variadic argument list.
/// @param stream Destination stream.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Bytes written, or negative on error.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vfprintf(FILE* stream, const char* format, va_list ap)
{
    if (stream == nullptr) {
        errno = EBADF;
        return -1;
    }
    StreamLockGuard streamGuard(stream);
    if (!stream->stream.writable) {
        errno = EBADF;
        return -1;
    }
    int err     = 0;
    const int n = victorios::libc::formatPrintf(
        [&](char ch) { (void)g_streamOps.putChar(&stream->stream, static_cast<uint8_t>(ch), err); }, format, ap);
    if (stream->stream.error) {
        errno = err;
        return -1;
    }
    return n;
}

/// @brief Format and write output to `stdout` using variadic argument list.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Bytes written, or negative on error.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vprintf(const char* format, va_list ap)
{
    return vfprintf(stdout, format, ap);
}

/// @brief Format into sized buffer `str` using variadic argument list.
/// @param str Destination buffer.
/// @param size Buffer capacity.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Total formatted length excluding null terminator.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vsnprintf(char* str, size_t size, const char* format, va_list ap)
{
    size_t pos      = 0U;
    const int total = victorios::libc::formatPrintf(
        [&](char ch) {
            if (str != nullptr && pos + 1U < size)
                str[pos] = ch;
            ++pos;
        },
        format, ap);
    if (str != nullptr && size > 0U) {
        const size_t term = pos < size ? pos : (size - 1U);
        str[term]         = '\0';
    }
    return total;
}

/// @brief Format into buffer `str` using variadic argument list.
/// @param str Destination buffer.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Total formatted length excluding null terminator.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vsprintf(char* str, const char* format, va_list ap)
{
    return vsnprintf(str, static_cast<size_t>(-1), format, ap);
}

/// @brief Format into newly allocated heap buffer using variadic argument list.
/// @param strp Output pointer receiving allocated string.
/// @param format Format string.
/// @param ap Variadic argument list.
/// @return Formatted byte length, or `-1` on allocation failure.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vasprintf(char** strp, const char* format, va_list ap)
{
    if (strp == nullptr)
        return -1;
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list copy;
    va_copy(copy, ap);
    const int needed = vsnprintf(nullptr, 0U, format, copy);
    va_end(copy);
    if (needed < 0)
        return -1;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* buf = static_cast<char*>(malloc(static_cast<size_t>(needed) + 1U));
    if (buf == nullptr)
        return -1;
    (void)vsnprintf(buf, static_cast<size_t>(needed) + 1U, format, ap);
    *strp = buf;
    return needed;
}

/// @brief Format and write output to `stream`.
/// @param stream Destination stream.
/// @param format Format string.
/// @return Bytes written, or negative on error.
extern "C" int fprintf(FILE* stream, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vfprintf(stream, format, ap);
    va_end(ap);
    return n;
}

/// @brief Format and write output to `stdout`.
/// @param format Format string.
/// @return Bytes written, or negative on error.
extern "C" int printf(const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vfprintf(stdout, format, ap);
    va_end(ap);
    return n;
}

/// @brief Format into sized buffer `str`.
/// @param str Destination buffer.
/// @param size Buffer capacity.
/// @param format Format string.
/// @return Total formatted length excluding null terminator.
extern "C" int snprintf(char* str, size_t size, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vsnprintf(str, size, format, ap);
    va_end(ap);
    return n;
}

/// @brief Format into buffer `str`.
/// @param str Destination buffer.
/// @param format Format string.
/// @return Total formatted length excluding null terminator.
// misra-cpp23-exempt: MISRA-M23-009 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int sprintf(char* str, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vsprintf(str, format, ap);
    va_end(ap);
    return n;
}

/// @brief Format and write directly to file descriptor `fd`.
/// @param fd Destination file descriptor.
/// @param format Format string.
/// @return Bytes written, or `-1` on error.
extern "C" int dprintf(int fd, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    char* buf   = nullptr;
    const int n = vasprintf(&buf, format, ap);
    va_end(ap);
    if (n < 0 || buf == nullptr)
        return -1;
    int err               = 0;
    const int64_t written = g_fileIo.writeFd(fd, buf, static_cast<size_t>(n), err);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(buf);
    if (written < 0LL) {
        errno = err;
        return -1;
    }
    return static_cast<int>(written);
}

/// @brief Format into newly allocated heap buffer.
/// @param strp Output pointer receiving allocated string.
/// @param format Format string.
/// @return Formatted byte length, or `-1` on allocation failure.
extern "C" int asprintf(char** strp, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vasprintf(strp, format, ap);
    va_end(ap);
    return n;
}

/// @brief Parse formatted input from string `str` using variadic argument list.
/// @param str Input string.
/// @param format Format string.
/// @param ap Variadic destination pointers.
/// @return Assigned item count, or `EOF`.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vsscanf(const char* str, const char* format, va_list ap)
{
    if (str == nullptr)
        return EOF;
    size_t pos = 0U;
    return victorios::libc::parseScanf(
        victorios::libc::makeScanfIo(
            [&]() -> int {
                if (str[pos] == '\0')
                    return -1;
                return static_cast<uint8_t>(str[pos++]);
            },
            [&](int) {
                if (pos > 0U)
                    --pos;
            },
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            [](size_t bytes) -> void* { return malloc(bytes); }, [](void* p) { free(p); }),
        format, ap);
}

/// @brief Parse formatted input from `stream` using variadic argument list.
/// @param stream Source stream.
/// @param format Format string.
/// @param ap Variadic destination pointers.
/// @return Assigned item count, or `EOF`.
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vfscanf(FILE* stream, const char* format, va_list ap)
{
    if (stream == nullptr)
        return EOF;
    StreamLockGuard streamGuard(stream);
    int err = 0;
    return victorios::libc::parseScanf(
        victorios::libc::makeScanfIo([&]() -> int { return g_streamOps.getChar(&stream->stream, err); },
            [&](int ch) { (void)g_streamOps.ungetChar(&stream->stream, ch); },
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            [](size_t bytes) -> void* { return malloc(bytes); }, [](void* p) { free(p); }),
        format, ap);
}

/// @brief Parse formatted input from string `str`.
/// @param str Input string.
/// @param format Format string.
/// @return Assigned item count, or `EOF`.
extern "C" int sscanf(const char* str, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vsscanf(str, format, ap);
    va_end(ap);
    return n;
}

/// @brief Parse formatted input from `stream`.
/// @param stream Source stream.
/// @param format Format string.
/// @return Assigned item count, or `EOF`.
extern "C" int fscanf(FILE* stream, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vfscanf(stream, format, ap);
    va_end(ap);
    return n;
}

/// @brief Parse formatted input from `stdin`.
/// @param format Format string.
/// @return Assigned item count, or `EOF`.
extern "C" int scanf(const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vfscanf(stdin, format, ap);
    va_end(ap);
    return n;
}
