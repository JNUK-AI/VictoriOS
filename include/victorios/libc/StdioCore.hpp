#pragma once

#include "victorios/libc/MemStreamOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Buffered `FILE` stream operations parameterised on `FileIoBackend`.
namespace victorios::libc {

/// @brief Buffered `FILE` stream operations parameterized on a `FileIoBackend`.
/// @tparam Io Backend satisfying `FileIoBackend`.
/// @satisfies POSIX-2024-C17-001-106
template <FileIoBackend Io> class StreamOps final : public MemStreamBase {
public:
    /// @brief Construct `StreamOps` bound to `io` with optional heap callbacks.
    /// @param io Underlying file descriptor I/O backend.
    /// @param memRealloc Realloc-style callback for growable memory streams.
    /// @param memFree Free callback for libc-owned memory-stream buffers.
    explicit StreamOps(Io& io, MemReallocFn memRealloc = nullptr, MemFreeFn memFree = nullptr) noexcept
        : MemStreamBase(memRealloc, memFree)
        , io_(io)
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
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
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

    /// @brief Underlying descriptor I/O backend.
    Io& io_;
};

} // namespace victorios::libc
