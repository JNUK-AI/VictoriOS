#pragma once

#include "victorios/elf/DynamicSection.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/RelocateOps.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/mm/UserSpaceCow.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding Ring-3 ELF64 segment loader for Page Map Level 4 (`PML4`) spaces and Position-Independent
/// Executable (`PIE`) images.
namespace victorios::elf {

/// @brief Loader mapping validated ELF64 images into isolated Ring-3 address spaces with strict W^X.
/// @tparam Backend Frame allocator and physical-to-virtual translator satisfying `victorios::mm::PageFrameBackend`.
/// @satisfies VICTORIOS-ELF-001-14
template <victorios::mm::PageFrameBackend Backend> class UserElfLoader {
public:
    /// @brief Construct a `UserElfLoader` bound to a frame backend.
    /// @param backend Frame backend supplying page-table and segment frames.
    explicit constexpr UserElfLoader(Backend& backend) noexcept
        : m_backend(backend)
        , m_mapper(backend)
        , m_cow(backend, m_mapper)
    {
    }

    /// @brief Load and map a Ring-3 ELF64 executable image with strict Write-XOR-Execute (W^X) flags.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param elfImage Raw ELF64 image bytes to validate and map.
    /// @param outInfo Output `ElfLoadInfo` receiving entry address and program header geometry.
    /// @param opts Load bias, optional read-only frame cache, and optional zero page.
    /// @return True when all loadable segments map inside canonical user memory, or false on error.
    bool loadElf64WithInfo(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        victorios::mm::ElfLoadInfo& outInfo, const victorios::mm::ElfLoadOptions& opts = {}) const noexcept
    {
        LoadSpan loadSpan {};
        ProgramHeaderInfo phInfo {};
        if (!validateElfLoadInputs(userPml4Phys, elfImage, opts.loadBias, loadSpan, phInfo))
            return false;

        if (!prevalidateElfSegmentsForLoad(userPml4Phys, elfImage, opts.loadBias))
            return false;

        ElfSegmentLoadContext segCtx { userPml4Phys, opts.loadBias, opts.roCache,
            findRoCacheEntry(elfImage, opts.roCache), opts.zeroPagePhys };
        bool ok                   = true;
        const ParseError parseErr = Elf64Parser::forEachLoadSegment(
            elfImage, [&](const Elf64ProgramHeader& ph, victorios::types::Span<const uint8_t> payload) {
                if (!ok || (ph.memsz == 0ULL))
                    return;
                if (!mapElfLoadSegment(segCtx, ph, payload))
                    ok = false;
            });
        const uint64_t loadPageStart = (loadSpan.virtualStart & ~(victorios::mm::kPageSize4K - 1ULL)) + opts.loadBias;
        const uint64_t loadPageEnd
            = victorios::mm::UserSpaceCowOps<Backend>::alignUp(loadSpan.virtualEnd) + opts.loadBias;
        if ((parseErr != ParseError::Ok) || !ok) {
            m_cow.rollbackNewUserRange(userPml4Phys, loadPageStart, loadPageEnd - loadPageStart);
            return false;
        }

        if (!applyStaticPiePostLoad(userPml4Phys, elfImage, opts.loadBias)) {
            m_cow.rollbackNewUserRange(userPml4Phys, loadPageStart, loadPageEnd - loadPageStart);
            return false;
        }

        outInfo.entryAddress = loadSpan.entryAddress + opts.loadBias;
        outInfo.phdrVaddr    = phInfo.phdrVaddr + opts.loadBias;
        outInfo.phentSize    = phInfo.phentSize;
        outInfo.phnum        = phInfo.phnum;
        outInfo.loadBias     = opts.loadBias;
        outInfo.spanSize     = loadSpan.virtualEnd - loadSpan.virtualStart;
        return true;
    }

    /// @brief Load and map a Ring-3 ELF64 executable image with strict Write-XOR-Execute (W^X) flags.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param elfImage Raw ELF64 image bytes to validate and map.
    /// @param outEntry Output virtual entry address parsed from the ELF64 header.
    /// @param loadBias Page-aligned bias added to every segment virtual address.
    /// @return True when all loadable segments map inside canonical user memory, or false on error.
    bool loadElf64(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage, uint64_t& outEntry,
        uint64_t loadBias = 0ULL) const noexcept
    {
        victorios::mm::ElfLoadInfo info {};
        if (!loadElf64WithInfo(userPml4Phys, elfImage, info, victorios::mm::ElfLoadOptions { loadBias, nullptr, 0ULL }))
            return false;
        outEntry = info.entryAddress;
        return true;
    }

private:
    /// @brief Shared context for mapping ELF64 `PT_LOAD` segments.
    /// @satisfies VICTORIOS-ELF-001-14
    struct ElfSegmentLoadContext {
        /// @brief Physical address of the target user PML4 table.
        uint64_t userPml4Phys { 0ULL };
        /// @brief Page-aligned load bias for the ELF64 image.
        uint64_t loadBias { 0ULL };
        /// @brief Optional read-only frame cache for `ET_DYN` images.
        victorios::mm::ElfRoPageCache* roCache { nullptr };
        /// @brief Active cache slot for this image, or `nullptr`.
        victorios::mm::ElfRoPageCache::Entry* cacheEntry { nullptr };
        /// @brief Optional shared zero frame physical address for `CoW` `.bss` pages.
        uint64_t zeroPagePhys { 0ULL };
    };

    /// @brief Per-segment geometry and flags for mapping one ELF64 `PT_LOAD` segment.
    /// @satisfies VICTORIOS-ELF-001-14
    struct ElfSegmentWindow {
        /// @brief Target leaf flags for segment pages.
        uint64_t flags { 0ULL };
        /// @brief Biased virtual start of file-backed bytes.
        uint64_t segDataStart { 0ULL };
        /// @brief Biased exclusive virtual end of file-backed bytes.
        uint64_t segDataEnd { 0ULL };
        /// @brief True when the segment is writable.
        bool isWritable { false };
        /// @brief True when read-only cache lookup and insertion are enabled.
        bool useRoCache { false };
    };

    /// @brief Single-page read/write cursor used during static position-independent relocation patching.
    /// @satisfies VICTORIOS-ELF-001-14
    struct UserPageCursor {
        /// @brief Cached 4 kB-aligned virtual page address, or `UINT64_MAX` when empty.
        uint64_t pageVirt { UINT64_MAX };
        /// @brief Mapped virtual pointer to the cached page frame.
        uint8_t* pagePtr { nullptr };
    };

    /// @brief Check that biased ELF virtual span and entry point lie inside canonical user memory.
    /// @param span Validated ELF64 load span.
    /// @param loadBias Page-aligned load bias.
    /// @return True when biased start, end, and entry fit without overflow.
    static bool isBiasedSpanCanonical(const LoadSpan& span, uint64_t loadBias) noexcept
    {
        if ((span.virtualEnd > UINT64_MAX - loadBias) || (span.entryAddress > UINT64_MAX - loadBias))
            return false;
        const uint64_t biasedStart = span.virtualStart + loadBias;
        const uint64_t biasedEnd   = span.virtualEnd + loadBias;
        const uint64_t biasedEntry = span.entryAddress + loadBias;
        const bool overlapsIpc
            = (biasedStart < victorios::mm::kUserIpcBufferLimit) && (biasedEnd > victorios::mm::kUserIpcBufferBase);
        const uint64_t limit = victorios::mm::kUserCanonicalLimit - victorios::mm::kPageSize4K;
        return (biasedEntry >= victorios::mm::kPageSize4K) && (biasedEntry < limit)
            && (biasedStart >= victorios::mm::kPageSize4K) && (biasedEnd <= limit) && !overlapsIpc;
    }

    /// @brief Validate ELF64 image geometry and biased canonical user bounds.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param loadBias Page-aligned load bias.
    /// @param outSpan Receives the validated `LoadSpan`.
    /// @param outPhInfo Receives the validated `ProgramHeaderInfo`.
    /// @return True when image and biased bounds are valid.
    static bool validateElfLoadInputs(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        uint64_t loadBias, LoadSpan& outSpan, ProgramHeaderInfo& outPhInfo) noexcept
    {
        if ((userPml4Phys == 0ULL) || elfImage.empty() || ((loadBias & (victorios::mm::kPageSize4K - 1ULL)) != 0ULL)
            || (loadBias >= victorios::mm::kUserCanonicalLimit))
            return false;
        if (Elf64Parser::computeLoadSpan(elfImage, outSpan) != ParseError::Ok)
            return false;
        if (!isBiasedSpanCanonical(outSpan, loadBias))
            return false;
        if (Elf64Parser::extractProgramHeaderInfo(elfImage, outPhInfo) != ParseError::Ok)
            return false;
        return outPhInfo.phdrVaddr <= UINT64_MAX - loadBias;
    }

    /// @brief Pre-validate W^X flags and non-overlap before mapping any ELF64 `PT_LOAD` page.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param loadBias Page-aligned bias added to segment virtual addresses.
    /// @return True when every `PT_LOAD` segment obeys W^X and does not overlap existing leaves.
    bool prevalidateElfSegmentsForLoad(
        uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage, uint64_t loadBias) const noexcept
    {
        bool valid                = true;
        const ParseError parseErr = Elf64Parser::forEachLoadSegment(
            elfImage, [&](const Elf64ProgramHeader& ph, victorios::types::Span<const uint8_t>) {
                if (!valid || (ph.memsz == 0ULL))
                    return;
                const bool isWritable = (ph.flags & kSegmentFlagWrite) != 0U;
                const bool isExec     = (ph.flags & kSegmentFlagExec) != 0U;
                if (isWritable && isExec) {
                    valid = false;
                    return;
                }
                const uint64_t pageStart = (ph.vaddr & ~(victorios::mm::kPageSize4K - 1ULL)) + loadBias;
                const uint64_t pageEnd
                    = victorios::mm::UserSpaceCowOps<Backend>::alignUp(ph.vaddr + ph.memsz) + loadBias;
                for (uint64_t pageVirt = pageStart; pageVirt < pageEnd; pageVirt += victorios::mm::kPageSize4K) {
                    uint64_t tmpPhys  = 0ULL;
                    uint64_t tmpFlags = 0ULL;
                    if (m_mapper.peekLeaf4K(userPml4Phys, pageVirt, tmpPhys, tmpFlags)) {
                        valid = false;
                        return;
                    }
                }
            });
        return (parseErr == ParseError::Ok) && valid;
    }

    /// @brief Locate or allocate an `ElfRoPageCache` slot for an `ET_DYN` image.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param roCache Optional read-only frame cache.
    /// @return Active cache entry pointer, or `nullptr` when caching is disabled.
    static victorios::mm::ElfRoPageCache::Entry* findRoCacheEntry(
        victorios::types::Span<const uint8_t> elfImage, victorios::mm::ElfRoPageCache* roCache) noexcept
    {
        if constexpr (victorios::mm::CowPageFrameBackend<Backend>) {
            uint16_t objectType = kObjectTypeExec;
            if ((roCache != nullptr) && (Elf64Parser::readObjectType(elfImage, objectType) == ParseError::Ok)
                && (objectType == kObjectTypeDyn)) {
                return roCache->findOrCreateEntry(elfImage.data(), elfImage.size());
            }
        }
        return nullptr;
    }

    /// @brief Map one cached read-only frame when present in `roCache`.
    /// @param ctx Active ELF segment load context.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param flags Target leaf flags.
    /// @param cache Leaf table cache for contiguous mappings.
    /// @param outMapped Set true when the page was mapped from cache.
    /// @return True on success (hit or miss), or false on retention/mapping failure.
    bool tryMapCachedRoPage(const ElfSegmentLoadContext& ctx, uint64_t pageVirt, uint64_t flags,
        victorios::mm::LeafTableCache& cache, bool& outMapped) const noexcept
    {
        outMapped = false;
        if constexpr (victorios::mm::CowPageFrameBackend<Backend>) {
            const uint64_t cachedPhys = ctx.roCache->lookupPage(*ctx.cacheEntry, pageVirt - ctx.loadBias);
            if (cachedPhys == 0ULL)
                return true;
            if (!m_backend.retainFrame(cachedPhys))
                return false;
            if (!m_mapper.mapPage4KCached(
                    ctx.userPml4Phys, pageVirt, cachedPhys, flags | victorios::mm::kFlagShared, cache)) {
                (void)m_backend.freeFrame(cachedPhys);
                return false;
            }
            outMapped = true;
        }
        return true;
    }

    /// @brief Map the shared `CoW` zero frame for an all-zero writable `.bss` page.
    /// @param ctx Active ELF segment load context.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param flags Target leaf flags.
    /// @param cache Leaf table cache for contiguous mappings.
    /// @return True on success, or false on retention/mapping failure.
    bool mapCowZeroPage(const ElfSegmentLoadContext& ctx, uint64_t pageVirt, uint64_t flags,
        victorios::mm::LeafTableCache& cache) const noexcept
    {
        if constexpr (victorios::mm::CowPageFrameBackend<Backend>) {
            if (!m_backend.retainFrame(ctx.zeroPagePhys))
                return false;
            const uint64_t cowFlags = (flags & ~victorios::mm::kFlagWritable) | victorios::mm::kFlagCow;
            if (!m_mapper.mapPage4KCached(ctx.userPml4Phys, pageVirt, ctx.zeroPagePhys, cowFlags, cache)) {
                (void)m_backend.freeFrame(ctx.zeroPagePhys);
                return false;
            }
            return true;
        }
        return false;
    }

    /// @brief Copy file-backed segment bytes for one 4 kB page into a newly allocated frame.
    /// @param framePhys Physical address of the destination frame.
    /// @param pageVirt 4 kB-aligned virtual address of the target page.
    /// @param win Segment geometry and flags.
    /// @param payload File payload bytes for this segment.
    /// @return True when payload bytes copied cleanly (or none overlapped this page).
    bool copySegmentBytesToFrame(uint64_t framePhys, uint64_t pageVirt, const ElfSegmentWindow& win,
        victorios::types::Span<const uint8_t> payload) const noexcept
    {
        const uint64_t pageLimit = pageVirt + victorios::mm::kPageSize4K;
        const uint64_t copyStart = win.segDataStart > pageVirt ? win.segDataStart : pageVirt;
        const uint64_t copyEnd   = win.segDataEnd < pageLimit ? win.segDataEnd : pageLimit;
        if (copyStart >= copyEnd)
            return true;
        auto* dst = static_cast<uint8_t*>(m_backend.physToVirt(framePhys));
        if (dst == nullptr)
            return false;
        __builtin_memcpy(dst + static_cast<size_t>(copyStart - pageVirt),
            payload.data() + static_cast<size_t>(copyStart - win.segDataStart),
            static_cast<size_t>(copyEnd - copyStart));
        return true;
    }

    /// @brief Retain and map a freshly populated read-only frame into `roCache`.
    /// @param ctx Active ELF segment load context.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param flags Target leaf flags.
    /// @param ownedFrame Move-only frame guard released on success.
    /// @param cache Leaf table cache for contiguous mappings.
    /// @return True when cached and mapped, or false on retention/mapping failure.
    bool mapAndInsertRoCache(const ElfSegmentLoadContext& ctx, uint64_t pageVirt, uint64_t flags,
        victorios::mm::OwnedFrame<Backend>& ownedFrame, victorios::mm::LeafTableCache& cache) const noexcept
    {
        if constexpr (victorios::mm::CowPageFrameBackend<Backend>) {
            const uint64_t phys = ownedFrame.get();
            if (!m_backend.retainFrame(phys))
                return false;
            if (!m_mapper.mapPage4KCached(
                    ctx.userPml4Phys, pageVirt, phys, flags | victorios::mm::kFlagShared, cache)) {
                (void)m_backend.freeFrame(phys);
                return false;
            }
            ctx.roCache->insertPage(*ctx.cacheEntry, pageVirt - ctx.loadBias, phys);
            (void)ownedFrame.release();
            return true;
        }
        return false;
    }

    /// @brief Allocate a frame, copy overlapping segment bytes, and map it into the address space.
    /// @param ctx Active ELF segment load context.
    /// @param win Segment geometry and permission flags.
    /// @param payload File payload bytes for this segment.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param cache Leaf table cache for contiguous mappings.
    /// @return True on success, or false on allocation or mapping failure.
    bool allocateAndMapSegmentPage(const ElfSegmentLoadContext& ctx, const ElfSegmentWindow& win,
        victorios::types::Span<const uint8_t> payload, uint64_t pageVirt,
        victorios::mm::LeafTableCache& cache) const noexcept
    {
        const bool fullOverwrite
            = (win.segDataStart <= pageVirt) && (win.segDataEnd >= (pageVirt + victorios::mm::kPageSize4K));
        victorios::mm::OwnedFrame<Backend> ownedFrame
            = fullOverwrite ? m_cow.allocateRawOrZeroedFrame() : m_cow.allocateOwnedFrame();
        if (!ownedFrame || !copySegmentBytesToFrame(ownedFrame.get(), pageVirt, win, payload))
            return false;

        if constexpr (victorios::mm::CowPageFrameBackend<Backend>) {
            if (win.useRoCache && (ctx.cacheEntry->pageCount < victorios::mm::ElfRoPageCache::kMaxPagesPerImage))
                return mapAndInsertRoCache(ctx, pageVirt, win.flags, ownedFrame, cache);
        }

        if (!m_mapper.mapPage4KCached(ctx.userPml4Phys, pageVirt, ownedFrame.get(), win.flags, cache))
            return false;
        (void)ownedFrame.release();
        return true;
    }

    /// @brief Allocate, populate, and map one page of an ELF64 `PT_LOAD` segment.
    /// @param ctx Active ELF segment load context.
    /// @param win Segment geometry and permission flags.
    /// @param payload File payload bytes for this segment.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param cache Leaf table cache for contiguous mappings.
    /// @return True on success, or false on allocation or mapping failure.
    bool mapElfSegmentPage(const ElfSegmentLoadContext& ctx, const ElfSegmentWindow& win,
        victorios::types::Span<const uint8_t> payload, uint64_t pageVirt,
        victorios::mm::LeafTableCache& cache) const noexcept
    {
        if (win.useRoCache) {
            bool mapped = false;
            if (!tryMapCachedRoPage(ctx, pageVirt, win.flags, cache, mapped))
                return false;
            if (mapped)
                return true;
        }

        const bool pureZeroPage
            = (win.segDataStart >= (pageVirt + victorios::mm::kPageSize4K)) || (win.segDataEnd <= pageVirt);
        if constexpr (victorios::mm::CowPageFrameBackend<Backend>) {
            if (win.isWritable && pureZeroPage && (ctx.zeroPagePhys != 0ULL))
                return mapCowZeroPage(ctx, pageVirt, win.flags, cache);
        }

        return allocateAndMapSegmentPage(ctx, win, payload, pageVirt, cache);
    }

    /// @brief Map all pages belonging to one ELF64 `PT_LOAD` segment with strict W^X.
    /// @param ctx Active ELF segment load context.
    /// @param ph Program header of the `PT_LOAD` segment.
    /// @param payload File payload bytes for this segment.
    /// @return True when every page of the segment maps cleanly.
    bool mapElfLoadSegment(const ElfSegmentLoadContext& ctx, const Elf64ProgramHeader& ph,
        victorios::types::Span<const uint8_t> payload) const noexcept
    {
        const bool isWritable = (ph.flags & kSegmentFlagWrite) != 0U;
        const bool isExec     = (ph.flags & kSegmentFlagExec) != 0U;
        if (isWritable && isExec)
            return false;

        const ElfSegmentWindow win {
            victorios::mm::UserSpaceCowOps<Backend>::buildUserMmapFlags(isWritable, isExec, false, false),
            ph.vaddr + ctx.loadBias,
            ph.vaddr + ctx.loadBias + static_cast<uint64_t>(payload.size()),
            isWritable,
            (ctx.cacheEntry != nullptr) && !isWritable,
        };
        const uint64_t pageStart = (ph.vaddr & ~(victorios::mm::kPageSize4K - 1ULL)) + ctx.loadBias;
        const uint64_t pageEnd   = victorios::mm::UserSpaceCowOps<Backend>::alignUp(ph.vaddr + ph.memsz) + ctx.loadBias;
        victorios::mm::LeafTableCache cache {};
        for (uint64_t pageVirt = pageStart; pageVirt < pageEnd; pageVirt += victorios::mm::kPageSize4K) {
            if (!mapElfSegmentPage(ctx, win, payload, pageVirt, cache))
                return false;
        }
        return true;
    }

    /// @brief Read `len` bytes from mapped user memory using a single-page cursor.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param virt Starting user virtual address.
    /// @param outBuf Destination buffer receiving `len` bytes.
    /// @param len Number of bytes to read.
    /// @param cursor Cached page cursor updated in place.
    /// @return True when every covered page is present and readable.
    bool readMappedUserBytes(
        uint64_t userPml4Phys, uint64_t virt, uint8_t* outBuf, size_t len, UserPageCursor& cursor) const noexcept
    {
        const uint64_t pageVirt = virt & ~(victorios::mm::kPageSize4K - 1ULL);
        const uint64_t pageOff  = virt & (victorios::mm::kPageSize4K - 1ULL);
        if (pageOff + len <= victorios::mm::kPageSize4K) {
            if (pageVirt != cursor.pageVirt) {
                uint64_t pPhys  = 0ULL;
                uint64_t pFlags = 0ULL;
                if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags)
                    || ((pFlags & victorios::mm::kFlagPresent) == 0ULL))
                    return false;
                cursor.pagePtr = static_cast<uint8_t*>(m_backend.physToVirt(pPhys));
                if (cursor.pagePtr == nullptr)
                    return false;
                cursor.pageVirt = pageVirt;
            }
            __builtin_memcpy(outBuf, cursor.pagePtr + pageOff, len);
            return true;
        }
        for (size_t b = 0U; b < len; ++b) {
            const uint64_t byteVirt = virt + b;
            uint64_t pPhys          = 0ULL;
            uint64_t pFlags         = 0ULL;
            if (!m_mapper.peekLeaf4K(userPml4Phys, byteVirt & ~(victorios::mm::kPageSize4K - 1ULL), pPhys, pFlags)
                || ((pFlags & victorios::mm::kFlagPresent) == 0ULL))
                return false;
            const auto* pv = static_cast<const uint8_t*>(m_backend.physToVirt(pPhys));
            if (pv == nullptr)
                return false;
            outBuf[b] = pv[byteVirt & (victorios::mm::kPageSize4K - 1ULL)];
        }
        return true;
    }

    /// @brief Resolve a writable virtual pointer to one mapped user page and split `CoW` pages.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param pageVirt 4 kB-aligned user virtual page address.
    /// @return Writable pointer to the page frame, or `nullptr` on failure.
    uint8_t* resolveWritableUserPage(uint64_t userPml4Phys, uint64_t pageVirt) const noexcept
    {
        uint64_t pPhys  = 0ULL;
        uint64_t pFlags = 0ULL;
        if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags)
            || ((pFlags & victorios::mm::kFlagPresent) == 0ULL))
            return nullptr;
        if constexpr (victorios::mm::CowPageFrameBackend<Backend>) {
            if (((pFlags & victorios::mm::kFlagWritable) == 0ULL) && ((pFlags & victorios::mm::kFlagCow) != 0ULL)) {
                if (!m_cow.resolveCowFault(userPml4Phys, pageVirt)
                    || !m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags))
                    return nullptr;
            }
        }
        if ((pFlags & victorios::mm::kFlagWritable) == 0ULL)
            return nullptr;
        return static_cast<uint8_t*>(m_backend.physToVirt(pPhys));
    }

    /// @brief Write one 64-bit little-endian value into mapped writable user memory.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param targetVirt Target user virtual address.
    /// @param value 64-bit value to store.
    /// @param cursor Cached writable page cursor updated in place.
    /// @return True when all target bytes were written cleanly.
    bool writeMappedUserQword(
        uint64_t userPml4Phys, uint64_t targetVirt, uint64_t value, UserPageCursor& cursor) const noexcept
    {
        const uint64_t targetPage = targetVirt & ~(victorios::mm::kPageSize4K - 1ULL);
        const uint64_t targetOff  = targetVirt & (victorios::mm::kPageSize4K - 1ULL);
        if (targetOff + sizeof(uint64_t) <= victorios::mm::kPageSize4K) {
            if (targetPage != cursor.pageVirt) {
                cursor.pagePtr = resolveWritableUserPage(userPml4Phys, targetPage);
                if (cursor.pagePtr == nullptr)
                    return false;
                cursor.pageVirt = targetPage;
            }
            __builtin_memcpy(cursor.pagePtr + targetOff, &value, sizeof(uint64_t));
            return true;
        }
        for (size_t b = 0U; b < 8U; ++b) {
            const uint64_t byteVirt = targetVirt + b;
            uint8_t* pv = resolveWritableUserPage(userPml4Phys, byteVirt & ~(victorios::mm::kPageSize4K - 1ULL));
            if (pv == nullptr)
                return false;
            pv[byteVirt & (victorios::mm::kPageSize4K - 1ULL)] = static_cast<uint8_t>((value >> (b * 8U)) & 0xFFULL);
        }
        return true;
    }

    /// @brief Apply self-contained `R_X86_64_RELATIVE` relocations for a standalone static PIE image.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param header Deserialised ELF64 file header.
    /// @param loadBias Page-aligned load bias.
    /// @return True when relocations are absent or applied cleanly.
    bool applyStaticPieRelocations(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        const Elf64Header& header, uint64_t loadBias) const noexcept
    {
        uint16_t objectType = kObjectTypeExec;
        if (Elf64Parser::readObjectType(elfImage, objectType) != ParseError::Ok)
            return false;
        if (objectType != kObjectTypeDyn)
            return true;

        Elf64ProgramHeader dynPh {};
        bool hasDynamic = false;
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t off = static_cast<size_t>(header.phoff) + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const auto ph    = readElfStruct<Elf64ProgramHeader>(elfImage, off);
            if ((ph.type == kProgramTypeDynamic) && (ph.memsz > 0ULL)) {
                hasDynamic = true;
                dynPh      = ph;
            }
        }
        if (!hasDynamic)
            return true;
        if ((dynPh.filesz > elfImage.size()) || (dynPh.offset > elfImage.size() - dynPh.filesz))
            return false;

        DynamicInfo dyn {};
        const victorios::types::Span<const uint8_t> dynBytes(
            elfImage.data() + static_cast<size_t>(dynPh.offset), static_cast<size_t>(dynPh.filesz));
        if (DynamicSectionParser::parse(dynBytes, dyn) != DynamicError::Ok)
            return false;
        return applyRelativeRelaTable(userPml4Phys, dyn, loadBias);
    }

    /// @brief Apply one `R_X86_64_RELATIVE` relocation entry read from `entryVirt`.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param entryVirt User virtual address of the `Elf64Rela` entry.
    /// @param loadBias Page-aligned load bias.
    /// @param relaCursor Cached read cursor for the relocation table.
    /// @param targetCursor Cached write cursor for relocation targets.
    /// @return True when the entry is `R_X86_64_NONE` or applied cleanly.
    bool applyOneRelativeRela(uint64_t userPml4Phys, uint64_t entryVirt, uint64_t loadBias, UserPageCursor& relaCursor,
        UserPageCursor& targetCursor) const noexcept
    {
        uint8_t rawRela[sizeof(Elf64Rela)] {};
        if (!readMappedUserBytes(userPml4Phys, entryVirt, rawRela, sizeof(rawRela), relaCursor))
            return false;
        const auto rela = readElfStruct<Elf64Rela>(victorios::types::Span<const uint8_t>(rawRela, sizeof(rawRela)), 0U);
        const uint32_t relType = static_cast<uint32_t>(rela.info & 0xFFFFFFFFULL);
        if (relType == kRelocNone)
            return true;
        if (relType != kRelocRelative)
            return false;
        if ((rela.offset > UINT64_MAX - loadBias) || (rela.offset + loadBias > UINT64_MAX - 8ULL))
            return false;
        return writeMappedUserQword(
            userPml4Phys, rela.offset + loadBias, loadBias + static_cast<uint64_t>(rela.addend), targetCursor);
    }

    /// @brief Apply all `R_X86_64_RELATIVE` entries in a parsed `DT_RELA` table.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param dyn Parsed dynamic section metadata.
    /// @param loadBias Page-aligned load bias.
    /// @return True when every entry applied cleanly.
    bool applyRelativeRelaTable(uint64_t userPml4Phys, const DynamicInfo& dyn, uint64_t loadBias) const noexcept
    {
        if (dyn.relaSize == 0ULL)
            return true;
        if ((dyn.relaEntrySize != sizeof(Elf64Rela)) || ((dyn.relaSize % sizeof(Elf64Rela)) != 0ULL))
            return false;
        if ((dyn.relaTab > UINT64_MAX - loadBias) || (dyn.relaTab + loadBias > UINT64_MAX - dyn.relaSize))
            return false;

        const uint64_t relaCount = dyn.relaSize / sizeof(Elf64Rela);
        UserPageCursor relaCursor {};
        UserPageCursor targetCursor {};
        for (uint64_t r = 0ULL; r < relaCount; ++r) {
            const uint64_t entryVirt = dyn.relaTab + loadBias + (r * sizeof(Elf64Rela));
            if (!applyOneRelativeRela(userPml4Phys, entryVirt, loadBias, relaCursor, targetCursor))
                return false;
        }
        return true;
    }

    /// @brief Check whether any `PT_LOAD` segment matches a `PT_GNU_RELRO` segment identically.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param header Deserialised ELF64 file header.
    /// @param relroPh Candidate `PT_GNU_RELRO` program header.
    /// @return True when a `PT_LOAD` segment has matching `vaddr` and `memsz`.
    static bool hasExactRelroLoadMatch(victorios::types::Span<const uint8_t> elfImage, const Elf64Header& header,
        const Elf64ProgramHeader& relroPh) noexcept
    {
        for (uint16_t k = 0U; k < header.phnum; ++k) {
            const size_t loff = static_cast<size_t>(header.phoff) + static_cast<size_t>(k) * sizeof(Elf64ProgramHeader);
            const auto lph    = readElfStruct<Elf64ProgramHeader>(elfImage, loff);
            if ((lph.type == kProgramTypeLoad) && (lph.vaddr == relroPh.vaddr) && (lph.memsz == relroPh.memsz))
                return true;
        }
        return false;
    }

    /// @brief Seal all `PT_GNU_RELRO` pages read-only and non-executable.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param header Deserialised ELF64 file header.
    /// @param loadBias Page-aligned load bias.
    /// @return True when every read-only-after-relocation page sealed cleanly.
    bool sealGnuRelroSegments(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        const Elf64Header& header, uint64_t loadBias) const noexcept
    {
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t off = static_cast<size_t>(header.phoff) + static_cast<size_t>(i) * sizeof(Elf64ProgramHeader);
            const auto ph    = readElfStruct<Elf64ProgramHeader>(elfImage, off);
            if ((ph.type != kProgramTypeGnuRelro) || (ph.memsz == 0ULL))
                continue;
            uint64_t relroStart = 0ULL;
            uint64_t relroEnd   = 0ULL;
            if (!victorios::sys::computeRelroProtectionBounds(
                    ph.vaddr, ph.memsz, hasExactRelroLoadMatch(elfImage, header, ph), relroStart, relroEnd))
                return false;
            if (relroStart >= relroEnd)
                continue;
            if (relroEnd > UINT64_MAX - loadBias)
                return false;
            for (uint64_t pageVirt = relroStart + loadBias; pageVirt < relroEnd + loadBias;
                pageVirt += victorios::mm::kPageSize4K) {
                uint64_t pPhys  = 0ULL;
                uint64_t pFlags = 0ULL;
                if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags)
                    || ((pFlags & victorios::mm::kFlagPresent) == 0ULL))
                    return false;
                const uint64_t sealedFlags = (pFlags & ~(victorios::mm::kFlagWritable | victorios::mm::kFlagCow))
                    | victorios::mm::kFlagNoExecute | victorios::mm::kFlagRelroSealed;
                if (!m_mapper.updateLeaf4KFlags(userPml4Phys, pageVirt, pPhys, sealedFlags))
                    return false;
            }
        }
        return true;
    }

    /// @brief Apply static position-independent relocations and `PT_GNU_RELRO` sealing without `PT_INTERP`.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param loadBias Page-aligned load bias.
    /// @return True when post-load steps succeed.
    bool applyStaticPiePostLoad(
        uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage, uint64_t loadBias) const noexcept
    {
        victorios::types::Span<const uint8_t> interpSpan {};
        if (Elf64Parser::extractInterpSpan(elfImage, interpSpan) != ParseError::Ok)
            return false;
        if (!interpSpan.empty())
            return true;
        const auto header = readElfStruct<Elf64Header>(elfImage, 0U);
        return applyStaticPieRelocations(userPml4Phys, elfImage, header, loadBias)
            && sealGnuRelroSegments(userPml4Phys, elfImage, header, loadBias);
    }

    /// @brief Frame allocator and translation backend.
    Backend& m_backend;
    /// @brief 4-level page-table mapper bound to `m_backend`.
    victorios::mm::PageTableMapper<Backend> m_mapper;
    /// @brief Copy-on-Write and frame allocation helper bound to `m_backend`.
    victorios::mm::UserSpaceCowOps<Backend> m_cow;
};

} // namespace victorios::elf
