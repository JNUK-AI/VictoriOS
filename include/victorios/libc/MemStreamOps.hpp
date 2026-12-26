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
/// @satisfies POSIX-2024-STR-001-22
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
/// @satisfies POSIX-2024-STR-001-22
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
    uint8_t mbBuf[4] {};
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
/// @satisfies POSIX-2024-STR-001-22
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
/// @satisfies POSIX-2024-STR-001-22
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
/// @satisfies POSIX-2024-STR-001-22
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

/// @brief Non-polymorphic base managing growable and fixed memory-backed `FILE` streams.
/// @satisfies POSIX-2024-STR-001-22
class MemStreamBase {
protected:
    /// @brief Construct `MemStreamBase` with optional heap callbacks.
    /// @param memRealloc Realloc-style callback for growable memory streams.
    /// @param memFree Free callback for libc-owned memory-stream buffers.
    explicit constexpr MemStreamBase(MemReallocFn memRealloc = nullptr, MemFreeFn memFree = nullptr) noexcept
        : memRealloc_(memRealloc)
        , memFree_(memFree)
    {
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

    /// @brief Realloc-style callback for growable memory streams.
    MemReallocFn memRealloc_;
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

    /// @brief Free callback for libc-owned memory-stream buffers.
    MemFreeFn memFree_;
};

} // namespace victorios::libc
