#pragma once

#include "victorios/elf/Elf64.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Dynamic section tag and query helpers for the ELF64 runtime linker.
namespace victorios::elf {

/// @brief Dynamic tag that ends the entry array (`DT_NULL`).
inline constexpr int64_t kDynNull = 0;
/// @brief Dynamic tag that names one needed object (`DT_NEEDED`).
inline constexpr int64_t kDynNeeded = 1;
/// @brief Dynamic tag that sizes the procedure linkage relocation array (`DT_PLTRELSZ`).
inline constexpr int64_t kDynPltRelSize = 2;
/// @brief Dynamic tag that locates the global offset table (`DT_PLTGOT`).
inline constexpr int64_t kDynPltGot = 3;
/// @brief Dynamic tag that locates the System V hash section (`DT_HASH`).
inline constexpr int64_t kDynHash = 4;
/// @brief Dynamic tag that locates the string table (`DT_STRTAB`).
inline constexpr int64_t kDynStrTab = 5;
/// @brief Dynamic tag that locates the symbol table (`DT_SYMTAB`).
inline constexpr int64_t kDynSymTab = 6;
/// @brief Dynamic tag that locates the relocation array (`DT_RELA`).
inline constexpr int64_t kDynRela = 7;
/// @brief Dynamic tag that sizes the relocation array (`DT_RELASZ`).
inline constexpr int64_t kDynRelaSize = 8;
/// @brief Dynamic tag that sizes one relocation entry (`DT_RELAENT`).
inline constexpr int64_t kDynRelaEntrySize = 9;
/// @brief Dynamic tag that sizes the string table (`DT_STRSZ`).
inline constexpr int64_t kDynStrSize = 10;
/// @brief Dynamic tag that names the object (`DT_SONAME`).
inline constexpr int64_t kDynSoname = 14;
/// @brief Dynamic tag that lists library search directories (`DT_RPATH`).
inline constexpr int64_t kDynRPath = 15;
/// @brief Dynamic tag that locates the procedure linkage relocation array (`DT_JMPREL`).
inline constexpr int64_t kDynPltRel = 23;
/// @brief Dynamic tag that locates the init array (`DT_INIT_ARRAY`).
inline constexpr int64_t kDynInitArray = 25;
/// @brief Dynamic tag that locates the fini array (`DT_FINI_ARRAY`).
inline constexpr int64_t kDynFiniArray = 26;
/// @brief Dynamic tag that sizes the init array (`DT_INIT_ARRAYSZ`).
inline constexpr int64_t kDynInitArraySize = 27;
/// @brief Dynamic tag that sizes the fini array (`DT_FINI_ARRAYSZ`).
inline constexpr int64_t kDynFiniArraySize = 28;
/// @brief Dynamic tag that lists run-time search directories (`DT_RUNPATH`).
inline constexpr int64_t kDynRunPath = 29;
/// @brief Dynamic tag that carries object flags (`DT_FLAGS`).
inline constexpr int64_t kDynFlags = 30;
/// @brief Dynamic tag that locates the GNU hash section (`DT_GNU_HASH`).
inline constexpr int64_t kDynGnuHash = 0x6FFFFEF5;

/// @brief Error codes that DynamicSectionParser operations return.
/// @satisfies VICTORIOS-ELF-001-03
enum class DynamicError : uint8_t {
    /// @brief Dynamic section passed parsing and validation.
    Ok = 0U,
    /// @brief Input span is smaller than one Elf64DynamicEntry.
    BufferTooSmall = 1U,
    /// @brief Input span size is not a multiple of the entry size.
    InvalidEntrySize = 2U,
    /// @brief Entry array ends without a `DT_NULL` terminator.
    MissingNullTerminator = 3U,
    /// @brief `DT_RELAENT` value differs from sizeof(Elf64Rela).
    InvalidRelaEntrySize = 4U
};

/// @brief Parsed view of one ELF64 dynamic section for the runtime linker.
/// @satisfies VICTORIOS-ELF-001-03
struct DynamicInfo {
    /// @brief Virtual address of the string table from `DT_STRTAB`.
    uint64_t strTab { 0ULL };
    /// @brief Byte size of the string table from `DT_STRSZ`.
    uint64_t strSize { 0ULL };
    /// @brief Virtual address of the symbol table from `DT_SYMTAB`.
    uint64_t symTab { 0ULL };
    /// @brief Virtual address of the relocation array from `DT_RELA`.
    uint64_t relaTab { 0ULL };
    /// @brief Byte size of the relocation array from `DT_RELASZ`.
    uint64_t relaSize { 0ULL };
    /// @brief Byte size of one relocation entry from `DT_RELAENT`.
    uint64_t relaEntrySize { 0ULL };
    /// @brief Virtual address of the procedure linkage array from `DT_JMPREL`.
    uint64_t pltRelTab { 0ULL };
    /// @brief Byte size of the procedure linkage array from `DT_PLTRELSZ`.
    uint64_t pltRelSize { 0ULL };
    /// @brief Virtual address of the System V hash section from `DT_HASH`.
    uint64_t hashTab { 0ULL };
    /// @brief Virtual address of the GNU hash section from `DT_GNU_HASH`.
    uint64_t gnuHashTab { 0ULL };
    /// @brief Virtual address of the init array from `DT_INIT_ARRAY`.
    uint64_t initArray { 0ULL };
    /// @brief Virtual address of the fini array from `DT_FINI_ARRAY`.
    uint64_t finiArray { 0ULL };
    /// @brief Byte size of the init array from `DT_INIT_ARRAYSZ`.
    uint64_t initArraySize { 0ULL };
    /// @brief Byte size of the fini array from `DT_FINI_ARRAYSZ`.
    uint64_t finiArraySize { 0ULL };
    /// @brief Object flags from `DT_FLAGS`.
    uint64_t flags { 0ULL };
    /// @brief Count of `DT_NEEDED` entries in the section.
    uint32_t neededCount { 0U };
};

/// @brief Freestanding parser for ELF64 dynamic section byte arrays.
/// @satisfies VICTORIOS-ELF-001-03
class DynamicSectionParser {
public:
    /// @brief Parse a raw dynamic section into a DynamicInfo query struct.
    /// @param dynBytes Raw bytes of consecutive Elf64DynamicEntry records.
    /// @param out Output DynamicInfo populated when parsing succeeds.
    /// @return DynamicError::Ok on success, or the validation error code.
    static constexpr DynamicError parse(victorios::types::Span<const uint8_t> dynBytes, DynamicInfo& out) noexcept
    {
        if (dynBytes.size() < sizeof(Elf64DynamicEntry))
            return DynamicError::BufferTooSmall;
        if (dynBytes.size() % sizeof(Elf64DynamicEntry) != 0U)
            return DynamicError::InvalidEntrySize;

        DynamicInfo info {};
        bool sawNull       = false;
        const size_t count = dynBytes.size() / sizeof(Elf64DynamicEntry);
        for (size_t i = 0U; i < count; ++i) {
            const Elf64DynamicEntry entry = readElfStruct<Elf64DynamicEntry>(dynBytes, i * sizeof(Elf64DynamicEntry));
            if (entry.tag == kDynNull) {
                sawNull = true;
                break;
            }
            applyEntry(entry, info);
        }
        if (!sawNull)
            return DynamicError::MissingNullTerminator;
        if ((info.relaEntrySize != 0ULL) && (info.relaEntrySize != sizeof(Elf64Rela)))
            return DynamicError::InvalidRelaEntrySize;

        out = info;
        return DynamicError::Ok;
    }

private:
    /// @brief Apply one dynamic entry to a parsed DynamicInfo record.
    /// @param entry Raw dynamic tag and value pair.
    /// @param info Parsed dynamic metadata updated in place.
    static constexpr void applyEntry(const Elf64DynamicEntry& entry, DynamicInfo& info) noexcept
    {
        if (!applyRelocAndSymbolTag(entry, info))
            applyHashAndLifecycleTag(entry, info);
    }

    /// @brief Apply symbol, string, or relocation tags to DynamicInfo.
    /// @param entry Raw dynamic tag and value pair.
    /// @param info Parsed dynamic metadata updated in place.
    /// @return True when the tag matched this group.
    static constexpr bool applyRelocAndSymbolTag(const Elf64DynamicEntry& entry, DynamicInfo& info) noexcept
    {
        switch (entry.tag) {
        case kDynNeeded:
            ++info.neededCount;
            return true;
        case kDynStrTab:
            info.strTab = entry.value;
            return true;
        case kDynStrSize:
            info.strSize = entry.value;
            return true;
        case kDynSymTab:
            info.symTab = entry.value;
            return true;
        case kDynRela:
            info.relaTab = entry.value;
            return true;
        case kDynRelaSize:
            info.relaSize = entry.value;
            return true;
        case kDynRelaEntrySize:
            info.relaEntrySize = entry.value;
            return true;
        case kDynPltRel:
            info.pltRelTab = entry.value;
            return true;
        case kDynPltRelSize:
            info.pltRelSize = entry.value;
            return true;
        default:
            return false;
        }
    }

    /// @brief Apply hash, init, fini, or flag tags to DynamicInfo.
    /// @param entry Raw dynamic tag and value pair.
    /// @param info Parsed dynamic metadata updated in place.
    static constexpr void applyHashAndLifecycleTag(const Elf64DynamicEntry& entry, DynamicInfo& info) noexcept
    {
        switch (entry.tag) {
        case kDynHash:
            info.hashTab = entry.value;
            break;
        case kDynGnuHash:
            info.gnuHashTab = entry.value;
            break;
        case kDynInitArray:
            info.initArray = entry.value;
            break;
        case kDynFiniArray:
            info.finiArray = entry.value;
            break;
        case kDynInitArraySize:
            info.initArraySize = entry.value;
            break;
        case kDynFiniArraySize:
            info.finiArraySize = entry.value;
            break;
        case kDynFlags:
            info.flags = entry.value;
            break;
        default:
            break;
        }
    }
};

} // namespace victorios::elf
