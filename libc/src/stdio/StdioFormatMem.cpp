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

#pragma GCC visibility push(hidden)
/// @brief Internal stream operations bridge shared with formatted input and output code.
namespace victorios::libc::stdio_internal {

/// @brief Read bytes from a locked stream.
size_t readBytes(victorios::libc::FileStream* s, void* ptr, size_t n, int& err) noexcept;

/// @brief Write bytes to a locked stream.
size_t writeBytes(victorios::libc::FileStream* s, const void* ptr, size_t n, int& err) noexcept;

/// @brief Seek within a locked stream.
int seekStream(victorios::libc::FileStream* s, int64_t offset, int whence, int& err) noexcept;

/// @brief Report the current byte offset of a locked stream.
int64_t tellStream(victorios::libc::FileStream* s, int& err) noexcept;

/// @brief Read one character from a locked stream.
int getChar(victorios::libc::FileStream* s, int& err) noexcept;

/// @brief Write one character to a locked stream.
int putChar(victorios::libc::FileStream* s, int ch, int& err) noexcept;

/// @brief Push one character back into a locked stream.
int ungetChar(victorios::libc::FileStream* s, int ch) noexcept;

/// @brief Read a bounded line from a locked stream.
char* getLineFixed(char* str, int size, victorios::libc::FileStream* s, int& err) noexcept;

/// @brief Write raw bytes to a file descriptor.
int64_t writeFd(int fd, const void* src, size_t count, int& err) noexcept;

/// @brief Read a delimited record from a locked stream.
int64_t getDelim(char** lineptr, size_t* n, int delim, victorios::libc::FileStream* s, int& err) noexcept;

} // namespace victorios::libc::stdio_internal
#pragma GCC visibility pop

namespace {

/// @brief Scope guard that acquires and releases a stream lock.
/// @satisfies POSIX-2024-STR-001-16
class StreamLockGuard {
public:
    /// @brief Acquire the recursive lock on the target stream. @param stream Input.
    explicit StreamLockGuard(FILE* stream) noexcept
        : m_stream(stream)
    {
        if (m_stream != nullptr)
            flockfile(m_stream);
    }

    /// @brief Release the held stream lock on scope exit.
    ~StreamLockGuard() noexcept
    {
        if (m_stream != nullptr)
            funlockfile(m_stream);
    }

    /// @brief Deleted copy constructor preventing lock duplication.
    StreamLockGuard(const StreamLockGuard&) = delete;

    /// @brief Deleted copy assignment preventing lock duplication.
    StreamLockGuard& operator=(const StreamLockGuard&) = delete;

private:
    /// @brief Locked target stream pointer.
    FILE* m_stream;
};

} // namespace

/// @brief Read `nmemb` items of `size` bytes from `stream` into `ptr`.
/// @satisfies POSIX-2024-STR-001-16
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
    const size_t got   = victorios::libc::stdio_internal::readBytes(&stream->stream, ptr, total, err);
    if (got < total && err != 0)
        errno = err;
    return got / size;
}

/// @brief Write `nmemb` items of `size` bytes from `ptr` to `stream`.
/// @satisfies POSIX-2024-STR-001-16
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
    const size_t sent  = victorios::libc::stdio_internal::writeBytes(&stream->stream, ptr, total, err);
    if (sent < total && err != 0)
        errno = err;
    return sent / size;
}

/// @brief Reposition `stream` offset using `off_t`.
/// @satisfies POSIX-2024-STR-001-16
extern "C" int fseeko(FILE* stream, off_t offset, int whence)
{
    if (stream == nullptr) {
        errno = EBADF;
        return -1;
    }
    StreamLockGuard streamGuard(stream);
    int err = 0;
    const int rc
        = victorios::libc::stdio_internal::seekStream(&stream->stream, static_cast<int64_t>(offset), whence, err);
    if (rc != 0)
        errno = err;
    return rc;
}

/// @brief Reposition `stream` offset.
/// @satisfies POSIX-2024-STR-001-16
extern "C" int fseek(FILE* stream, long offset, int whence)
{
    return fseeko(stream, static_cast<off_t>(offset), whence);
}

/// @brief Query current file position of `stream` as `off_t`.
/// @satisfies POSIX-2024-STR-001-16
extern "C" off_t ftello(FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return -1;
    }
    StreamLockGuard streamGuard(stream);
    int err           = 0;
    const int64_t pos = victorios::libc::stdio_internal::tellStream(&stream->stream, err);
    if (pos < 0LL) {
        errno = err;
        return -1;
    }
    return static_cast<off_t>(pos);
}

/// @brief Query current file position of `stream`.
/// @satisfies POSIX-2024-STR-001-16
extern "C" long ftell(FILE* stream)
{
    return static_cast<long>(ftello(stream));
}

/// @brief Reset `stream` position to the start and clear errors.
/// @satisfies POSIX-2024-STR-001-16
extern "C" void rewind(FILE* stream)
{
    if (stream != nullptr) {
        StreamLockGuard streamGuard(stream);
        (void)fseeko(stream, 0, SEEK_SET);
        stream->stream.error = false;
    }
}

/// @brief Read next byte from `stream` without external locking.
/// @satisfies POSIX-2024-STR-001-16
extern "C" int getc_unlocked(FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return EOF;
    }
    int err      = 0;
    const int ch = victorios::libc::stdio_internal::getChar(&stream->stream, err);
    if (ch < 0 && err != 0)
        errno = err;
    return ch;
}

/// @brief Read next byte from `stream`.
/// @satisfies POSIX-2024-STR-001-16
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
/// @satisfies POSIX-2024-STR-001-64
extern "C" int getc(FILE* stream)
{
    return fgetc(stream);
}

/// @brief Read next byte from `stdin`.
/// @satisfies POSIX-2024-STR-001-64
extern "C" int getchar(void)
{
    return fgetc(stdin);
}

/// @brief Read next byte from `stdin` without external locking.
/// @satisfies POSIX-2024-STR-001-64
extern "C" int getchar_unlocked(void)
{
    return getc_unlocked(stdin);
}

/// @brief Write byte `ch` to `stream` without external locking.
/// @satisfies POSIX-2024-STR-001-64
extern "C" int putc_unlocked(int ch, FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return EOF;
    }
    int err       = 0;
    const int out = victorios::libc::stdio_internal::putChar(&stream->stream, ch, err);
    if (out < 0 && err != 0)
        errno = err;
    return out;
}

/// @brief Write byte `ch` to `stream`.
/// @satisfies POSIX-2024-STR-001-64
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
/// @satisfies POSIX-2024-STR-001-64
extern "C" int putc(int ch, FILE* stream)
{
    return fputc(ch, stream);
}

/// @brief Write byte `ch` to `stdout`.
/// @satisfies POSIX-2024-STR-001-64
extern "C" int putchar(int ch)
{
    return fputc(ch, stdout);
}

/// @brief Write byte `ch` to `stdout` without external locking.
/// @satisfies POSIX-2024-STR-001-64
extern "C" int putchar_unlocked(int ch)
{
    return putc_unlocked(ch, stdout);
}

/// @brief Write null-terminated string `str` to `stream`.
/// @satisfies POSIX-2024-STR-001-64
extern "C" int fputs(const char* str, FILE* stream)
{
    if (str == nullptr || stream == nullptr)
        return EOF;
    StreamLockGuard streamGuard(stream);
    const size_t len = victorios::libc::strLen(str);
    return fwrite(str, 1U, len, stream) == len ? 0 : EOF;
}

/// @brief Write null-terminated string `str` followed by newline to `stdout`.
/// @satisfies POSIX-2024-STR-001-64
extern "C" int puts(const char* str)
{
    StreamLockGuard streamGuard(stdout);
    if (fputs(str, stdout) == EOF)
        return EOF;
    return putc_unlocked('\n', stdout) == EOF ? EOF : 0;
}

/// @brief Read at most `size - 1` characters up to newline into `str`.
/// @satisfies POSIX-2024-STR-001-65
extern "C" char* fgets(char* str, int size, FILE* stream)
{
    if (stream == nullptr) {
        errno = EBADF;
        return nullptr;
    }
    StreamLockGuard streamGuard(stream);
    int err   = 0;
    char* res = victorios::libc::stdio_internal::getLineFixed(str, size, &stream->stream, err);
    if (res == nullptr && err != 0)
        errno = err;
    return res;
}

/// @brief Push byte `ch` back onto `stream`.
/// @satisfies POSIX-2024-STR-001-65
extern "C" int ungetc(int ch, FILE* stream)
{
    if (stream == nullptr)
        return EOF;
    StreamLockGuard streamGuard(stream);
    return victorios::libc::stdio_internal::ungetChar(&stream->stream, ch);
}

/// @brief Read a delimiter-terminated line into a heap buffer.
/// @satisfies POSIX-2024-STR-001-65
extern "C" ssize_t getdelim(char** lineptr, size_t* n, int delim, FILE* stream)
{
    if (stream == nullptr) {
        errno = EINVAL;
        return -1L;
    }
    StreamLockGuard streamGuard(stream);
    int err          = 0;
    const int64_t rc = victorios::libc::stdio_internal::getDelim(lineptr, n, delim, &stream->stream, err);
    if (rc < 0LL && err != 0)
        errno = err;
    return static_cast<ssize_t>(rc);
}

/// @brief Read a newline-terminated line into a heap buffer.
/// @satisfies POSIX-2024-STR-001-65
extern "C" ssize_t getline(char** lineptr, size_t* n, FILE* stream)
{
    return getdelim(lineptr, n, '\n', stream);
}

/// @brief Clear end-of-file and error flags on `stream`.
/// @satisfies POSIX-2024-STR-001-65
extern "C" void clearerr(FILE* stream)
{
    if (stream != nullptr) {
        StreamLockGuard streamGuard(stream);
        stream->stream.eof   = false;
        stream->stream.error = false;
    }
}

/// @brief Test end-of-file indicator on `stream`.
/// @satisfies POSIX-2024-STR-001-65
extern "C" int feof(FILE* stream)
{
    if (stream == nullptr)
        return 0;
    StreamLockGuard streamGuard(stream);
    return stream->stream.eof ? 1 : 0;
}

/// @brief Test error indicator on `stream`.
/// @satisfies POSIX-2024-STR-001-65
extern "C" int ferror(FILE* stream)
{
    if (stream == nullptr)
        return 0;
    StreamLockGuard streamGuard(stream);
    return stream->stream.error ? 1 : 0;
}

/// @brief Return underlying file descriptor of `stream`.
/// @satisfies POSIX-2024-STR-001-65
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
/// @satisfies POSIX-2024-STR-001-65
extern "C" void setbuf(FILE* stream, char* buf)
{
    (void)setvbuf(stream, buf, buf != nullptr ? _IOFBF : _IONBF, BUFSIZ);
}

/// @brief Release any owned buffer and reset cursor fields on `stream`.
/// @satisfies POSIX-2024-STR-001-65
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
/// @satisfies POSIX-2024-STR-001-66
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
/// @satisfies POSIX-2024-STR-001-66
extern "C" void perror(const char* s)
{
    const char* msg = strerror(errno);
    if (s != nullptr && s[0] != '\0')
        (void)fprintf(stderr, "%s: %s\n", s, msg);
    else
        (void)fprintf(stderr, "%s\n", msg);
}

/// @brief Format and write output to `stream` using variadic argument list.
/// @satisfies POSIX-2024-STR-001-66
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
        [&](char ch) {
            (void)victorios::libc::stdio_internal::putChar(&stream->stream, static_cast<uint8_t>(ch), err);
        },
        format, ap);
    if (stream->stream.error) {
        errno = err;
        return -1;
    }
    return n;
}

/// @brief Format and write output to `stdout` using variadic argument list.
/// @satisfies POSIX-2024-STR-001-66
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vprintf(const char* format, va_list ap)
{
    return vfprintf(stdout, format, ap);
}

/// @brief Format into sized buffer `str` using variadic argument list.
/// @satisfies POSIX-2024-STR-001-66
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
/// @satisfies POSIX-2024-STR-001-66
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vsprintf(char* str, const char* format, va_list ap)
{
    return vsnprintf(str, static_cast<size_t>(-1), format, ap);
}

/// @brief Format into newly allocated heap buffer using variadic argument list.
/// @satisfies POSIX-2024-STR-001-66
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
/// @satisfies POSIX-2024-STR-001-66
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
/// @satisfies POSIX-2024-STR-001-66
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
/// @satisfies POSIX-2024-STR-001-66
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
/// @satisfies POSIX-2024-STR-001-67
// misra-cpp23-exempt: MISRA-M23-009 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int sprintf( // sec-allow: POSIX.1-2024 standard libc declaration/definition
    char* str, const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vsprintf(str, format, ap);
    va_end(ap);
    return n;
}

/// @brief Format and write directly to file descriptor `fd`.
/// @satisfies POSIX-2024-STR-001-67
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
    const int64_t written = victorios::libc::stdio_internal::writeFd(fd, buf, static_cast<size_t>(n), err);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(buf);
    if (written < 0LL) {
        errno = err;
        return -1;
    }
    return static_cast<int>(written);
}

/// @brief Format into newly allocated heap buffer.
/// @satisfies POSIX-2024-STR-001-67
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
/// @satisfies POSIX-2024-STR-001-67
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
/// @satisfies POSIX-2024-STR-001-67
// misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" int vfscanf(FILE* stream, const char* format, va_list ap)
{
    if (stream == nullptr)
        return EOF;
    StreamLockGuard streamGuard(stream);
    int err = 0;
    return victorios::libc::parseScanf(
        victorios::libc::makeScanfIo(
            [&]() -> int { return victorios::libc::stdio_internal::getChar(&stream->stream, err); },
            [&](int ch) { (void)victorios::libc::stdio_internal::ungetChar(&stream->stream, ch); },
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            [](size_t bytes) -> void* { return malloc(bytes); }, [](void* p) { free(p); }),
        format, ap);
}

/// @brief Parse formatted input from string `str`.
/// @satisfies POSIX-2024-STR-001-67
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
/// @satisfies POSIX-2024-STR-001-67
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
/// @satisfies POSIX-2024-STR-001-67
extern "C" int scanf(const char* format, ...)
{
    // misra-cpp23-exempt: MISRA-M23-012 (std-byteswap-unreachable) - POSIX C library implementation
    va_list ap;
    va_start(ap, format);
    const int n = vfscanf(stdin, format, ap);
    va_end(ap);
    return n;
}
