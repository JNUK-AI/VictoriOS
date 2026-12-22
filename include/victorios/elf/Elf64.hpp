#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Executable and Linkable Format 64-bit (ELF64) validation and segment parsing utilities.
namespace victorios::elf {

/// @brief Byte 0 of the ELF64 identification header (0x7F).
inline constexpr uint8_t kElfMagic0 = 0x7FU;

/// @brief Byte 1 of the ELF64 identification header ('E').
inline constexpr uint8_t kElfMagic1 = 0x45U;

/// @brief Byte 2 of the ELF64 identification header ('L').
inline constexpr uint8_t kElfMagic2 = 0x4CU;

/// @brief Byte 3 of the ELF64 identification header ('F').
inline constexpr uint8_t kElfMagic3 = 0x46U;

/// @brief ELF64 class value for 64-bit objects (ELFCLASS64).
inline constexpr uint8_t kElfClass64 = 2U;

/// @brief ELF64 data encoding value for little-endian layout (ELFDATA2LSB).
inline constexpr uint8_t kElfDataLittleEndian = 1U;

/// @brief ELF64 machine identifier for x86_64 (EM_X86_64).
inline constexpr uint16_t kElfMachineX86_64 = 62U;

/// @brief ELF64 program header type for loadable segments (PT_LOAD).
inline constexpr uint32_t kProgramTypeLoad = 1U;

/// @brief ELF64 program header type for the program header table (`PT_PHDR`).
inline constexpr uint32_t kProgramTypePhdr = 6U;

/// @brief ELF64 program header type for the dynamic section segment (`PT_DYNAMIC`).
inline constexpr uint32_t kProgramTypeDynamic = 2U;

/// @brief ELF64 program header type for the interpreter path segment (`PT_INTERP`).
inline constexpr uint32_t kProgramTypeInterp = 3U;
/// @brief ELF64 program header type for thread-local storage (`TLS`) segments (`PT_TLS`).
inline constexpr uint32_t kProgramTypeTls = 7U;
/// @brief ELF64 program header type for read-only-after-relocation (`PT_GNU_RELRO`).
inline constexpr uint32_t kProgramTypeGnuRelro = 0x6474E552U;

/// @brief ELF64 object file type for a fixed-address executable (`ET_EXEC`).
inline constexpr uint16_t kObjectTypeExec = 2U;
/// @brief ELF64 object file type for a position-independent object (`ET_DYN`).
inline constexpr uint16_t kObjectTypeDyn = 3U;

/// @brief ELF64 segment flag indicating executable permissions (PF_X).
inline constexpr uint32_t kSegmentFlagExec = 1U;

/// @brief ELF64 segment flag indicating writable permissions (PF_W).
inline constexpr uint32_t kSegmentFlagWrite = 2U;

/// @brief ELF64 segment flag indicating readable permissions (PF_R).
inline constexpr uint32_t kSegmentFlagRead = 4U;

/// @brief Standard x86_64 4 KiB physical page size in bytes.
inline constexpr uint64_t kPageSize = 4096ULL;

/// @brief ELF64 file header that matches the System V AMD64 Application Binary Interface (ABI).
struct Elf64Header {
    /// @brief ELF64 magic, class, data encoding, version, and Operating System (OS) ABI bytes.
    uint8_t ident[16];
    /// @brief Object file type, such as ET_EXEC or ET_DYN.
    uint16_t type;
    /// @brief Target machine architecture identifier.
    uint16_t machine;
    /// @brief ELF64 object format version.
    uint32_t version;
    /// @brief Entry point address of the executable.
    uint64_t entry;
    /// @brief Byte offset of the program header table in the file.
    uint64_t phoff;
    /// @brief Byte offset of the section header table in the file.
    uint64_t shoff;
    /// @brief Processor-specific flags.
    uint32_t flags;
    /// @brief Size of this ELF64 header in bytes.
    uint16_t ehsize;
    /// @brief Size of one program header entry in bytes.
    uint16_t phentsize;
    /// @brief Number of program header entries.
    uint16_t phnum;
    /// @brief Size of one section header entry in bytes.
    uint16_t shentsize;
    /// @brief Number of section header entries.
    uint16_t shnum;
    /// @brief Section header string table index.
    uint16_t shstrndx;
};

/// @brief ELF64 program header that describes a segment in the file and memory.
struct Elf64ProgramHeader {
    /// @brief Segment type, such as kProgramTypeLoad.
    uint32_t type;
    /// @brief Segment permission flags (PF_X, PF_W, PF_R).
    uint32_t flags;
    /// @brief Byte offset of segment contents in the ELF64 file.
    uint64_t offset;
    /// @brief Target virtual address in memory.
    uint64_t vaddr;
    /// @brief Target physical address in memory.
    uint64_t paddr;
    /// @brief Count of initialized bytes in the ELF64 file.
    uint64_t filesz;
    /// @brief Total segment size in memory, including zero-filled Block Started by Symbol (BSS) bytes.
    uint64_t memsz;
    /// @brief Required segment alignment in bytes.
    uint64_t align;
};

/// @brief ELF64 symbol table entry that matches the System V AMD64 Application Binary Interface (`ABI`).
struct Elf64Symbol {
    /// @brief Byte offset of the symbol name inside the string table.
    uint32_t nameOffset;
    /// @brief Symbol binding and type packed into one byte.
    uint8_t info;
    /// @brief Symbol visibility and other data.
    uint8_t other;
    /// @brief Section index or special value for the symbol.
    uint16_t sectionIndex;
    /// @brief Symbol value or relative address.
    uint64_t value;
    /// @brief Symbol size in bytes.
    uint64_t size;
};

/// @brief ELF64 relocation entry with explicit addend for the `Rela` format.
struct Elf64Rela {
    /// @brief Offset of the relocation target inside the object.
    uint64_t offset;
    /// @brief Packed symbol index in the high word and relocation type in the low word.
    uint64_t info;
    /// @brief Explicit addend added to the relocation formula.
    int64_t addend;
};

/// @brief ELF64 dynamic section entry that pairs a tag with a value.
struct Elf64DynamicEntry {
    /// @brief Dynamic tag such as `kDynStrTab`.
    int64_t tag;
    /// @brief Tag value, often a virtual address or byte count.
    uint64_t value;
};

static_assert(sizeof(Elf64Header) == 64U, "Elf64Header must be 64 bytes");
static_assert(sizeof(Elf64ProgramHeader) == 56U, "Elf64ProgramHeader must be 56 bytes");
static_assert(sizeof(Elf64Symbol) == 24U, "Elf64Symbol must be 24 bytes");
static_assert(sizeof(Elf64Rela) == 24U, "Elf64Rela must be 24 bytes");
static_assert(sizeof(Elf64DynamicEntry) == 16U, "Elf64DynamicEntry must be 16 bytes");

/// @brief Read a trivially copyable little-endian structure from an unaligned byte offset.
/// @tparam T Structure type to deserialize.
/// @param bytes Source byte buffer that covers the full structure.
/// @param offset Starting byte offset inside bytes.
/// @return Deserialized value of type T.
template <typename T>
constexpr T readElfStruct(victorios::types::Span<const uint8_t> bytes, size_t offset) noexcept
{
    struct Wrapper {
        uint8_t raw[sizeof(T)];
    } buf { };
    for (size_t i = 0U; i < sizeof(T); ++i)
        buf.raw[i] = bytes[offset + i];
    return __builtin_bit_cast(T, buf);
}

/// @brief Error codes that Elf64Parser operations return.
enum class ParseError : uint8_t {
    /// @brief ELF64 image passed validation and parsing.
    Ok = 0U,
    /// @brief Input buffer size is smaller than an Elf64Header.
    BufferTooSmall = 1U,
    /// @brief ELF64 magic bytes do not match 0x7F 'E' 'L' 'F'.
    InvalidMagic = 2U,
    /// @brief ELF64 class is not 64-bit.
    UnsupportedClass = 3U,
    /// @brief ELF64 byte order is not little-endian.
    UnsupportedEndian = 4U,
    /// @brief ELF64 machine architecture is not x86_64.
    UnsupportedMachine = 5U,
    /// @brief Program header table offset, size, or count fails bounds checks.
    InvalidProgramHeaderTable = 6U,
    /// @brief ELF64 image contains zero PT_LOAD segments.
    NoLoadableSegments = 7U,
    /// @brief A PT_LOAD segment has filesz > memsz or exceeds the input buffer.
    SegmentOutOfBounds = 8U,
    /// @brief PT_INTERP path is empty or lacks a null terminator.
    InvalidInterpPath = 9U
};

/// @brief Program header metadata passed in ELF auxiliary vectors.
struct ProgramHeaderInfo {
    /// @brief Virtual address of the ELF64 program header table in memory.
    uint64_t phdrVaddr { 0ULL };
    /// @brief Size of one program header entry in bytes.
    uint16_t phentSize { 0U };
    /// @brief Number of program header entries.
    uint16_t phnum { 0U };
};

/// @brief Page-aligned physical and virtual memory span for an ELF64 image.
struct LoadSpan {
    /// @brief Page-aligned lowest physical address across all PT_LOAD segments.
    uint64_t physicalStart { 0ULL };
    /// @brief Page-aligned exclusive upper physical address across all PT_LOAD segments.
    uint64_t physicalEnd { 0ULL };
    /// @brief Page-aligned lowest virtual address across all PT_LOAD segments.
    uint64_t virtualStart { 0ULL };
    /// @brief Page-aligned exclusive upper virtual address across all PT_LOAD segments.
    uint64_t virtualEnd { 0ULL };
    /// @brief Executable entry point address from Elf64Header::entry.
    uint64_t entryAddress { 0ULL };
    /// @brief Count of PT_LOAD segments in the image.
    uint32_t loadableCount { 0U };
};

/// @brief Freestanding parser and validator for x86_64 ELF64 images.
class Elf64Parser {
private:
    /// @brief Read a trivially copyable little-endian structure from an unaligned byte offset.
    /// @tparam T Structure type to deserialize.
    /// @param bytes Source byte buffer.
    /// @param offset Starting byte offset inside bytes.
    /// @return Deserialized value of type T.
    template <typename T>
    static constexpr T readStruct(victorios::types::Span<const uint8_t> bytes, size_t offset) noexcept
    {
        return readElfStruct<T>(bytes, offset);
    }

    /// @brief Align an address downward to a 4 KiB page boundary.
    /// @param address Input byte address.
    /// @return Page-aligned address less than or equal to address.
    static constexpr uint64_t alignDown(uint64_t address) noexcept
    {
        return address & ~(kPageSize - 1ULL);
    }

    /// @brief Align an address upward to a 4 KiB page boundary.
    /// @param address Input byte address.
    /// @return Page-aligned address greater than or equal to address.
    static constexpr uint64_t alignUp(uint64_t address) noexcept
    {
        return (address + (kPageSize - 1ULL)) & ~(kPageSize - 1ULL);
    }

public:
    /// @brief Validate an ELF64 image buffer and all PT_LOAD segment bounds.
    /// @param image Raw bytes of the ELF64 file.
    /// @return ParseError::Ok when valid, or an error code that identifies the failure.
    static constexpr ParseError validate(victorios::types::Span<const uint8_t> image) noexcept
    {
        if (image.size() < sizeof(Elf64Header))
            return ParseError::BufferTooSmall;

        const Elf64Header header = readStruct<Elf64Header>(image, 0U);
        if (header.ident[0] != kElfMagic0 || header.ident[1] != kElfMagic1
            || header.ident[2] != kElfMagic2 || header.ident[3] != kElfMagic3)
            return ParseError::InvalidMagic;
        if (header.ident[4] != kElfClass64)
            return ParseError::UnsupportedClass;
        if (header.ident[5] != kElfDataLittleEndian)
            return ParseError::UnsupportedEndian;
        if (header.machine != kElfMachineX86_64)
            return ParseError::UnsupportedMachine;
        if (header.ehsize < sizeof(Elf64Header)
            || header.phentsize != sizeof(Elf64ProgramHeader)
            || header.phnum == 0U)
            return ParseError::InvalidProgramHeaderTable;

        const uint64_t tableBytes = static_cast<uint64_t>(header.phnum) * header.phentsize;
        if (header.phoff > image.size() || tableBytes > image.size() - header.phoff)
            return ParseError::InvalidProgramHeaderTable;

        uint32_t loadCount = 0U;
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t phOffset = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const Elf64ProgramHeader ph = readStruct<Elf64ProgramHeader>(image, phOffset);
            if (ph.type != kProgramTypeLoad)
                continue;
            if (ph.filesz > ph.memsz)
                return ParseError::SegmentOutOfBounds;
            if (ph.offset > image.size() || ph.filesz > image.size() - ph.offset)
                return ParseError::SegmentOutOfBounds;
            if (ph.paddr > UINT64_MAX - ph.memsz || ph.vaddr > UINT64_MAX - ph.memsz)
                return ParseError::SegmentOutOfBounds;
            if ((ph.paddr + ph.memsz) > UINT64_MAX - (kPageSize - 1ULL)
                || (ph.vaddr + ph.memsz) > UINT64_MAX - (kPageSize - 1ULL))
                return ParseError::SegmentOutOfBounds;
            if (ph.memsz > 0ULL) {
                const uint64_t startI = alignDown(ph.vaddr);
                const uint64_t endI = alignUp(ph.vaddr + ph.memsz);
                for (uint16_t j = 0U; j < i; ++j) {
                    const size_t prevOff = static_cast<size_t>(header.phoff)
                        + static_cast<size_t>(j) * sizeof(Elf64ProgramHeader);
                    const Elf64ProgramHeader prev = readStruct<Elf64ProgramHeader>(image, prevOff);
                    if (prev.type != kProgramTypeLoad || prev.memsz == 0ULL)
                        continue;
                    const uint64_t startJ = alignDown(prev.vaddr);
                    const uint64_t endJ = alignUp(prev.vaddr + prev.memsz);
                    if (startI < endJ && startJ < endI)
                        return ParseError::SegmentOutOfBounds;
                }
            }
            ++loadCount;
        }

        if (loadCount == 0U)
            return ParseError::NoLoadableSegments;
        return ParseError::Ok;
    }

    /// @brief Compute the page-aligned physical memory span for an ELF64 image.
    /// @param image Raw bytes of the ELF64 file.
    /// @param outSpan Output LoadSpan that receives the span when validation succeeds.
    /// @return ParseError::Ok on success, or the validation error code.
    static constexpr ParseError computeLoadSpan(victorios::types::Span<const uint8_t> image,
        LoadSpan& outSpan) noexcept
    {
        const ParseError err = validate(image);
        if (err != ParseError::Ok)
            return err;

        const Elf64Header header = readStruct<Elf64Header>(image, 0U);
        uint64_t minPhys = UINT64_MAX;
        uint64_t maxPhys = 0ULL;
        uint64_t minVirt = UINT64_MAX;
        uint64_t maxVirt = 0ULL;
        uint32_t loadCount = 0U;

        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t phOffset = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const Elf64ProgramHeader ph = readStruct<Elf64ProgramHeader>(image, phOffset);
            if (ph.type != kProgramTypeLoad || ph.memsz == 0ULL)
                continue;

            const uint64_t physStart = alignDown(ph.paddr);
            const uint64_t physEnd = alignUp(ph.paddr + ph.memsz);
            const uint64_t virtStart = alignDown(ph.vaddr);
            const uint64_t virtEnd = alignUp(ph.vaddr + ph.memsz);
            if (physStart < minPhys)
                minPhys = physStart;
            if (physEnd > maxPhys)
                maxPhys = physEnd;
            if (virtStart < minVirt)
                minVirt = virtStart;
            if (virtEnd > maxVirt)
                maxVirt = virtEnd;
            ++loadCount;
        }

        if (loadCount == 0U)
            return ParseError::NoLoadableSegments;

        outSpan.physicalStart = minPhys;
        outSpan.physicalEnd = maxPhys;
        outSpan.virtualStart = minVirt;
        outSpan.virtualEnd = maxVirt;
        outSpan.entryAddress = header.entry;
        outSpan.loadableCount = loadCount;
        return ParseError::Ok;
    }

    /// @brief Check whether a `PT_PHDR` virtual range lies inside one `PT_LOAD` segment.
    /// @param phdrVaddr Virtual start address of `PT_PHDR`.
    /// @param tableBytes Total byte size of the program header table.
    /// @param loadVaddr Virtual start address of candidate `PT_LOAD` segment.
    /// @param loadMemsz Memory byte size of candidate `PT_LOAD` segment.
    /// @return True when the `PT_LOAD` segment covers `[phdrVaddr, phdrVaddr + tableBytes)` without overflow.
    static constexpr bool isPhdrRangeInLoadSegment(
        uint64_t phdrVaddr, uint64_t tableBytes, uint64_t loadVaddr, uint64_t loadMemsz) noexcept
    {
        if (loadMemsz == 0ULL || phdrVaddr > UINT64_MAX - tableBytes || loadVaddr > UINT64_MAX - loadMemsz)
            return false;
        return phdrVaddr >= loadVaddr && (phdrVaddr + tableBytes) <= (loadVaddr + loadMemsz);
    }

    /// @brief Extract program header table virtual location and geometry for auxiliary vectors.
    /// @param image Raw bytes of the ELF64 file.
    /// @param outInfo Output ProgramHeaderInfo populated on success.
    /// @return ParseError::Ok on success, or the validation error code.
    static constexpr ParseError extractProgramHeaderInfo(victorios::types::Span<const uint8_t> image,
        ProgramHeaderInfo& outInfo) noexcept
    {
        const ParseError err = validate(image);
        if (err != ParseError::Ok)
            return err;

        const Elf64Header header = readStruct<Elf64Header>(image, 0U);
        outInfo.phentSize = header.phentsize;
        outInfo.phnum = header.phnum;
        outInfo.phdrVaddr = 0ULL;

        const uint64_t tableBytes = static_cast<uint64_t>(header.phnum) * header.phentsize;
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t phOffset = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const Elf64ProgramHeader ph = readStruct<Elf64ProgramHeader>(image, phOffset);
            if (ph.type == kProgramTypePhdr) {
                if (ph.vaddr > UINT64_MAX - tableBytes)
                    return ParseError::SegmentOutOfBounds;
                bool covered = false;
                for (uint16_t j = 0U; j < header.phnum; ++j) {
                    const size_t loadOff = static_cast<size_t>(header.phoff)
                        + static_cast<size_t>(j) * sizeof(Elf64ProgramHeader);
                    const Elf64ProgramHeader lph = readStruct<Elf64ProgramHeader>(image, loadOff);
                    if (lph.type == kProgramTypeLoad
                        && isPhdrRangeInLoadSegment(ph.vaddr, tableBytes, lph.vaddr, lph.memsz)) {
                        covered = true;
                        break;
                    }
                }
                if (!covered)
                    return ParseError::SegmentOutOfBounds;
                outInfo.phdrVaddr = ph.vaddr;
                return ParseError::Ok;
            }
        }
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t phOffset = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const Elf64ProgramHeader ph = readStruct<Elf64ProgramHeader>(image, phOffset);
            if (ph.type == kProgramTypeLoad && header.phoff >= ph.offset
                && (header.phoff + tableBytes) <= (ph.offset + ph.filesz)) {
                outInfo.phdrVaddr = ph.vaddr + (header.phoff - ph.offset);
                break;
            }
        }
        return ParseError::Ok;
    }

    /// @brief Read the object file type from an ELF64 header without full validation.
    /// @param image Raw bytes of the ELF64 file.
    /// @param outType Receives the object type, such as kObjectTypeExec or kObjectTypeDyn.
    /// @return ParseError::Ok on success, or a header validation error.
    static constexpr ParseError readObjectType(victorios::types::Span<const uint8_t> image, uint16_t& outType) noexcept
    {
        if (image.size() < sizeof(Elf64Header))
            return ParseError::BufferTooSmall;
        const Elf64Header header = readStruct<Elf64Header>(image, 0U);
        if (header.ident[0] != kElfMagic0 || header.ident[1] != kElfMagic1 || header.ident[2] != kElfMagic2
            || header.ident[3] != kElfMagic3)
            return ParseError::InvalidMagic;
        outType = header.type;
        return ParseError::Ok;
    }

    /// @brief Extract the PT_INTERP interpreter path span from a validated ELF64 image.
    /// @param image Raw bytes of the ELF64 file.
    /// @param outInterp Receives the interpreter path bytes including the null terminator,
    ///        or an empty span when the image has no PT_INTERP segment.
    /// @return ParseError::Ok on success, or the validation error code.
    static constexpr ParseError extractInterpSpan(victorios::types::Span<const uint8_t> image,
        victorios::types::Span<const uint8_t>& outInterp) noexcept
    {
        outInterp = { };
        const ParseError err = validate(image);
        if (err != ParseError::Ok)
            return err;
        const Elf64Header header = readStruct<Elf64Header>(image, 0U);
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t phOffset = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const Elf64ProgramHeader ph = readStruct<Elf64ProgramHeader>(image, phOffset);
            if (ph.type != kProgramTypeInterp)
                continue;
            if (ph.filesz == 0ULL || ph.offset > image.size() || ph.filesz > image.size() - ph.offset)
                return ParseError::SegmentOutOfBounds;
            const auto pathSpan = image.subspan(static_cast<size_t>(ph.offset), static_cast<size_t>(ph.filesz));
            if (pathSpan.size() == 1U || pathSpan[pathSpan.size() - 1U] != 0U)
                return ParseError::InvalidInterpPath;
            outInterp = pathSpan;
            return ParseError::Ok;
        }
        return ParseError::Ok;
    }

    /// @brief Run a callback for every PT_LOAD segment in a validated ELF64 image.
    /// @tparam Callback Callable that accepts (const Elf64ProgramHeader&, victorios::types::Span<const uint8_t>).
    /// @param image Raw bytes of the ELF64 file.
    /// @param callback Functor that receives each segment header and file payload slice.
    /// @return ParseError::Ok on success, or the validation error code.
    template <typename Callback>
    static constexpr ParseError forEachLoadSegment(victorios::types::Span<const uint8_t> image,
        Callback&& callback) noexcept
    {
        const ParseError err = validate(image);
        if (err != ParseError::Ok)
            return err;

        const Elf64Header header = readStruct<Elf64Header>(image, 0U);
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t phOffset = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const Elf64ProgramHeader ph = readStruct<Elf64ProgramHeader>(image, phOffset);
            if (ph.type != kProgramTypeLoad)
                continue;

            const auto payload = image.subspan(static_cast<size_t>(ph.offset),
                static_cast<size_t>(ph.filesz));
            callback(ph, payload);
        }
        return ParseError::Ok;
    }
};

} // namespace victorios::elf
