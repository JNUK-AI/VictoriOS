#pragma once

#include "victorios/elf/Elf64.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_ALLOW_UNSIGNED_WRAP
#if defined(__clang__)
#define VICTORIOS_ALLOW_UNSIGNED_WRAP [[clang::no_sanitize("unsigned-integer-overflow")]]
#else
#define VICTORIOS_ALLOW_UNSIGNED_WRAP
#endif
#endif

/// @brief Symbol name hashing and lookup for ELF64 System V and GNU hash sections.
namespace victorios::elf {

/// @brief Error codes that SymbolHash operations return.
/// @satisfies VICTORIOS-ELF-001-07
enum class HashError : uint8_t {
    /// @brief Lookup finished with a symbol match or a clean not-found result.
    Ok = 0U,
    /// @brief Hash section span is smaller than its declared geometry.
    BufferTooSmall = 1U,
    /// @brief Hash section header declares zero counts or invalid bloom geometry.
    InvalidHeader = 2U,
    /// @brief Chain walk left the declared chain or symbol table bounds.
    InvalidIndex = 3U,
    /// @brief Hash walk finished without a name match.
    NotFound = 4U
};

/// @brief Compute the System V ELF hash for a symbol name.
/// @param name Symbol name bytes without a terminator.
/// @return 32-bit hash value for bucket and chain selection.
/// @satisfies VICTORIOS-ELF-001-07
constexpr uint32_t sysVHash(victorios::types::StringView name) noexcept
{
    uint32_t hash = 0U;
    for (size_t i = 0U; i < name.size(); ++i) {
        hash                = (hash << 4U) + static_cast<uint8_t>(name[i]);
        const uint32_t high = hash & 0xF0000000U;
        if (high != 0U)
            hash ^= high >> 24U;
        hash &= ~high;
    }
    return hash;
}

/// @brief Compute the GNU ELF hash for a symbol name.
/// @param name Symbol name bytes without a terminator.
/// @return 32-bit hash value for bloom, bucket, and chain selection.
/// @satisfies VICTORIOS-ELF-001-07
VICTORIOS_ALLOW_UNSIGNED_WRAP
constexpr uint32_t gnuHash(victorios::types::StringView name) noexcept
{
    uint32_t hash = 5381U;
    for (size_t i = 0U; i < name.size(); ++i)
        hash = hash * 33U + static_cast<uint8_t>(name[i]);
    return hash;
}

/// @brief Freestanding lookup into ELF64 System V and GNU hash sections.
/// @satisfies VICTORIOS-ELF-001-07
class SymbolHash {
public:
    /// @brief Look up a name in a System V hash section.
    /// @param hashBytes Raw bytes of the count header, buckets, and chains.
    /// @param strTab String table bytes that hold symbol names.
    /// @param symTab Symbol table bytes of consecutive Elf64Symbol records.
    /// @param name Exact symbol name to find.
    /// @param outIndex Receives the symbol table index on a match.
    /// @return HashError::Ok on a match, or the failure reason.
    static constexpr HashError sysVLookup(victorios::types::Span<const uint8_t> hashBytes,
        victorios::types::Span<const uint8_t> strTab, victorios::types::Span<const uint8_t> symTab,
        victorios::types::StringView name, uint32_t& outIndex) noexcept
    {
        if (hashBytes.size() < 8U)
            return HashError::BufferTooSmall;
        const uint32_t bucketCount = readU32(hashBytes, 0U);
        const uint32_t chainCount  = readU32(hashBytes, 4U);
        if ((bucketCount == 0U) || (chainCount == 0U))
            return HashError::InvalidHeader;

        const uint64_t bucketsBytes = static_cast<uint64_t>(bucketCount) * 4ULL;
        const uint64_t chainsBytes  = static_cast<uint64_t>(chainCount) * 4ULL;
        if (bucketsBytes + chainsBytes > static_cast<uint64_t>(hashBytes.size() - 8U))
            return HashError::BufferTooSmall;
        const size_t chainsBase = 8U + static_cast<size_t>(bucketsBytes);

        const uint32_t hash = sysVHash(name);
        uint32_t index      = readU32(hashBytes, 8U + static_cast<size_t>(hash % bucketCount) * 4U);
        for (uint32_t guard = 0U; guard < chainCount; ++guard) {
            if (index == 0U)
                return HashError::NotFound;
            if (index >= chainCount)
                return HashError::InvalidIndex;
            if (static_cast<uint64_t>(index) * sizeof(Elf64Symbol) + sizeof(Elf64Symbol) > symTab.size())
                return HashError::InvalidIndex;
            const Elf64Symbol sym = readElfStruct<Elf64Symbol>(symTab, index * sizeof(Elf64Symbol));
            if (nameEquals(strTab, sym.nameOffset, name)) {
                outIndex = index;
                return HashError::Ok;
            }
            index = readU32(hashBytes, chainsBase + index * 4U);
        }
        return HashError::InvalidIndex;
    }

    /// @brief Look up a name in a GNU hash section.
    /// @param hashBytes Raw bytes of the header, bloom words, buckets, and chains.
    /// @param strTab String table bytes that hold symbol names.
    /// @param symTab Symbol table bytes of consecutive Elf64Symbol records.
    /// @param name Exact symbol name to find.
    /// @param outIndex Receives the symbol table index on a match.
    /// @return HashError::Ok on a match, or the failure reason.
    static constexpr HashError gnuLookup(victorios::types::Span<const uint8_t> hashBytes,
        victorios::types::Span<const uint8_t> strTab, victorios::types::Span<const uint8_t> symTab,
        victorios::types::StringView name, uint32_t& outIndex) noexcept
    {
        GnuHashLayout layout {};
        const HashError headerErr = parseGnuHeader(hashBytes, layout);
        if (headerErr != HashError::Ok)
            return headerErr;

        const uint32_t hash = gnuHash(name);
        if (!bloomMayContain(hashBytes, layout, hash))
            return HashError::NotFound;

        const uint32_t index = readU32(hashBytes, layout.bucketsBase + (hash % layout.bucketCount) * 4U);
        if (index < layout.symOffset)
            return HashError::NotFound;
        const GnuTableSpans tables { hashBytes, strTab, symTab };
        return walkGnuChain(tables, layout, { hash, index, name }, outIndex);
    }

private:
    /// @brief Byte spans required to walk a GNU hash chain.
    /// @satisfies VICTORIOS-ELF-001-07
    struct GnuTableSpans {
        /// @brief Raw bytes of the GNU hash section.
        victorios::types::Span<const uint8_t> hashBytes {};
        /// @brief String table bytes.
        victorios::types::Span<const uint8_t> strTab {};
        /// @brief Symbol table bytes.
        victorios::types::Span<const uint8_t> symTab {};
    };

    /// @brief Parsed header and section offsets for one GNU hash table.
    /// @satisfies VICTORIOS-ELF-001-07
    struct GnuHashLayout {
        /// @brief Number of hash buckets.
        uint32_t bucketCount { 0U };
        /// @brief First symbol table index covered by the hash chains.
        uint32_t symOffset { 0U };
        /// @brief Number of 64-bit bloom filter words.
        uint32_t bloomSize { 0U };
        /// @brief Secondary bit shift count for bloom filter probes.
        uint32_t bloomShift { 0U };
        /// @brief Byte offset of the bucket array inside hashBytes.
        size_t bucketsBase { 0U };
        /// @brief Byte offset of the hash chain array inside hashBytes.
        size_t chainsBase { 0U };
        /// @brief Number of 32-bit words available in the chain array.
        size_t chainWords { 0U };
    };

    /// @brief Query parameters for walking a GNU hash chain.
    /// @satisfies VICTORIOS-ELF-001-07
    struct GnuChainQuery {
        /// @brief Precomputed GNU hash of the symbol name.
        uint32_t hash { 0U };
        /// @brief Starting symbol table index from the bucket.
        uint32_t startIndex { 0U };
        /// @brief Exact symbol name to match.
        victorios::types::StringView name {};
    };

    /// @brief Parse and validate a GNU hash table header.
    /// @param hashBytes Raw bytes of the GNU hash section.
    /// @param outLayout Receives the validated table geometry.
    /// @return HashError::Ok on success, or an error code.
    static constexpr HashError parseGnuHeader(
        victorios::types::Span<const uint8_t> hashBytes, GnuHashLayout& outLayout) noexcept
    {
        if (hashBytes.size() < 16U)
            return HashError::BufferTooSmall;
        outLayout.bucketCount = readU32(hashBytes, 0U);
        outLayout.symOffset   = readU32(hashBytes, 4U);
        outLayout.bloomSize   = readU32(hashBytes, 8U);
        outLayout.bloomShift  = readU32(hashBytes, 12U);
        if ((outLayout.bucketCount == 0U) || (outLayout.bloomSize == 0U)
            || ((outLayout.bloomSize & (outLayout.bloomSize - 1U)) != 0U) || (outLayout.bloomShift >= 32U))
            return HashError::InvalidHeader;

        const uint64_t bloomBytes   = static_cast<uint64_t>(outLayout.bloomSize) * 8ULL;
        const uint64_t bucketsBytes = static_cast<uint64_t>(outLayout.bucketCount) * 4ULL;
        const uint64_t bucketsBase  = 16ULL + bloomBytes;
        if (bucketsBase + bucketsBytes > static_cast<uint64_t>(hashBytes.size()))
            return HashError::BufferTooSmall;

        outLayout.bucketsBase = static_cast<size_t>(bucketsBase);
        outLayout.chainsBase  = static_cast<size_t>(bucketsBase + bucketsBytes);
        outLayout.chainWords  = (hashBytes.size() - outLayout.chainsBase) / 4U;
        return HashError::Ok;
    }

    /// @brief Measure the bounded byte size and total symbol count of a `DT_GNU_HASH` section in memory.
    /// @param base Runtime pointer to the start of the `DT_GNU_HASH` table.
    /// @param maxBytes Maximum readable bytes starting at `base`.
    /// @param outHashBytes Output exact table byte length covering header, bloom, buckets, and chains.
    /// @param outSymCount Output total symbol table entry count required (`>= symOffset`).
    /// @return True when the table header and terminator chains are bounded and valid.
public:
    static constexpr bool measureGnuHashBounds(
        const uint8_t* base, size_t maxBytes, size_t& outHashBytes, uint32_t& outSymCount) noexcept
    {
        outHashBytes = 0U;
        outSymCount  = 0U;
        if ((base == nullptr) || (maxBytes < 16U))
            return false;
        GnuHashLayout layout {};
        const victorios::types::Span<const uint8_t> span(base, maxBytes);
        if (parseGnuHeader(span, layout) != HashError::Ok)
            return false;
        uint32_t maxSym = layout.symOffset;
        if (!findMaxGnuBucketSym(span, layout, maxSym))
            return false;
        if ((maxSym == layout.symOffset) && (layout.chainWords == 0U)) {
            outHashBytes = layout.chainsBase;
            outSymCount  = layout.symOffset;
            return true;
        }
        size_t chainIdx = (maxSym > layout.symOffset) ? static_cast<size_t>(maxSym - layout.symOffset) : 0U;
        return findGnuChainEnd(span, layout, chainIdx, outHashBytes, outSymCount);
    }

private:
    /// @brief Scan `DT_GNU_HASH` buckets and return the largest referenced symbol index.
    /// @param span Bounded view over the hash section.
    /// @param layout Validated `DT_GNU_HASH` header layout.
    /// @param outMaxSym Output maximum symbol index (`>= symOffset`).
    /// @return True when every non-zero bucket index is `>= symOffset`.
    static constexpr bool findMaxGnuBucketSym(
        victorios::types::Span<const uint8_t> span, const GnuHashLayout& layout, uint32_t& outMaxSym) noexcept
    {
        uint32_t maxSym = layout.symOffset;
        for (uint32_t b = 0U; b < layout.bucketCount; ++b) {
            const uint32_t start = readU32(span, layout.bucketsBase + static_cast<size_t>(b) * 4U);
            if (start == 0U)
                continue;
            if (start < layout.symOffset)
                return false;
            if (start > maxSym)
                maxSym = start;
        }
        outMaxSym = maxSym;
        return true;
    }

    /// @brief Advance from `chainIdx` to the terminating odd word in a `DT_GNU_HASH` chain.
    /// @param span Bounded view over the hash section.
    /// @param layout Validated `DT_GNU_HASH` header layout.
    /// @param startChainIdx Starting index into the chain array.
    /// @param outHashBytes Output total hash section byte size.
    /// @param outSymCount Output total symbol entry count.
    /// @return True when a terminating chain word is found within bounds.
    static constexpr bool findGnuChainEnd(victorios::types::Span<const uint8_t> span, const GnuHashLayout& layout,
        size_t startChainIdx, size_t& outHashBytes, uint32_t& outSymCount) noexcept
    {
        size_t chainIdx = startChainIdx;
        for (size_t guard = 0U; guard < layout.chainWords; ++guard) {
            if (chainIdx >= layout.chainWords)
                return false;
            const uint32_t word = readU32(span, layout.chainsBase + chainIdx * 4U);
            ++chainIdx;
            if ((word & 1U) != 0U) {
                outHashBytes = layout.chainsBase + chainIdx * 4U;
                outSymCount  = layout.symOffset + static_cast<uint32_t>(chainIdx);
                return true;
            }
        }
        return false;
    }
    /// @brief Probe the GNU hash bloom filter for a candidate hash.
    /// @param hashBytes Raw bytes of the GNU hash section.
    /// @param layout Validated GNU hash layout.
    /// @param hash Precomputed GNU hash of the symbol name.
    /// @return True when both bloom bits are set.
    static constexpr bool bloomMayContain(
        victorios::types::Span<const uint8_t> hashBytes, const GnuHashLayout& layout, uint32_t hash) noexcept
    {
        const uint64_t wordIndex = (hash / 64U) % layout.bloomSize;
        const uint64_t word      = readU64(hashBytes, 16U + static_cast<size_t>(wordIndex) * 8U);
        const uint64_t mask      = (1ULL << (hash % 64U)) | (1ULL << ((hash >> layout.bloomShift) % 64U));
        return (word & mask) == mask;
    }

    /// @brief Walk one GNU hash chain until a match or chain terminator appears.
    /// @param tables Hash, string, and symbol table byte spans.
    /// @param layout Validated GNU hash layout.
    /// @param query Hash, start index, and symbol name to match.
    /// @param outIndex Receives the matching symbol index.
    /// @return HashError::Ok on a match, or the failure reason.
    static constexpr HashError walkGnuChain(const GnuTableSpans& tables, const GnuHashLayout& layout,
        const GnuChainQuery& query, uint32_t& outIndex) noexcept
    {
        uint32_t index    = query.startIndex;
        size_t chainIndex = index - layout.symOffset;
        for (size_t guard = 0U; guard <= layout.chainWords; ++guard) {
            if (chainIndex >= layout.chainWords)
                return HashError::InvalidIndex;
            if (static_cast<uint64_t>(index) * sizeof(Elf64Symbol) + sizeof(Elf64Symbol) > tables.symTab.size())
                return HashError::InvalidIndex;
            const uint32_t chainValue = readU32(tables.hashBytes, layout.chainsBase + chainIndex * 4U);
            const Elf64Symbol sym     = readElfStruct<Elf64Symbol>(tables.symTab, index * sizeof(Elf64Symbol));
            if (((chainValue | 1U) == (query.hash | 1U)) && nameEquals(tables.strTab, sym.nameOffset, query.name)) {
                outIndex = index;
                return HashError::Ok;
            }
            if ((chainValue & 1U) != 0U)
                return HashError::NotFound;
            ++chainIndex;
            ++index;
        }
        return HashError::InvalidIndex;
    }
    /// @brief Compare a name against one string table entry with bounds checks.
    /// @param strTab String table bytes that hold symbol names.
    /// @param nameOffset Byte offset of the candidate name inside strTab.
    /// @param name Exact symbol name to compare.
    /// @return True when the table entry equals name and ends with a null byte.
    static constexpr bool nameEquals(
        victorios::types::Span<const uint8_t> strTab, uint32_t nameOffset, victorios::types::StringView name) noexcept
    {
        if (nameOffset >= strTab.size())
            return false;
        for (size_t i = 0U; i < name.size(); ++i) {
            const size_t pos = static_cast<size_t>(nameOffset) + i;
            if ((pos >= strTab.size()) || (strTab[pos] != static_cast<uint8_t>(name[i])))
                return false;
        }
        const size_t end = static_cast<size_t>(nameOffset) + name.size();
        return (end < strTab.size()) && (strTab[end] == 0U);
    }

    /// @brief Read one little-endian 32-bit word from a byte span.
    /// @param bytes Source byte buffer.
    /// @param offset Byte offset of the word.
    /// @return Deserialized 32-bit value.
    static constexpr uint32_t readU32(victorios::types::Span<const uint8_t> bytes, size_t offset) noexcept
    {
        uint32_t value = 0U;
        for (size_t i = 0U; i < 4U; ++i)
            value |= static_cast<uint32_t>(bytes[offset + i]) << (i * 8U);
        return value;
    }

    /// @brief Read one little-endian 64-bit word from a byte span.
    /// @param bytes Source byte buffer.
    /// @param offset Byte offset of the word.
    /// @return Deserialized 64-bit value.
    static constexpr uint64_t readU64(victorios::types::Span<const uint8_t> bytes, size_t offset) noexcept
    {
        uint64_t value = 0ULL;
        for (size_t i = 0U; i < 8U; ++i)
            value |= static_cast<uint64_t>(bytes[offset + i]) << (i * 8U);
        return value;
    }
};

} // namespace victorios::elf
