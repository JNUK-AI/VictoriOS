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
        if ((data == nullptr) || (size == 0U))
            return nullptr;
        for (size_t i = 0U; i < kMaxImages; ++i) {
            if ((entries[i].imageData == data) && (entries[i].imageSize == size))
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
        if ((entry.pageCount >= kMaxPagesPerImage) || (phys == 0ULL))
            return;
        entry.pageRelVirts[entry.pageCount] = relVirt;
        entry.pagePhys[entry.pageCount]     = phys;
        ++entry.pageCount;
    }
};

/// @brief Optional load bias, read-only page cache, and shared zero page for `loadElf64WithInfo()`.
struct ElfLoadOptions {
    /// @brief Page-aligned bias added to every segment virtual address.
    uint64_t loadBias { 0ULL };
    /// @brief Optional cache sharing immutable read-only frames for `ET_DYN` images.
    ElfRoPageCache* roCache { nullptr };
    /// @brief Optional shared zero-filled frame mapped `CoW` for pure-zero `.bss` pages.
    uint64_t zeroPagePhys { 0ULL };
};

/// @brief Specification for mapping a contiguous shared physical region into the IPC buffer window.
struct SharedRegionSpec {
    /// @brief 4 kB-aligned target address inside `[kUserIpcBufferBase, kUserIpcBufferLimit)`.
    uint64_t virtBase { 0ULL };
    /// @brief 4 kB-aligned starting physical address of the backing MemoryFrame.
    uint64_t physBase { 0ULL };
    /// @brief Byte length of the physical region rounded up to 4 kB pages.
    uint64_t sizeBytes { 0ULL };
    /// @brief True for read-write mapping, or false for read-only mapping.
    bool writable { false };
    /// @brief True for uncacheable `MMIO` mappings.
    bool cacheDisable { false };
};

/// @brief Specification for mapping zeroed anonymous user pages inside the `mmap` window.
struct AnonymousRegionSpec {
    /// @brief 4 kB-aligned starting virtual address inside `[kUserMmapBase, kUserMmapLimit)`.
    uint64_t virtBase { 0ULL };
    /// @brief Positive byte length rounded up to 4 kB pages.
    uint64_t sizeBytes { 0ULL };
    /// @brief True for writable pages.
    bool writable { false };
    /// @brief True for executable pages (rejected when `writable` is true).
    bool executable { false };
};

/// @brief Specification for mapping an explicit array of shared physical frames into the `mmap` window.
struct SharedPhysArraySpec {
    /// @brief 4 kB-aligned starting virtual address inside `[kUserMmapBase, kUserMmapLimit)`.
    uint64_t virtBase { 0ULL };
    /// @brief Array of 4 kB-aligned physical frame addresses; zero entries remain unmapped.
    const uint64_t* physPages { nullptr };
    /// @brief Number of valid entries in `physPages`.
    uint64_t arrayLen { 0ULL };
    /// @brief Total number of 4 kB pages in the mapping.
    uint64_t pageCount { 0ULL };
    /// @brief True to map pages writable (`PROT_WRITE`).
    bool writable { false };
    /// @brief True to map pages executable (`PROT_EXEC`); rejected when `writable` is true.
    bool executable { false };
    /// @brief True when the backing capability permits future `PROT_WRITE` upgrades.
    bool maxWritable { false };
};

/// @brief Optional backend refinement providing unzeroed frames for full-page overwrites.
template <typename T>
concept RawPageFrameBackend = PageFrameBackend<T> && requires(T& backend) {
    { backend.allocateRawFrame() } -> victorios::types::SameAs<uint64_t>;
};

/// @brief Helper for constructing isolated Ring-3 address spaces that share upper kernel mappings.
/// @tparam Backend Frame allocator and physical-to-virtual translator satisfying PageFrameBackend.
template <PageFrameBackend Backend> class UserAddressSpace {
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
    uint64_t create(uint64_t kernelPml4Phys) const noexcept
    {
        if (kernelPml4Phys == 0ULL)
            return 0ULL;

        OwnedFrame ownedPml4 = allocateOwnedFrame();
        if (!ownedPml4)
            return 0ULL;

        const auto* kernelPml4 = static_cast<const uint64_t*>(m_backend.physToVirt(kernelPml4Phys));
        auto* userPml4         = static_cast<uint64_t*>(m_backend.physToVirt(ownedPml4.get()));
        if ((kernelPml4 == nullptr) || (userPml4 == nullptr))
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
    bool mapUserCode(
        uint64_t userPml4Phys, uint64_t virtBase, victorios::types::Span<const uint8_t> code) const noexcept
    {
        if ((userPml4Phys == 0ULL) || code.empty())
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;

        const uint64_t spanBytes = alignUp(static_cast<uint64_t>(code.size()));
        if ((virtBase > kUserCanonicalLimit) || (spanBytes > kUserCanonicalLimit - virtBase))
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
            const size_t chunk     = remaining < kPageSize4K ? remaining : kPageSize4K;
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
    bool mapUserStack(uint64_t userPml4Phys, uint64_t stackTop, size_t pageCount) const noexcept
    {
        if ((userPml4Phys == 0ULL) || (pageCount == 0U))
            return false;
        if (((stackTop & (kPageSize4K - 1ULL)) != 0ULL) || (stackTop > kUserCanonicalLimit))
            return false;

        const uint64_t totalBytes = static_cast<uint64_t>(pageCount) * kPageSize4K;
        if (stackTop < totalBytes + kPageSize4K)
            return false;

        const uint64_t stackBottom = stackTop - totalBytes;
        for (uint64_t virt = stackBottom; virt < stackTop; virt += kPageSize4K) {
            OwnedFrame ownedFrame = allocateOwnedFrame();
            if (!ownedFrame)
                return false;
            if (!m_mapper.mapPage4K(userPml4Phys, virt, ownedFrame.get(), kFlagWritable | kFlagUser | kFlagNoExecute))
                return false;
            (void)ownedFrame.release();
        }
        return true;
    }

    /// @brief Load and map a Ring-3 ELF64 executable image with strict Write-XOR-Execute (W^X) flags.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param elfImage Raw ELF64 image bytes to validate and map.
    /// @param outInfo Output ElfLoadInfo receiving entry address and program header geometry.
    /// @param opts Load bias, optional read-only frame cache, and optional zero page.
    /// @return True when all loadable segments map inside canonical user memory, or false on error.
    bool loadElf64WithInfo(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage, ElfLoadInfo& outInfo,
        const ElfLoadOptions& opts = { }) const noexcept
    {
        victorios::elf::LoadSpan loadSpan { };
        victorios::elf::ProgramHeaderInfo phInfo { };
        if (!validateElfLoadInputs(userPml4Phys, elfImage, opts.loadBias, loadSpan, phInfo))
            return false;

        ElfSegmentLoadContext segCtx { userPml4Phys, opts.loadBias, opts.roCache,
            findRoCacheEntry(elfImage, opts.roCache), opts.zeroPagePhys };
        bool ok                                   = true;
        const victorios::elf::ParseError parseErr = victorios::elf::Elf64Parser::forEachLoadSegment(
            elfImage, [&](const victorios::elf::Elf64ProgramHeader& ph, victorios::types::Span<const uint8_t> payload) {
                if (!ok || (ph.memsz == 0ULL))
                    return;
                if (!mapElfLoadSegment(segCtx, ph, payload))
                    ok = false;
            });
        if ((parseErr != victorios::elf::ParseError::Ok) || !ok)
            return false;

        if (!applyStaticPiePostLoad(userPml4Phys, elfImage, opts.loadBias))
            return false;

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
        ElfLoadInfo info { };
        if (!loadElf64WithInfo(userPml4Phys, elfImage, info, ElfLoadOptions { loadBias, nullptr, 0ULL }))
            return false;
        outEntry = info.entryAddress;
        return true;
    }

    /// @brief Map a contiguous physical MemoryFrame region inside the shared buffer window.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param spec Shared region virtual base, physical base, byte size, and attribute flags.
    /// @return True when all pages map cleanly with NX and User bits set, or false on error.
    bool mapSharedRegion(uint64_t userPml4Phys, const SharedRegionSpec& spec) const noexcept
    {
        uint64_t spanBytes = 0ULL;
        if (!validateSharedRegionSpec(userPml4Phys, spec, spanBytes))
            return false;

        uint64_t flags = kFlagUser | kFlagNoExecute;
        if (spec.writable)
            flags |= kFlagWritable;
        if (spec.cacheDisable)
            flags |= kFlagCacheDisable | kFlagWriteThrough;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            if (!m_mapper.mapPage4K(userPml4Phys, spec.virtBase + off, spec.physBase + off, flags))
                return false;
        }
        return true;
    }

    /// @brief Map zeroed anonymous user pages inside `[kUserMmapBase, kUserMmapLimit)` with W^X.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` before freeing displaced frames.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param spec Virtual base, byte size, and W^X permissions.
    /// @param shootdownFn Callback invoked for any overwritten virtual page before its old frame frees.
    /// @return True when all requested pages map cleanly, or false on W^X violation or error.
    template <typename ShootdownFn>
    bool mapAnonymousRegion(
        uint64_t userPml4Phys, const AnonymousRegionSpec& spec, ShootdownFn&& shootdownFn) const noexcept
    {
        uint64_t spanBytes = 0ULL;
        if ((spec.writable && spec.executable)
            || !validateMmapWindow(userPml4Phys, spec.virtBase, spec.sizeBytes, spanBytes))
            return false;

        const uint64_t flags = buildUserMmapFlags(spec.writable, spec.executable, false, false);
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = spec.virtBase + off;
            uint64_t oldPhys        = 0ULL;
            uint64_t oldFlags       = 0ULL;
            const bool hadLeaf      = m_mapper.peekLeaf4K(userPml4Phys, pageVirt, oldPhys, oldFlags);
            OwnedFrame ownedFrame   = allocateOwnedFrame();
            if (!ownedFrame || !m_mapper.mapPage4K(userPml4Phys, pageVirt, ownedFrame.get(), flags))
                return false;
            (void)ownedFrame.release();
            if (hadLeaf && (oldPhys != 0ULL))
                releaseDisplacedLeaf(pageVirt, oldPhys, oldFlags, shootdownFn);
        }
        return true;
    }

    /// @brief Map zeroed anonymous user pages inside `[kUserMmapBase, kUserMmapLimit)` with W^X.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param spec Virtual base, byte size, and W^X permissions.
    /// @return True when all requested pages map cleanly, or false on W^X violation or error.
    bool mapAnonymousRegion(uint64_t userPml4Phys, const AnonymousRegionSpec& spec) const noexcept
    {
        return mapAnonymousRegion(userPml4Phys, spec, [](uint64_t) noexcept { });
    }

    /// @brief Unmap anonymous or `PROT_NONE` user pages inside `[kUserMmapBase, kUserMmapLimit)`.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` before freeing each frame.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param shootdownFn Callback invoked for every cleared leaf page before frame release.
    /// @return True when at least one leaf page was cleared and shot down.
    template <typename ShootdownFn>
    bool unmapAnonymousRegion(
        uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes, ShootdownFn&& shootdownFn) const noexcept
    {
        if ((userPml4Phys == 0ULL) || (sizeBytes == 0ULL) || ((virtBase & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if ((virtBase < kUserMmapBase) || (virtBase >= kUserMmapLimit) || (spanBytes > (kUserMmapLimit - virtBase)))
            return false;
        bool anyUnmapped = false;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = virtBase + off;
            uint64_t phys           = 0ULL;
            uint64_t flags          = 0ULL;
            if (!m_mapper.clearLeaf4KAndGetPhys(userPml4Phys, pageVirt, phys, flags))
                continue;
            shootdownFn(pageVirt);
            if constexpr (CowPageFrameBackend<Backend>) {
                (void)m_backend.freeFrame(phys);
            } else if ((flags & kFlagShared) == 0ULL) {
                (void)m_backend.freeFrame(phys);
            }
            // else: intentionally unhandled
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
        RangeShootdownFn&& shootdownRangeFn, uint64_t* outUnmappedPages = nullptr) const noexcept
    {
        if (outUnmappedPages != nullptr)
            *outUnmappedPages = 0ULL;
        uint64_t spanBytes = 0ULL;
        if (!validateMmapWindow(userPml4Phys, virtBase, sizeBytes, spanBytes))
            return false;

        UnmapBatch batch { };
        uint64_t totalUnmapped = 0ULL;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = virtBase + off;
            uint64_t phys           = 0ULL;
            uint64_t flags          = 0ULL;
            if (!m_mapper.clearLeaf4KAndGetPhys(userPml4Phys, pageVirt, phys, flags))
                continue;
            if (batch.count == 0U)
                batch.firstVa = pageVirt;
            batch.lastVa             = pageVirt;
            batch.phys[batch.count]  = phys;
            batch.flags[batch.count] = flags;
            ++batch.count;
            ++totalUnmapped;
            if (batch.count == UnmapBatch::kCapacity)
                flushUnmapBatch(batch, shootdownRangeFn);
        }
        flushUnmapBatch(batch, shootdownRangeFn);

        if (outUnmappedPages != nullptr)
            *outUnmappedPages = totalUnmapped;
        return totalUnmapped > 0ULL;
    }

    /// @brief Unmap anonymous user pages inside `[kUserMmapBase, kUserMmapLimit)` and free their frames.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @return True when at least one leaf page was cleared and released.
    bool unmapAnonymousRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes) const noexcept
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
    bool protectRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes, uint32_t prot,
        ShootdownFn&& shootdownFn, bool* outPermDenied = nullptr) const noexcept
        requires CowPageFrameBackend<Backend>
    {
        if (outPermDenied != nullptr)
            *outPermDenied = false;
        if ((userPml4Phys == 0ULL) || (sizeBytes == 0ULL) || ((virtBase & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        const bool sealRelro    = (prot & victorios::sys::kVmProtSealRelro) != 0ULL;
        const uint32_t baseProt = prot & 7U;
        if (sealRelro) {
            if (prot != (1U | static_cast<uint32_t>(victorios::sys::kVmProtSealRelro)))
                return false;
        } else if (((prot & ~7U) != 0U) || (((prot & 2U) != 0U) && ((prot & 4U) != 0U))) {
            return false;
        }
        // else: intentionally unhandled
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if ((virtBase < kUserMmapBase) || (virtBase >= kUserMmapLimit) || (spanBytes > (kUserMmapLimit - virtBase)))
            return false;

        const bool wantsWrite = (baseProt & 2U) != 0U;
        // Pre-validate every leaf page before mutating any entry.
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            uint64_t phys  = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.peekLeaf4K(userPml4Phys, virtBase + off, phys, flags))
                return false;
            if (((flags & kFlagRelroSealed) != 0ULL) && ((baseProt & 6U) != 0U)) {
                if (outPermDenied != nullptr)
                    *outPermDenied = true;
                return false;
            }
            if (wantsWrite && ((flags & kFlagShared) != 0ULL) && ((flags & kFlagSharedMaxWrite) == 0ULL)) {
                if (outPermDenied != nullptr)
                    *outPermDenied = true;
                return false;
            }
        }

        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = virtBase + off;
            uint64_t phys           = 0ULL;
            uint64_t flags          = 0ULL;
            if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, phys, flags))
                return false;

            if (wantsWrite && ((flags & kFlagCow) != 0ULL) && !resolveCowFault(userPml4Phys, pageVirt))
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
    bool protectRegionRange(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes, uint32_t prot,
        RangeShootdownFn&& shootdownRangeFn, bool* outPermDenied = nullptr) const noexcept
        requires CowPageFrameBackend<Backend>
    {
        const bool ok
            = protectRegion(userPml4Phys, virtBase, sizeBytes, prot, [](uint64_t) noexcept { }, outPermDenied);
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
    bool protectRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes, uint32_t prot) const noexcept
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
    bool mapSharedPhysRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t physBase, uint64_t sizeBytes,
        bool writable = true) const noexcept
    {
        uint64_t spanBytes = 0ULL;
        if ((physBase == 0ULL) || ((physBase & (kPageSize4K - 1ULL)) != 0ULL)
            || !validateMmapWindow(userPml4Phys, virtBase, sizeBytes, spanBytes))
            return false;

        const uint64_t flags = buildUserMmapFlags(writable, false, true, writable);
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            if (!mapRetainedSharedPage(userPml4Phys, virtBase + off, physBase + off, flags))
                return false;
        }
        return true;
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages from an explicit frame list.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` before freeing displaced frames.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param spec Virtual base, physical frame array, page count, and W^X permissions.
    /// @param shootdownFn Callback invoked for any overwritten virtual page before its old frame frees.
    /// @return True when all listed pages map cleanly with W^X and shared flags.
    template <typename ShootdownFn>
    bool mapSharedPhysArray(
        uint64_t userPml4Phys, const SharedPhysArraySpec& spec, ShootdownFn&& shootdownFn) const noexcept
    {
        if (!validateSharedPhysArraySpec(userPml4Phys, spec))
            return false;

        const uint64_t flags = buildUserMmapFlags(spec.writable, spec.executable, true, spec.maxWritable);
        for (uint64_t i = 0ULL; i < spec.pageCount; ++i) {
            const uint64_t phys = i < spec.arrayLen ? spec.physPages[i] : 0ULL;
            if (phys == 0ULL)
                continue;
            if ((phys & (kPageSize4K - 1ULL)) != 0ULL)
                return false;
            if (!mapOneSharedArrayPage(userPml4Phys, spec.virtBase + i * kPageSize4K, phys, flags, shootdownFn))
                return false;
        }
        return true;
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages from an explicit frame list.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param spec Virtual base, physical frame array, page count, and W^X permissions.
    /// @return True when all listed pages map cleanly with W^X and shared flags.
    bool mapSharedPhysArray(uint64_t userPml4Phys, const SharedPhysArraySpec& spec) const noexcept
    {
        return mapSharedPhysArray(userPml4Phys, spec, [](uint64_t) noexcept { });
    }

    /// @brief Free all lower-half user frames and page tables owned by userPml4Phys.
    /// @param userPml4Phys Physical address of the exiting user PML4 table.
    /// @return True when userPml4Phys was valid and reclaimed cleanly.
    bool destroyUserSpace(uint64_t userPml4Phys) const noexcept
    {
        return m_mapper.destroyLowerHalf(userPml4Phys, kKernelPml4StartIndex, kUserIpcBufferBase, kUserIpcBufferLimit);
    }

    /// @brief Clone lower-half user pages from srcPml4Phys into a fresh user PML4 table.
    /// @param srcPml4Phys Physical root PML4 of the parent user address space.
    /// @param kernelPml4Phys Physical root PML4 supplying upper-half kernel entries `[256..511]`.
    /// @param skipVirtPage Single 4 kB virtual page excluded from cloning (`IPC` client buffer).
    /// @return Physical address of the cloned child PML4 table, or zero on error or exhaustion.
    uint64_t cloneUserSpace(uint64_t srcPml4Phys, uint64_t kernelPml4Phys, uint64_t skipVirtPage) const noexcept
    {
        if ((srcPml4Phys == 0ULL) || (kernelPml4Phys == 0ULL))
            return 0ULL;

        const uint64_t dstPml4 = create(kernelPml4Phys);
        if (dstPml4 == 0ULL)
            return 0ULL;
        auto cleanupFn = [&]() noexcept { (void)destroyUserSpace(dstPml4); };
        victorios::types::ScopeExit cleanup(victorios::types::move(cleanupFn));

        bool ok = true;
        m_mapper.forEachLeaf4K(
            srcPml4Phys, kKernelPml4StartIndex, [&](uint64_t virt, uint64_t srcPhys, uint64_t flags) {
                if (!ok || (virt == skipVirtPage) || ((virt >= kUserIpcBufferBase) && (virt < kUserIpcBufferLimit)))
                    return;
                if (!cloneLeafPageCopy(dstPml4, virt, srcPhys, flags))
                    ok = false;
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
    uint64_t cloneUserSpaceCow(uint64_t srcPml4Phys, uint64_t kernelPml4Phys, uint64_t skipVirtPage) const noexcept
        requires CowPageFrameBackend<Backend>
    {
        if ((srcPml4Phys == 0ULL) || (kernelPml4Phys == 0ULL))
            return 0ULL;

        const uint64_t dstPml4 = create(kernelPml4Phys);
        if (dstPml4 == 0ULL)
            return 0ULL;
        auto cleanupFn = [&]() noexcept { (void)destroyUserSpace(dstPml4); };
        victorios::types::ScopeExit cleanup(victorios::types::move(cleanupFn));

        const LeafCloneFilter filter { kKernelPml4StartIndex, skipVirtPage, kUserIpcBufferBase, kUserIpcBufferLimit };
        const bool ok = m_mapper.cloneLowerHalfLeaves(srcPml4Phys, dstPml4, filter,
            [&](uint64_t srcPhys, uint64_t flags, uint64_t& dstPte, uint64_t& updatedSrcPte) noexcept {
                if (!m_backend.retainFrame(srcPhys))
                    return false;
                const bool isShared = (flags & kFlagShared) != 0ULL;
                const bool trackCow = !isShared && ((flags & (kFlagWritable | kFlagCow)) != 0ULL);
                const uint64_t mappedFlags
                    = trackCow ? ((flags & ~(kFlagPresent | kFlagWritable)) | kFlagCow) : (flags & ~kFlagPresent);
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
    bool resolveCowFault(uint64_t userPml4Phys, uint64_t faultAddr) const noexcept
        requires CowPageFrameBackend<Backend>
    {
        if ((userPml4Phys == 0ULL) || (faultAddr >= kUserCanonicalLimit))
            return false;

        const uint64_t pageVirt = faultAddr & ~(kPageSize4K - 1ULL);
        uint64_t phys           = 0ULL;
        uint64_t flags          = 0ULL;
        if (!m_mapper.translate(userPml4Phys, pageVirt, phys, flags))
            return false;
        if (((flags & kFlagPresent) == 0ULL) || ((flags & kFlagCow) == 0ULL))
            return false;

        const uint64_t writableFlags = (flags & ~(kFlagPresent | kFlagCow)) | kFlagWritable;
        if (m_backend.frameRefCount(phys) <= 1U)
            return m_mapper.updateLeaf4K(userPml4Phys, pageVirt, phys, writableFlags);

        OwnedFrame ownedNewFrame = allocateOwnedFrame();
        if (!ownedNewFrame)
            return false;

        const auto* srcBytes = static_cast<const uint8_t*>(m_backend.physToVirt(phys));
        auto* dstBytes       = static_cast<uint8_t*>(m_backend.physToVirt(ownedNewFrame.get()));
        if ((srcBytes == nullptr) || (dstBytes == nullptr))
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
    bool mapSharedFrame(uint64_t userPml4Phys, uint64_t virtAddr, uint64_t physAddr, bool writable) const noexcept
    {
        if ((userPml4Phys == 0ULL) || (physAddr == 0ULL))
            return false;
        if (((virtAddr & (kPageSize4K - 1ULL)) != 0ULL) || ((physAddr & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        if ((virtAddr < kUserIpcBufferBase) || (virtAddr >= kUserIpcBufferLimit))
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
    bool unmapSharedFrame(uint64_t userPml4Phys, uint64_t virtAddr) const noexcept
    {
        if ((userPml4Phys == 0ULL) || ((virtAddr & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        if ((virtAddr < kUserIpcBufferBase) || (virtAddr >= kUserIpcBufferLimit))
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
            if ((backend != nullptr) && (phys != 0ULL))
                (void)backend->freeFrame(phys);
        }
    };

    /// @brief Move-only guard owning a physical 4 kB frame until mapped into page tables.
    using OwnedFrame = victorios::types::OwnedResource<uint64_t, FrameDeleter, 0ULL>;

    /// @brief Shared context for mapping ELF64 PT_LOAD segments.
    struct ElfSegmentLoadContext {
        /// @brief Physical address of the target user PML4 table.
        uint64_t userPml4Phys { 0ULL };
        /// @brief Page-aligned load bias for the ELF64 image.
        uint64_t loadBias { 0ULL };
        /// @brief Optional read-only frame cache for ET_DYN images.
        ElfRoPageCache* roCache { nullptr };
        /// @brief Active cache slot for this image, or nullptr.
        ElfRoPageCache::Entry* cacheEntry { nullptr };
        /// @brief Optional shared zero frame physical address for CoW .bss pages.
        uint64_t zeroPagePhys { 0ULL };
    };

    /// @brief Per-segment geometry and flags for mapping one ELF64 PT_LOAD segment.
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

    /// @brief Single-page read/write cache used during static position-independent relocation patching.
    struct UserPageCursor {
        /// @brief Cached 4 kB-aligned virtual page address, or UINT64_MAX when empty.
        uint64_t pageVirt { UINT64_MAX };
        /// @brief Mapped virtual pointer to the cached page frame.
        uint8_t* pagePtr { nullptr };
    };

    /// @brief Fixed-size batch of unmapped frames awaiting a range TLB shootdown.
    struct UnmapBatch {
        /// @brief Maximum frames accumulated per range shootdown batch.
        static constexpr size_t kCapacity = 64U;
        /// @brief Physical frame addresses to release after shootdown.
        uint64_t phys[kCapacity] { };
        /// @brief Original leaf flags for each frame.
        uint64_t flags[kCapacity] { };
        /// @brief Number of populated entries in `phys` and `flags`.
        size_t count { 0U };
        /// @brief Lowest unmapped virtual address in this batch.
        uint64_t firstVa { 0ULL };
        /// @brief Highest unmapped virtual address in this batch.
        uint64_t lastVa { 0ULL };
    };

    /// @brief Check that biased ELF virtual span and entry point lie inside canonical user memory.
    /// @param span Validated ELF64 load span.
    /// @param loadBias Page-aligned load bias.
    /// @return True when biased start, end, and entry fit without overflow.
    static bool isBiasedSpanCanonical(const victorios::elf::LoadSpan& span, uint64_t loadBias) noexcept
    {
        if ((span.virtualEnd > UINT64_MAX - loadBias) || (span.entryAddress > UINT64_MAX - loadBias))
            return false;
        const uint64_t biasedStart = span.virtualStart + loadBias;
        const uint64_t biasedEnd   = span.virtualEnd + loadBias;
        const uint64_t biasedEntry = span.entryAddress + loadBias;
        return (biasedEntry >= kPageSize4K) && (biasedEntry < kUserCanonicalLimit) && (biasedStart >= kPageSize4K)
            && (biasedEnd <= kUserCanonicalLimit);
    }

    /// @brief Validate ELF64 image geometry and biased canonical user bounds.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param loadBias Page-aligned load bias.
    /// @param outSpan Receives the validated LoadSpan.
    /// @param outPhInfo Receives the validated ProgramHeaderInfo.
    /// @return True when image and biased bounds are valid.
    static bool validateElfLoadInputs(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        uint64_t loadBias, victorios::elf::LoadSpan& outSpan, victorios::elf::ProgramHeaderInfo& outPhInfo) noexcept
    {
        if ((userPml4Phys == 0ULL) || elfImage.empty() || ((loadBias & (kPageSize4K - 1ULL)) != 0ULL)
            || (loadBias >= kUserCanonicalLimit))
            return false;
        if (victorios::elf::Elf64Parser::computeLoadSpan(elfImage, outSpan) != victorios::elf::ParseError::Ok)
            return false;
        if (!isBiasedSpanCanonical(outSpan, loadBias))
            return false;
        if (victorios::elf::Elf64Parser::extractProgramHeaderInfo(elfImage, outPhInfo)
            != victorios::elf::ParseError::Ok)
            return false;
        return outPhInfo.phdrVaddr <= UINT64_MAX - loadBias;
    }

    /// @brief Locate or allocate an ElfRoPageCache slot for an ET_DYN image.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param roCache Optional read-only frame cache.
    /// @return Active cache entry pointer, or nullptr when caching is disabled.
    static ElfRoPageCache::Entry* findRoCacheEntry(
        victorios::types::Span<const uint8_t> elfImage, ElfRoPageCache* roCache) noexcept
    {
        if constexpr (CowPageFrameBackend<Backend>) {
            uint16_t objectType = victorios::elf::kObjectTypeExec;
            if ((roCache != nullptr)
                && (victorios::elf::Elf64Parser::readObjectType(elfImage, objectType) == victorios::elf::ParseError::Ok)
                && (objectType == victorios::elf::kObjectTypeDyn)) {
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
    bool tryMapCachedRoPage(const ElfSegmentLoadContext& ctx, uint64_t pageVirt, uint64_t flags, LeafTableCache& cache,
        bool& outMapped) const noexcept
    {
        outMapped = false;
        if constexpr (CowPageFrameBackend<Backend>) {
            const uint64_t cachedPhys = ctx.roCache->lookupPage(*ctx.cacheEntry, pageVirt - ctx.loadBias);
            if (cachedPhys == 0ULL)
                return true;
            if (!m_backend.retainFrame(cachedPhys))
                return false;
            if (!m_mapper.mapPage4KCached(ctx.userPml4Phys, pageVirt, cachedPhys, flags | kFlagShared, cache)) {
                (void)m_backend.freeFrame(cachedPhys);
                return false;
            }
            outMapped = true;
        }
        return true;
    }

    /// @brief Map the shared CoW zero frame for an all-zero writable .bss page.
    /// @param ctx Active ELF segment load context.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param flags Target leaf flags.
    /// @param cache Leaf table cache for contiguous mappings.
    /// @return True on success, or false on retention/mapping failure.
    bool mapCowZeroPage(
        const ElfSegmentLoadContext& ctx, uint64_t pageVirt, uint64_t flags, LeafTableCache& cache) const noexcept
    {
        if constexpr (CowPageFrameBackend<Backend>) {
            if (!m_backend.retainFrame(ctx.zeroPagePhys))
                return false;
            const uint64_t cowFlags = (flags & ~kFlagWritable) | kFlagCow;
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
        const uint64_t pageLimit = pageVirt + kPageSize4K;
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
    /// @return True when cached and mapped, or false when caller must map uncached or fail.
    bool mapAndInsertRoCache(const ElfSegmentLoadContext& ctx, uint64_t pageVirt, uint64_t flags,
        OwnedFrame& ownedFrame, LeafTableCache& cache) const noexcept
    {
        if constexpr (CowPageFrameBackend<Backend>) {
            const uint64_t phys = ownedFrame.get();
            if (!m_backend.retainFrame(phys))
                return false;
            if (!m_mapper.mapPage4KCached(ctx.userPml4Phys, pageVirt, phys, flags | kFlagShared, cache)) {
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
        victorios::types::Span<const uint8_t> payload, uint64_t pageVirt, LeafTableCache& cache) const noexcept
    {
        const bool fullOverwrite = (win.segDataStart <= pageVirt) && (win.segDataEnd >= (pageVirt + kPageSize4K));
        OwnedFrame ownedFrame    = fullOverwrite ? allocateRawOrZeroedFrame() : allocateOwnedFrame();
        if (!ownedFrame || !copySegmentBytesToFrame(ownedFrame.get(), pageVirt, win, payload))
            return false;

        if constexpr (CowPageFrameBackend<Backend>) {
            if (win.useRoCache && (ctx.cacheEntry->pageCount < ElfRoPageCache::kMaxPagesPerImage))
                return mapAndInsertRoCache(ctx, pageVirt, win.flags, ownedFrame, cache);
        }

        if (!m_mapper.mapPage4KCached(ctx.userPml4Phys, pageVirt, ownedFrame.get(), win.flags, cache))
            return false;
        (void)ownedFrame.release();
        return true;
    }

    /// @brief Allocate, populate, and map one page of an ELF64 PT_LOAD segment.
    /// @param ctx Active ELF segment load context.
    /// @param win Segment geometry and permission flags.
    /// @param payload File payload bytes for this segment.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param cache Leaf table cache for contiguous mappings.
    /// @return True on success, or false on allocation or mapping failure.
    bool mapElfSegmentPage(const ElfSegmentLoadContext& ctx, const ElfSegmentWindow& win,
        victorios::types::Span<const uint8_t> payload, uint64_t pageVirt, LeafTableCache& cache) const noexcept
    {
        if (win.useRoCache) {
            bool mapped = false;
            if (!tryMapCachedRoPage(ctx, pageVirt, win.flags, cache, mapped))
                return false;
            if (mapped)
                return true;
        }

        const bool pureZeroPage = (win.segDataStart >= (pageVirt + kPageSize4K)) || (win.segDataEnd <= pageVirt);
        if constexpr (CowPageFrameBackend<Backend>) {
            if (win.isWritable && pureZeroPage && (ctx.zeroPagePhys != 0ULL))
                return mapCowZeroPage(ctx, pageVirt, win.flags, cache);
        }

        return allocateAndMapSegmentPage(ctx, win, payload, pageVirt, cache);
    }

    /// @brief Map all pages belonging to one ELF64 PT_LOAD segment with strict W^X.
    /// @param ctx Active ELF segment load context.
    /// @param ph Program header of the PT_LOAD segment.
    /// @param payload File payload bytes for this segment.
    /// @return True when every page of the segment maps cleanly.
    bool mapElfLoadSegment(const ElfSegmentLoadContext& ctx, const victorios::elf::Elf64ProgramHeader& ph,
        victorios::types::Span<const uint8_t> payload) const noexcept
    {
        const bool isWritable = (ph.flags & victorios::elf::kSegmentFlagWrite) != 0U;
        const bool isExec     = (ph.flags & victorios::elf::kSegmentFlagExec) != 0U;
        if (isWritable && isExec)
            return false;

        const ElfSegmentWindow win {
            buildUserMmapFlags(isWritable, isExec, false, false),
            ph.vaddr + ctx.loadBias,
            ph.vaddr + ctx.loadBias + static_cast<uint64_t>(payload.size()),
            isWritable,
            (ctx.cacheEntry != nullptr) && !isWritable,
        };
        const uint64_t pageStart = (ph.vaddr & ~(kPageSize4K - 1ULL)) + ctx.loadBias;
        const uint64_t pageEnd   = alignUp(ph.vaddr + ph.memsz) + ctx.loadBias;
        LeafTableCache cache { };
        for (uint64_t pageVirt = pageStart; pageVirt < pageEnd; pageVirt += kPageSize4K) {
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
        const uint64_t pageVirt = virt & ~(kPageSize4K - 1ULL);
        const uint64_t pageOff  = virt & (kPageSize4K - 1ULL);
        if (pageOff + len <= kPageSize4K) {
            if (pageVirt != cursor.pageVirt) {
                uint64_t pPhys  = 0ULL;
                uint64_t pFlags = 0ULL;
                if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags) || ((pFlags & kFlagPresent) == 0ULL))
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
            if (!m_mapper.peekLeaf4K(userPml4Phys, byteVirt & ~(kPageSize4K - 1ULL), pPhys, pFlags)
                || ((pFlags & kFlagPresent) == 0ULL))
                return false;
            const auto* pv = static_cast<const uint8_t*>(m_backend.physToVirt(pPhys));
            if (pv == nullptr)
                return false;
            outBuf[b] = pv[byteVirt & (kPageSize4K - 1ULL)];
        }
        return true;
    }

    /// @brief Resolve a writable virtual pointer to one mapped user page and split Copy-on-Write when needed.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param pageVirt 4 kB-aligned user virtual page address.
    /// @return Writable pointer to the page frame, or nullptr on failure.
    uint8_t* resolveWritableUserPage(uint64_t userPml4Phys, uint64_t pageVirt) const noexcept
    {
        uint64_t pPhys  = 0ULL;
        uint64_t pFlags = 0ULL;
        if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags) || ((pFlags & kFlagPresent) == 0ULL))
            return nullptr;
        if constexpr (CowPageFrameBackend<Backend>) {
            if (((pFlags & kFlagWritable) == 0ULL) && ((pFlags & kFlagCow) != 0ULL)) {
                if (!resolveCowFault(userPml4Phys, pageVirt)
                    || !m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags))
                    return nullptr;
            }
        }
        if ((pFlags & kFlagWritable) == 0ULL)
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
        const uint64_t targetPage = targetVirt & ~(kPageSize4K - 1ULL);
        const uint64_t targetOff  = targetVirt & (kPageSize4K - 1ULL);
        if (targetOff + sizeof(uint64_t) <= kPageSize4K) {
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
            uint8_t* pv             = resolveWritableUserPage(userPml4Phys, byteVirt & ~(kPageSize4K - 1ULL));
            if (pv == nullptr)
                return false;
            pv[byteVirt & (kPageSize4K - 1ULL)] = static_cast<uint8_t>((value >> (b * 8U)) & 0xFFULL);
        }
        return true;
    }

    /// @brief Apply self-contained `R_X86_64_RELATIVE` relocations for a standalone static position-independent image.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param header Deserialized ELF64 file header.
    /// @param loadBias Page-aligned load bias.
    /// @return True when relocations are absent or applied cleanly.
    bool applyStaticPieRelocations(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        const victorios::elf::Elf64Header& header, uint64_t loadBias) const noexcept
    {
        uint16_t objectType = victorios::elf::kObjectTypeExec;
        if (victorios::elf::Elf64Parser::readObjectType(elfImage, objectType) != victorios::elf::ParseError::Ok)
            return false;
        if (objectType != victorios::elf::kObjectTypeDyn)
            return true;

        victorios::elf::Elf64ProgramHeader dynPh { };
        bool hasDynamic = false;
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t off = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(i) * sizeof(victorios::elf::Elf64ProgramHeader);
            const auto ph = victorios::elf::readElfStruct<victorios::elf::Elf64ProgramHeader>(elfImage, off);
            if ((ph.type == victorios::elf::kProgramTypeDynamic) && (ph.memsz > 0ULL)) {
                hasDynamic = true;
                dynPh      = ph;
            }
        }
        if (!hasDynamic)
            return true;
        if ((dynPh.filesz > elfImage.size()) || (dynPh.offset > elfImage.size() - dynPh.filesz))
            return false;

        victorios::elf::DynamicInfo dyn { };
        const victorios::types::Span<const uint8_t> dynBytes(
            elfImage.data() + static_cast<size_t>(dynPh.offset), static_cast<size_t>(dynPh.filesz));
        if (victorios::elf::DynamicSectionParser::parse(dynBytes, dyn) != victorios::elf::DynamicError::Ok)
            return false;
        return applyRelativeRelaTable(userPml4Phys, dyn, loadBias);
    }

    /// @brief Apply one `R_X86_64_RELATIVE` relocation entry read from `entryVirt`.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param entryVirt User virtual address of the Elf64Rela entry.
    /// @param loadBias Page-aligned load bias.
    /// @param relaCursor Cached read cursor for the relocation table.
    /// @param targetCursor Cached write cursor for relocation targets.
    /// @return True when the entry is `R_X86_64_NONE` or applied cleanly.
    bool applyOneRelativeRela(uint64_t userPml4Phys, uint64_t entryVirt, uint64_t loadBias, UserPageCursor& relaCursor,
        UserPageCursor& targetCursor) const noexcept
    {
        uint8_t rawRela[sizeof(victorios::elf::Elf64Rela)] { };
        if (!readMappedUserBytes(userPml4Phys, entryVirt, rawRela, sizeof(rawRela), relaCursor))
            return false;
        const auto rela = victorios::elf::readElfStruct<victorios::elf::Elf64Rela>(
            victorios::types::Span<const uint8_t>(rawRela, sizeof(rawRela)), 0U);
        const uint32_t relType = static_cast<uint32_t>(rela.info & 0xFFFFFFFFULL);
        if (relType == victorios::elf::kRelocNone)
            return true;
        if (relType != victorios::elf::kRelocRelative)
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
    bool applyRelativeRelaTable(
        uint64_t userPml4Phys, const victorios::elf::DynamicInfo& dyn, uint64_t loadBias) const noexcept
    {
        if (dyn.relaSize == 0ULL)
            return true;
        if ((dyn.relaEntrySize != sizeof(victorios::elf::Elf64Rela))
            || ((dyn.relaSize % sizeof(victorios::elf::Elf64Rela)) != 0ULL))
            return false;
        if ((dyn.relaTab > UINT64_MAX - loadBias) || (dyn.relaTab + loadBias > UINT64_MAX - dyn.relaSize))
            return false;

        const uint64_t relaCount = dyn.relaSize / sizeof(victorios::elf::Elf64Rela);
        UserPageCursor relaCursor { };
        UserPageCursor targetCursor { };
        for (uint64_t r = 0ULL; r < relaCount; ++r) {
            const uint64_t entryVirt = dyn.relaTab + loadBias + (r * sizeof(victorios::elf::Elf64Rela));
            if (!applyOneRelativeRela(userPml4Phys, entryVirt, loadBias, relaCursor, targetCursor))
                return false;
        }
        return true;
    }

    /// @brief Check whether any PT_LOAD segment matches a PT_GNU_RELRO segment identically.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param header Deserialized ELF64 file header.
    /// @param relroPh Candidate PT_GNU_RELRO program header.
    /// @return True when a PT_LOAD segment has matching `vaddr` and `memsz`.
    static bool hasExactRelroLoadMatch(victorios::types::Span<const uint8_t> elfImage,
        const victorios::elf::Elf64Header& header, const victorios::elf::Elf64ProgramHeader& relroPh) noexcept
    {
        for (uint16_t k = 0U; k < header.phnum; ++k) {
            const size_t loff = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(k) * sizeof(victorios::elf::Elf64ProgramHeader);
            const auto lph = victorios::elf::readElfStruct<victorios::elf::Elf64ProgramHeader>(elfImage, loff);
            if ((lph.type == victorios::elf::kProgramTypeLoad) && (lph.vaddr == relroPh.vaddr)
                && (lph.memsz == relroPh.memsz))
                return true;
        }
        return false;
    }

    /// @brief Seal all `PT_GNU_RELRO` pages read-only and non-executable.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param elfImage Raw ELF64 image bytes.
    /// @param header Deserialized ELF64 file header.
    /// @param loadBias Page-aligned load bias.
    /// @return True when every read-only-after-relocation page sealed cleanly.
    bool sealGnuRelroSegments(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        const victorios::elf::Elf64Header& header, uint64_t loadBias) const noexcept
    {
        for (uint16_t i = 0U; i < header.phnum; ++i) {
            const size_t off = static_cast<size_t>(header.phoff)
                + static_cast<size_t>(i) * sizeof(victorios::elf::Elf64ProgramHeader);
            const auto ph = victorios::elf::readElfStruct<victorios::elf::Elf64ProgramHeader>(elfImage, off);
            if ((ph.type != victorios::elf::kProgramTypeGnuRelro) || (ph.memsz == 0ULL))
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
            for (uint64_t pageVirt = relroStart + loadBias; pageVirt < relroEnd + loadBias; pageVirt += kPageSize4K) {
                uint64_t pPhys  = 0ULL;
                uint64_t pFlags = 0ULL;
                if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, pPhys, pFlags) || ((pFlags & kFlagPresent) == 0ULL))
                    return false;
                const uint64_t sealedFlags = (pFlags & ~(kFlagWritable | kFlagCow)) | kFlagNoExecute | kFlagRelroSealed;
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
        victorios::types::Span<const uint8_t> interpSpan { };
        if (victorios::elf::Elf64Parser::extractInterpSpan(elfImage, interpSpan) != victorios::elf::ParseError::Ok)
            return false;
        if (!interpSpan.empty())
            return true;
        const auto header = victorios::elf::readElfStruct<victorios::elf::Elf64Header>(elfImage, 0U);
        return applyStaticPieRelocations(userPml4Phys, elfImage, header, loadBias)
            && sealGnuRelroSegments(userPml4Phys, elfImage, header, loadBias);
    }

    /// @brief Validate alignment and bounds for a shared region inside the IPC buffer window.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param spec Shared region specification.
    /// @param outSpanBytes Receives the page-aligned byte span on success.
    /// @return True when all fields are aligned and inside `[kUserIpcBufferBase, kUserIpcBufferLimit)`.
    static bool validateSharedRegionSpec(
        uint64_t userPml4Phys, const SharedRegionSpec& spec, uint64_t& outSpanBytes) noexcept
    {
        if ((userPml4Phys == 0ULL) || (spec.physBase == 0ULL) || (spec.sizeBytes == 0ULL))
            return false;
        if (((spec.virtBase & (kPageSize4K - 1ULL)) != 0ULL) || ((spec.physBase & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        outSpanBytes = alignUp(spec.sizeBytes);
        return (spec.virtBase >= kUserIpcBufferBase) && (spec.virtBase < kUserIpcBufferLimit)
            && (outSpanBytes <= (kUserIpcBufferLimit - spec.virtBase));
    }

    /// @brief Validate alignment and bounds inside `[kUserMmapBase, kUserMmapLimit)`.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param virtBase Starting virtual address.
    /// @param sizeBytes Positive byte length.
    /// @param outSpanBytes Receives the page-aligned byte span on success.
    /// @return True when the range lies cleanly inside the mmap window.
    static bool validateMmapWindow(
        uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes, uint64_t& outSpanBytes) noexcept
    {
        if ((userPml4Phys == 0ULL) || (sizeBytes == 0ULL) || ((virtBase & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;
        outSpanBytes = alignUp(sizeBytes);
        return (virtBase >= kUserMmapBase) && (virtBase < kUserMmapLimit)
            && (outSpanBytes <= (kUserMmapLimit - virtBase));
    }

    /// @brief Validate W^X, pointer, and window bounds for `mapSharedPhysArray()`.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param spec Shared physical frame array specification.
    /// @return True when the specification is valid.
    static bool validateSharedPhysArraySpec(uint64_t userPml4Phys, const SharedPhysArraySpec& spec) noexcept
    {
        if ((userPml4Phys == 0ULL) || (spec.pageCount == 0ULL) || (spec.writable && spec.executable)
            || (spec.writable && !spec.maxWritable))
            return false;
        if ((spec.arrayLen > 0ULL) && (spec.physPages == nullptr))
            return false;
        if (spec.pageCount > (kUserMmapLimit - kUserMmapBase) / kPageSize4K)
            return false;
        uint64_t unusedSpan = 0ULL;
        return validateMmapWindow(userPml4Phys, spec.virtBase, spec.pageCount * kPageSize4K, unusedSpan);
    }

    /// @brief Construct user leaf page flags from W^X and shared attributes.
    /// @param writable True to set kFlagWritable.
    /// @param executable True to omit kFlagNoExecute.
    /// @param shared True to set kFlagShared.
    /// @param maxWritable True to set kFlagSharedMaxWrite.
    /// @return Encoded leaf flag bitmask.
    static constexpr uint64_t buildUserMmapFlags(bool writable, bool executable, bool shared, bool maxWritable) noexcept
    {
        uint64_t flags = kFlagUser;
        if (shared)
            flags |= kFlagShared;
        if (maxWritable)
            flags |= kFlagSharedMaxWrite;
        if (writable)
            flags |= kFlagWritable;
        if (!executable)
            flags |= kFlagNoExecute;
        return flags;
    }

    /// @brief Shoot down a displaced virtual page and release its backing frame.
    /// @tparam ShootdownFn Shootdown callback type.
    /// @param pageVirt Displaced virtual page address.
    /// @param oldPhys Physical frame address of the displaced page.
    /// @param oldFlags Original leaf flags of the displaced page.
    /// @param shootdownFn Callback invoked before freeing `oldPhys`.
    template <typename ShootdownFn>
    void releaseDisplacedLeaf(
        uint64_t pageVirt, uint64_t oldPhys, uint64_t oldFlags, ShootdownFn&& shootdownFn) const noexcept
    {
        shootdownFn(pageVirt);
        if constexpr (CowPageFrameBackend<Backend>) {
            (void)m_backend.freeFrame(oldPhys);
        } else if ((oldFlags & kFlagShared) == 0ULL) {
            (void)m_backend.freeFrame(oldPhys);
        }
        // else: intentionally unhandled
    }

    /// @brief Emit one batched range TLB shootdown and free all frames in `batch`.
    /// @tparam RangeShootdownFn Range shootdown callback type.
    /// @param batch Mutable unmap batch flushed and reset to empty.
    /// @param shootdownRangeFn Callback invoked with `(firstVa, spanPages)`.
    template <typename RangeShootdownFn>
    void flushUnmapBatch(UnmapBatch& batch, RangeShootdownFn&& shootdownRangeFn) const noexcept
    {
        if (batch.count == 0U)
            return;
        const uint64_t spanPages = ((batch.lastVa - batch.firstVa) / kPageSize4K) + 1ULL;
        shootdownRangeFn(batch.firstVa, spanPages);
        for (size_t i = 0U; i < batch.count; ++i) {
            if constexpr (CowPageFrameBackend<Backend>) {
                (void)m_backend.freeFrame(batch.phys[i]);
            } else if ((batch.flags[i] & kFlagShared) == 0ULL) {
                (void)m_backend.freeFrame(batch.phys[i]);
            }
            // else: intentionally unhandled
        }
        batch.count = 0U;
    }

    /// @brief Retain and map one shared physical frame into user memory.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param phys 4 kB-aligned physical frame address.
    /// @param flags Leaf page flags.
    /// @return True when retained and mapped cleanly.
    bool mapRetainedSharedPage(uint64_t userPml4Phys, uint64_t pageVirt, uint64_t phys, uint64_t flags) const noexcept
    {
        if constexpr (CowPageFrameBackend<Backend>) {
            if (!m_backend.retainFrame(phys))
                return false;
        }
        if (!m_mapper.mapPage4K(userPml4Phys, pageVirt, phys, flags)) {
            if constexpr (CowPageFrameBackend<Backend>)
                (void)m_backend.freeFrame(phys);
            return false;
        }
        return true;
    }

    /// @brief Map one shared physical frame array element and release any displaced leaf.
    /// @tparam ShootdownFn Shootdown callback type.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param phys 4 kB-aligned physical frame address.
    /// @param flags Leaf page flags.
    /// @param shootdownFn Callback invoked when displacing an existing leaf.
    /// @return True when mapped cleanly.
    template <typename ShootdownFn>
    bool mapOneSharedArrayPage(uint64_t userPml4Phys, uint64_t pageVirt, uint64_t phys, uint64_t flags,
        ShootdownFn&& shootdownFn) const noexcept
    {
        uint64_t oldPhys   = 0ULL;
        uint64_t oldFlags  = 0ULL;
        const bool hadLeaf = m_mapper.peekLeaf4K(userPml4Phys, pageVirt, oldPhys, oldFlags);
        if (!mapRetainedSharedPage(userPml4Phys, pageVirt, phys, flags))
            return false;
        if (hadLeaf && (oldPhys != 0ULL))
            releaseDisplacedLeaf(pageVirt, oldPhys, oldFlags, shootdownFn);
        return true;
    }

    /// @brief Allocate a fresh frame, copy one 4 kB page, and map it into `dstPml4`.
    /// @param dstPml4 Destination user PML4 physical address.
    /// @param virt Target virtual page address.
    /// @param srcPhys Source physical frame address.
    /// @param flags Original leaf flags from the source mapping.
    /// @return True when copied and mapped cleanly.
    bool cloneLeafPageCopy(uint64_t dstPml4, uint64_t virt, uint64_t srcPhys, uint64_t flags) const noexcept
    {
        OwnedFrame ownedCopy = allocateOwnedFrame();
        if (!ownedCopy)
            return false;
        const auto* srcBytes = static_cast<const uint8_t*>(m_backend.physToVirt(srcPhys));
        auto* dstBytes       = static_cast<uint8_t*>(m_backend.physToVirt(ownedCopy.get()));
        if ((srcBytes == nullptr) || (dstBytes == nullptr))
            return false;
        __builtin_memcpy(dstBytes, srcBytes, kPageSize4K);
        if (!m_mapper.mapPage4K(dstPml4, virt, ownedCopy.get(), flags & ~kFlagPresent))
            return false;
        (void)ownedCopy.release();
        return true;
    }

    /// @brief Allocate one zeroed physical frame wrapped in an OwnedFrame guard.
    /// @return OwnedFrame managing the allocated physical frame, or empty on exhaustion.
    OwnedFrame allocateOwnedFrame() const noexcept
    {
        return OwnedFrame(m_backend.allocateZeroedFrame(), FrameDeleter { &m_backend });
    }

    /// @brief Allocate one raw frame when supported, or fall back to a zeroed frame.
    /// @return OwnedFrame managing the allocated physical frame, or empty on exhaustion.
    OwnedFrame allocateRawOrZeroedFrame() const noexcept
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
