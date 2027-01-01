#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief User address-space layout types, Copy-on-Write helpers, and page-protection operations.
namespace victorios::mm {

/// @brief First Page Map Level 4 (PML4) slot belonging to higher-half kernel mappings.
inline constexpr size_t kKernelPml4StartIndex = 256U;

/// @brief ELF64 entry and program header geometry returned by loadElf64WithInfo().
/// @satisfies VICTORIOS-MM-002-04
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
/// @satisfies VICTORIOS-MM-002-04
struct ElfRoPageCache {
    /// @brief Maximum distinct `ELF64` images tracked in the cache.
    static constexpr size_t kMaxImages = 4U;
    /// @brief Maximum cached `4 kB` read-only pages per image.
    static constexpr size_t kMaxPagesPerImage = 128U;

    /// @brief Cached read-only frame entries for one immutable image span.
    /// @satisfies VICTORIOS-MM-002-04
    struct Entry {
        /// @brief Immutable image pointer key (for example inside the ramdisk `TAR` span).
        const uint8_t* imageData { nullptr };
        /// @brief Byte size of the immutable image span.
        size_t imageSize { 0U };
        /// @brief Number of populated entries in `pageRelVirts` and `pagePhys`.
        size_t pageCount { 0U };
        /// @brief Bias-relative `4 kB`-aligned virtual page offsets.
        uint64_t pageRelVirts[kMaxPagesPerImage] {};
        /// @brief Physical frame addresses retained by this cache entry.
        uint64_t pagePhys[kMaxPagesPerImage] {};
    };

    /// @brief Fixed array of cached immutable image entries.
    Entry entries[kMaxImages] {};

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
/// @satisfies VICTORIOS-MM-002-04
struct ElfLoadOptions {
    /// @brief Page-aligned bias added to every segment virtual address.
    uint64_t loadBias { 0ULL };
    /// @brief Optional cache sharing immutable read-only frames for `ET_DYN` images.
    ElfRoPageCache* roCache { nullptr };
    /// @brief Optional shared zero-filled frame mapped `CoW` for pure-zero `.bss` pages.
    uint64_t zeroPagePhys { 0ULL };
};

/// @brief Specification for mapping a contiguous shared physical region into the IPC buffer window.
/// @satisfies VICTORIOS-MM-002-04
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
/// @satisfies VICTORIOS-MM-002-04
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
/// @satisfies VICTORIOS-MM-002-04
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

/// @brief Frame deleter policy releasing an allocated physical frame back to `Backend`.
/// @tparam Backend Frame allocator satisfying `PageFrameBackend`.
/// @satisfies VICTORIOS-MM-002-04
template <PageFrameBackend Backend> struct FrameDeleter {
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
/// @tparam Backend Frame allocator satisfying `PageFrameBackend`.
template <PageFrameBackend Backend>
using OwnedFrame = victorios::types::OwnedResource<uint64_t, FrameDeleter<Backend>, 0ULL>;

/// @brief Shared Copy-on-Write, protection, cloning, and rollback helpers for user address spaces.
/// @tparam Backend Frame allocator and physical-to-virtual translator satisfying `PageFrameBackend`.
/// @satisfies VICTORIOS-MM-002-04
template <PageFrameBackend Backend> class UserSpaceCowOps {
public:
    /// @brief Construct helper bound to a frame backend and page-table mapper.
    /// @param backend Frame allocator backend reference.
    /// @param mapper Page-table mapper bound to `backend`.
    constexpr UserSpaceCowOps(Backend& backend, const PageTableMapper<Backend>& mapper) noexcept
        : m_backend(backend)
        , m_mapper(mapper)
    {
    }

    /// @brief Align a byte size upward to a 4 kB page boundary.
    /// @param bytes Input byte length.
    /// @return Page-aligned byte length greater than or equal to bytes.
    static constexpr uint64_t alignUp(uint64_t bytes) noexcept
    {
        return (bytes + kPageSize4K - 1ULL) & ~(kPageSize4K - 1ULL);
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

    /// @brief Check whether a leaf page allows changing permissions to `baseProt` / `wantsWrite`.
    /// @param flags Existing page table leaf flags.
    /// @param baseProt Requested base protection bits (`1` read, `2` write, `4` execute).
    /// @param wantsWrite True when `PROT_WRITE` is requested.
    /// @return True when Read-Only Relocations (RELRO) sealing and shared-mapping ceilings permit the change.
    static constexpr bool isProtectLeafPermitted(uint64_t flags, uint32_t baseProt, bool wantsWrite) noexcept
    {
        if (((flags & kFlagRelroSealed) != 0ULL) && ((baseProt & 6U) != 0U))
            return false;
        if (wantsWrite && ((flags & kFlagShared) != 0ULL) && ((flags & kFlagSharedMaxWrite) == 0ULL))
            return false;
        return true;
    }

    /// @brief Allocate one zeroed physical frame wrapped in an `OwnedFrame` guard.
    /// @return `OwnedFrame` managing the allocated physical frame, or empty on exhaustion.
    OwnedFrame<Backend> allocateOwnedFrame() const noexcept
    {
        return OwnedFrame<Backend>(m_backend.allocateZeroedFrame(), FrameDeleter<Backend> { &m_backend });
    }

    /// @brief Allocate one raw frame when supported, or fall back to a zeroed frame.
    /// @return `OwnedFrame` managing the allocated physical frame, or empty on exhaustion.
    OwnedFrame<Backend> allocateRawOrZeroedFrame() const noexcept
    {
        if constexpr (RawPageFrameBackend<Backend>)
            return OwnedFrame<Backend>(m_backend.allocateRawFrame(), FrameDeleter<Backend> { &m_backend });
        else
            return allocateOwnedFrame();
    }

    /// @brief Unmap and free newly mapped user pages inside `[virtBase, virtBase + mappedBytes)`.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param virtBase 4 kB-aligned starting virtual address of the partial mapping.
    /// @param mappedBytes Byte length already mapped before failure.
    void rollbackNewUserRange(uint64_t userPml4Phys, uint64_t virtBase, uint64_t mappedBytes) const noexcept
    {
        for (uint64_t off = 0ULL; off < mappedBytes; off += kPageSize4K) {
            uint64_t phys  = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.clearLeaf4KAndGetPhys(userPml4Phys, virtBase + off, phys, flags))
                continue;
            if constexpr (CowPageFrameBackend<Backend>) {
                (void)m_backend.freeFrame(phys);
            } else if ((flags & kFlagShared) == 0ULL) {
                (void)m_backend.freeFrame(phys);
            } else {
                // Shared frame remains owned by its backing region.
            }
        }
    }

    /// @brief Count existing leaf page mappings inside `[virtBase, virtBase + spanBytes)`.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param virtBase 4 kB-aligned starting virtual address.
    /// @param spanBytes Page-aligned byte length to scan.
    /// @return Number of pages in the range that currently have leaf entries.
    uint64_t countMappedLeaves(uint64_t userPml4Phys, uint64_t virtBase, uint64_t spanBytes) const noexcept
    {
        uint64_t count = 0ULL;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            uint64_t phys  = 0ULL;
            uint64_t flags = 0ULL;
            if (m_mapper.peekLeaf4K(userPml4Phys, virtBase + off, phys, flags)) {
                ++count;
            }
        }
        return count;
    }

    /// @brief Return true when any leaf page in `[virtBase, virtBase + spanBytes)` is `RELRO`-sealed.
    /// @param userPml4Phys Target user PML4 physical address.
    /// @param virtBase Page-aligned starting virtual address.
    /// @param spanBytes Page-aligned byte length to scan.
    /// @return True when any covered page carries `kFlagRelroSealed`.
    bool rangeHasRelroSealedLeaf(uint64_t userPml4Phys, uint64_t virtBase, uint64_t spanBytes) const noexcept
    {
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            uint64_t phys  = 0ULL;
            uint64_t flags = 0ULL;
            if (m_mapper.peekLeaf4K(userPml4Phys, virtBase + off, phys, flags)
                && ((flags & kFlagRelroSealed) != 0ULL)) {
                return true;
            }
        }
        return false;
    }

    /// @brief Restore saved leaf entries (`0` for previously absent) after a failed range remap.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param virtBase 4 kB-aligned starting virtual address.
    /// @param savedPtes Saved prior raw leaf PTEs (`oldPhys | oldFlags`, or `0` when absent).
    /// @param count Number of modified entries `[0, count)` to roll back.
    void restoreSavedRawPtes(
        uint64_t userPml4Phys, uint64_t virtBase, const uint64_t* savedPtes, size_t count) const noexcept
    {
        for (size_t j = 0U; j < count; ++j) {
            const uint64_t pageVirt = virtBase + (static_cast<uint64_t>(j) * kPageSize4K);
            uint64_t newPhys        = 0ULL;
            uint64_t newFlags       = 0ULL;
            if (m_mapper.clearLeaf4KAndGetPhys(userPml4Phys, pageVirt, newPhys, newFlags)) {
                (void)m_backend.freeFrame(newPhys);
            }
            const uint64_t oldPte = savedPtes[j];
            if (oldPte != 0ULL) {
                const uint64_t oldPhys  = oldPte & kPageAddressMask;
                const uint64_t oldFlags = oldPte & ~kPageAddressMask;
                (void)m_mapper.mapPage4K(userPml4Phys, pageVirt, oldPhys, oldFlags);
            }
        }
    }

    /// @brief Allocate a fresh frame, copy one 4 kB page, and map it into `dstPml4`.
    /// @param dstPml4 Destination user PML4 physical address.
    /// @param virt Target virtual page address.
    /// @param srcPhys Source physical frame address.
    /// @param flags Original leaf flags from the source mapping.
    /// @return True when copied and mapped cleanly.
    bool cloneLeafPageCopy(uint64_t dstPml4, uint64_t virt, uint64_t srcPhys, uint64_t flags) const noexcept
    {
        OwnedFrame<Backend> ownedCopy = allocateOwnedFrame();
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

        OwnedFrame<Backend> ownedNewFrame = allocateOwnedFrame();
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

    /// @brief Clone lower-half leaves using shared Copy-on-Write (`CoW`) page mappings.
    /// @param srcPml4Phys Physical root PML4 of the parent user address space.
    /// @param dstPml4 Physical root PML4 of the newly created child user address space.
    /// @param skipVirtPage Single 4 kB virtual page excluded from cloning (`IPC` client buffer).
    /// @return True when all leaves cloned cleanly.
    bool cloneLowerHalfCow(uint64_t srcPml4Phys, uint64_t dstPml4, uint64_t skipVirtPage) const noexcept
        requires CowPageFrameBackend<Backend>
    {
        const LeafCloneFilter filter { kKernelPml4StartIndex, skipVirtPage, kUserIpcBufferBase, kUserIpcBufferLimit };
        return m_mapper.cloneLowerHalfLeaves(srcPml4Phys, dstPml4, filter,
            [&](uint64_t srcPhys, uint64_t flags, uint64_t& dstPte, uint64_t& updatedSrcPte) noexcept {
                if (!m_backend.retainFrame(srcPhys))
                    return false;
                const bool isShared        = (flags & kFlagShared) != 0ULL;
                const bool trackCow        = !isShared && ((flags & (kFlagWritable | kFlagCow)) != 0ULL);
                const uint64_t cleanFlags  = flags & ~(kFlagPresent | kFlagEdacSealed);
                const uint64_t mappedFlags = trackCow ? ((cleanFlags & ~kFlagWritable) | kFlagCow) : cleanFlags;
                dstPte                     = (srcPhys & kPageAddressMask) | (mappedFlags | kFlagPresent);
                if (trackCow)
                    updatedSrcPte = dstPte;
                return true;
            });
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
        uint64_t spanBytes = 0ULL;
        bool sealRelro     = false;
        if (!validateProtectArgs(userPml4Phys, virtBase, sizeBytes, prot, spanBytes, sealRelro))
            return false;

        const uint32_t baseProt = prot & 7U;
        const bool wantsWrite   = (baseProt & 2U) != 0U;
        if ((spanBytes > kPageSize4K)
            && !precheckProtectRange(userPml4Phys, virtBase, spanBytes, baseProt, wantsWrite, outPermDenied))
            return false;

        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            if (!applyProtectLeaf(userPml4Phys, virtBase + off, baseProt, wantsWrite, sealRelro,
                    spanBytes == kPageSize4K, outPermDenied, shootdownFn))
                return false;
        }
        return true;
    }

private:
    /// @brief Validate `protectRegion` arguments, W^X flags, and `mmap` window bounds.
    /// @param userPml4Phys Target user PML4 physical address.
    /// @param virtBase Starting virtual address.
    /// @param sizeBytes Requested byte length.
    /// @param prot Requested protection mask.
    /// @param outSpanBytes Receives page-aligned byte span.
    /// @param outSealRelro Receives true when `kVmProtSealRelro` is requested.
    /// @return True when all arguments are valid.
    static bool validateProtectArgs(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes, uint32_t prot,
        uint64_t& outSpanBytes, bool& outSealRelro) noexcept
    {
        if ((userPml4Phys == 0ULL) || (sizeBytes == 0ULL) || ((virtBase & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        outSealRelro = (prot & victorios::abi::kVmProtSealRelro) != 0ULL;
        if (outSealRelro) {
            if (prot != (1U | static_cast<uint32_t>(victorios::abi::kVmProtSealRelro)))
                return false;
        } else if (((prot & ~7U) != 0U) || (((prot & 2U) != 0U) && ((prot & 4U) != 0U))) {
            return false;
        }
        // else: intentionally unhandled
        if (sizeBytes > (kUserMmapLimit - kUserMmapBase))
            return false;
        outSpanBytes = alignUp(sizeBytes);
        return (virtBase >= kUserMmapBase) && (virtBase < kUserMmapLimit)
            && (outSpanBytes <= (kUserMmapLimit - virtBase));
    }

    /// @brief Pre-validate every leaf page before mutating a multi-page protection range.
    /// @param userPml4Phys Target user PML4 physical address.
    /// @param virtBase Starting virtual address.
    /// @param spanBytes Page-aligned range span in bytes.
    /// @param baseProt Base protection bits.
    /// @param wantsWrite True when write access is requested.
    /// @param outPermDenied Optional output flag set true on permission denial.
    /// @return True when every covered leaf allows the change.
    bool precheckProtectRange(uint64_t userPml4Phys, uint64_t virtBase, uint64_t spanBytes, uint32_t baseProt,
        bool wantsWrite, bool* outPermDenied) const noexcept
    {
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            uint64_t phys  = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.peekLeaf4K(userPml4Phys, virtBase + off, phys, flags))
                return false;
            if (!isProtectLeafPermitted(flags, baseProt, wantsWrite)) {
                if (outPermDenied != nullptr)
                    *outPermDenied = true;
                return false;
            }
        }
        return true;
    }

    /// @brief Copy-break a private shared-ref leaf page, including non-present `PROT_NONE` pages.
    /// @param userPml4Phys Target user PML4 physical address.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param ioPhys In/out leaf physical frame address replaced with the private copy.
    /// @param ioFlags In/out leaf flags with `kFlagCow` cleared on success.
    /// @return True when the leaf points at an exclusively owned frame.
    bool breakPrivateSharedLeaf(
        uint64_t userPml4Phys, uint64_t pageVirt, uint64_t& ioPhys, uint64_t& ioFlags) const noexcept
        requires CowPageFrameBackend<Backend>
    {
        if (m_backend.frameRefCount(ioPhys) <= 1U) {
            ioFlags &= ~kFlagCow;
            return true;
        }
        OwnedFrame<Backend> ownedNew = allocateOwnedFrame();
        if (!ownedNew)
            return false;
        const auto* srcBytes = static_cast<const uint8_t*>(m_backend.physToVirt(ioPhys));
        auto* dstBytes       = static_cast<uint8_t*>(m_backend.physToVirt(ownedNew.get()));
        if ((srcBytes == nullptr) || (dstBytes == nullptr))
            return false;
        __builtin_memcpy(dstBytes, srcBytes, kPageSize4K);
        const uint64_t newFlags = ioFlags & ~(kFlagPresent | kFlagCow);
        if (!m_mapper.updateLeaf4K(userPml4Phys, pageVirt, ownedNew.get(), newFlags))
            return false;
        const uint64_t newPhys = ownedNew.release();
        (void)m_backend.freeFrame(ioPhys);
        ioPhys  = newPhys;
        ioFlags = newFlags;
        return true;
    }

    /// @brief Update one leaf page's protection bits, resolving `CoW` before granting write access.
    /// @tparam ShootdownFn Shootdown callback type.
    /// @param userPml4Phys Target user PML4 physical address.
    /// @param pageVirt Target 4 kB virtual page address.
    /// @param baseProt Base protection bits.
    /// @param wantsWrite True when write access is requested.
    /// @param sealRelro True to permanently seal the leaf read-only.
    /// @param checkPerm True to re-check `isProtectLeafPermitted` for single-page updates.
    /// @param outPermDenied Optional output flag set true on permission denial.
    /// @param shootdownFn Callback invoked after updating the leaf entry.
    /// @return True on success.
    template <typename ShootdownFn>
    bool applyProtectLeaf(uint64_t userPml4Phys, uint64_t pageVirt, uint32_t baseProt, bool wantsWrite, bool sealRelro,
        bool checkPerm, bool* outPermDenied, ShootdownFn&& shootdownFn) const noexcept
        requires CowPageFrameBackend<Backend>
    {
        uint64_t phys  = 0ULL;
        uint64_t flags = 0ULL;
        if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, phys, flags))
            return false;
        if (checkPerm && !isProtectLeafPermitted(flags, baseProt, wantsWrite)) {
            if (outPermDenied != nullptr)
                *outPermDenied = true;
            return false;
        }
        const bool isShared     = (flags & kFlagShared) != 0ULL;
        const bool hasSharedRef = !isShared && (((flags & kFlagCow) != 0ULL) || (m_backend.frameRefCount(phys) > 1U));
        if (wantsWrite && hasSharedRef && !breakPrivateSharedLeaf(userPml4Phys, pageVirt, phys, flags))
            return false;
        const uint64_t keepCow = (!wantsWrite && hasSharedRef) ? kFlagCow : 0ULL;
        uint64_t newFlags      = kFlagUser | (wantsWrite ? kFlagWritable : 0ULL)
            | (((baseProt & 4U) == 0U) ? kFlagNoExecute : 0ULL)
            | (isShared ? (flags & (kFlagShared | kFlagSharedMaxWrite)) : 0ULL) | (flags & kFlagRelroSealed)
            | (sealRelro ? kFlagRelroSealed : 0ULL) | keepCow | ((baseProt != 0U) ? kFlagPresent : 0ULL);
        if (!m_mapper.updateLeaf4KFlags(userPml4Phys, pageVirt, phys, newFlags))
            return false;
        shootdownFn(pageVirt);
        return true;
    }

    /// @brief Frame allocator and translation backend.
    Backend& m_backend;
    /// @brief Page-table mapper bound to `m_backend`.
    const PageTableMapper<Backend>& m_mapper;
};

} // namespace victorios::mm
