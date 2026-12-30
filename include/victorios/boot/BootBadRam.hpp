#pragma once

#include "victorios/boot/BootInfo.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::boot {

/// @brief Default count of low 4 kB frames pattern-screened before loading `kernel.elf`.
/// @satisfies VICTORIOS-EDAC-004-02
inline constexpr uint32_t kDefaultBootPreScanFrames = 16U;

/// @brief Maximum accepted byte length for `badram.conf`.
/// @satisfies VICTORIOS-EDAC-004-02
inline constexpr size_t kMaxBadRamConfBytes = 2048U;

/// @brief Maximum line count accepted inside `badram.conf`.
/// @satisfies VICTORIOS-EDAC-004-02
inline constexpr size_t kMaxBadRamConfLines = 96U;

/// @brief No-op cache flush policy for host unit tests and bounded model checking.
/// @satisfies VICTORIOS-EDAC-004-02
struct NullBootFlushPolicy {
    /// @brief Ignore the cache-flush request on host builds without hardware `CLFLUSH`.
    /// @param ptr Unused 4 kB page pointer.
    static void flushPage4K(const void* ptr) noexcept
    {
        (void)ptr;
    }
};

/// @brief Bounded deduplicated set of quarantined 4 kB physical frame addresses.
/// @satisfies VICTORIOS-EDAC-004-02
class BootBadRamSet {
public:
    /// @brief Page size mask aligning addresses down to 4 kB boundaries.
    static constexpr uint64_t kFrameSizeBytes = 4096ULL;
    /// @brief Low-bit mask selecting the intra-page byte offset.
    static constexpr uint64_t kFrameOffsetMask = kFrameSizeBytes - 1ULL;

    /// @brief Construct an empty bad-RAM frame set.
    constexpr BootBadRamSet() noexcept = default;

    /// @brief Clear every recorded frame address and reset the count to zero.
    constexpr void clear() noexcept
    {
        for (uint32_t i = 0U; i < kMaxBootBadFrames; ++i)
            m_frames[i] = 0ULL;
        m_count = 0U;
    }

    /// @brief Return the number of unique bad 4 kB frames stored.
    /// @return Entry count in `[0, kMaxBootBadFrames]`.
    constexpr uint32_t count() const noexcept
    {
        return m_count;
    }

    /// @brief Return the bad physical frame address stored at index `idx`.
    /// @param idx Entry index in `[0, count())`.
    /// @return Page-aligned physical address, or zero when out of bounds.
    constexpr uint64_t frameAt(uint32_t idx) const noexcept
    {
        return idx < m_count ? m_frames[idx] : 0ULL;
    }

    /// @brief Return a read-only pointer to the contiguous frame address array.
    /// @return Pointer to `count()` physical frame addresses.
    constexpr const uint64_t* frames() const noexcept
    {
        return m_frames;
    }

    /// @brief Return true when `phys` is already present in this bad-RAM set.
    /// @param phys Candidate physical address.
    /// @return True when matching a stored 4 kB frame.
    constexpr bool contains(uint64_t phys) const noexcept
    {
        for (uint32_t i = 0U; i < m_count; ++i) {
            if (m_frames[i] == phys)
                return true;
        }
        return false;
    }

    /// @brief Return true when `[basePhys, basePhys + byteLen)` touches any recorded bad frame.
    /// @param basePhys Inclusive starting physical address.
    /// @param byteLen Byte length of the candidate region.
    /// @return True when at least one bad frame overlaps the region.
    constexpr bool overlapsRange(uint64_t basePhys, uint64_t byteLen) const noexcept
    {
        if (byteLen == 0ULL)
            return false;
        const uint64_t endPhys = basePhys <= (UINT64_MAX - byteLen) ? (basePhys + byteLen) : UINT64_MAX;
        for (uint32_t i = 0U; i < m_count; ++i) {
            const uint64_t fStart = m_frames[i];
            const uint64_t fEnd   = fStart <= (UINT64_MAX - kFrameSizeBytes) ? (fStart + kFrameSizeBytes) : UINT64_MAX;
            if ((fStart < endPhys) && (fEnd > basePhys))
                return true;
        }
        return false;
    }

    /// @brief Add one non-zero, 4 kB-aligned physical frame address with deduplication.
    /// @param phys Physical frame address to record.
    /// @return True when inserted or already present, or false on invalid input or full set.
    constexpr bool addFrame(uint64_t phys) noexcept
    {
        if ((phys == 0ULL) || ((phys & kFrameOffsetMask) != 0ULL))
            return false;
        if (contains(phys))
            return true;
        if (m_count >= kMaxBootBadFrames)
            return false;
        m_frames[m_count++] = phys;
        return true;
    }

    /// @brief Add every 4 kB frame intersecting `[startPhys, endPhys)`.
    /// @param startPhys Inclusive starting physical address.
    /// @param endPhys Exclusive ending physical address strictly greater than `startPhys`.
    /// @return True when every intersected frame fits cleanly inside the bounded set.
    constexpr bool addRange(uint64_t startPhys, uint64_t endPhys) noexcept
    {
        if (startPhys >= endPhys)
            return false;
        const uint64_t alignedStart = startPhys & ~kFrameOffsetMask;
        const uint64_t alignedEnd   = endPhys <= (UINT64_MAX - kFrameOffsetMask)
            ? ((endPhys + kFrameOffsetMask) & ~kFrameOffsetMask)
            : (UINT64_MAX & ~kFrameOffsetMask);
        uint64_t cur                = alignedStart;
        uint32_t added              = 0U;
        while ((cur < alignedEnd) && (added <= kMaxBootBadFrames)) {
            if (!addFrame(cur))
                return false;
            ++added;
            if (cur > (UINT64_MAX - kFrameSizeBytes))
                break;
            cur += kFrameSizeBytes;
        }
        return cur >= alignedEnd;
    }

    /// @brief Parse persisted `badram.conf` text into this set with fail-closed rollback on errors.
    /// @param text Raw configuration file bytes.
    /// @return True when every non-comment line parses cleanly within bounds.
    constexpr bool parseConfig(victorios::types::Span<const uint8_t> text) noexcept
    {
        clear();
        if (text.size() > kMaxBadRamConfBytes)
            return false;
        size_t pos   = 0U;
        size_t lines = 0U;
        while (pos < text.size()) {
            if (lines >= kMaxBadRamConfLines) {
                clear();
                return false;
            }
            ++lines;
            const size_t start = pos;
            while ((pos < text.size()) && (text[pos] != '\n'))
                ++pos;
            const size_t end = pos;
            if (pos < text.size())
                ++pos;
            if (!parseLine(text, start, end)) {
                clear();
                return false;
            }
        }
        return true;
    }

    /// @brief Format recorded bad frames as a persisted `badram.conf` text buffer.
    /// @param out Destination character buffer.
    /// @param cap Byte capacity of `out`.
    /// @return Formatted byte length excluding trailing null terminator.
    constexpr size_t formatConfig(char* out, size_t cap) const noexcept
    {
        if ((out == nullptr) || (cap == 0U))
            return 0U;
        size_t pos = 0U;
        appendText(out, cap, pos, "# VictoriOS persisted EDAC bad-RAM quarantine list\n");
        for (uint32_t i = 0U; i < m_count; ++i) {
            appendText(out, cap, pos, "bad_frame = 0x");
            appendHex64(out, cap, pos, m_frames[i]);
            appendText(out, cap, pos, "\n");
        }
        out[pos] = '\0';
        return pos;
    }

private:
    /// @brief Test whether `ch` is ASCII space, tab, or carriage return.
    /// @param ch Input byte.
    /// @return True when horizontal whitespace or CR.
    static constexpr bool isSpace(uint8_t ch) noexcept
    {
        return (ch == ' ') || (ch == '\t') || (ch == '\r');
    }

    /// @brief Trim leading and trailing ASCII whitespace around `[start, end)`.
    /// @param text Configuration byte span.
    /// @param start In/out inclusive start index.
    /// @param end In/out exclusive end index.
    static constexpr void trim(victorios::types::Span<const uint8_t> text, size_t& start, size_t& end) noexcept
    {
        while ((start < end) && isSpace(text[start]))
            ++start;
        while ((end > start) && isSpace(text[end - 1U]))
            --end;
    }

    /// @brief Compare a `StringView` against a null-terminated ASCII literal.
    /// @param view Input slice.
    /// @param literal Expected null-terminated literal.
    /// @return True when lengths and bytes match.
    static constexpr bool equalsCString(victorios::types::StringView view, const char* literal) noexcept
    {
        if (literal == nullptr)
            return false;
        size_t len = 0U;
        while (literal[len] != '\0')
            ++len;
        if (view.size() != len)
            return false;
        for (size_t i = 0U; i < len; ++i) {
            if (view[i] != literal[i])
                return false;
        }
        return true;
    }

    /// @brief Decode one ASCII hex character into `0..15`.
    /// @param ch Input character.
    /// @param outNib Output nibble value.
    /// @return True when `ch` is a valid hexadecimal digit.
    static constexpr bool hexDigit(char ch, uint64_t& outNib) noexcept
    {
        if ((ch >= '0') && (ch <= '9')) {
            outNib = static_cast<uint64_t>(ch - '0');
            return true;
        }
        if ((ch >= 'a') && (ch <= 'f')) {
            outNib = static_cast<uint64_t>(ch - 'a') + 10ULL;
            return true;
        }
        if ((ch >= 'A') && (ch <= 'F')) {
            outNib = static_cast<uint64_t>(ch - 'A') + 10ULL;
            return true;
        }
        return false;
    }

    /// @brief Parse a `0x`-prefixed hexadecimal 64-bit value without overflow.
    /// @param val Input slice.
    /// @param outVal Output parsed 64-bit value.
    /// @return True when valid.
    static constexpr bool parseHex64(victorios::types::StringView val, uint64_t& outVal) noexcept
    {
        if ((val.size() < 3U) || (val[0] != '0') || ((val[1] != 'x') && (val[1] != 'X')))
            return false;
        uint64_t acc = 0ULL;
        for (size_t i = 2U; i < val.size(); ++i) {
            uint64_t nib = 0ULL;
            if (!hexDigit(val[i], nib) || (acc > (UINT64_MAX >> 4U)))
                return false;
            acc = (acc << 4U) | nib;
        }
        outVal = acc;
        return true;
    }

    /// @brief Parse either one hex frame address or a `0xSTART-0xEND` range.
    /// @param val Trimmed address or range slice.
    /// @return True when valid and recorded.
    constexpr bool parseValue(victorios::types::StringView val) noexcept
    {
        size_t dash = 0U;
        while ((dash < val.size()) && (val[dash] != '-'))
            ++dash;
        if (dash == val.size()) {
            uint64_t phys = 0ULL;
            return parseHex64(val, phys) && addFrame(phys);
        }
        if ((dash == 0U) || (dash + 1U >= val.size()))
            return false;
        uint64_t start = 0ULL;
        uint64_t end   = 0ULL;
        const victorios::types::StringView lhs(val.data(), dash);
        const victorios::types::StringView rhs(val.data() + dash + 1U, val.size() - dash - 1U);
        return parseHex64(lhs, start) && parseHex64(rhs, end) && addRange(start, end);
    }

    /// @brief Parse one configuration line skipping blanks and `#` comments.
    /// @param text Source byte span.
    /// @param start Inclusive line start index.
    /// @param end Exclusive line end index.
    /// @return True when empty, comment, or valid bad-RAM entry.
    constexpr bool parseLine(victorios::types::Span<const uint8_t> text, size_t start, size_t end) noexcept
    {
        trim(text, start, end);
        if ((start == end) || (text[start] == '#'))
            return true;
        size_t eq = start;
        while ((eq < end) && (text[eq] != '='))
            ++eq;
        if (eq == end) {
            const victorios::types::StringView raw(
                static_cast<const char*>(static_cast<const void*>(text.data() + start)), end - start);
            return parseValue(raw);
        }
        size_t keyStart = start;
        size_t keyEnd   = eq;
        size_t valStart = eq + 1U;
        size_t valEnd   = end;
        trim(text, keyStart, keyEnd);
        trim(text, valStart, valEnd);
        const victorios::types::StringView key(
            static_cast<const char*>(static_cast<const void*>(text.data() + keyStart)), keyEnd - keyStart);
        const victorios::types::StringView val(
            static_cast<const char*>(static_cast<const void*>(text.data() + valStart)), valEnd - valStart);
        if (equalsCString(key, "bad_frame")) {
            uint64_t phys = 0ULL;
            return parseHex64(val, phys) && addFrame(phys);
        }
        if (equalsCString(key, "bad_frames"))
            return parseValue(val);
        return false;
    }

    /// @brief Append a null-terminated ASCII literal without overflowing `cap`.
    /// @param dst Output character buffer.
    /// @param cap Byte capacity of `dst`.
    /// @param pos Current write offset updated in place.
    /// @param literal Source string literal.
    static constexpr void appendText(char* dst, size_t cap, size_t& pos, const char* literal) noexcept
    {
        for (size_t i = 0U; (literal[i] != '\0') && ((pos + 1U) < cap); ++i)
            dst[pos++] = literal[i];
        dst[pos] = '\0';
    }

    /// @brief Append a zero-padded 16-digit lowercase hexadecimal 64-bit integer.
    /// @param dst Output character buffer.
    /// @param cap Byte capacity of `dst`.
    /// @param pos Current write offset updated in place.
    /// @param value Value to format.
    static constexpr void appendHex64(char* dst, size_t cap, size_t& pos, uint64_t value) noexcept
    {
        static constexpr char kHex[] = "0123456789abcdef";
        for (int shift = 60; (shift >= 0) && ((pos + 1U) < cap); shift -= 4)
            dst[pos++] = kHex[(value >> static_cast<uint32_t>(shift)) & 0xFULL];
        dst[pos] = '\0';
    }

    /// @brief Deduplicated array of page-aligned bad physical frame addresses.
    uint64_t m_frames[kMaxBootBadFrames] {};
    /// @brief Count of populated entries in `m_frames`.
    uint32_t m_count { 0U };
};

/// @brief Pre-boot 4 kB `RAM` pattern screener with injectable cache-flush policy.
/// @tparam FlushPolicy Cache flush provider exposing `static void flushPage4K(const void*) noexcept`.
/// @tparam WordsPerFrame Number of 64-bit words tested per 4 kB frame.
/// @satisfies VICTORIOS-EDAC-004-02
template <typename FlushPolicy = NullBootFlushPolicy, size_t WordsPerFrame = 512U> class BootPreScanner {
    static_assert((WordsPerFrame > 0U) && (WordsPerFrame <= 512U), "WordsPerFrame must be in [1, 512]");

public:
    /// @brief Screen one mapped 4 kB frame with checkerboard and optional walking-bit patterns.
    /// @param pageVirt Writable pointer to the 4096-byte frame.
    /// @param marchMode True to include a rotating walking-one pass.
    /// @return True when every pattern reads back unchanged, or false on any bit defect.
    static bool screenFrame4K(void* pageVirt, bool marchMode) noexcept
    {
        if (pageVirt == nullptr)
            return false;
        const bool baseOk
            = testConstant(pageVirt, 0x5555555555555555ULL) && testConstant(pageVirt, 0xAAAAAAAAAAAAAAAAULL);
        if (!baseOk)
            return false;
        if (marchMode && !testWalkingOne(pageVirt))
            return false;
        return testConstant(pageVirt, 0ULL);
    }

private:
    /// @brief Write, flush, and read back one uniform 64-bit pattern across `WordsPerFrame` words.
    /// @param pageVirt Writable page pointer.
    /// @param pattern Test pattern word.
    /// @return True when every word matches after cache flush.
    static bool testConstant(void* pageVirt, uint64_t pattern) noexcept
    {
        volatile uint64_t* const words = static_cast<volatile uint64_t*>(pageVirt);
        for (size_t i = 0U; i < WordsPerFrame; ++i)
            words[i] = pattern;
        FlushPolicy::flushPage4K(pageVirt);
        for (size_t i = 0U; i < WordsPerFrame; ++i) {
            if (words[i] != pattern)
                return false;
        }
        return true;
    }

    /// @brief Write, flush, and read back a rotating walking-one pattern across `WordsPerFrame` words.
    /// @param pageVirt Writable page pointer.
    /// @return True when every word matches after cache flush.
    static bool testWalkingOne(void* pageVirt) noexcept
    {
        volatile uint64_t* const words = static_cast<volatile uint64_t*>(pageVirt);
        for (size_t i = 0U; i < WordsPerFrame; ++i)
            words[i] = 1ULL << (i & 63U);
        FlushPolicy::flushPage4K(pageVirt);
        for (size_t i = 0U; i < WordsPerFrame; ++i) {
            if (words[i] != (1ULL << (i & 63U)))
                return false;
        }
        return true;
    }
};

} // namespace victorios::boot
