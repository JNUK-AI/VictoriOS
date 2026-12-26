#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/elf/Elf64.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure `ELF64` program-header span validation, static `PIE` load-bias, and segment-matching helpers.
namespace victorios::elf {

/// @brief Maximum program-header entries accepted during bounded traversal.
/// @satisfies VICTORIOS-CXXABI-003-02
inline constexpr uint16_t kMaxPhdrWalkEntries = 64U;

/// @brief Validated view of an in-memory `ELF64` program-header table.
/// @satisfies VICTORIOS-CXXABI-003-02
struct PhdrSpanView {
    /// @brief Runtime virtual base address of the program-header array.
    uint64_t phdrAddr { 0ULL };
    /// @brief Byte count of one program-header entry.
    uint64_t phentSize { 0ULL };
    /// @brief Total entry count inside the table.
    uint16_t phnum { 0U };
};

/// @brief Validate canonical user bounds and entry geometry for a program-header table.
/// @satisfies VICTORIOS-CXXABI-003-02
/// @param phdrRuntime Runtime virtual base address from `AT_PHDR`.
/// @param phentSize Entry byte size from `AT_PHENT`.
/// @param phnum Entry count from `AT_PHNUM`.
/// @return True when the table fits inside canonical user space within `kMaxPhdrWalkEntries`.
constexpr bool isValidPhdrTable(uint64_t phdrRuntime, uint64_t phentSize, uint64_t phnum) noexcept
{
    if ((phdrRuntime == 0ULL) || (phdrRuntime >= victorios::abi::kUserCanonicalLimit)) {
        return false;
    }
    if ((phentSize != sizeof(Elf64ProgramHeader)) || (phnum == 0U) || (phnum > kMaxPhdrWalkEntries)) {
        return false;
    }
    const uint64_t tableBytes = phnum * phentSize;
    return tableBytes <= (victorios::abi::kUserCanonicalLimit - phdrRuntime);
}

/// @brief Compute the runtime load bias of a static `PIE` executable from its program headers.
/// @satisfies VICTORIOS-CXXABI-003-02
/// @param phdrRuntime Runtime virtual base address of the program-header table.
/// @param phdrs Validated pointer to `phnum` program-header entries.
/// @param phnum Entry count inside `phdrs`.
/// @param outBias Output load bias subtracted from runtime addresses to yield link-time addresses.
/// @return True when `PT_PHDR` or an offset-zero `PT_LOAD` fallback yields a valid bias.
constexpr bool computeStaticPieLoadBias(
    uint64_t phdrRuntime, const Elf64ProgramHeader* phdrs, uint16_t phnum, uint64_t& outBias) noexcept
{
    outBias = 0ULL;
    if ((phdrs == nullptr) || !isValidPhdrTable(phdrRuntime, sizeof(Elf64ProgramHeader), phnum)) {
        return false;
    }
    for (uint16_t i = 0U; i < phnum; ++i) {
        const Elf64ProgramHeader& ph = phdrs[i];
        if (ph.type != kProgramTypePhdr) {
            continue;
        }
        if (phdrRuntime < ph.vaddr) {
            return false;
        }
        outBias = phdrRuntime - ph.vaddr;
        return true;
    }
    const uint64_t pageMask = kPageSize - 1ULL;
    const uint64_t phdrPage = phdrRuntime & ~pageMask;
    for (uint16_t i = 0U; i < phnum; ++i) {
        const Elf64ProgramHeader& ph = phdrs[i];
        if ((ph.type != kProgramTypeLoad) || (ph.offset != 0ULL) || (ph.filesz < sizeof(Elf64Header))) {
            continue;
        }
        const uint64_t segPage = ph.vaddr & ~pageMask;
        if (phdrPage < segPage) {
            return false;
        }
        outBias = phdrPage - segPage;
        return true;
    }
    return false;
}

/// @brief Return true when `addr` falls inside one page-aligned `PT_LOAD` segment.
/// @param ph Candidate program-header entry.
/// @param addr Candidate virtual address to test.
/// @param loadBias Runtime load bias applied to segment virtual addresses.
/// @return True when `ph` is a non-empty `PT_LOAD` segment covering `addr`.
/// @satisfies VICTORIOS-CXXABI-003-02
constexpr bool loadSegmentContainsAddress(const Elf64ProgramHeader& ph, uint64_t addr, uint64_t loadBias) noexcept
{
    if ((ph.type != kProgramTypeLoad) || (ph.memsz == 0ULL)) {
        return false;
    }
    const uint64_t pageMask = kPageSize - 1ULL;
    if (ph.vaddr > (UINT64_MAX - ph.memsz)) {
        return false;
    }
    const uint64_t rawEnd = ph.vaddr + ph.memsz;
    if (rawEnd > (UINT64_MAX - pageMask)) {
        return false;
    }
    const uint64_t segLo = ph.vaddr & ~pageMask;
    const uint64_t segHi = (rawEnd + pageMask) & ~pageMask;
    if ((loadBias > (UINT64_MAX - segLo)) || (loadBias > (UINT64_MAX - segHi))) {
        return false;
    }
    return (addr >= (segLo + loadBias)) && (addr < (segHi + loadBias));
}

/// @brief Return true when `addr` falls inside any page-aligned `PT_LOAD` segment.
/// @satisfies VICTORIOS-CXXABI-003-02
/// @param addr Candidate virtual address to test.
/// @param loadBias Runtime load bias applied to segment virtual addresses.
/// @param phdrs Pointer to `phnum` program-header entries.
/// @param phnum Entry count inside `phdrs`.
/// @return True when `addr` lies within one loaded segment range.
constexpr bool addressInLoadedSegments(
    uint64_t addr, uint64_t loadBias, const Elf64ProgramHeader* phdrs, uint16_t phnum) noexcept
{
    if ((addr == 0ULL) || (phdrs == nullptr) || (phnum == 0U) || (phnum > kMaxPhdrWalkEntries)) {
        return false;
    }
    for (uint16_t i = 0U; i < phnum; ++i) {
        if (loadSegmentContainsAddress(phdrs[i], addr, loadBias)) {
            return true;
        }
    }
    return false;
}

} // namespace victorios::elf
