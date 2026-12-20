#pragma once

#include "victorios/elf/Elf64.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Symbol name hashing and lookup for ELF64 System V and GNU hash sections.
namespace victorios::elf {

/// @brief Error codes that SymbolHash operations return.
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
constexpr uint32_t sysVHash(victorios::types::StringView name) noexcept
{
    uint32_t hash = 0U;
    for (size_t i = 0U; i < name.size(); ++i) {
        hash = (hash << 4) + static_cast<uint8_t>(name[i]);
        const uint32_t high = hash & 0xF0000000U;
        if (high != 0U)
            hash ^= high >> 24;
        hash &= ~high;
    }
    return hash;
}

/// @brief Compute the GNU ELF hash for a symbol name.
/// @param name Symbol name bytes without a terminator.
/// @return 32-bit hash value for bloom, bucket, and chain selection.
constexpr uint32_t gnuHash(victorios::types::StringView name) noexcept
{
    uint32_t hash = 5381U;
    for (size_t i = 0U; i < name.size(); ++i)
        hash = hash * 33U + static_cast<uint8_t>(name[i]);
    return hash;
}

/// @brief Freestanding lookup into ELF64 System V and GNU hash sections.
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
        const uint32_t chainCount = readU32(hashBytes, 4U);
        if (bucketCount == 0U || chainCount == 0U)
            return HashError::InvalidHeader;

        const uint64_t bucketsBytes = static_cast<uint64_t>(bucketCount) * 4ULL;
        const uint64_t chainsBytes = static_cast<uint64_t>(chainCount) * 4ULL;
        if (bucketsBytes + chainsBytes > static_cast<uint64_t>(hashBytes.size() - 8U))
            return HashError::BufferTooSmall;
        const size_t chainsBase = 8U + static_cast<size_t>(bucketsBytes);

        const uint32_t hash = sysVHash(name);
        uint32_t index = readU32(hashBytes, 8U + static_cast<size_t>(hash % bucketCount) * 4U);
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
        if (hashBytes.size() < 16U)
            return HashError::BufferTooSmall;
        const uint32_t bucketCount = readU32(hashBytes, 0U);
        const uint32_t symOffset = readU32(hashBytes, 4U);
        const uint32_t bloomSize = readU32(hashBytes, 8U);
        const uint32_t bloomShift = readU32(hashBytes, 12U);
        if (bucketCount == 0U || bloomSize == 0U || (bloomSize & (bloomSize - 1U)) != 0U)
            return HashError::InvalidHeader;

        const uint64_t bloomBytes = static_cast<uint64_t>(bloomSize) * 8ULL;
        const uint64_t bucketsBytes = static_cast<uint64_t>(bucketCount) * 4ULL;
        const uint64_t bucketsBase = 16ULL + bloomBytes;
        if (bucketsBase + bucketsBytes > static_cast<uint64_t>(hashBytes.size()))
            return HashError::BufferTooSmall;
        const size_t chainsBase = static_cast<size_t>(bucketsBase + bucketsBytes);
        const size_t chainWords = (hashBytes.size() - chainsBase) / 4U;

        const uint32_t hash = gnuHash(name);
        const uint64_t wordIndex = (hash / 64U) % bloomSize;
        const uint64_t word = readU64(hashBytes, 16U + static_cast<size_t>(wordIndex) * 8U);
        const uint64_t mask = (1ULL << (hash % 64U)) | (1ULL << ((hash >> bloomShift) % 64U));
        if ((word & mask) != mask)
            return HashError::NotFound;

        uint32_t index = readU32(hashBytes, static_cast<size_t>(bucketsBase) + (hash % bucketCount) * 4U);
        if (index < symOffset)
            return HashError::NotFound;
        size_t chainIndex = index - symOffset;
        for (size_t guard = 0U; guard <= chainWords; ++guard) {
            if (chainIndex >= chainWords)
                return HashError::InvalidIndex;
            if (static_cast<uint64_t>(index) * sizeof(Elf64Symbol) + sizeof(Elf64Symbol) > symTab.size())
                return HashError::InvalidIndex;
            const uint32_t chainValue = readU32(hashBytes, chainsBase + chainIndex * 4U);
            const Elf64Symbol sym = readElfStruct<Elf64Symbol>(symTab, index * sizeof(Elf64Symbol));
            if ((chainValue | 1U) == (hash | 1U) && nameEquals(strTab, sym.nameOffset, name)) {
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

private:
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
            if (pos >= strTab.size() || strTab[pos] != static_cast<uint8_t>(name[i]))
                return false;
        }
        const size_t end = static_cast<size_t>(nameOffset) + name.size();
        return end < strTab.size() && strTab[end] == 0U;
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
