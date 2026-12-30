#pragma once

#include "victorios/mm/EdacCodecs.hpp"
#include "victorios/mm/EdacStepState.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Bounded `CRC32C` digest table and round-robin scrubber for immutable kernel `.text` and `.rodata` pages.
/// @tparam MaxPages Maximum immutable 4 kB kernel pages recorded.
/// @tparam Flush Cache-flush policy invoked before reading backing memory.
/// @tparam PageWords Number of 64-bit words hashed per page.
/// @satisfies VICTORIOS-EDAC-005-01
template <size_t MaxPages = 256U, CacheFlushPolicy Flush = NullCacheFlushPolicy, size_t PageWords = kEdacWordsPerPage4K>
class KernelRoScrubber {
    static_assert((MaxPages > 0U) && (MaxPages <= 4096U), "MaxPages must be in [1, 4096]");
    static_assert((PageWords > 0U) && (PageWords <= kEdacWordsPerPage4K), "PageWords must be in [1, 512]");

public:
    /// @brief Construct an empty immutable kernel page digest table.
    constexpr KernelRoScrubber() noexcept = default;

    /// @brief Clear every stored page address, digest, cursor, and counter.
    constexpr void clear() noexcept
    {
        for (size_t i = 0U; i < MaxPages; ++i) {
            m_virts[i] = 0ULL;
            m_crcs[i]  = 0U;
        }
        m_count         = 0U;
        m_cursor        = 0U;
        m_checkedPages  = 0ULL;
        m_mismatchCount = 0ULL;
    }

    /// @brief Register one immutable 4 kB kernel page and compute its reference `CRC32C` digest.
    /// @param virtAddr Non-zero, 4 kB-aligned canonical virtual address.
    /// @param pagePtr Readable pointer to `PageWords * 8` bytes of immutable page contents.
    /// @return True when stored or already registered, or false on invalid input or full capacity.
    bool registerPage(uint64_t virtAddr, const void* pagePtr) noexcept
    {
        if ((virtAddr == 0ULL) || ((virtAddr & (kPageSize4K - 1ULL)) != 0ULL) || (pagePtr == nullptr))
            return false;
        for (size_t i = 0U; i < m_count; ++i) {
            if (m_virts[i] == virtAddr)
                return true;
        }
        if (m_count >= MaxPages)
            return false;
        m_virts[m_count] = virtAddr;
        m_crcs[m_count]  = Crc32c::computeWords(static_cast<const uint64_t*>(pagePtr), PageWords);
        ++m_count;
        return true;
    }

    /// @brief Verify one registered immutable kernel page against its reference `CRC32C` digest.
    /// @param idx Slot index in `[0, pageCount())`.
    /// @param pagePtr Readable pointer to the live page contents.
    /// @param flushCache True to flush CPU cache lines before reading backing `DRAM`.
    /// @return True when the digest matches, or false on invalid input or mismatch.
    bool verifySlot(size_t idx, const void* pagePtr, bool flushCache) noexcept
    {
        if ((idx >= m_count) || (pagePtr == nullptr))
            return false;
        if (flushCache)
            Flush::flushPage4K(pagePtr);
        ++m_checkedPages;
        const uint32_t actual = Crc32c::computeWords(static_cast<const uint64_t*>(pagePtr), PageWords);
        if (actual != m_crcs[idx]) {
            ++m_mismatchCount;
            return false;
        }
        return true;
    }

    /// @brief Return the next slot index in round-robin order and advance the cursor.
    /// @return Slot index in `[0, pageCount())`, or `MaxPages` when empty.
    constexpr size_t nextCursor() noexcept
    {
        if (m_count == 0U)
            return MaxPages;
        const size_t idx = m_cursor < m_count ? m_cursor : 0U;
        m_cursor         = (idx + 1U) < m_count ? (idx + 1U) : 0U;
        return idx;
    }

    /// @brief Return the count of registered immutable kernel pages.
    /// @return Entry count in `[0, MaxPages]`.
    constexpr size_t pageCount() const noexcept
    {
        return m_count;
    }

    /// @brief Return the virtual page address stored at slot `idx`.
    /// @param idx Slot index in `[0, pageCount())`.
    /// @return Page-aligned virtual address, or zero when out of bounds.
    constexpr uint64_t virtAt(size_t idx) const noexcept
    {
        return idx < m_count ? m_virts[idx] : 0ULL;
    }

    /// @brief Return the expected `CRC32C` digest stored at slot `idx`.
    /// @param idx Slot index in `[0, pageCount())`.
    /// @return Expected 32-bit digest, or zero when out of bounds.
    constexpr uint32_t expectedCrcAt(size_t idx) const noexcept
    {
        return idx < m_count ? m_crcs[idx] : 0U;
    }

    /// @brief Return the total number of immutable kernel page checks executed.
    /// @return Cumulative verified page count.
    constexpr uint64_t checkedPages() const noexcept
    {
        return m_checkedPages;
    }

    /// @brief Return the total number of immutable kernel page digest mismatches detected.
    /// @return Cumulative mismatch count.
    constexpr uint64_t mismatchCount() const noexcept
    {
        return m_mismatchCount;
    }

private:
    /// @brief Registered 4 kB-aligned kernel virtual page addresses.
    uint64_t m_virts[MaxPages] {};
    /// @brief Reference Castagnoli `CRC32C` digests matching `m_virts`.
    uint32_t m_crcs[MaxPages] {};
    /// @brief Number of registered immutable kernel pages.
    size_t m_count { 0U };
    /// @brief Round-robin cursor selecting the next page to verify.
    size_t m_cursor { 0U };
    /// @brief Cumulative count of page verifications executed.
    uint64_t m_checkedPages { 0ULL };
    /// @brief Cumulative count of digest mismatches observed.
    uint64_t m_mismatchCount { 0ULL };
};

} // namespace victorios::mm
