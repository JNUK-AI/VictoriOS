#pragma once

#include "victorios/elf/DynamicSection.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/RelocateOps.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief First Page Map Level 4 (PML4) slot belonging to higher-half kernel mappings.
inline constexpr size_t kKernelPml4StartIndex = 256U;

/// @brief ELF64 entry and program header geometry returned by loadElf64WithInfo().
struct ElfLoadInfo {
    /// @brief Loaded virtual entry point instruction address.
    uint64_t entryAddress { 0ULL };
    /// @brief Virtual address of the ELF64 program header table in user memory.
    uint64_t phdrVaddr { 0ULL };
    /// @brief Byte size of one program header entry.
    uint16_t phentSize { 0U };
    /// @brief Count of program header entries.
    uint16_t phnum { 0U };
    /// @brief Load bias added to every segment virtual address.
    uint64_t loadBias { 0ULL };
    /// @brief Page-aligned byte span covered by all PT_LOAD segments.
    uint64_t spanSize { 0ULL };
};

/// @brief Bounded cache sharing immutable read-only physical frames across `ET_DYN` `ELF64` loads.
struct ElfRoPageCache {
    /// @brief Maximum distinct `ELF64` images tracked in the cache.
    static constexpr size_t kMaxImages = 4U;
    /// @brief Maximum cached `4 kB` read-only pages per image.
    static constexpr size_t kMaxPagesPerImage = 128U;

    /// @brief Cached read-only frame entries for one immutable image span.
    struct Entry {
        /// @brief Immutable image pointer key (for example inside the ramdisk `TAR` span).
        const uint8_t* imageData { nullptr };
        /// @brief Byte size of the immutable image span.
        size_t imageSize { 0U };
        /// @brief Number of populated entries in `pageRelVirts` and `pagePhys`.
        size_t pageCount { 0U };
        /// @brief Bias-relative `4 kB`-aligned virtual page offsets.
        uint64_t pageRelVirts[kMaxPagesPerImage] { };
        /// @brief Physical frame addresses retained by this cache entry.
        uint64_t pagePhys[kMaxPagesPerImage] { };
    };

    /// @brief Fixed array of cached immutable image entries.
    Entry entries[kMaxImages] { };

    /// @brief Find an existing cache entry for `(data, size)`, or allocate an empty slot.
    /// @param data Immutable image byte pointer.
    /// @param size Byte length of the image.
    /// @return Matching or newly initialised `Entry*`, or `nullptr` when full.
    Entry* findOrCreateEntry(const uint8_t* data, size_t size) noexcept
    {
        if (data == nullptr || size == 0U)
            return nullptr;
        for (size_t i = 0U; i < kMaxImages; ++i) {
            if (entries[i].imageData == data && entries[i].imageSize == size)
                return &entries[i];
        }
        for (size_t i = 0U; i < kMaxImages; ++i) {
            if (entries[i].imageData == nullptr) {
                entries[i].imageData = data;
                entries[i].imageSize = size;
                entries[i].pageCount = 0U;
                return &entries[i];
            }
        }
        return nullptr;
    }

    /// @brief Look up a cached physical frame by bias-relative page offset.
    /// @param entry Cache entry for the active image.
    /// @param relVirt Bias-relative `4 kB`-aligned virtual address.
    /// @return Cached physical frame address, or zero on miss.
    static uint64_t lookupPage(const Entry& entry, uint64_t relVirt) noexcept
    {
        for (size_t i = 0U; i < entry.pageCount; ++i) {
            if (entry.pageRelVirts[i] == relVirt)
                return entry.pagePhys[i];
        }
        return 0ULL;
    }

    /// @brief Record a retained physical frame inside `entry` when space remains.
    /// @param entry Cache entry for the active image.
    /// @param relVirt Bias-relative `4 kB`-aligned virtual address.
    /// @param phys Retained physical frame address.
    static void insertPage(Entry& entry, uint64_t relVirt, uint64_t phys) noexcept
    {
        if (entry.pageCount >= kMaxPagesPerImage || phys == 0ULL)
            return;
        entry.pageRelVirts[entry.pageCount] = relVirt;
        entry.pagePhys[entry.pageCount] = phys;
        ++entry.pageCount;
    }
};

/// @brief Optional backend refinement providing unzeroed frames for full-page overwrites.
template <typename T>
concept RawPageFrameBackend = PageFrameBackend<T> && requires(T& backend) {
    { backend.allocateRawFrame() } -> victorios::types::SameAs<uint64_t>;
};

/// @brief Helper for constructing isolated Ring-3 address spaces that share upper kernel mappings.
/// @tparam Backend Frame allocator and physical-to-virtual translator satisfying PageFrameBackend.
template <PageFrameBackend Backend>
class UserAddressSpace {
public:
    /// @brief Construct a UserAddressSpace builder bound to a frame backend.
    /// @param backend Frame backend used to allocate and access page tables and user pages.
    explicit constexpr UserAddressSpace(Backend& backend) noexcept
        : m_backend(backend)
        , m_mapper(backend)
    {
    }

    /// @brief Allocate a new user PML4 table and clone upper-half kernel entries [256..511].
    /// @param kernelPml4Phys Physical address of the kernel root PML4 table.
    /// @return Physical address of the new user PML4 table, or zero on error or exhaustion.
    uint64_t create(uint64_t kernelPml4Phys) noexcept
    {
        if (kernelPml4Phys == 0ULL)
            return 0ULL;

        OwnedFrame ownedPml4 = allocateOwnedFrame();
        if (!ownedPml4)
            return 0ULL;

        const auto* kernelPml4 = static_cast<const uint64_t*>(m_backend.physToVirt(kernelPml4Phys));
        auto* userPml4 = static_cast<uint64_t*>(m_backend.physToVirt(ownedPml4.get()));
        if (kernelPml4 == nullptr || userPml4 == nullptr)
            return 0ULL;

        for (size_t i = kKernelPml4StartIndex; i < kTableEntryCount; ++i)
            userPml4[i] = kernelPml4[i];
        return ownedPml4.release();
    }

    /// @brief Map Ring-3 executable pages starting at virtBase and copy code bytes into them.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned canonical lower-half virtual start address.
    /// @param code Machine code payload bytes to copy into user pages.
    /// @return True when all code pages map cleanly with RX + User permissions.
    bool mapUserCode(uint64_t userPml4Phys, uint64_t virtBase,
        victorios::types::Span<const uint8_t> code) noexcept
    {
        if (userPml4Phys == 0ULL || code.empty())
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;

        const uint64_t spanBytes = alignUp(static_cast<uint64_t>(code.size()));
        if (virtBase > kUserCanonicalLimit || spanBytes > kUserCanonicalLimit - virtBase)
            return false;

        size_t copied = 0U;
        for (uint64_t offset = 0ULL; offset < spanBytes; offset += kPageSize4K) {
            OwnedFrame ownedFrame = allocateOwnedFrame();
            if (!ownedFrame)
                return false;

            auto* dst = static_cast<uint8_t*>(m_backend.physToVirt(ownedFrame.get()));
            if (dst == nullptr)
                return false;

            const size_t remaining = code.size() - copied;
            const size_t chunk = remaining < kPageSize4K ? remaining : kPageSize4K;
            for (size_t i = 0U; i < chunk; ++i)
                dst[i] = code[copied + i];
            copied += chunk;

            if (!m_mapper.mapPage4K(userPml4Phys, virtBase + offset, ownedFrame.get(), kFlagUser))
                return false;
            (void)ownedFrame.release();
        }
        return true;
    }

    /// @brief Map Ring-3 writable non-executable stack pages directly below stackTop.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param stackTop 4 kB-aligned exclusive upper address of the user stack.
    /// @param pageCount Number of 4 kB stack pages to map (guard page stays unmapped below).
    /// @return True when all stack pages map cleanly with RW + NX + User permissions.
    bool mapUserStack(uint64_t userPml4Phys, uint64_t stackTop, size_t pageCount) noexcept
    {
        if (userPml4Phys == 0ULL || pageCount == 0U)
            return false;
        if ((stackTop & (kPageSize4K - 1ULL)) != 0ULL || stackTop > kUserCanonicalLimit)
            return false;

        const uint64_t totalBytes = static_cast<uint64_t>(pageCount) * kPageSize4K;
        if (stackTop < totalBytes + kPageSize4K)
            return false;

        const uint64_t stackBottom = stackTop - totalBytes;
        for (uint64_t virt = stackBottom; virt < stackTop; virt += kPageSize4K) {
            OwnedFrame ownedFrame = allocateOwnedFrame();
            if (!ownedFrame)
                return false;
            if (!m_mapper.mapPage4K(userPml4Phys, virt, ownedFrame.get(),
                    kFlagWritable | kFlagUser | kFlagNoExecute))
                return false;
            (void)ownedFrame.release();
        }
        return true;
    }

    /// @brief Load and map a Ring-3 ELF64 executable image with strict Write-XOR-Execute (W^X) flags.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param elfImage Raw ELF64 image bytes to validate and map.
    /// @param outInfo Output ElfLoadInfo receiving entry address and program header geometry.
    /// @param loadBias Page-aligned bias added to every segment virtual address.
    /// @param roCache Optional cache sharing immutable read-only frames for `ET_DYN` images.
    /// @param zeroPagePhys Optional shared zero-filled frame mapped `CoW` for pure-zero `.bss` pages.
    /// @return True when all loadable segments map inside canonical user memory, or false on error.
    bool loadElf64WithInfo(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        ElfLoadInfo& outInfo, uint64_t loadBias = 0ULL, ElfRoPageCache* roCache = nullptr,
        uint64_t zeroPagePhys = 0ULL) noexcept
    {
        if (userPml4Phys == 0ULL || elfImage.empty())
            return false;
        if ((loadBias & (kPageSize4K - 1ULL)) != 0ULL || loadBias >= kUserCanonicalLimit)
            return false;

        victorios::elf::LoadSpan loadSpan { };
        if (victorios::elf::Elf64Parser::computeLoadSpan(elfImage, loadSpan) != victorios::elf::ParseError::Ok)
            return false;

        if (loadSpan.virtualEnd > UINT64_MAX - loadBias || loadSpan.entryAddress > UINT64_MAX - loadBias)
            return false;
        const uint64_t biasedStart = loadSpan.virtualStart + loadBias;
        const uint64_t biasedEnd = loadSpan.virtualEnd + loadBias;
        const uint64_t biasedEntry = loadSpan.entryAddress + loadBias;
        if (biasedEntry < kPageSize4K || biasedEntry >= kUserCanonicalLimit)
            return false;
        if (biasedStart < kPageSize4K || biasedEnd > kUserCanonicalLimit)
            return false;

        victorios::elf::ProgramHeaderInfo phInfo { };
        if (victorios::elf::Elf64Parser::extractProgramHeaderInfo(elfImage, phInfo) != victorios::elf::ParseError::Ok)
            return false;
        if (phInfo.phdrVaddr > UINT64_MAX - loadBias)
            return false;

        uint16_t preObjectType = victorios::elf::kObjectTypeExec;
        const bool havePreObjectType = (victorios::elf::Elf64Parser::readObjectType(
                                            elfImage, preObjectType)
            == victorios::elf::ParseError::Ok);
        ElfRoPageCache::Entry* cacheEntry = nullptr;
        if constexpr (CowPageFrameBackend<Backend>) {
            if (roCache != nullptr && havePreObjectType
                && preObjectType == victorios::elf::kObjectTypeDyn) {
                cacheEntry = roCache->findOrCreateEntry(elfImage.data(), elfImage.size());
            }
        }

        bool ok = true;
        const auto parseErr = victorios::elf::Elf64Parser::forEachLoadSegment(
            elfImage, [&](const victorios::elf::Elf64ProgramHeader& ph, victorios::types::Span<const uint8_t> payload) {
                if (!ok || ph.memsz == 0ULL)
                    return;

                const bool isWritable = (ph.flags & victorios::elf::kSegmentFlagWrite) != 0U;
                const bool isExec = (ph.flags & victorios::elf::kSegmentFlagExec) != 0U;
                if (isWritable && isExec) {
                    ok = false;
                    return;
                }

                uint64_t flags = kFlagUser;
                if (isWritable)
                    flags |= kFlagWritable;
                if (!isExec)
                    flags |= kFlagNoExecute;

                const uint64_t pageStart = (ph.vaddr & ~(kPageSize4K - 1ULL)) + loadBias;
                const uint64_t pageEnd = alignUp(ph.vaddr + ph.memsz) + loadBias;
                const uint64_t segDataStart = ph.vaddr + loadBias;
                const uint64_t segDataEnd = segDataStart + static_cast<uint64_t>(payload.size());
                const bool useRoCache = (cacheEntry != nullptr && !isWritable);

                uint64_t cachedPdVirt = UINT64_MAX;
                uint64_t* cachedPt = nullptr;
                for (uint64_t pageVirt = pageStart; pageVirt < pageEnd; pageVirt += kPageSize4K) {
                    if constexpr (CowPageFrameBackend<Backend>) {
                        if (useRoCache) {
                            const uint64_t relVirt = pageVirt - loadBias;
                            const uint64_t cachedPhys = roCache->lookupPage(*cacheEntry, relVirt);
                            if (cachedPhys != 0ULL) {
                                if (!m_backend.retainFrame(cachedPhys)) {
                                    ok = false;
                                    return;
                                }
                                if (!m_mapper.mapPage4KCached(userPml4Phys, pageVirt, cachedPhys,
                                        flags | kFlagShared, cachedPdVirt, cachedPt)) {
                                    (void)m_backend.freeFrame(cachedPhys);
                                    ok = false;
                                    return;
                                }
                                continue;
                            }
                        }
                    }

                    const uint64_t pageLimit = pageVirt + kPageSize4K;
                    const uint64_t copyStart = segDataStart > pageVirt ? segDataStart : pageVirt;
                    const uint64_t copyEnd = segDataEnd < pageLimit ? segDataEnd : pageLimit;
                    if constexpr (CowPageFrameBackend<Backend>) {
                        if (isWritable && copyStart >= copyEnd && zeroPagePhys != 0ULL) {
                            if (!m_backend.retainFrame(zeroPagePhys)) {
                                ok = false;
                                return;
                            }
                            const uint64_t cowFlags = (flags & ~kFlagWritable) | kFlagCow;
                            if (!m_mapper.mapPage4KCached(userPml4Phys, pageVirt, zeroPagePhys,
                                    cowFlags, cachedPdVirt, cachedPt)) {
                                (void)m_backend.freeFrame(zeroPagePhys);
                                ok = false;
                                return;
                            }
                            continue;
                        }
                    }
                    const bool fullOverwrite = (copyStart == pageVirt && copyEnd == pageLimit);

                    OwnedFrame ownedFrame = fullOverwrite ? allocateRawOrZeroedFrame() : allocateOwnedFrame();
                    if (!ownedFrame) {
                        ok = false;
                        return;
                    }

                    if (copyStart < copyEnd) {
                        auto* dst = static_cast<uint8_t*>(m_backend.physToVirt(ownedFrame.get()));
                        if (dst == nullptr) {
                            ok = false;
                            return;
                        }
                        const size_t dstOff = static_cast<size_t>(copyStart - pageVirt);
                        const size_t srcOff = static_cast<size_t>(copyStart - segDataStart);
                        const size_t copyBytes = static_cast<size_t>(copyEnd - copyStart);
                        __builtin_memcpy(dst + dstOff, payload.data() + srcOff, copyBytes);
                    }

                    if constexpr (CowPageFrameBackend<Backend>) {
                        if (useRoCache && cacheEntry->pageCount < ElfRoPageCache::kMaxPagesPerImage) {
                            const uint64_t phys = ownedFrame.get();
                            if (m_backend.retainFrame(phys)) {
                                if (!m_mapper.mapPage4KCached(userPml4Phys, pageVirt, phys,
                                        flags | kFlagShared, cachedPdVirt, cachedPt)) {
                                    (void)m_backend.freeFrame(phys);
                                    ok = false;
                                    return;
                                }
                                roCache->insertPage(*cacheEntry, pageVirt - loadBias, phys);
                                (void)ownedFrame.release();
                                continue;
                            }
                        }
                    }

                    if (!m_mapper.mapPage4KCached(
                            userPml4Phys, pageVirt, ownedFrame.get(), flags, cachedPdVirt, cachedPt)) {
                        ok = false;
                        return;
                    }
                    (void)ownedFrame.release();
                }
            });

        if (parseErr != victorios::elf::ParseError::Ok || !ok)
            return false;

        victorios::types::Span<const uint8_t> interpSpan { };
        if (victorios::elf::Elf64Parser::extractInterpSpan(elfImage, interpSpan)
            != victorios::elf::ParseError::Ok)
            return false;

        // Apply self-contained R_X86_64_RELATIVE relocations and seal PT_GNU_RELRO
        // for standalone static-PIE executables without an external interpreter.
        if (interpSpan.empty()) {
            uint16_t objectType = victorios::elf::kObjectTypeExec;
            if (victorios::elf::Elf64Parser::readObjectType(elfImage, objectType)
                != victorios::elf::ParseError::Ok)
                return false;
            const victorios::elf::Elf64Header header = victorios::elf::readElfStruct<victorios::elf::Elf64Header>(
                elfImage, 0U);
            bool hasDynamic = false;
            victorios::elf::Elf64ProgramHeader dynPh { };
            for (uint16_t i = 0U; i < header.phnum; ++i) {
                const size_t off = static_cast<size_t>(header.phoff)
                    + static_cast<size_t>(i) * sizeof(victorios::elf::Elf64ProgramHeader);
                const victorios::elf::Elf64ProgramHeader ph = victorios::elf::readElfStruct<victorios::elf::Elf64ProgramHeader>(
                    elfImage, off);
                if (ph.type == victorios::elf::kProgramTypeDynamic && ph.memsz > 0ULL) {
                    hasDynamic = true;
                    dynPh = ph;
                }
            }
            if (hasDynamic && objectType == victorios::elf::kObjectTypeDyn) {
                if (dynPh.filesz > elfImage.size() || dynPh.offset > elfImage.size() - dynPh.filesz)
                    return false;
                victorios::elf::DynamicInfo dyn { };
                const victorios::types::Span<const uint8_t> dynBytes(
                    elfImage.data() + static_cast<size_t>(dynPh.offset),
                    static_cast<size_t>(dynPh.filesz));
                if (victorios::elf::DynamicSectionParser::parse(dynBytes, dyn)
                    != victorios::elf::DynamicError::Ok)
                    return false;
                if (dyn.relaSize > 0ULL) {
                    if (dyn.relaEntrySize != sizeof(victorios::elf::Elf64Rela)
                        || (dyn.relaSize % sizeof(victorios::elf::Elf64Rela)) != 0ULL)
                        return false;
                    if (dyn.relaTab > UINT64_MAX - loadBias
                        || dyn.relaTab + loadBias > UINT64_MAX - dyn.relaSize)
                        return false;
                    const uint64_t relaCount = dyn.relaSize / sizeof(victorios::elf::Elf64Rela);
                    uint64_t cachedRelaPage = UINT64_MAX;
                    const uint8_t* cachedRelaPtr = nullptr;
                    uint64_t cachedTargetPage = UINT64_MAX;
                    uint8_t* cachedTargetPtr = nullptr;
                    for (uint64_t r = 0ULL; r < relaCount; ++r) {
                        const uint64_t entryVirt = dyn.relaTab + loadBias
                            + (r * sizeof(victorios::elf::Elf64Rela));
                        const uint64_t entryPage = entryVirt & ~(kPageSize4K - 1ULL);
                        const uint64_t entryOff = entryVirt & (kPageSize4K - 1ULL);
                        uint8_t rawRela[sizeof(victorios::elf::Elf64Rela)] { };
                        if (entryOff + sizeof(rawRela) <= kPageSize4K) {
                            if (entryPage != cachedRelaPage) {
                                uint64_t pPhys = 0ULL;
                                uint64_t pFlags = 0ULL;
                                if (!m_mapper.peekLeaf4K(userPml4Phys, entryPage, pPhys, pFlags)
                                    || (pFlags & kFlagPresent) == 0ULL)
                                    return false;
                                cachedRelaPtr = static_cast<const uint8_t*>(m_backend.physToVirt(pPhys));
                                if (cachedRelaPtr == nullptr)
                                    return false;
                                cachedRelaPage = entryPage;
                            }
                            __builtin_memcpy(rawRela, cachedRelaPtr + entryOff, sizeof(rawRela));
                        } else {
                            for (size_t b = 0U; b < sizeof(rawRela); ++b) {
                                const uint64_t byteVirt = entryVirt + b;
                                uint64_t pPhys = 0ULL;
                                uint64_t pFlags = 0ULL;
                                if (!m_mapper.peekLeaf4K(userPml4Phys,
                                        byteVirt & ~(kPageSize4K - 1ULL), pPhys, pFlags)
                                    || (pFlags & kFlagPresent) == 0ULL)
                                    return false;
                                const auto* pv = static_cast<const uint8_t*>(m_backend.physToVirt(pPhys));
                                if (pv == nullptr)
                                    return false;
                                rawRela[b] = pv[byteVirt & (kPageSize4K - 1ULL)];
                            }
                        }
                        const victorios::elf::Elf64Rela rela = victorios::elf::readElfStruct<victorios::elf::Elf64Rela>(
                            victorios::types::Span<const uint8_t>(rawRela, sizeof(rawRela)), 0U);
                        const uint32_t relType = static_cast<uint32_t>(rela.info & 0xFFFFFFFFULL);
                        if (relType == victorios::elf::kRelocNone)
                            continue;
                        if (relType != victorios::elf::kRelocRelative)
                            return false;
                        if (rela.offset > UINT64_MAX - loadBias
                            || rela.offset + loadBias > UINT64_MAX - 8ULL)
                            return false;
                        const uint64_t targetVirt = rela.offset + loadBias;
                        const uint64_t targetPage = targetVirt & ~(kPageSize4K - 1ULL);
                        const uint64_t targetOff = targetVirt & (kPageSize4K - 1ULL);
                        const uint64_t value = loadBias + static_cast<uint64_t>(rela.addend);
                        if (targetOff + sizeof(uint64_t) <= kPageSize4K) {
                            if (targetPage != cachedTargetPage) {
                                uint64_t pPhys = 0ULL;
                                uint64_t pFlags = 0ULL;
                                if (!m_mapper.peekLeaf4K(userPml4Phys, targetPage, pPhys, pFlags)
                                    || (pFlags & kFlagPresent) == 0ULL)
                                    return false;
                                if constexpr (CowPageFrameBackend<Backend>) {
                                    if ((pFlags & kFlagWritable) == 0ULL
                                        && (pFlags & kFlagCow) != 0ULL) {
                                        if (!resolveCowFault(userPml4Phys, targetPage)
                                            || !m_mapper.peekLeaf4K(
                                                userPml4Phys, targetPage, pPhys, pFlags))
                                            return false;
                                    }
                                }
                                if ((pFlags & kFlagWritable) == 0ULL)
                                    return false;
                                cachedTargetPtr = static_cast<uint8_t*>(m_backend.physToVirt(pPhys));
                                if (cachedTargetPtr == nullptr)
                                    return false;
                                cachedTargetPage = targetPage;
                            }
                            __builtin_memcpy(cachedTargetPtr + targetOff, &value, sizeof(uint64_t));
                        } else {
                            for (size_t b = 0U; b < 8U; ++b) {
                                const uint64_t byteVirt = targetVirt + b;
                                const uint64_t bytePage = byteVirt & ~(kPageSize4K - 1ULL);
                                uint64_t pPhys = 0ULL;
                                uint64_t pFlags = 0ULL;
                                if (!m_mapper.peekLeaf4K(userPml4Phys, bytePage, pPhys, pFlags)
                                    || (pFlags & kFlagPresent) == 0ULL)
                                    return false;
                                if constexpr (CowPageFrameBackend<Backend>) {
                                    if ((pFlags & kFlagWritable) == 0ULL
                                        && (pFlags & kFlagCow) != 0ULL) {
                                        if (!resolveCowFault(userPml4Phys, bytePage)
                                            || !m_mapper.peekLeaf4K(
                                                userPml4Phys, bytePage, pPhys, pFlags))
                                            return false;
                                    }
                                }
                                if ((pFlags & kFlagWritable) == 0ULL)
                                    return false;
                                auto* pv = static_cast<uint8_t*>(m_backend.physToVirt(pPhys));
                                if (pv == nullptr)
                                    return false;
                                pv[byteVirt & (kPageSize4K - 1ULL)] = static_cast<uint8_t>(
                                    (value >> (b * 8U)) & 0xFFULL);
                            }
                        }
                    }
                }
            }

            for (uint16_t i = 0U; i < header.phnum; ++i) {
                const size_t off = static_cast<size_t>(header.phoff)
                    + static_cast<size_t>(i) * sizeof(victorios::elf::Elf64ProgramHeader);
                const victorios::elf::Elf64ProgramHeader ph = victorios::elf::readElfStruct<victorios::elf::Elf64ProgramHeader>(
                    elfImage, off);
                if (ph.type != victorios::elf::kProgramTypeGnuRelro || ph.memsz == 0ULL)
                    continue;
                bool exactLoadMatch = false;
                for (uint16_t k = 0U; k < header.phnum; ++k) {
                    const size_t loff = static_cast<size_t>(header.phoff)
                        + static_cast<size_t>(k) * sizeof(victorios::elf::Elf64ProgramHeader);
                    const victorios::elf::Elf64ProgramHeader lph = victorios::elf::readElfStruct<victorios::elf::Elf64ProgramHeader>(
                        elfImage, loff);
                    if (lph.type == victorios::elf::kProgramTypeLoad && lph.vaddr == ph.vaddr
                        && lph.memsz == ph.memsz) {
                        exactLoadMatch = true;
                        break;
                    }
                }
                uint64_t relroStart = 0ULL;
                uint64_t relroEnd = 0ULL;
                if (!victorios::sys::computeRelroProtectionBounds(
                        ph.vaddr, ph.memsz, exactLoadMatch, relroStart, relroEnd))
                    return false;
                if (relroStart >= relroEnd)
                    continue;
                if (relroEnd > UINT64_MAX - loadBias)
                    return false;
                const uint64_t absStart = relroStart + loadBias;
                const uint64_t absEnd = relroEnd + loadBias;
                for (uint64_t pageVirt = absStart; pageVirt < absEnd; pageVirt += kPageSize4K) {
                    uint64_t pPhys = 0ULL;
                    uint64_t pFlags = 0ULL;
                    if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags)
                        || (pFlags & kFlagPresent) == 0ULL)
                        return false;
                    const uint64_t sealedFlags = (pFlags & ~(kFlagWritable | kFlagCow))
                        | kFlagNoExecute | kFlagRelroSealed;
                    if (!m_mapper.updateLeaf4KFlags(userPml4Phys, pageVirt, pPhys, sealedFlags))
                        return false;
                }
            }
        }

        outInfo.entryAddress = biasedEntry;
        outInfo.phdrVaddr = phInfo.phdrVaddr + loadBias;
        outInfo.phentSize = phInfo.phentSize;
        outInfo.phnum = phInfo.phnum;
        outInfo.loadBias = loadBias;
        outInfo.spanSize = loadSpan.virtualEnd - loadSpan.virtualStart;
        return true;
    }

    /// @brief Load and map a Ring-3 ELF64 executable image with strict Write-XOR-Execute (W^X) flags.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param elfImage Raw ELF64 image bytes to validate and map.
    /// @param outEntry Output virtual entry address parsed from the ELF64 header.
    /// @param loadBias Page-aligned bias added to every segment virtual address.
    /// @return True when all loadable segments map inside canonical user memory, or false on error.
    bool loadElf64(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        uint64_t& outEntry, uint64_t loadBias = 0ULL) noexcept
    {
        ElfLoadInfo info { };
        if (!loadElf64WithInfo(userPml4Phys, elfImage, info, loadBias))
            return false;
        outEntry = info.entryAddress;
        return true;
    }

    /// @brief Map a contiguous physical MemoryFrame region inside the shared buffer window.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned target address inside [kUserIpcBufferBase, kUserIpcBufferLimit).
    /// @param physBase 4 kB-aligned starting physical address of the backing MemoryFrame.
    /// @param sizeBytes Byte length of the physical region rounded up to 4 kB pages.
    /// @param writable True for read-write mapping, or false for read-only mapping.
    /// @param cacheDisable True for uncacheable `MMIO` mappings.
    /// @return True when all pages map cleanly with NX and User bits set, or false on error.
    bool mapSharedRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t physBase,
        uint64_t sizeBytes, bool writable, bool cacheDisable = false) noexcept
    {
        if (userPml4Phys == 0ULL || physBase == 0ULL || sizeBytes == 0ULL)
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL || (physBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;

        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserIpcBufferBase || virtBase >= kUserIpcBufferLimit
            || spanBytes > (kUserIpcBufferLimit - virtBase))
            return false;

        uint64_t flags = kFlagUser | kFlagNoExecute;
        if (writable)
            flags |= kFlagWritable;
        if (cacheDisable)
            flags |= kFlagCacheDisable | kFlagWriteThrough;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            if (!m_mapper.mapPage4K(userPml4Phys, virtBase + off, physBase + off, flags))
                return false;
        }
        return true;
    }

    /// @brief Map zeroed anonymous user pages inside `[kUserMmapBase, kUserMmapLimit)` with W^X.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` before freeing displaced frames.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param writable True for writable pages.
    /// @param executable True for executable pages (rejected when writable is true).
    /// @param shootdownFn Callback invoked for any overwritten virtual page before its old frame frees.
    /// @return True when all requested pages map cleanly, or false on W^X violation or error.
    template <typename ShootdownFn>
    bool mapAnonymousRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        bool writable, bool executable, ShootdownFn&& shootdownFn) noexcept
    {
        if (userPml4Phys == 0ULL || sizeBytes == 0ULL || (writable && executable))
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;

        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;

        uint64_t flags = kFlagUser;
        if (writable)
            flags |= kFlagWritable;
        if (!executable)
            flags |= kFlagNoExecute;

        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = virtBase + off;
            uint64_t oldPhys = 0ULL;
            uint64_t oldFlags = 0ULL;
            const bool hadLeaf = m_mapper.peekLeaf4K(userPml4Phys, pageVirt, oldPhys, oldFlags);
            OwnedFrame ownedFrame = allocateOwnedFrame();
            if (!ownedFrame || !m_mapper.mapPage4K(userPml4Phys, pageVirt, ownedFrame.get(), flags))
                return false;
            (void)ownedFrame.release();
            if (hadLeaf && oldPhys != 0ULL) {
                shootdownFn(pageVirt);
                if constexpr (CowPageFrameBackend<Backend>) {
                    (void)m_backend.freeFrame(oldPhys);
                } else if ((oldFlags & kFlagShared) == 0ULL) {
                    (void)m_backend.freeFrame(oldPhys);
                }
            }
        }
        return true;
    }

    /// @brief Map zeroed anonymous user pages inside `[kUserMmapBase, kUserMmapLimit)` with W^X.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param writable True for writable pages.
    /// @param executable True for executable pages (rejected when writable is true).
    /// @return True when all requested pages map cleanly, or false on W^X violation or error.
    bool mapAnonymousRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        bool writable, bool executable) noexcept
    {
        return mapAnonymousRegion(
            userPml4Phys, virtBase, sizeBytes, writable, executable, [](uint64_t) noexcept { });
    }

    /// @brief Unmap anonymous or `PROT_NONE` user pages inside `[kUserMmapBase, kUserMmapLimit)`.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` before freeing each frame.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param shootdownFn Callback invoked for every cleared leaf page before frame release.
    /// @return True when at least one leaf page was cleared and shot down.
    template <typename ShootdownFn>
    bool unmapAnonymousRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        ShootdownFn&& shootdownFn) noexcept
    {
        if (userPml4Phys == 0ULL || sizeBytes == 0ULL || (virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;
        bool anyUnmapped = false;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = virtBase + off;
            uint64_t phys = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.clearLeaf4KAndGetPhys(userPml4Phys, pageVirt, phys, flags))
                continue;
            shootdownFn(pageVirt);
            if constexpr (CowPageFrameBackend<Backend>) {
                (void)m_backend.freeFrame(phys);
            } else if ((flags & kFlagShared) == 0ULL) {
                (void)m_backend.freeFrame(phys);
            }
            anyUnmapped = true;
        }
        return anyUnmapped;
    }

    /// @brief Unmap anonymous or `PROT_NONE` user pages using batched range shootdowns.
    /// @tparam RangeShootdownFn Callable invoked as `shootdownRangeFn(vaStart, pageCount)`.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param shootdownRangeFn Callback invoked once per batch before freeing frames.
    /// @param outUnmappedPages Optional output receiving total unmapped page count.
    /// @return True when at least one leaf page was cleared and released.
    template <typename RangeShootdownFn>
    bool unmapAnonymousRegionRange(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        RangeShootdownFn&& shootdownRangeFn, uint64_t* outUnmappedPages = nullptr) noexcept
    {
        if (outUnmappedPages != nullptr)
            *outUnmappedPages = 0ULL;
        if (userPml4Phys == 0ULL || sizeBytes == 0ULL || (virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;

        constexpr size_t kMaxBatchPages = 64U;
        uint64_t batchPhys[kMaxBatchPages] { };
        uint64_t batchFlags[kMaxBatchPages] { };
        size_t batchCount = 0U;
        uint64_t batchFirstVa = 0ULL;
        uint64_t batchLastVa = 0ULL;
        uint64_t totalUnmapped = 0ULL;

        auto flushBatch = [&]() noexcept {
            if (batchCount == 0U)
                return;
            const uint64_t spanPages = ((batchLastVa - batchFirstVa) / kPageSize4K) + 1ULL;
            shootdownRangeFn(batchFirstVa, spanPages);
            for (size_t i = 0U; i < batchCount; ++i) {
                if constexpr (CowPageFrameBackend<Backend>) {
                    (void)m_backend.freeFrame(batchPhys[i]);
                } else if ((batchFlags[i] & kFlagShared) == 0ULL) {
                    (void)m_backend.freeFrame(batchPhys[i]);
                }
            }
            batchCount = 0U;
        };

        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = virtBase + off;
            uint64_t phys = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.clearLeaf4KAndGetPhys(userPml4Phys, pageVirt, phys, flags))
                continue;
            if (batchCount == 0U)
                batchFirstVa = pageVirt;
            batchLastVa = pageVirt;
            batchPhys[batchCount] = phys;
            batchFlags[batchCount] = flags;
            ++batchCount;
            ++totalUnmapped;
            if (batchCount == kMaxBatchPages)
                flushBatch();
        }
        flushBatch();

        if (outUnmappedPages != nullptr)
            *outUnmappedPages = totalUnmapped;
        return totalUnmapped > 0ULL;
    }

    /// @brief Unmap anonymous user pages inside `[kUserMmapBase, kUserMmapLimit)` and free their frames.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @return True when at least one leaf page was cleared and released.
    bool unmapAnonymousRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes) noexcept
    {
        return unmapAnonymousRegion(userPml4Phys, virtBase, sizeBytes, [](uint64_t) noexcept { });
    }

    /// @brief Update protection flags on user pages inside the anonymous `mmap` window with W^X.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` after updating each leaf.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param prot Protection mask (`1` read, `2` write, `4` execute, `0` none).
    /// @param shootdownFn Callback invoked for every updated leaf page.
    /// @param outPermDenied Optional output flag set true when a read-only shared page denied `PROT_WRITE`.
    /// @return True when every covered page existed, obeyed W^X, and updated cleanly.
    template <typename ShootdownFn>
    bool protectRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        uint32_t prot, ShootdownFn&& shootdownFn, bool* outPermDenied = nullptr) noexcept
        requires CowPageFrameBackend<Backend>
    {
        if (outPermDenied != nullptr)
            *outPermDenied = false;
        if (userPml4Phys == 0ULL || sizeBytes == 0ULL || (virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        const bool sealRelro = (prot & victorios::sys::kVmProtSealRelro) != 0ULL;
        const uint32_t baseProt = prot & 7U;
        if (sealRelro) {
            if (prot != (1U | static_cast<uint32_t>(victorios::sys::kVmProtSealRelro)))
                return false;
        } else if ((prot & ~7U) != 0U || ((prot & 2U) != 0U && (prot & 4U) != 0U)) {
            return false;
        }
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;

        const bool wantsWrite = (baseProt & 2U) != 0U;
        // Pre-validate every leaf page before mutating any entry.
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            uint64_t phys = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.peekLeaf4K(userPml4Phys, virtBase + off, phys, flags))
                return false;
            if ((flags & kFlagRelroSealed) != 0ULL && (baseProt & 6U) != 0U) {
                if (outPermDenied != nullptr)
                    *outPermDenied = true;
                return false;
            }
            if (wantsWrite && (flags & kFlagShared) != 0ULL
                && (flags & kFlagSharedMaxWrite) == 0ULL) {
                if (outPermDenied != nullptr)
                    *outPermDenied = true;
                return false;
            }
        }

        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = virtBase + off;
            uint64_t phys = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, phys, flags))
                return false;

            if (wantsWrite && (flags & kFlagCow) != 0ULL
                && !resolveCowFault(userPml4Phys, pageVirt))
                return false;
            if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, phys, flags))
                return false;

            uint64_t newFlags = kFlagUser;
            if (wantsWrite)
                newFlags |= kFlagWritable;
            if ((baseProt & 4U) == 0U)
                newFlags |= kFlagNoExecute;
            if ((flags & kFlagShared) != 0ULL)
                newFlags |= (flags & (kFlagShared | kFlagSharedMaxWrite));
            newFlags |= (flags & kFlagRelroSealed);
            if (sealRelro)
                newFlags |= kFlagRelroSealed;
            if (baseProt != 0U)
                newFlags |= kFlagPresent;
            if (!m_mapper.updateLeaf4KFlags(userPml4Phys, pageVirt, phys, newFlags))
                return false;
            shootdownFn(pageVirt);
        }
        return true;
    }

    /// @brief Update protection flags on user pages and emit one range `TLB` shootdown.
    /// @tparam RangeShootdownFn Callable invoked as `shootdownRangeFn(vaStart, pageCount)`.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param prot Protection mask (`1` read, `2` write, `4` execute, `0` none).
    /// @param shootdownRangeFn Callback invoked once after updating all covered pages.
    /// @param outPermDenied Optional output flag set true when a read-only shared page denied `PROT_WRITE`.
    /// @return True when every covered page existed, obeyed W^X, and updated cleanly.
    template <typename RangeShootdownFn>
    bool protectRegionRange(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        uint32_t prot, RangeShootdownFn&& shootdownRangeFn, bool* outPermDenied = nullptr) noexcept
        requires CowPageFrameBackend<Backend>
    {
        const bool ok = protectRegion(
            userPml4Phys, virtBase, sizeBytes, prot, [](uint64_t) noexcept { }, outPermDenied);
        if (!ok)
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        shootdownRangeFn(virtBase, spanBytes / kPageSize4K);
        return true;
    }

    /// @brief Update protection flags on user pages inside the anonymous `mmap` window with W^X.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param prot Protection mask (`1` read, `2` write, `4` execute, `0` none).
    /// @return True when every covered page existed, obeyed W^X, and updated cleanly.
    bool protectRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        uint32_t prot) noexcept
        requires CowPageFrameBackend<Backend>
    {
        return protectRegion(userPml4Phys, virtBase, sizeBytes, prot, [](uint64_t) noexcept { });
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages inside the anonymous mmap window.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param physBase 4 kB-aligned starting physical address of the shared backing frames.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param writable True to map pages writable (`PROT_WRITE`); always NX and shared.
    /// @return True when all pages map cleanly with User + NX + shared flags (plus `kFlagWritable` when `writable`).
    bool mapSharedPhysRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t physBase,
        uint64_t sizeBytes, bool writable = true) noexcept
    {
        if (userPml4Phys == 0ULL || physBase == 0ULL || sizeBytes == 0ULL)
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL || (physBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;
        uint64_t flags = kFlagUser | kFlagNoExecute | kFlagShared;
        if (writable)
            flags |= kFlagWritable | kFlagSharedMaxWrite;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t phys = physBase + off;
            if constexpr (CowPageFrameBackend<Backend>) {
                if (!m_backend.retainFrame(phys))
                    return false;
            }
            if (!m_mapper.mapPage4K(userPml4Phys, virtBase + off, phys, flags)) {
                if constexpr (CowPageFrameBackend<Backend>)
                    (void)m_backend.freeFrame(phys);
                return false;
            }
        }
        return true;
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages from an explicit frame list.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` before freeing displaced frames.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param physPages Array of 4 kB-aligned physical frame addresses; zero entries are left unmapped.
    /// @param arrayLen Number of valid entries in `physPages`; pages past it stay unmapped.
    /// @param pageCount Number of pages in the mapping.
    /// @param writable True to map pages writable (`PROT_WRITE`).
    /// @param executable True to map pages executable (`PROT_EXEC`); rejected when `writable` is true.
    /// @param shootdownFn Callback invoked for any overwritten virtual page before its old frame frees.
    /// @param maxWritable True when the backing capability permits future `PROT_WRITE` upgrades.
    /// @return True when all listed pages map cleanly with W^X and shared flags.
    template <typename ShootdownFn>
    bool mapSharedPhysArray(uint64_t userPml4Phys, uint64_t virtBase, const uint64_t* physPages,
        uint64_t arrayLen, uint64_t pageCount, bool writable, bool executable,
        ShootdownFn&& shootdownFn, bool maxWritable) noexcept
    {
        if (userPml4Phys == 0ULL || pageCount == 0ULL || (writable && executable)
            || (writable && !maxWritable))
            return false;
        if (arrayLen > 0ULL && physPages == nullptr)
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        if (pageCount > (kUserMmapLimit - kUserMmapBase) / kPageSize4K)
            return false;
        const uint64_t spanBytes = pageCount * kPageSize4K;
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;
        uint64_t flags = kFlagUser | kFlagShared;
        if (maxWritable)
            flags |= kFlagSharedMaxWrite;
        if (writable)
            flags |= kFlagWritable;
        if (!executable)
            flags |= kFlagNoExecute;
        for (uint64_t i = 0ULL; i < pageCount; ++i) {
            const uint64_t phys = i < arrayLen ? physPages[i] : 0ULL;
            if (phys == 0ULL)
                continue;
            if ((phys & (kPageSize4K - 1ULL)) != 0ULL)
                return false;
            const uint64_t pageVirt = virtBase + i * kPageSize4K;
            uint64_t oldPhys = 0ULL;
            uint64_t oldFlags = 0ULL;
            const bool hadLeaf = m_mapper.peekLeaf4K(userPml4Phys, pageVirt, oldPhys, oldFlags);
            if constexpr (CowPageFrameBackend<Backend>) {
                if (!m_backend.retainFrame(phys))
                    return false;
            }
            if (!m_mapper.mapPage4K(userPml4Phys, pageVirt, phys, flags)) {
                if constexpr (CowPageFrameBackend<Backend>)
                    (void)m_backend.freeFrame(phys);
                return false;
            }
            if (hadLeaf && oldPhys != 0ULL) {
                shootdownFn(pageVirt);
                if constexpr (CowPageFrameBackend<Backend>) {
                    (void)m_backend.freeFrame(oldPhys);
                } else if ((oldFlags & kFlagShared) == 0ULL) {
                    (void)m_backend.freeFrame(oldPhys);
                }
            }
        }
        return true;
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages from an explicit frame list.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` before freeing displaced frames.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param physPages Array of 4 kB-aligned physical frame addresses; zero entries are left unmapped.
    /// @param arrayLen Number of valid entries in `physPages`; pages past it stay unmapped.
    /// @param pageCount Number of pages in the mapping.
    /// @param writable True to map pages writable (`PROT_WRITE`).
    /// @param executable True to map pages executable (`PROT_EXEC`); rejected when `writable` is true.
    /// @param shootdownFn Callback invoked for any overwritten virtual page before its old frame frees.
    /// @return True when all listed pages map cleanly with W^X and shared flags.
    template <typename ShootdownFn>
    bool mapSharedPhysArray(uint64_t userPml4Phys, uint64_t virtBase, const uint64_t* physPages,
        uint64_t arrayLen, uint64_t pageCount, bool writable, bool executable,
        ShootdownFn&& shootdownFn) noexcept
    {
        return mapSharedPhysArray(userPml4Phys, virtBase, physPages, arrayLen, pageCount, writable,
            executable, static_cast<ShootdownFn&&>(shootdownFn), writable);
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages from an explicit frame list.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param physPages Array of 4 kB-aligned physical frame addresses; zero entries are left unmapped.
    /// @param arrayLen Number of valid entries in `physPages`; pages past it stay unmapped.
    /// @param pageCount Number of pages in the mapping.
    /// @param writable True to map pages writable (`PROT_WRITE`); always NX and shared.
    /// @return True when all listed pages map cleanly with User + NX + shared flags (plus `kFlagWritable` when `writable`).
    bool mapSharedPhysArray(uint64_t userPml4Phys, uint64_t virtBase, const uint64_t* physPages,
        uint64_t arrayLen, uint64_t pageCount, bool writable = true) noexcept
    {
        return mapSharedPhysArray(userPml4Phys, virtBase, physPages, arrayLen, pageCount, writable, false, [](uint64_t) noexcept { }, writable);
    }

    /// @brief Free all lower-half user frames and page tables owned by userPml4Phys.
    /// @param userPml4Phys Physical address of the exiting user PML4 table.
    /// @return True when userPml4Phys was valid and reclaimed cleanly.
    bool destroyUserSpace(uint64_t userPml4Phys) noexcept
    {
        return m_mapper.destroyLowerHalf(
            userPml4Phys, kKernelPml4StartIndex, kUserIpcBufferBase, kUserIpcBufferLimit);
    }

    /// @brief Clone lower-half user pages from srcPml4Phys into a fresh user PML4 table.
    /// @param srcPml4Phys Physical root PML4 of the parent user address space.
    /// @param kernelPml4Phys Physical root PML4 supplying upper-half kernel entries `[256..511]`.
    /// @param skipVirtPage Single 4 kB virtual page excluded from cloning (`IPC` client buffer).
    /// @return Physical address of the cloned child PML4 table, or zero on error or exhaustion.
    uint64_t cloneUserSpace(uint64_t srcPml4Phys, uint64_t kernelPml4Phys,
        uint64_t skipVirtPage) noexcept
    {
        if (srcPml4Phys == 0ULL || kernelPml4Phys == 0ULL)
            return 0ULL;

        const uint64_t dstPml4 = create(kernelPml4Phys);
        if (dstPml4 == 0ULL)
            return 0ULL;
        auto cleanup = victorios::types::makeScopeExit([&]() noexcept { (void)destroyUserSpace(dstPml4); });

        bool ok = true;
        m_mapper.forEachLeaf4K(srcPml4Phys, kKernelPml4StartIndex,
            [&](uint64_t virt, uint64_t srcPhys, uint64_t flags) {
                if (!ok || virt == skipVirtPage
                    || (virt >= kUserIpcBufferBase && virt < kUserIpcBufferLimit))
                    return;
                OwnedFrame ownedCopy = allocateOwnedFrame();
                if (!ownedCopy) {
                    ok = false;
                    return;
                }
                const auto* srcBytes = static_cast<const uint8_t*>(m_backend.physToVirt(srcPhys));
                auto* dstBytes = static_cast<uint8_t*>(m_backend.physToVirt(ownedCopy.get()));
                if (srcBytes == nullptr || dstBytes == nullptr) {
                    ok = false;
                    return;
                }
                __builtin_memcpy(dstBytes, srcBytes, kPageSize4K);

                if (!m_mapper.mapPage4K(dstPml4, virt, ownedCopy.get(), flags & ~kFlagPresent)) {
                    ok = false;
                    return;
                }
                (void)ownedCopy.release();
            });

        if (!ok)
            return 0ULL;
        cleanup.dismiss();
        return dstPml4;
    }

    /// @brief Clone lower-half user pages using shared Copy-on-Write (`CoW`) page mappings.
    /// @param srcPml4Phys Physical root PML4 of the parent user address space.
    /// @param kernelPml4Phys Physical root PML4 supplying upper-half kernel entries `[256..511]`.
    /// @param skipVirtPage Single 4 kB virtual page excluded from cloning (`IPC` client buffer).
    /// @return Physical address of the cloned child PML4 table, or zero on error or exhaustion.
    uint64_t cloneUserSpaceCow(uint64_t srcPml4Phys, uint64_t kernelPml4Phys,
        uint64_t skipVirtPage) noexcept
        requires CowPageFrameBackend<Backend>
    {
        if (srcPml4Phys == 0ULL || kernelPml4Phys == 0ULL)
            return 0ULL;

        const uint64_t dstPml4 = create(kernelPml4Phys);
        if (dstPml4 == 0ULL)
            return 0ULL;
        auto cleanup = victorios::types::makeScopeExit([&]() noexcept { (void)destroyUserSpace(dstPml4); });

        const bool ok = m_mapper.cloneLowerHalfLeaves(srcPml4Phys, dstPml4, kKernelPml4StartIndex,
            skipVirtPage, kUserIpcBufferBase, kUserIpcBufferLimit,
            [&](uint64_t srcPhys, uint64_t flags, uint64_t& dstPte, uint64_t& updatedSrcPte) noexcept {
                if (!m_backend.retainFrame(srcPhys))
                    return false;
                const bool isShared = (flags & kFlagShared) != 0ULL;
                const bool trackCow = !isShared && (flags & (kFlagWritable | kFlagCow)) != 0ULL;
                const uint64_t mappedFlags = trackCow
                    ? ((flags & ~(kFlagPresent | kFlagWritable)) | kFlagCow)
                    : (flags & ~kFlagPresent);
                dstPte = (srcPhys & kPageAddressMask) | (mappedFlags | kFlagPresent);
                if (trackCow)
                    updatedSrcPte = dstPte;
                return true;
            });

        if (!ok)
            return 0ULL;
        cleanup.dismiss();
        return dstPml4;
    }

    /// @brief Resolve a Copy-on-Write (`CoW`) write page fault inside a user address space.
    /// @param userPml4Phys Physical root PML4 of the faulting user address space.
    /// @param faultAddr Faulting lower-half virtual address from CR2.
    /// @return True when the faulting `CoW` page becomes writable, or false for genuine faults.
    bool resolveCowFault(uint64_t userPml4Phys, uint64_t faultAddr) noexcept
        requires CowPageFrameBackend<Backend>
    {
        if (userPml4Phys == 0ULL || faultAddr >= kUserCanonicalLimit)
            return false;

        const uint64_t pageVirt = faultAddr & ~(kPageSize4K - 1ULL);
        uint64_t phys = 0ULL;
        uint64_t flags = 0ULL;
        if (!m_mapper.translate(userPml4Phys, pageVirt, phys, flags))
            return false;
        if ((flags & kFlagPresent) == 0ULL || (flags & kFlagCow) == 0ULL)
            return false;

        const uint64_t writableFlags = (flags & ~(kFlagPresent | kFlagCow)) | kFlagWritable;
        if (m_backend.frameRefCount(phys) <= 1U)
            return m_mapper.updateLeaf4K(userPml4Phys, pageVirt, phys, writableFlags);

        OwnedFrame ownedNewFrame = allocateOwnedFrame();
        if (!ownedNewFrame)
            return false;

        const auto* srcBytes = static_cast<const uint8_t*>(m_backend.physToVirt(phys));
        auto* dstBytes = static_cast<uint8_t*>(m_backend.physToVirt(ownedNewFrame.get()));
        if (srcBytes == nullptr || dstBytes == nullptr)
            return false;
        __builtin_memcpy(dstBytes, srcBytes, kPageSize4K);

        if (!m_mapper.updateLeaf4K(userPml4Phys, pageVirt, ownedNewFrame.get(), writableFlags))
            return false;
        (void)ownedNewFrame.release();
        (void)m_backend.freeFrame(phys);
        return true;
    }

    /// @brief Map a 4 kB physical frame into the shared user buffer window with Write-XOR-Execute permissions.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtAddr 4 kB-aligned target address inside [kUserIpcBufferBase, kUserIpcBufferLimit).
    /// @param physAddr 4 kB-aligned physical address of the backing MemoryFrame.
    /// @param writable True for read-write mapping, or false for read-only mapping.
    /// @return True when mapped cleanly with NX and User bits set, or false on invalid input.
    bool mapSharedFrame(uint64_t userPml4Phys, uint64_t virtAddr, uint64_t physAddr,
        bool writable) noexcept
    {
        if (userPml4Phys == 0ULL || physAddr == 0ULL)
            return false;
        if ((virtAddr & (kPageSize4K - 1ULL)) != 0ULL || (physAddr & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        if (virtAddr < kUserIpcBufferBase || virtAddr >= kUserIpcBufferLimit)
            return false;

        uint64_t flags = kFlagUser | kFlagNoExecute;
        if (writable)
            flags |= kFlagWritable;
        return m_mapper.mapPage4K(userPml4Phys, virtAddr, physAddr, flags);
    }

    /// @brief Unmap a previously mapped 4 kB shared user buffer page.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtAddr 4 kB-aligned virtual address inside [kUserIpcBufferBase, kUserIpcBufferLimit).
    /// @return True when unmapped cleanly, or false on invalid address or missing mapping.
    bool unmapSharedFrame(uint64_t userPml4Phys, uint64_t virtAddr) noexcept
    {
        if (userPml4Phys == 0ULL || (virtAddr & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        if (virtAddr < kUserIpcBufferBase || virtAddr >= kUserIpcBufferLimit)
            return false;
        return m_mapper.unmapPage4K(userPml4Phys, virtAddr);
    }

private:
    /// @brief Frame deleter policy releasing an allocated physical frame back to `Backend`.
    struct FrameDeleter {
        /// @brief Backend instance used to free unowned physical frames.
        Backend* backend { nullptr };

        /// @brief Release `phys` when non-zero and `backend` is valid.
        /// @param phys 4 kB-aligned physical frame address to release.
        void operator()(uint64_t phys) const noexcept
        {
            if (backend != nullptr && phys != 0ULL)
                (void)backend->freeFrame(phys);
        }
    };

    /// @brief Move-only guard owning a physical 4 kB frame until mapped into page tables.
    using OwnedFrame = victorios::types::OwnedResource<uint64_t, FrameDeleter, 0ULL>;

    /// @brief Allocate one zeroed physical frame wrapped in an OwnedFrame guard.
    /// @return OwnedFrame managing the allocated physical frame, or empty on exhaustion.
    OwnedFrame allocateOwnedFrame() noexcept
    {
        return OwnedFrame(m_backend.allocateZeroedFrame(), FrameDeleter { &m_backend });
    }

    /// @brief Allocate one raw frame when supported, or fall back to a zeroed frame.
    /// @return OwnedFrame managing the allocated physical frame, or empty on exhaustion.
    OwnedFrame allocateRawOrZeroedFrame() noexcept
    {
        if constexpr (RawPageFrameBackend<Backend>)
            return OwnedFrame(m_backend.allocateRawFrame(), FrameDeleter { &m_backend });
        else
            return allocateOwnedFrame();
    }

    /// @brief Align a byte size upward to a 4 kB page boundary.
    /// @param bytes Input byte length.
    /// @return Page-aligned byte length greater than or equal to bytes.
    static constexpr uint64_t alignUp(uint64_t bytes) noexcept
    {
        return (bytes + kPageSize4K - 1ULL) & ~(kPageSize4K - 1ULL);
    }

    /// @brief Frame allocator and translation backend.
    Backend& m_backend;
    /// @brief 4-level page table mapper operating on m_backend.
    PageTableMapper<Backend> m_mapper;
};

} // namespace victorios::mm
