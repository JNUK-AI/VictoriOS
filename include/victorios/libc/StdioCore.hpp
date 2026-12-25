#pragma once

#include "victorios/libc/StringOps.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding buffered `stdio` stream state and I/O operations.
namespace victorios::libc {

/// @brief Default stream buffer byte size (`4` kB).
inline constexpr size_t kStdioBufBytes = 4096U;

/// @brief POSIX `O_RDONLY` open flag value.
inline constexpr int kOpenReadOnly = 0x0000;

/// @brief POSIX `O_WRONLY` open flag value.
inline constexpr int kOpenWriteOnly = 0x0001;

/// @brief POSIX `O_RDWR` open flag value.
inline constexpr int kOpenReadWrite = 0x0002;

/// @brief POSIX `O_CREAT` open flag value.
inline constexpr int kOpenCreate = 0x0040;

/// @brief POSIX `O_TRUNC` open flag value.
inline constexpr int kOpenTruncate = 0x0200;

/// @brief POSIX `O_APPEND` open flag value.
inline constexpr int kOpenAppend = 0x0400;

/// @brief POSIX `O_CLOEXEC` open flag value.
inline constexpr int kOpenCloExec = 0x80000;

/// @brief Stream buffering mode matching `_IOFBF`, `_IOLBF`, and `_IONBF`.
enum class BufferMode : uint8_t { Full = 0U, Line = 1U, Unbuffered = 2U };

/// @brief Concept defining low-level descriptor I/O operations for `StreamOps`.
/// @tparam T Concrete descriptor I/O backend type.
template <typename T>
concept FileIoBackend
    = requires(T io, int fd, void* dst, const void* src, size_t count, int64_t off, int whence, int& err) {
          { io.readFd(fd, dst, count, err) } -> victorios::types::SameAs<int64_t>;
          { io.writeFd(fd, src, count, err) } -> victorios::types::SameAs<int64_t>;
          { io.seekFd(fd, off, whence, err) } -> victorios::types::SameAs<int64_t>;
          { io.closeFd(fd, err) } -> victorios::types::SameAs<int>;
      };

/// @brief Buffered stream control block backing `FILE`.
struct FileStream {
    /// @brief Underlying POSIX file descriptor, or `-1` when closed.
    int fd { -1 };
    /// @brief True when stream permits reading.
    bool readable { false };
    /// @brief True when stream permits writing.
    bool writable { false };
    /// @brief True when stream writes append to end of file.
    bool append { false };
    /// @brief End-of-file sticky indicator.
    bool eof { false };
    /// @brief Stream error sticky indicator.
    bool error { false };
    /// @brief True when `libc` allocated `buf` and frees it on close.
    bool ownsBuffer { false };
    /// @brief Active buffering mode.
    BufferMode mode { BufferMode::Full };
    /// @brief Stream buffer pointer.
    uint8_t* buf { nullptr };
    /// @brief Byte capacity of `buf`.
    size_t bufCap { 0U };
    /// @brief Current read cursor index inside `buf`.
    size_t rPos { 0U };
    /// @brief Valid buffered read byte count inside `buf`.
    size_t rLen { 0U };
    /// @brief Pending buffered write byte count inside `buf`.
    size_t wLen { 0U };
    /// @brief True when `ungetByte` holds a pushed-back character.
    bool hasUnget { false };
    /// @brief Single-byte pushback storage for `ungetc`.
    uint8_t ungetByte { 0U };
    /// @brief Intrusive linked list pointer for process-wide stream tracking.
    FileStream* next { nullptr };
    /// @brief Recursive lock depth for `flockfile` (zero means unlocked).
    uint32_t lockDepth { 0U };
    /// @brief Thread ID (`TID`) of the current lock owner, or zero when unlocked.
    uint32_t lockOwner { 0U };
    /// @brief Count of threads waiting on `lockOwner` via futex.
    uint32_t lockWaiters { 0U };
    /// @brief Memory backing for `fmemopen` / `open_memstream`, or null for fd streams.
    uint8_t* mem { nullptr };
    /// @brief Allocated capacity of `mem` in bytes.
    size_t memCap { 0U };
    /// @brief Logical content length of the memory stream.
    size_t memLen { 0U };
    /// @brief Current cursor offset inside the memory stream.
    int64_t memPos { 0LL };
    /// @brief True to allow `mem` growth on write (`open_memstream`).
    bool memGrow { false };
    /// @brief True when libc allocated `mem` and frees it on close.
    bool memOwned { false };
    /// @brief `open_memstream` output buffer pointer refreshed on flush/close.
    char** memOutPtr { nullptr };
    /// @brief `open_memstream` output length refreshed on flush/close.
    size_t* memOutSize { nullptr };
    /// @brief Buffered bytes of a partial multibyte sequence for wide reads.
    uint8_t mbBuf[4] { };
    /// @brief Bytes currently stored in `mbBuf`.
    uint8_t mbHave { 0U };
    /// @brief Total expected length of the in-progress multibyte sequence.
    uint8_t mbNeed { 0U };
};

/// @brief Internal mode-parsing helpers for `StdioCore.hpp`.
namespace detail {

/// @brief Parse optional `+`, `e`, and `b` suffixes from an `fopen` mode string.
/// @param modeStr Null-terminated mode string.
/// @param plus Output true when `+` is present.
/// @param cloexec Output true when `e` is present.
/// @return True when all suffix characters are valid.
inline bool parseOpenModeSuffix(const char* modeStr, bool& plus, bool& cloexec) noexcept
{
    for (size_t i = 1U; modeStr[i] != '\0'; ++i) {
        if (modeStr[i] == '+')
            plus = true;
        else if (modeStr[i] == 'e')
            cloexec = true;
        else if (modeStr[i] != 'b')
            return false;
    }
    return true;
}

} // namespace detail

/// @brief Parse an `fopen` mode string into POSIX `open` flags and access bits.
/// @param modeStr Null-terminated mode string (`"r"`, `"w"`, `"a"`, `"r+"`, `"w+"`, `"a+"`).
/// @param outFlags Output POSIX `O_*` flags.
/// @param outRead Output readable flag.
/// @param outWrite Output writable flag.
/// @param outAppend Output append flag.
/// @return True when `modeStr` is valid.
inline bool parseOpenMode(const char* modeStr, int& outFlags, bool& outRead, bool& outWrite, bool& outAppend) noexcept
{
    if ((modeStr == nullptr) || (modeStr[0] == '\0'))
        return false;

    outRead      = false;
    outWrite     = false;
    outAppend    = false;
    bool plus    = false;
    bool cloexec = false;
    if (!detail::parseOpenModeSuffix(modeStr, plus, cloexec))
        return false;

    const char base = modeStr[0];
    if (base == 'r') {
        outRead  = true;
        outWrite = plus;
        outFlags = plus ? kOpenReadWrite : kOpenReadOnly;
    } else if (base == 'w') {
        outWrite = true;
        outRead  = plus;
        outFlags = static_cast<int>(static_cast<unsigned int>((plus ? kOpenReadWrite : kOpenWriteOnly))
            | static_cast<unsigned int>(kOpenCreate) | static_cast<unsigned int>(kOpenTruncate));
    } else if (base == 'a') {
        outWrite  = true;
        outRead   = plus;
        outAppend = true;
        outFlags  = static_cast<int>(static_cast<unsigned int>((plus ? kOpenReadWrite : kOpenWriteOnly))
            | static_cast<unsigned int>(kOpenCreate) | static_cast<unsigned int>(kOpenAppend));
    } else {
        return false;
    }
    if (cloexec)
        outFlags = static_cast<int>(static_cast<unsigned int>(outFlags) | static_cast<unsigned int>(kOpenCloExec));
    return true;
}

/// @brief Growable caller buffer pair for `StreamOps::getDelim`.
struct DelimBuffer {
    /// @brief Pointer to caller buffer pointer.
    char** linePtr { nullptr };
    /// @brief Pointer to caller buffer capacity.
    size_t* capPtr { nullptr };
};

/// @brief Realloc-style heap callback type for memory-stream growth.
using MemReallocFn = void* (*)(void* ptr, size_t size);
/// @brief Heap free callback type for memory-stream teardown.
using MemFreeFn = void (*)(void* ptr);

/// @brief Buffered `FILE` stream operations parameterized on a `FileIoBackend`.
/// @tparam Io Backend satisfying `FileIoBackend`.
template <FileIoBackend Io> class StreamOps {
public:
    /// @brief Construct `StreamOps` bound to `io` with optional heap callbacks.
    /// @param io Underlying file descriptor I/O backend.
    /// @param memRealloc Realloc-style callback for growable memory streams.
    /// @param memFree Free callback for libc-owned memory-stream buffers.
    explicit StreamOps(Io& io, MemReallocFn memRealloc = nullptr, MemFreeFn memFree = nullptr) noexcept
        : io_(io)
        , memRealloc_(memRealloc)
        , memFree_(memFree)
    {
    }

    /// @brief Flush pending buffered write data in `stream` to `io_`.
    /// @param stream Target stream pointer.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Zero on success, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int flush(FileStream* stream, int& outErrno) noexcept
    {
        if (stream == nullptr) {
            outErrno = 9;
            return -1;
        }
        if (stream->mem != nullptr) {
            memSync(stream);
            stream->wLen = 0U;
            return 0;
        }
        if (stream->fd < 0) {
            outErrno = 9;
            return -1;
        }
        if (stream->wLen == 0U)
            return 0;
        size_t sent = 0U;
        while (sent < stream->wLen) {
            const int64_t w = io_.writeFd(stream->fd, stream->buf + sent, stream->wLen - sent, outErrno);
            if (w <= 0LL) {
                stream->error = true;
                return -1;
            }
            sent += static_cast<size_t>(w);
        }
        stream->wLen = 0U;
        return 0;
    }

    /// @brief Write `count` bytes from `src` into `stream`.
    /// @param stream Target writable stream.
    /// @param src Source byte buffer.
    /// @param count Number of bytes to write.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Number of bytes written (`< count` on error).
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t writeBytes(FileStream* stream, const void* src, size_t count, int& outErrno) noexcept
    {
        if ((stream == nullptr) || !stream->writable || (src == nullptr)) {
            if (stream != nullptr)
                stream->error = true;
            outErrno = 9;
            return 0U;
        }
        if (count == 0U)
            return 0U;
        if (stream->mem != nullptr)
            return memWrite(stream, static_cast<const uint8_t*>(src), count, outErrno);
        stream->rPos      = 0U;
        stream->rLen      = 0U;
        stream->hasUnget  = false;
        const auto* bytes = static_cast<const uint8_t*>(src);
        if ((stream->mode == BufferMode::Unbuffered) || (stream->buf == nullptr) || (stream->bufCap == 0U))
            return writeUnbuffered(stream, bytes, count, outErrno);
        return writeBuffered(stream, bytes, count, outErrno);
    }

    /// @brief Read up to `count` bytes from `stream` into `dst`.
    /// @param stream Target readable stream.
    /// @param dst Destination byte buffer.
    /// @param count Maximum byte count requested.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Actual byte count read (`0` on `EOF` or error).
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t readBytes(FileStream* stream, void* dst, size_t count, int& outErrno) noexcept
    {
        if ((stream == nullptr) || !stream->readable || (dst == nullptr)) {
            if (stream != nullptr)
                stream->error = true;
            outErrno = 9;
            return 0U;
        }
        if (count == 0U)
            return 0U;
        if (stream->mem != nullptr)
            return memRead(stream, static_cast<uint8_t*>(dst), count);
        if ((stream->wLen > 0U) && (flush(stream, outErrno) != 0))
            return 0U;

        auto* out            = static_cast<uint8_t*>(dst);
        const size_t drained = drainReadBuffer(stream, out, count);
        return drained + readFromFdLoop(stream, out + drained, count - drained, outErrno);
    }

    /// @brief Read one unsigned byte from `stream`, or return `-1` (`EOF`).
    /// @param stream Target readable stream.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Character value `0..255`, or `-1`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int getChar(FileStream* stream, int& outErrno) noexcept
    {
        uint8_t ch = 0U;
        if (readBytes(stream, &ch, 1U, outErrno) != 1U)
            return -1;
        return static_cast<int>(ch);
    }

    /// @brief Write one byte `ch` to `stream`.
    /// @param stream Target writable stream.
    /// @param ch Byte value converted to `unsigned char`.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Written byte `0..255`, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int putChar(FileStream* stream, int ch, int& outErrno) noexcept
    {
        const uint8_t b = static_cast<uint8_t>(ch);
        if (writeBytes(stream, &b, 1U, outErrno) != 1U)
            return -1;
        return static_cast<int>(b);
    }

    /// @brief Push back one character `ch` onto `stream` for the next read.
    /// @param stream Target stream.
    /// @param ch Character value, or `-1` (no-op failure).
    /// @return Pushed-back byte, or `-1`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates stream and pushes back byte
    int ungetChar(FileStream* stream, int ch) noexcept
    {
        if ((stream == nullptr) || (ch < 0) || stream->hasUnget)
            return -1;
        stream->eof = false;
        if ((stream->rPos > 0U) && (stream->buf != nullptr)) {
            --stream->rPos;
            stream->buf[stream->rPos] = static_cast<uint8_t>(ch);
            return static_cast<uint8_t>(ch);
        }
        stream->hasUnget  = true;
        stream->ungetByte = static_cast<uint8_t>(ch);
        return static_cast<uint8_t>(ch);
    }

    /// @brief Read at most `size - 1` characters up to newline or `EOF` into `str`.
    /// @param str Destination character buffer.
    /// @param size Byte capacity of `str`.
    /// @param stream Source readable stream.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return `str` on success, or `nullptr` on `EOF` or error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    char* getLineFixed(char* str, int size, FileStream* stream, int& outErrno) noexcept
    {
        if ((str == nullptr) || (size <= 0) || (stream == nullptr))
            return nullptr;
        int pos = 0;
        while (pos + 1 < size) {
            const int ch = getChar(stream, outErrno);
            if (ch < 0)
                break;
            str[pos++] = static_cast<char>(ch);
            if (ch == '\n')
                break;
        }
        if (pos == 0)
            return nullptr;
        str[pos] = '\0';
        return str;
    }

    /// @brief Read characters up to `delim` into a growable caller buffer.
    /// @tparam ReallocFn Callable matching `void* reallocFn(void*, size_t)`.
    /// @param buf Caller buffer pointer and capacity pair.
    /// @param delim Delimiter byte.
    /// @param stream Source readable stream.
    /// @param reallocFn Reallocation callback.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Byte count read excluding null terminator, or `-1` on `EOF`/error.
    template <typename ReallocFn>
    int64_t getDelim(DelimBuffer buf, int delim, FileStream* stream, ReallocFn&& reallocFn, int& outErrno) noexcept
    {
        if ((buf.linePtr == nullptr) || (buf.capPtr == nullptr) || (stream == nullptr)) {
            outErrno = 22;
            return -1LL;
        }
        if (!ensureDelimCapacity(buf, 128U, stream, reallocFn, outErrno))
            return -1LL;
        size_t len = 0U;
        for (;;) {
            const int ch = getChar(stream, outErrno);
            if (ch < 0)
                return ((len == 0U) || stream->error) ? -1LL : finishDelimLine(*buf.linePtr, len);
            if ((len + 2U >= *buf.capPtr) && !ensureDelimCapacity(buf, len + 2U, stream, reallocFn, outErrno))
                return -1LL;
            (*buf.linePtr)[len++] = static_cast<char>(ch);
            if (ch == delim)
                break;
        }
        return finishDelimLine(*buf.linePtr, len);
    }

    /// @brief Reposition `stream` file offset, flushing buffered writes first.
    /// @param stream Target stream.
    /// @param offset Signed byte offset relative to `whence`.
    /// @param whence Seek origin (`0` = `SEEK_SET`, `1` = `SEEK_CUR`, `2` = `SEEK_END`).
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Zero on success, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int seek(FileStream* stream, int64_t offset, int whence, int& outErrno) noexcept
    {
        if (stream == nullptr) {
            outErrno = 9;
            return -1;
        }
        if (stream->mem != nullptr)
            return seekMemory(stream, offset, whence, outErrno);
        if (stream->fd < 0) {
            outErrno = 9;
            return -1;
        }
        if (flush(stream, outErrno) != 0)
            return -1;
        int64_t adjOffset = offset;
        if (whence == 1) {
            const int64_t unread = static_cast<int64_t>(stream->rLen - stream->rPos) + (stream->hasUnget ? 1LL : 0LL);
            adjOffset -= unread;
        }
        if (io_.seekFd(stream->fd, adjOffset, whence, outErrno) < 0LL)
            return -1;
        resetReadState(stream);
        return 0;
    }

    /// @brief Query current logical file position of `stream`.
    /// @param stream Target stream.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Non-negative byte offset, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t tell(FileStream* stream, int& outErrno) noexcept
    {
        if (stream == nullptr) {
            outErrno = 9;
            return -1LL;
        }
        if (stream->mem != nullptr)
            return stream->memPos;
        if (stream->fd < 0) {
            outErrno = 9;
            return -1LL;
        }
        // Append streams report the end-of-file offset, not the fd cursor.
        const int64_t pos = io_.seekFd(stream->fd, 0LL, stream->append ? 2 : 1, outErrno);
        if (pos < 0LL)
            return -1LL;
        const int64_t unread = static_cast<int64_t>(stream->rLen - stream->rPos) + (stream->hasUnget ? 1LL : 0LL);
        return pos + static_cast<int64_t>(stream->wLen) - unread;
    }

    /// @brief Close `stream` after flushing buffered output.
    /// @param stream Target stream.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Zero on success, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int close(FileStream* stream, int& outErrno) noexcept
    {
        if (stream == nullptr) {
            outErrno = 9;
            return -1;
        }
        if (stream->mem != nullptr) {
            memSync(stream);
            // The caller owns the buffer for `fmemopen` with a user buffer and
            // for `open_memstream` (POSIX requires the caller to free it).
            if (stream->memOwned && (memFree_ != nullptr))
                memFree_(stream->mem);
            stream->mem        = nullptr;
            stream->memOwned   = false;
            stream->memOutPtr  = nullptr;
            stream->memOutSize = nullptr;
            stream->fd         = -1;
            stream->rPos       = 0U;
            stream->rLen       = 0U;
            stream->wLen       = 0U;
            stream->hasUnget   = false;
            stream->mbHave     = 0U;
            stream->mbNeed     = 0U;
            return 0;
        }
        if (stream->fd < 0) {
            outErrno = 9;
            return -1;
        }
        const int flushRc = flush(stream, outErrno);
        const int closeRc = io_.closeFd(stream->fd, outErrno);
        stream->fd        = -1;
        stream->rPos      = 0U;
        stream->rLen      = 0U;
        stream->wLen      = 0U;
        stream->hasUnget  = false;
        stream->mbHave    = 0U;
        stream->mbNeed    = 0U;
        return ((flushRc == 0) && (closeRc == 0)) ? 0 : -1;
    }

private:
    /// @brief Write bytes directly to the underlying descriptor without buffering.
    /// @param stream Target stream.
    /// @param bytes Source bytes.
    /// @param count Number of bytes to write.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Number of bytes written.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t writeUnbuffered(FileStream* stream, const uint8_t* bytes, size_t count, int& outErrno) noexcept
    {
        if (flush(stream, outErrno) != 0)
            return 0U;
        size_t total = 0U;
        while (total < count) {
            const int64_t w = io_.writeFd(stream->fd, bytes + total, count - total, outErrno);
            if (w <= 0LL) {
                stream->error = true;
                break;
            }
            total += static_cast<size_t>(w);
        }
        return total;
    }

    /// @brief Stage bytes into the stream write buffer and flush on overflow or line breaks.
    /// @param stream Target stream.
    /// @param bytes Source bytes.
    /// @param count Number of bytes to write.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Number of bytes written.
    size_t writeBuffered(FileStream* stream, const uint8_t* bytes, size_t count, int& outErrno) noexcept
    {
        size_t written  = 0U;
        bool sawNewline = false;
        while (written < count) {
            if ((stream->wLen == stream->bufCap) && (flush(stream, outErrno) != 0))
                break;
            const size_t space = stream->bufCap - stream->wLen;
            const size_t rem   = count - written;
            const size_t chunk = rem < space ? rem : space;
            for (size_t i = 0U; i < chunk; ++i) {
                const uint8_t b               = bytes[written + i];
                stream->buf[stream->wLen + i] = b;
                if (b == '\n')
                    sawNewline = true;
            }
            stream->wLen += chunk;
            written += chunk;
        }
        if ((stream->mode == BufferMode::Line) && sawNewline)
            (void)flush(stream, outErrno);
        return written;
    }

    /// @brief Copy pending unget and buffered bytes into `out`.
    /// @param stream Target stream.
    /// @param out Destination buffer.
    /// @param count Maximum bytes to drain.
    /// @return Number of bytes copied.
    static size_t drainReadBuffer(FileStream* stream, uint8_t* out, size_t count) noexcept
    {
        size_t total = 0U;
        if (stream->hasUnget && (total < count)) {
            out[total++]     = stream->ungetByte;
            stream->hasUnget = false;
        }
        while ((total < count) && (stream->rPos < stream->rLen))
            out[total++] = stream->buf[stream->rPos++];
        return total;
    }

    /// @brief Read one direct chunk from the file descriptor into `dst`.
    /// @param stream Target stream.
    /// @param dst Destination buffer.
    /// @param want Maximum bytes requested.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Bytes read, or zero on `EOF` or error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t readDirectChunk(FileStream* stream, uint8_t* dst, size_t want, int& outErrno) noexcept
    {
        const int64_t r = io_.readFd(stream->fd, dst, want, outErrno);
        if (r < 0LL) {
            stream->error = true;
            return 0U;
        }
        if (r == 0LL) {
            stream->eof = true;
            return 0U;
        }
        return static_cast<size_t>(r);
    }

    /// @brief Read remaining bytes from the underlying file descriptor into `out`.
    /// @param stream Target stream.
    /// @param out Destination buffer.
    /// @param count Remaining bytes requested.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Additional bytes read.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t readFromFdLoop(FileStream* stream, uint8_t* out, size_t count, int& outErrno) noexcept
    {
        size_t total = 0U;
        while (total < count) {
            const bool direct = (stream->mode == BufferMode::Unbuffered) || (stream->buf == nullptr)
                || (stream->bufCap == 0U) || ((count - total) >= stream->bufCap);
            if (direct) {
                const size_t got = readDirectChunk(stream, out + total, count - total, outErrno);
                if (got == 0U)
                    break;
                total += got;
            } else {
                if (!refillReadBuffer(stream, outErrno))
                    break;
                total += drainReadBuffer(stream, out + total, count - total);
            }
        }
        return total;
    }

    /// @brief Refill the stream read buffer from the underlying file descriptor.
    /// @param stream Target stream.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return True when at least one byte was read.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool refillReadBuffer(FileStream* stream, int& outErrno) noexcept
    {
        const size_t got = readDirectChunk(stream, stream->buf, stream->bufCap, outErrno);
        if (got == 0U)
            return false;
        stream->rPos = 0U;
        stream->rLen = got;
        return true;
    }

    /// @brief Grow `buf` so it holds at least `minCap` allocated bytes.
    /// @tparam ReallocFn Callable matching `void* reallocFn(void*, size_t)`.
    /// @param buf Caller buffer pair.
    /// @param minCap Minimum required capacity.
    /// @param stream Associated stream for error reporting.
    /// @param reallocFn Reallocation callback.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return True when sufficient capacity is available.
    template <typename ReallocFn>
    static bool ensureDelimCapacity(
        DelimBuffer buf, size_t minCap, FileStream* stream, ReallocFn&& reallocFn, int& outErrno) noexcept
    {
        if ((*buf.linePtr != nullptr) && (*buf.capPtr > minCap))
            return true;
        size_t nextCap = ((*buf.linePtr == nullptr) || (*buf.capPtr == 0U)) ? 128U : *buf.capPtr;
        if ((*buf.linePtr != nullptr) && (*buf.capPtr != 0U)) {
            constexpr size_t kMaxCap = ~static_cast<size_t>(0U);
            if (*buf.capPtr > kMaxCap / 2U) {
                stream->error = true;
                outErrno      = 75;
                return false;
            }
            nextCap = (*buf.capPtr) * 2U;
        }
        auto* grown = static_cast<char*>(reallocFn(*buf.linePtr, nextCap));
        if (grown == nullptr) {
            outErrno = 12;
            return false;
        }
        *buf.linePtr = grown;
        *buf.capPtr  = nextCap;
        return true;
    }

    /// @brief Write a trailing null byte at `line[len]` and return `len` as `int64_t`.
    /// @param line Buffer to finish.
    /// @param len Byte length written.
    /// @return Signed byte count.
    static int64_t finishDelimLine(char* line, size_t len) noexcept
    {
        line[len] = '\0';
        return static_cast<int64_t>(len);
    }

    /// @brief Clear buffered read, unget, multibyte, and `EOF` state after seeking.
    /// @param stream Target stream.
    static void resetReadState(FileStream* stream) noexcept
    {
        stream->rPos     = 0U;
        stream->rLen     = 0U;
        stream->hasUnget = false;
        stream->mbHave   = 0U;
        stream->mbNeed   = 0U;
        stream->eof      = false;
    }

    /// @brief Reposition a memory-backed stream cursor.
    /// @param stream Memory-backed stream.
    /// @param offset Signed byte offset.
    /// @param whence Seek origin (`0`, `1`, or `2`).
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Zero on success, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int seekMemory(FileStream* stream, int64_t offset, int whence, int& outErrno) noexcept
    {
        memSync(stream);
        int64_t target = offset;
        if ((whence == 1) && __builtin_add_overflow(offset, stream->memPos, &target)) {
            outErrno = 75;
            return -1;
        }
        if ((whence == 2) && __builtin_add_overflow(offset, static_cast<int64_t>(stream->memLen), &target)) {
            outErrno = 75;
            return -1;
        }
        if ((target < 0LL) || (!stream->memGrow && (target > static_cast<int64_t>(stream->memCap)))) {
            outErrno = 22;
            return -1;
        }
        stream->memPos = target;
        resetReadState(stream);
        return 0;
    }

    /// @brief Grow a memory-backed stream buffer to hold at least `end` bytes.
    /// @param stream Memory-backed stream.
    /// @param end Required end offset in bytes.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return True when capacity is sufficient.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool ensureMemCapacity(FileStream* stream, size_t end, int& outErrno) noexcept
    {
        if (end <= stream->memCap)
            return true;
        if (!stream->memGrow || (stream->mem == nullptr) || (memRealloc_ == nullptr)) {
            stream->error = true;
            outErrno      = 27;
            return false;
        }
        constexpr size_t kMaxMemStream = 0x7FFFFFFFFFFFFFFFULL;
        size_t newCap                  = stream->memCap == 0U ? 128U : stream->memCap;
        const size_t needed            = end + 1U;
        while (newCap < needed) {
            if (newCap > kMaxMemStream / 2U) {
                newCap = needed;
                break;
            }
            newCap *= 2U;
        }
        auto* grown = static_cast<uint8_t*>(memRealloc_(stream->mem, newCap));
        if (grown == nullptr) {
            stream->error = true;
            outErrno      = 12;
            return false;
        }
        stream->mem    = grown;
        stream->memCap = newCap;
        return true;
    }

    /// @brief Publish memory-stream contents to `open_memstream` output pointers.
    /// @param stream Memory-backed stream.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - updates backing memory buffer via stream
    void memSync(FileStream* stream) noexcept
    {
        if (stream->memOutPtr != nullptr) {
            *stream->memOutPtr = static_cast<char*>(static_cast<void*>(stream->mem));
            if (stream->memOutSize != nullptr)
                *stream->memOutSize = stream->memLen;
        }
        if (stream->memGrow && (stream->mem != nullptr) && (stream->memLen < stream->memCap))
            stream->mem[stream->memLen] = 0U;
    }

    /// @brief Read up to `count` bytes from a memory-backed stream.
    /// @param stream Memory-backed readable stream.
    /// @param dst Destination byte buffer.
    /// @param count Maximum byte count requested.
    /// @return Actual byte count read (`0` at end of stream).
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t memRead(FileStream* stream, uint8_t* dst, size_t count) noexcept
    {
        size_t total = 0U;
        if (stream->hasUnget) {
            dst[total++]     = stream->ungetByte;
            stream->hasUnget = false;
        }
        const int64_t avail = static_cast<int64_t>(stream->memLen) - stream->memPos;
        if ((avail > 0LL) && (total < count)) {
            const size_t want = count - total;
            const size_t n    = want < static_cast<size_t>(avail) ? want : static_cast<size_t>(avail);
            for (size_t i = 0U; i < n; ++i)
                dst[total + i] = stream->mem[stream->memPos + static_cast<int64_t>(i)];
            total += n;
            stream->memPos += static_cast<int64_t>(n);
        }
        if (total == 0U)
            stream->eof = true;
        return total;
    }

    /// @brief Write `count` bytes into a memory-backed stream. The buffer grows when allowed.
    /// @param stream Memory-backed writable stream.
    /// @param src Source byte buffer.
    /// @param count Number of bytes to write.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Number of bytes written (`0` on error).
    size_t memWrite(FileStream* stream, const uint8_t* src, size_t count, int& outErrno) noexcept
    {
        if (count == 0U)
            return 0U;
        const int64_t signedPos = stream->append ? static_cast<int64_t>(stream->memLen) : stream->memPos;
        if (signedPos < 0LL) {
            stream->error = true;
            outErrno      = 22;
            return 0U;
        }
        const size_t pos               = static_cast<size_t>(signedPos);
        constexpr size_t kMaxMemStream = 0x7FFFFFFFFFFFFFFFULL;
        if (count > kMaxMemStream - pos - 1U) {
            stream->error = true;
            outErrno      = 75;
            return 0U;
        }
        const size_t end = pos + count;
        if (!ensureMemCapacity(stream, end, outErrno))
            return 0U;
        for (size_t i = 0U; i < count; ++i)
            stream->mem[pos + i] = src[i];
        stream->memPos = static_cast<int64_t>(end);
        if (end > stream->memLen)
            stream->memLen = end;
        if (!stream->memGrow && (stream->mem != nullptr) && (stream->memLen < stream->memCap))
            stream->mem[stream->memLen] = 0U;
        memSync(stream);
        return count;
    }

    /// @brief Underlying descriptor I/O backend.
    Io& io_;
    /// @brief Realloc-style callback for growable memory streams.
    MemReallocFn memRealloc_;
    /// @brief Free callback for libc-owned memory-stream buffers.
    MemFreeFn memFree_;
};

} // namespace victorios::libc
