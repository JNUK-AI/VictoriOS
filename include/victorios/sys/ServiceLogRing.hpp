#pragma once

#include "victorios/mm/Zeroize.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Bounded `4 kB` circular log capture for background userspace services.
namespace victorios::sys {

/// @brief Static byte capacity of one per-service log ring buffer (`4 kB`).
inline constexpr size_t kServiceLogRingBytes = 4096U;

/// @brief Fixed-capacity circular byte buffer storing service `stdout` and `stderr` output.
/// @satisfies VICTORIOS-SVC-002-03
class ServiceLogRing {
public:
    /// @brief Construct an empty zeroised service log ring buffer.
    constexpr ServiceLogRing() noexcept = default;

    /// @brief Wipe stored log bytes and reset ring cursors to empty.
    /// @satisfies VICTORIOS-SVC-002-03
    void reset() noexcept
    {
        victorios::mm::zeroizeBytes(m_buf, sizeof(m_buf));
        m_head         = 0U;
        m_len          = 0U;
        m_droppedBytes = 0ULL;
    }

    /// @brief Append output bytes into the circular buffer, overwriting oldest bytes when full.
    /// @param data Input byte span produced by the supervised service.
    /// @return Number of bytes processed from `data`.
    /// @satisfies VICTORIOS-SVC-002-03
    size_t write(victorios::types::Span<const uint8_t> data) noexcept
    {
        if (data.data() == nullptr) {
            return 0U;
        }
        const size_t total = data.size();
        for (size_t i = 0U; i < total; ++i) {
            const size_t writePos = (m_head + m_len) % kServiceLogRingBytes;
            m_buf[writePos]       = data[i];
            if (m_len < kServiceLogRingBytes) {
                ++m_len;
            } else {
                m_head = (m_head + 1U) % kServiceLogRingBytes;
                ++m_droppedBytes;
            }
        }
        return total;
    }

    /// @brief Copy chronological log bytes from oldest to newest into `out` without consuming them.
    /// @param out Destination byte buffer.
    /// @param maxBytes Maximum number of bytes to write into `out`.
    /// @return Number of bytes copied into `out`.
    /// @satisfies VICTORIOS-SVC-002-03
    size_t read(uint8_t* out, size_t maxBytes) const noexcept
    {
        if ((out == nullptr) || (maxBytes == 0U) || (m_len == 0U)) {
            return 0U;
        }
        const size_t count = (m_len < maxBytes) ? m_len : maxBytes;
        for (size_t i = 0U; i < count; ++i) {
            out[i] = m_buf[(m_head + i) % kServiceLogRingBytes];
        }
        return count;
    }

    /// @brief Return number of unread bytes currently stored in the ring buffer.
    /// @return Active byte count in `[0, kServiceLogRingBytes]`.
    constexpr size_t size() const noexcept
    {
        return m_len;
    }

    /// @brief Return total fixed byte capacity of the ring buffer.
    /// @return Constant `kServiceLogRingBytes` (`4096`).
    constexpr size_t capacity() const noexcept
    {
        return kServiceLogRingBytes;
    }

    /// @brief Return cumulative count of oldest bytes overwritten due to overflow.
    /// @return Dropped byte count since construction or last `reset()`.
    constexpr uint64_t droppedBytes() const noexcept
    {
        return m_droppedBytes;
    }

private:
    /// @brief Fixed `4 kB` circular byte storage array.
    uint8_t m_buf[kServiceLogRingBytes] {};
    /// @brief Index of the oldest valid byte in `m_buf`.
    size_t m_head { 0U };
    /// @brief Number of valid bytes stored in `m_buf`.
    size_t m_len { 0U };
    /// @brief Count of oldest bytes overwritten on ring wrap-around.
    uint64_t m_droppedBytes { 0ULL };
};

} // namespace victorios::sys
