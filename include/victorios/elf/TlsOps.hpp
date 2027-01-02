#pragma once

#include "victorios/elf/Elf64.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Thread-local storage (`TLS`) segment parsing and thread vector layout math.
namespace victorios::elf {

/// @brief Error codes that TlsOps operations return.
/// @satisfies VICTORIOS-ELF-001-08
enum class TlsError : uint8_t {
    /// @brief Operation finished without errors.
    Ok = 0U,
    /// @brief Image is smaller than an Elf64Header.
    BufferTooSmall = 1U,
    /// @brief ELF64 magic bytes do not match the file signature.
    InvalidMagic = 2U,
    /// @brief Program header geometry fails bounds checks.
    InvalidProgramTable = 3U,
    /// @brief Segment alignment is not a power of two.
    InvalidAlignment = 4U,
    /// @brief Combined static block size overflows 64 bits.
    SizeOverflow = 5U
};

/// @brief Parsed view of one ELF64 `PT_TLS` thread-local storage segment.
/// @satisfies VICTORIOS-ELF-001-08
struct TlsSegmentInfo {
    /// @brief Virtual address of the segment inside the object.
    uint64_t vaddr { 0ULL };
    /// @brief Total segment size in memory, including alignment bytes.
    uint64_t memsz { 0ULL };
    /// @brief Required segment alignment in bytes.
    uint64_t align { 0ULL };
    /// @brief Non-zero when the image contains a `PT_TLS` segment.
    bool present { false };
    /// @brief Byte size of the segment content stored in the file.
    uint64_t filesz { 0ULL };
};

/// @brief One dynamic thread vector (`DTV`) entry with a module pointer and generation counter.
/// @satisfies VICTORIOS-ELF-001-08
struct DtvEntry {
    /// @brief Module pointer, or zero when the module uses the static block.
    uint64_t pointer { 0ULL };
    /// @brief Generation counter for stale entry detection.
    uint64_t generation { 0ULL };
};

static_assert(sizeof(DtvEntry) == 16U, "DtvEntry must be 16 bytes");

/// @brief Maximum number of static `TLS` modules tracked in one layout.
inline constexpr size_t kTlsStaticModuleCapacity = 16U;

/// @brief Computed Variant 2 static `TLS` layout below the thread pointer.
/// @satisfies VICTORIOS-ELF-001-08
struct TlsStaticLayout {
    /// @brief Total bytes reserved below the thread pointer, aligned to `maxAlign`.
    uint64_t totalSize { 0ULL };
    /// @brief Maximum alignment across all static modules and the `TCB`, at least `16`.
    uint64_t maxAlign { 16ULL };
    /// @brief Positive byte offset below the thread pointer for each module slot.
    uint64_t moduleOffsets[kTlsStaticModuleCapacity] {};
};

/// @brief Freestanding `PT_TLS` parsing and dynamic thread vector layout math.
/// @satisfies VICTORIOS-ELF-001-08
class TlsOps {
public:
    /// @brief Module identifier of the main executable in the thread vector.
    static constexpr uint64_t kMainModuleId = 1ULL;

    /// @brief Parse the `PT_TLS` segment from a raw ELF64 image.
    /// @param image Raw bytes of the ELF64 file.
    /// @param out Output TlsSegmentInfo populated when parsing succeeds.
    /// @return TlsError::Ok on success, or the validation error code.
    static constexpr TlsError parseTlsSegment(victorios::types::Span<const uint8_t> image, TlsSegmentInfo& out) noexcept
    {
        Elf64Header header {};
        const TlsError headerErr = validateImageHeader(image, header);
        if (headerErr != TlsError::Ok)
            return headerErr;

        TlsSegmentInfo info {};
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t phOffset
                = static_cast<size_t>(header.phoff) + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const Elf64ProgramHeader ph = readElfStruct<Elf64ProgramHeader>(image, phOffset);
            if (ph.type != kProgramTypeTls)
                continue;
            const TlsError segErr = populateTlsInfo(ph, image.size(), info);
            if (segErr != TlsError::Ok)
                return segErr;
            break;
        }
        out = info;
        return TlsError::Ok;
    }

    /// @brief Parse the `PT_TLS` segment from a program header table.
    /// @param phdrs Program header entries of one loaded object.
    /// @param out Output TlsSegmentInfo populated when parsing succeeds.
    /// @return TlsError::Ok on success, or the validation error code.
    static constexpr TlsError parseTlsSegmentPhdrs(
        victorios::types::Span<const Elf64ProgramHeader> phdrs, TlsSegmentInfo& out) noexcept
    {
        TlsSegmentInfo info {};
        for (size_t i = 0U; i < phdrs.size(); ++i) {
            const Elf64ProgramHeader& ph = phdrs[i];
            if (ph.type != kProgramTypeTls)
                continue;
            if ((ph.filesz > ph.memsz) || (ph.vaddr > UINT64_MAX - ph.memsz))
                return TlsError::SizeOverflow;
            if ((ph.align != 0ULL) && ((ph.align & (ph.align - 1ULL)) != 0ULL))
                return TlsError::InvalidAlignment;
            info.vaddr   = ph.vaddr;
            info.memsz   = ph.memsz;
            info.filesz  = ph.filesz;
            info.align   = ph.align;
            info.present = true;
            break;
        }
        out = info;
        return TlsError::Ok;
    }

    /// @brief Align a value upward to a power-of-two boundary.
    /// @param value Input byte count or address.
    /// @param align Power-of-two alignment, or zero to disable alignment.
    /// @return Smallest aligned value greater than or equal to value.
    static constexpr uint64_t alignUp(uint64_t value, uint64_t align) noexcept
    {
        if (align <= 1ULL)
            return value;
        return (value + (align - 1ULL)) & ~(align - 1ULL);
    }

    /// @brief Compute the aligned memory size of one module.
    /// @param module Parsed segment info for one object.
    /// @param outSize Receives the aligned size, or zero for absent modules.
    /// @return TlsError::Ok on success, or the validation error code.
    static constexpr TlsError alignedModuleSize(const TlsSegmentInfo& module, uint64_t& outSize) noexcept
    {
        outSize = 0ULL;
        if (!module.present)
            return TlsError::Ok;
        if (module.memsz == 0ULL)
            return TlsError::Ok;
        if ((module.align != 0ULL) && ((module.align & (module.align - 1ULL)) != 0ULL))
            return TlsError::InvalidAlignment;
        if ((module.align > 1ULL) && (module.memsz > UINT64_MAX - (module.align - 1ULL)))
            return TlsError::SizeOverflow;
        outSize = alignUp(module.memsz, module.align);
        return TlsError::Ok;
    }

    /// @brief Sum the aligned sizes of all present modules into one static block size.
    /// @param modules Parsed segment info for every loaded object.
    /// @param outSize Receives the combined static block size in bytes.
    /// @return TlsError::Ok on success, or the first failure reason.
    static constexpr TlsError computeStaticBlockSize(
        victorios::types::Span<const TlsSegmentInfo> modules, uint64_t& outSize) noexcept
    {
        uint64_t total = 0ULL;
        for (size_t i = 0U; i < modules.size(); ++i) {
            uint64_t size      = 0ULL;
            const TlsError err = alignedModuleSize(modules[i], size);
            if (err != TlsError::Ok)
                return err;
            if (size > UINT64_MAX - total)
                return TlsError::SizeOverflow;
            total += size;
        }
        outSize = total;
        return TlsError::Ok;
    }

    /// @brief Compute Variant 2 static `TLS` offsets and total size below `TP`.
    /// @param modules Parsed segment info for every loaded object.
    /// @param out Output layout with per-module offsets and total aligned size.
    /// @return `TlsError::Ok` on success, or the first validation error code.
    static constexpr TlsError computeStaticLayout(
        victorios::types::Span<const TlsSegmentInfo> modules, TlsStaticLayout& out) noexcept
    {
        out = TlsStaticLayout {};
        if (modules.size() > kTlsStaticModuleCapacity)
            return TlsError::SizeOverflow;
        uint64_t cursor = 0ULL;
        for (size_t i = 0U; i < modules.size(); ++i) {
            const TlsError err = appendStaticModule(modules[i], cursor, out.maxAlign, out.moduleOffsets[i]);
            if (err != TlsError::Ok)
                return err;
        }
        if (cursor > UINT64_MAX - (out.maxAlign - 1ULL))
            return TlsError::SizeOverflow;
        out.totalSize = alignUp(cursor, out.maxAlign);
        return TlsError::Ok;
    }

private:
    /// @brief Validate ELF64 header magic and program header table bounds.
    /// @param image Raw bytes of the ELF64 file.
    /// @param outHeader Receives the deserialized header on success.
    /// @return TlsError::Ok on success, or the validation error code.
    static constexpr TlsError validateImageHeader(
        victorios::types::Span<const uint8_t> image, Elf64Header& outHeader) noexcept
    {
        if (image.size() < sizeof(Elf64Header))
            return TlsError::BufferTooSmall;
        outHeader = readElfStruct<Elf64Header>(image, 0U);
        if ((outHeader.ident[0] != kElfMagic0) || (outHeader.ident[1] != kElfMagic1)
            || (outHeader.ident[2] != kElfMagic2) || (outHeader.ident[3] != kElfMagic3))
            return TlsError::InvalidMagic;
        if ((outHeader.phentsize != sizeof(Elf64ProgramHeader)) || (outHeader.phnum == 0U))
            return TlsError::InvalidProgramTable;
        const uint64_t tableBytes = static_cast<uint64_t>(outHeader.phnum) * outHeader.phentsize;
        if ((outHeader.phoff > image.size()) || (tableBytes > image.size() - outHeader.phoff))
            return TlsError::InvalidProgramTable;
        return TlsError::Ok;
    }

    /// @brief Validate one PT_TLS program header and populate TlsSegmentInfo.
    /// @param ph Candidate PT_TLS program header.
    /// @param imageSize Total byte size of the ELF64 image.
    /// @param outInfo Receives the validated TLS segment fields.
    /// @return TlsError::Ok on success, or the validation error code.
    static constexpr TlsError populateTlsInfo(
        const Elf64ProgramHeader& ph, size_t imageSize, TlsSegmentInfo& outInfo) noexcept
    {
        if ((ph.filesz > ph.memsz) || (ph.vaddr > UINT64_MAX - ph.memsz))
            return TlsError::SizeOverflow;
        if ((ph.offset > imageSize) || (ph.filesz > imageSize - ph.offset))
            return TlsError::BufferTooSmall;
        if ((ph.align != 0ULL) && ((ph.align & (ph.align - 1ULL)) != 0ULL))
            return TlsError::InvalidAlignment;
        outInfo.vaddr   = ph.vaddr;
        outInfo.memsz   = ph.memsz;
        outInfo.filesz  = ph.filesz;
        outInfo.align   = ph.align;
        outInfo.present = true;
        return TlsError::Ok;
    }

    /// @brief Place one module into the Variant 2 static TLS block cursor.
    /// @param mod Parsed segment info for one object.
    /// @param cursor Running byte cursor below the thread pointer.
    /// @param maxAlign Running maximum alignment requirement.
    /// @param outOffset Receives the placed module offset below the thread pointer.
    /// @return TlsError::Ok on success, or an alignment or overflow error.
    static constexpr TlsError appendStaticModule(
        const TlsSegmentInfo& mod, uint64_t& cursor, uint64_t& maxAlign, uint64_t& outOffset) noexcept
    {
        if (!mod.present)
            return TlsError::Ok;
        if (mod.memsz == 0ULL)
            return TlsError::Ok;
        if ((mod.align != 0ULL) && ((mod.align & (mod.align - 1ULL)) != 0ULL))
            return TlsError::InvalidAlignment;
        const uint64_t a = mod.align > 0ULL ? mod.align : 1ULL;
        if (a > maxAlign)
            maxAlign = a;
        if (mod.memsz > UINT64_MAX - cursor)
            return TlsError::SizeOverflow;
        const uint64_t next = cursor + mod.memsz;
        if ((a > 1ULL) && (next > UINT64_MAX - (a - 1ULL)))
            return TlsError::SizeOverflow;
        cursor    = alignUp(next, a);
        outOffset = cursor;
        return TlsError::Ok;
    }

public:
    /// @brief Compute the dynamic thread vector byte size for a module count.
    /// @param moduleCount Number of assigned module identifiers, including the main object.
    /// @return Byte size with one reserved header entry plus one entry per module.
    static constexpr size_t dtvSize(uint64_t moduleCount) noexcept
    {
        return static_cast<size_t>(moduleCount + 1ULL) * sizeof(DtvEntry);
    }

    /// @brief Return the next free module identifier after a count of assigned identifiers.
    /// @param assignedCount Number of module identifiers already assigned.
    /// @return Next free module identifier.
    static constexpr uint64_t nextModuleId(uint64_t assignedCount) noexcept
    {
        return assignedCount + 1ULL;
    }
};

} // namespace victorios::elf
