#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::fs {

/// @brief Fixed circular byte capacity of one kernel or Virtual File System (VFS) POSIX pipe buffer.
inline constexpr size_t kPipeCapacity = 4096U;

/// @brief Bounded First-In, First-Out (FIFO) circular byte buffer implementing POSIX pipes.
class PipeBuffer {
public:
    /// @brief Construct an inactive empty PipeBuffer.
    constexpr PipeBuffer() noexcept = default;

    /// @brief Reset all read/write cursors, byte counts, and reference counts.
    constexpr void reset() noexcept
    {
        m_head = 0U;
        m_count = 0U;
        m_readers = 0U;
        m_writers = 0U;
        m_active = false;
    }

    /// @brief Activate this pipe with one initial reader and one initial writer.
    constexpr void openPair() noexcept
    {
        reset();
        m_readers = 1U;
        m_writers = 1U;
        m_active = true;
    }

    /// @brief Increment the open read-end reference count.
    constexpr void addReader() noexcept
    {
        if (m_active)
            ++m_readers;
    }

    /// @brief Increment the open write-end reference count.
    constexpr void addWriter() noexcept
    {
        if (m_active)
            ++m_writers;
    }

    /// @brief Decrement read references and deactivate the pipe when both ends reach zero.
    constexpr void closeReader() noexcept
    {
        if (m_readers > 0U)
            --m_readers;
        if (m_readers == 0U && m_writers == 0U)
            m_active = false;
    }

    /// @brief Decrement write references and deactivate the pipe when both ends reach zero.
    constexpr void closeWriter() noexcept
    {
        if (m_writers > 0U)
            --m_writers;
        if (m_readers == 0U && m_writers == 0U)
            m_active = false;
    }

    /// @brief Append bytes into the circular pipe buffer until full.
    /// @param src Byte slice to write into the pipe.
    /// @return Positive byte count written, zero when full, or negative errno on closed/broken pipe.
    int64_t write(victorios::types::Span<const uint8_t> src) noexcept
    {
        if (!m_active)
            return victorios::abi::kErrBadCap;
        if (m_readers == 0U)
            return victorios::abi::kErrPipe;
        if (src.empty())
            return 0LL;

        const size_t space = kPipeCapacity - m_count;
        const size_t toWrite = src.size() < space ? src.size() : space;
        for (size_t i = 0U; i < toWrite; ++i) {
            const size_t tail = (m_head + m_count) % kPipeCapacity;
            m_data[tail] = src[i];
            ++m_count;
        }
        return static_cast<int64_t>(toWrite);
    }

    /// @brief Consume up to dst.size() queued bytes from the circular pipe buffer.
    /// @param dst Destination buffer receiving bytes in FIFO order.
    /// @return Positive byte count read, zero when empty or at writer close, or kErrBadCap when inactive.
    int64_t read(victorios::types::Span<uint8_t> dst) noexcept
    {
        if (!m_active)
            return victorios::abi::kErrBadCap;
        if (dst.empty() || m_count == 0U)
            return 0LL;

        const size_t toRead = dst.size() < m_count ? dst.size() : m_count;
        for (size_t i = 0U; i < toRead; ++i) {
            dst[i] = m_data[m_head];
            m_head = (m_head + 1U) % kPipeCapacity;
            --m_count;
        }
        return static_cast<int64_t>(toRead);
    }

    /// @brief Check whether this pipe slot is active and usable.
    /// @return True when initialized and at least one end remains open.
    constexpr bool isActive() const noexcept { return m_active; }

    /// @brief Return the count of unread bytes currently buffered.
    /// @return Buffered byte count.
    constexpr size_t available() const noexcept { return m_count; }

    /// @brief Return open reader reference count.
    /// @return Open read-end count.
    constexpr uint32_t readerCount() const noexcept { return m_readers; }

    /// @brief Return open writer reference count.
    /// @return Open write-end count.
    constexpr uint32_t writerCount() const noexcept { return m_writers; }

private:
    /// @brief Fixed 4 KiB circular byte storage.
    uint8_t m_data[kPipeCapacity] { };
    /// @brief Index of oldest unread byte in m_data.
    size_t m_head { 0U };
    /// @brief Current number of buffered unread bytes.
    size_t m_count { 0U };
    /// @brief Open read descriptor count.
    uint32_t m_readers { 0U };
    /// @brief Open write descriptor count.
    uint32_t m_writers { 0U };
    /// @brief True while this pipe buffer is allocated.
    bool m_active { false };
};

} // namespace victorios::fs
