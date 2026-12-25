#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Virtual base address of the Higher-Half Direct Map (HHDM) covering physical memory.
inline constexpr uint64_t kHhdmBase = 0xFFFF800000000000ULL;

/// @brief Virtual base address of the dynamic microkernel heap region.
inline constexpr uint64_t kKernelHeapBase = 0xFFFF900000000000ULL;

/// @brief Virtual base address for remapping uncached Memory-Mapped Input/Output (MMIO) devices.
inline constexpr uint64_t kMmioRemapBase = 0xFFFFA00000000000ULL;

/// @brief Higher-half link base address of the microkernel image.
inline constexpr uint64_t kKernelVirtualBase = 0xFFFFFFFF80000000ULL;

/// @brief Standard x86_64 4 kB page size in bytes.
inline constexpr uint64_t kPageSize4K = 4096ULL;

/// @brief Large x86_64 2 MB page size in bytes.
inline constexpr uint64_t kPageSize2M = 0x200000ULL;

/// @brief Number of 64-bit entries inside one x86_64 paging table level.
inline constexpr size_t kTableEntryCount = 512U;

/// @brief Page table entry Present bit (bit 0).
inline constexpr uint64_t kFlagPresent = 1ULL << 0U;

/// @brief Page table entry Read/Write bit (bit 1).
inline constexpr uint64_t kFlagWritable = 1ULL << 1U;

/// @brief Page table entry User-Supervisor bit (bit 2).
inline constexpr uint64_t kFlagUser = 1ULL << 2U;

/// @brief Page table entry Page Write-Through (PWT) bit (bit 3).
inline constexpr uint64_t kFlagWriteThrough = 1ULL << 3U;

/// @brief Page table entry Page Cache Disable (PCD) bit (bit 4).
inline constexpr uint64_t kFlagCacheDisable = 1ULL << 4U;

/// @brief Page Directory entry Page Size (PS) bit for 2 MB pages (bit 7).
inline constexpr uint64_t kFlagHugePage = 1ULL << 7U;

/// @brief Software-available Page Table Entry bit marking shared Copy-on-Write (`CoW`) pages (bit 9).
inline constexpr uint64_t kFlagCow = 1ULL << 9U;

/// @brief Software-available Page Table Entry bit tagging `MAP_SHARED` pages (bit 10) that stay shared across `fork()`.
inline constexpr uint64_t kFlagShared = 1ULL << 10U;

/// @brief Software-available Page Table Entry bit allowing write protection upgrades on `MAP_SHARED` pages (bit 11).
inline constexpr uint64_t kFlagSharedMaxWrite = 1ULL << 11U;

/// @brief Software-available Page Table Entry bit sealing `PT_GNU_RELRO` pages read-only (bit 52).
inline constexpr uint64_t kFlagRelroSealed = 1ULL << 52U;

/// @brief Page table entry No-Execute (NX) bit (bit 63).
inline constexpr uint64_t kFlagNoExecute = 1ULL << 63U;

/// @brief Bitmask that extracts the 4 kB-aligned physical address from a page table entry.
inline constexpr uint64_t kPageAddressMask = 0x000FFFFFFFFFF000ULL;

/// @brief Concept that provides zeroed physical frames, frame freeing, and virtual translation for PageTableMapper.
template <typename T>
concept PageFrameBackend = requires(T& backend, uint64_t phys) {
    { backend.allocateZeroedFrame() } -> victorios::types::SameAs<uint64_t>;
    { backend.freeFrame(phys) } -> victorios::types::SameAs<bool>;
    { backend.physToVirt(phys) } -> victorios::types::SameAs<void*>;
};

/// @brief Refined page-frame backend concept adding physical reference counting for Copy-on-Write (`CoW`).
template <typename T>
concept CowPageFrameBackend = PageFrameBackend<T> && requires(T& backend, uint64_t phys) {
    { backend.retainFrame(phys) } -> victorios::types::SameAs<bool>;
    { backend.frameRefCount(phys) } -> victorios::types::SameAs<uint16_t>;
};

/// @brief Cached 2 MB leaf page-table handle used across contiguous 4 kB mappings.
struct LeafTableCache {
    /// @brief Cached 2 MB-aligned virtual base (`UINT64_MAX` when invalid).
    uint64_t pdVirt { UINT64_MAX };
    /// @brief Cached pointer to the leaf page table covering `pdVirt`.
    uint64_t* pt { nullptr };
};

/// @brief Exclusion filter for cloning lower-half 4 kB page-table leaves.
struct LeafCloneFilter {
    /// @brief Exclusive upper `PML4` slot bound.
    size_t maxPml4Index { 0U };
    /// @brief Single 4 kB virtual page excluded from cloning.
    uint64_t skipVirtPage { 0ULL };
    /// @brief Inclusive virtual start of excluded shared buffer window.
    uint64_t skipRangeStart { 0ULL };
    /// @brief Exclusive virtual end of excluded shared buffer window.
    uint64_t skipRangeEnd { 0ULL };
};

/// @brief Concept-parameterized 4-level x86_64 page table walker and mapper.
/// @tparam Backend Frame allocator and physical-to-virtual translator satisfying PageFrameBackend.
template <PageFrameBackend Backend> class PageTableMapper {
public:
    /// @brief Construct a PageTableMapper bound to a frame backend reference.
    /// @param backend Backend instance that supplies zeroed page-table frames.
    explicit constexpr PageTableMapper(Backend& backend) noexcept
        : m_backend(backend)
    {
    }

    /// @brief Map a 4 kB virtual page to a physical frame with explicit permission flags.
    /// @param pml4Phys Physical address of the root Page Map Level 4 (PML4) table.
    /// @param virt 4 kB-aligned virtual byte address.
    /// @param phys 4 kB-aligned physical byte address.
    /// @param flags Leaf page flags including kFlagPresent and optional kFlagWritable or kFlagNoExecute.
    /// @return True on success, or false on unaligned addresses or frame exhaustion.
    bool mapPage4K(uint64_t pml4Phys, uint64_t virt, uint64_t phys, uint64_t flags) const noexcept
    {
        if ((pml4Phys == 0ULL) || ((virt & (kPageSize4K - 1ULL)) != 0ULL) || ((phys & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        uint64_t* pdpt = ensureChildTable(pml4Phys, pml4Index(virt), flags);
        if (pdpt == nullptr)
            return false;

        const uint64_t pdptPhys = tableEntryPhys(pml4Phys, pml4Index(virt));
        uint64_t* pd            = ensureChildTable(pdptPhys, pdptIndex(virt), flags);
        if (pd == nullptr)
            return false;

        const uint64_t pdPhys = tableEntryPhys(pdptPhys, pdptIndex(virt));
        uint64_t* pt          = ensureChildTable(pdPhys, pdIndex(virt), flags);
        if (pt == nullptr)
            return false;

        pt[ptIndex(virt)] = (phys & kPageAddressMask) | (flags | kFlagPresent);
        return true;
    }

    /// @brief Map a 4 kB page while caching the leaf page table across contiguous 2 MB ranges.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 4 kB-aligned virtual byte address.
    /// @param phys 4 kB-aligned physical byte address.
    /// @param flags Leaf page flags including kFlagPresent and optional kFlagWritable or kFlagNoExecute.
    /// @param cache Mutable cache holding the active 2 MB base and leaf page table pointer.
    /// @return True on success, or false on unaligned addresses or frame exhaustion.
    bool mapPage4KCached(
        uint64_t pml4Phys, uint64_t virt, uint64_t phys, uint64_t flags, LeafTableCache& cache) const noexcept
    {
        if ((pml4Phys == 0ULL) || ((virt & (kPageSize4K - 1ULL)) != 0ULL) || ((phys & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        const uint64_t pdBase = virt & ~(kPageSize2M - 1ULL);
        if ((pdBase != cache.pdVirt) || (cache.pt == nullptr)) {
            uint64_t* pdpt = ensureChildTable(pml4Phys, pml4Index(virt), flags);
            if (pdpt == nullptr)
                return false;
            const uint64_t pdptPhys = tableEntryPhys(pml4Phys, pml4Index(virt));
            uint64_t* pd            = ensureChildTable(pdptPhys, pdptIndex(virt), flags);
            if (pd == nullptr)
                return false;
            const uint64_t pdPhys = tableEntryPhys(pdptPhys, pdptIndex(virt));
            uint64_t* pt          = ensureChildTable(pdPhys, pdIndex(virt), flags);
            if (pt == nullptr)
                return false;
            cache.pdVirt = pdBase;
            cache.pt     = pt;
        }
        cache.pt[ptIndex(virt)] = (phys & kPageAddressMask) | (flags | kFlagPresent);
        return true;
    }

    /// @brief Map a 2 MB huge page at the Page Directory (PD) level.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 2 MB-aligned virtual byte address.
    /// @param phys 2 MB-aligned physical byte address.
    /// @param flags Leaf page flags combined with kFlagPresent and kFlagHugePage.
    /// @return True on success, or false on unaligned addresses or frame exhaustion.
    bool mapPage2M(uint64_t pml4Phys, uint64_t virt, uint64_t phys, uint64_t flags) const noexcept
    {
        if ((pml4Phys == 0ULL) || ((virt & (kPageSize2M - 1ULL)) != 0ULL) || ((phys & (kPageSize2M - 1ULL)) != 0ULL))
            return false;

        uint64_t* pdpt = ensureChildTable(pml4Phys, pml4Index(virt), flags);
        if (pdpt == nullptr)
            return false;

        const uint64_t pdptPhys = tableEntryPhys(pml4Phys, pml4Index(virt));
        uint64_t* pd            = ensureChildTable(pdptPhys, pdptIndex(virt), flags);
        if (pd == nullptr)
            return false;

        pd[pdIndex(virt)] = (phys & kPageAddressMask) | (flags | kFlagPresent | kFlagHugePage);
        return true;
    }

    /// @brief Split a present 2 MB huge-page entry into 512 present 4 kB page-table entries.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt Virtual address inside the 2 MB huge page to split.
    /// @return True when the 2 MB entry was split cleanly; false when absent or already 4 kB.
    bool splitPage2M(uint64_t pml4Phys, uint64_t virt) const noexcept
    {
        if (pml4Phys == 0ULL)
            return false;

        const uint64_t* pml4 = tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        uint64_t* pd       = tablePtr(pdpte & kPageAddressMask);
        const size_t idx   = pdIndex(virt);
        const uint64_t pde = pd[idx];
        if (((pde & kFlagPresent) == 0ULL) || ((pde & kFlagHugePage) == 0ULL))
            return false;

        const uint64_t ptPhys = m_backend.allocateZeroedFrame();
        if (ptPhys == 0ULL)
            return false;

        const uint64_t basePhys  = pde & kPageAddressMask;
        const uint64_t leafFlags = (pde & ~kPageAddressMask) & ~kFlagHugePage;
        uint64_t* pt             = tablePtr(ptPhys);
        for (size_t i = 0U; i < kTableEntryCount; ++i)
            pt[i] = (basePhys + static_cast<uint64_t>(i) * kPageSize4K) | leafFlags | kFlagPresent;

        const uint64_t upperFlags = kFlagPresent | kFlagWritable | (leafFlags & kFlagUser);
        pd[idx]                   = (ptPhys & kPageAddressMask) | upperFlags;
        return true;
    }

    /// @brief Unmap a previously mapped 4 kB virtual page and return its physical frame address.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 4 kB-aligned virtual byte address to unmap.
    /// @param outPhys Output variable receiving the unmapped 4 kB physical frame address.
    /// @return True when the leaf entry existed and was cleared, or false otherwise.
    bool unmapPage4KAndGetPhys(uint64_t pml4Phys, uint64_t virt, uint64_t& outPhys) const noexcept
    {
        outPhys = 0ULL;
        if ((pml4Phys == 0ULL) || ((virt & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        const uint64_t* pml4 = tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pd = tablePtr(pdpte & kPageAddressMask);
        const uint64_t pde = pd[pdIndex(virt)];
        if (((pde & kFlagPresent) == 0ULL) || ((pde & kFlagHugePage) != 0ULL))
            return false;

        uint64_t* pt     = tablePtr(pde & kPageAddressMask);
        const size_t idx = ptIndex(virt);
        if ((pt[idx] & kFlagPresent) == 0ULL)
            return false;

        outPhys = pt[idx] & kPageAddressMask;
        pt[idx] = 0ULL;
        return true;
    }

    /// @brief Unmap a previously mapped 4 kB virtual page.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 4 kB-aligned virtual byte address to unmap.
    /// @return True when the leaf entry existed and was cleared, or false otherwise.
    bool unmapPage4K(uint64_t pml4Phys, uint64_t virt) const noexcept
    {
        uint64_t unusedPhys = 0ULL;
        return unmapPage4KAndGetPhys(pml4Phys, virt, unusedPhys);
    }

    /// @brief Clear a leaf 4 kB entry (present or non-present) and return its physical frame and flags.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 4 kB-aligned virtual byte address to clear.
    /// @param outPhys Output physical frame address of the cleared leaf entry.
    /// @param outFlags Output leaf flags including the prior present bit state.
    /// @return True when a leaf entry with a non-zero physical address existed and was cleared.
    bool clearLeaf4KAndGetPhys(uint64_t pml4Phys, uint64_t virt, uint64_t& outPhys, uint64_t& outFlags) const noexcept
    {
        outPhys  = 0ULL;
        outFlags = 0ULL;
        if ((pml4Phys == 0ULL) || ((virt & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        const uint64_t* pml4 = tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pd = tablePtr(pdpte & kPageAddressMask);
        const uint64_t pde = pd[pdIndex(virt)];
        if (((pde & kFlagPresent) == 0ULL) || ((pde & kFlagHugePage) != 0ULL))
            return false;

        uint64_t* pt            = tablePtr(pde & kPageAddressMask);
        const size_t idx        = ptIndex(virt);
        const uint64_t pte      = pt[idx];
        const uint64_t leafPhys = pte & kPageAddressMask;
        if (leafPhys == 0ULL)
            return false;

        outPhys  = leafPhys;
        outFlags = pte & ~kPageAddressMask;
        pt[idx]  = 0ULL;
        return true;
    }

    /// @brief Update the physical frame and permission flags of an existing present 4 kB leaf entry.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 4 kB-aligned virtual byte address with an active leaf entry.
    /// @param phys New 4 kB-aligned physical byte address.
    /// @param flags Updated leaf flags combined with kFlagPresent.
    /// @return True when an existing 4 kB leaf entry was updated cleanly.
    bool updateLeaf4K(uint64_t pml4Phys, uint64_t virt, uint64_t phys, uint64_t flags) const noexcept
    {
        if ((pml4Phys == 0ULL) || ((virt & (kPageSize4K - 1ULL)) != 0ULL) || ((phys & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        const uint64_t* pml4 = tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pd = tablePtr(pdpte & kPageAddressMask);
        const uint64_t pde = pd[pdIndex(virt)];
        if (((pde & kFlagPresent) == 0ULL) || ((pde & kFlagHugePage) != 0ULL))
            return false;

        uint64_t* pt     = tablePtr(pde & kPageAddressMask);
        const size_t idx = ptIndex(virt);
        if ((pt[idx] & kFlagPresent) == 0ULL)
            return false;

        pt[idx] = (phys & kPageAddressMask) | (flags | kFlagPresent);
        return true;
    }

    /// @brief Overwrite an existing leaf 4 kB entry with exact flags where the caller controls presence.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 4 kB-aligned virtual byte address with an existing leaf entry.
    /// @param phys 4 kB-aligned physical byte address to keep.
    /// @param flags Exact leaf flags; kFlagPresent is written only when set by the caller.
    /// @return True when an existing 4 kB leaf entry was updated cleanly.
    bool updateLeaf4KFlags(uint64_t pml4Phys, uint64_t virt, uint64_t phys, uint64_t flags) const noexcept
    {
        if ((pml4Phys == 0ULL) || ((virt & (kPageSize4K - 1ULL)) != 0ULL) || ((phys & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        const uint64_t* pml4 = tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pd = tablePtr(pdpte & kPageAddressMask);
        const uint64_t pde = pd[pdIndex(virt)];
        if (((pde & kFlagPresent) == 0ULL) || ((pde & kFlagHugePage) != 0ULL))
            return false;

        uint64_t* pt     = tablePtr(pde & kPageAddressMask);
        const size_t idx = ptIndex(virt);
        if ((pt[idx] & kPageAddressMask) == 0ULL)
            return false;

        pt[idx] = (phys & kPageAddressMask) | flags;
        return true;
    }

    /// @brief Read a leaf 4 kB entry even when the present bit is clear.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 4 kB-aligned virtual byte address.
    /// @param outPhys Output physical byte address of the leaf entry.
    /// @param outFlags Output leaf entry flags including the present bit state.
    /// @return True when the leaf entry exists (present or not), or false when unmapped.
    bool peekLeaf4K(uint64_t pml4Phys, uint64_t virt, uint64_t& outPhys, uint64_t& outFlags) const noexcept
    {
        if ((pml4Phys == 0ULL) || ((virt & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        const uint64_t* pml4 = tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pd = tablePtr(pdpte & kPageAddressMask);
        const uint64_t pde = pd[pdIndex(virt)];
        if (((pde & kFlagPresent) == 0ULL) || ((pde & kFlagHugePage) != 0ULL))
            return false;

        const uint64_t* pt = tablePtr(pde & kPageAddressMask);
        const uint64_t pte = pt[ptIndex(virt)];
        if ((pte & kPageAddressMask) == 0ULL)
            return false;

        outPhys  = pte & kPageAddressMask;
        outFlags = pte & ~kPageAddressMask;
        return true;
    }

    /// @brief Translate a virtual address to its mapped physical address and permission flags.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt Virtual address to translate.
    /// @param outPhys Output physical byte address including page offset.
    /// @param outFlags Output leaf entry permission flags.
    /// @return True when a present 4 kB or 2 MB mapping covers virt.
    bool translate(uint64_t pml4Phys, uint64_t virt, uint64_t& outPhys, uint64_t& outFlags) const noexcept
    {
        if (pml4Phys == 0ULL)
            return false;

        const uint64_t* pml4 = tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pd = tablePtr(pdpte & kPageAddressMask);
        const uint64_t pde = pd[pdIndex(virt)];
        if ((pde & kFlagPresent) == 0ULL)
            return false;

        if ((pde & kFlagHugePage) != 0ULL) {
            outPhys  = (pde & kPageAddressMask) | (virt & (kPageSize2M - 1ULL));
            outFlags = pde & ~kPageAddressMask;
            return true;
        }

        const uint64_t* pt = tablePtr(pde & kPageAddressMask);
        const uint64_t pte = pt[ptIndex(virt)];
        if ((pte & kFlagPresent) == 0ULL)
            return false;

        outPhys  = (pte & kPageAddressMask) | (virt & (kPageSize4K - 1ULL));
        outFlags = pte & ~kPageAddressMask;
        return true;
    }

    /// @brief Clear a single top-level PML4 entry to drop temporary boot mappings.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param index Zero-based PML4 slot index less than 512.
    void clearRootEntry(uint64_t pml4Phys, size_t index) noexcept
    {
        if ((pml4Phys != 0ULL) && (index < kTableEntryCount))
            tablePtr(pml4Phys)[index] = 0ULL;
    }

    /// @brief Invoke callback(virt, phys, flags) for every present 4 kB leaf in [0, maxPml4Index).
    /// @tparam Callback Functor accepting (uint64_t virt, uint64_t phys, uint64_t flags).
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param maxPml4Index Exclusive upper PML4 slot index bound.
    /// @param callback Invoked once per mapped 4 kB leaf page.
    template <typename Callback>
    void forEachLeaf4K(uint64_t pml4Phys, size_t maxPml4Index, Callback&& callback) const noexcept
    {
        if (pml4Phys == 0ULL)
            return;
        const size_t rootLimit = maxPml4Index < kTableEntryCount ? maxPml4Index : kTableEntryCount;
        const uint64_t* pml4   = tablePtr(pml4Phys);
        if (pml4 == nullptr)
            return;

        for (size_t i4 = 0U; i4 < rootLimit; ++i4) {
            if ((pml4[i4] & kFlagPresent) == 0ULL)
                continue;
            const uint64_t* pdpt = tablePtr(pml4[i4] & kPageAddressMask);
            if (pdpt != nullptr)
                forEachLeafInPdpt(pdpt, static_cast<uint64_t>(i4) << 39U, callback);
        }
    }

    /// @brief Clone present 4 kB lower-half leaves in lockstep without repeated PML4 walks.
    /// @tparam LeafCloneFn Callback `(uint64_t srcPhys, uint64_t srcFlags, uint64_t& dstPte, uint64_t& srcPte)`.
    /// @param srcPml4Phys Physical root PML4 of the parent address space.
    /// @param dstPml4Phys Physical root PML4 of the child address space.
    /// @param filter PML4 limit and virtual ranges excluded from cloning.
    /// @param onLeaf Callback updating child and parent PTEs for each retained leaf page.
    /// @return True on success, or false on allocation or callback failure.
    template <typename LeafCloneFn>
    bool cloneLowerHalfLeaves(
        uint64_t srcPml4Phys, uint64_t dstPml4Phys, const LeafCloneFilter& filter, LeafCloneFn&& onLeaf) const noexcept
    {
        if ((srcPml4Phys == 0ULL) || (dstPml4Phys == 0ULL))
            return false;
        const size_t rootLimit  = filter.maxPml4Index < kTableEntryCount ? filter.maxPml4Index : kTableEntryCount;
        const uint64_t* srcPml4 = tablePtr(srcPml4Phys);
        uint64_t* dstPml4       = tablePtr(dstPml4Phys);
        if ((srcPml4 == nullptr) || (dstPml4 == nullptr))
            return false;

        for (size_t i4 = 0U; i4 < rootLimit; ++i4) {
            if ((srcPml4[i4] & kFlagPresent) == 0ULL)
                continue;
            const uint64_t* srcPdpt = tablePtr(srcPml4[i4] & kPageAddressMask);
            if (srcPdpt == nullptr)
                continue;
            const CloneRootContext ctx { dstPml4Phys, dstPml4, i4, static_cast<uint64_t>(i4) << 39U, filter };
            if (!clonePdptLeaves(srcPdpt, ctx, onLeaf))
                return false;
        }
        return true;
    }

    /// @brief Free all leaf 4 kB frames and page-table frames in PML4 slots `[0, maxPml4Index)` plus pml4Phys.
    /// @param pml4Phys Physical address of the root PML4 table to destroy.
    /// @param maxPml4Index Exclusive upper PML4 slot index bound.
    /// @param skipVirtStart Inclusive start of a virtual range whose backing frames stay unfreed.
    /// @param skipVirtEnd Exclusive end of a virtual range whose backing frames stay unfreed.
    /// @return True when pml4Phys was non-zero and reclaimed cleanly.
    bool destroyLowerHalf(
        uint64_t pml4Phys, size_t maxPml4Index, uint64_t skipVirtStart, uint64_t skipVirtEnd) const noexcept
    {
        if (pml4Phys == 0ULL)
            return false;
        const size_t rootLimit = maxPml4Index < kTableEntryCount ? maxPml4Index : kTableEntryCount;
        uint64_t* pml4         = tablePtr(pml4Phys);
        if (pml4 == nullptr)
            return false;

        for (size_t i4 = 0U; i4 < rootLimit; ++i4) {
            if ((pml4[i4] & kFlagPresent) == 0ULL)
                continue;
            const uint64_t pdptPhys = pml4[i4] & kPageAddressMask;
            destroyPdpt(pdptPhys, static_cast<uint64_t>(i4) << 39U, skipVirtStart, skipVirtEnd);
            pml4[i4] = 0ULL;
        }
        return m_backend.freeFrame(pml4Phys);
    }

private:
    /// @brief Context passed while cloning one PML4 slot in lockstep.
    struct CloneRootContext {
        /// @brief Physical address of the destination PML4 table.
        uint64_t dstPml4Phys;
        /// @brief Virtual pointer to the destination PML4 table.
        uint64_t* dstPml4;
        /// @brief Active PML4 slot index.
        size_t i4;
        /// @brief Base virtual address of this PML4 slot.
        uint64_t baseVirt;
        /// @brief Exclusion filter for cloned leaves.
        const LeafCloneFilter& filter;
    };

    /// @brief Walk all present 4 kB leaves inside one `PDPT`.
    /// @tparam Callback Leaf callback functor.
    /// @param pdpt Virtual pointer to the `PDPT`.
    /// @param baseVirt Base virtual address of the `PDPT`.
    /// @param callback Invoked once per present 4 kB leaf.
    template <typename Callback>
    void forEachLeafInPdpt(const uint64_t* pdpt, uint64_t baseVirt, Callback&& callback) const noexcept
    {
        for (size_t i3 = 0U; i3 < kTableEntryCount; ++i3) {
            if (((pdpt[i3] & kFlagPresent) == 0ULL) || ((pdpt[i3] & kFlagHugePage) != 0ULL))
                continue;
            const uint64_t* pd = tablePtr(pdpt[i3] & kPageAddressMask);
            if (pd != nullptr)
                forEachLeafInPd(pd, baseVirt | (static_cast<uint64_t>(i3) << 30U), callback);
        }
    }

    /// @brief Walk all present 4 kB leaves inside one Page Directory.
    /// @tparam Callback Leaf callback functor.
    /// @param pd Virtual pointer to the Page Directory.
    /// @param baseVirt Base virtual address of the Page Directory.
    /// @param callback Invoked once per present 4 kB leaf.
    template <typename Callback>
    void forEachLeafInPd(const uint64_t* pd, uint64_t baseVirt, Callback&& callback) const noexcept
    {
        for (size_t i2 = 0U; i2 < kTableEntryCount; ++i2) {
            if (((pd[i2] & kFlagPresent) == 0ULL) || ((pd[i2] & kFlagHugePage) != 0ULL))
                continue;
            const uint64_t* pt = tablePtr(pd[i2] & kPageAddressMask);
            if (pt == nullptr)
                continue;
            const uint64_t ptBase = baseVirt | (static_cast<uint64_t>(i2) << 21U);
            for (size_t i1 = 0U; i1 < kTableEntryCount; ++i1) {
                const uint64_t pte = pt[i1];
                if ((pte & kFlagPresent) == 0ULL)
                    continue;
                callback(ptBase | (static_cast<uint64_t>(i1) << 12U), pte & kPageAddressMask, pte & ~kPageAddressMask);
            }
        }
    }

    /// @brief Lazily allocated destination intermediate table pointers during leaf cloning.
    struct CloneTableCursors {
        /// @brief Destination `PDPT` pointer for the active `PML4` slot.
        uint64_t* dstPdpt { nullptr };
        /// @brief Destination Page Directory pointer for the active `PDPT` slot.
        uint64_t* dstPd { nullptr };
    };

    /// @brief Clone all present 4 kB leaves beneath one source `PDPT`.
    /// @tparam LeafCloneFn Leaf cloning callback type.
    /// @param srcPdpt Virtual pointer to the source `PDPT`.
    /// @param ctx Destination `PML4` slot and filter context.
    /// @param onLeaf Callback updating child and parent PTEs.
    /// @return True on success, or false on allocation or callback failure.
    template <typename LeafCloneFn>
    bool clonePdptLeaves(const uint64_t* srcPdpt, const CloneRootContext& ctx, LeafCloneFn&& onLeaf) const noexcept
    {
        uint64_t* dstPdpt = nullptr;
        for (size_t i3 = 0U; i3 < kTableEntryCount; ++i3) {
            if (((srcPdpt[i3] & kFlagPresent) == 0ULL) || ((srcPdpt[i3] & kFlagHugePage) != 0ULL))
                continue;
            const uint64_t* srcPd = tablePtr(srcPdpt[i3] & kPageAddressMask);
            if (srcPd == nullptr)
                continue;
            if (!clonePdLeaves(srcPd, ctx, i3, dstPdpt, onLeaf))
                return false;
        }
        return true;
    }

    /// @brief Clone all present 4 kB leaves beneath one source Page Directory.
    /// @tparam LeafCloneFn Leaf cloning callback type.
    /// @param srcPd Virtual pointer to the source Page Directory.
    /// @param ctx Destination `PML4` slot and filter context.
    /// @param i3 Active `PDPT` slot index.
    /// @param dstPdpt Lazily allocated destination `PDPT` pointer.
    /// @param onLeaf Callback updating child and parent PTEs.
    /// @return True on success, or false on allocation or callback failure.
    template <typename LeafCloneFn>
    bool clonePdLeaves(const uint64_t* srcPd, const CloneRootContext& ctx, size_t i3, uint64_t*& dstPdpt,
        LeafCloneFn&& onLeaf) const noexcept
    {
        CloneTableCursors cursors { dstPdpt, nullptr };
        const uint64_t pdBaseVirt = ctx.baseVirt | (static_cast<uint64_t>(i3) << 30U);
        for (size_t i2 = 0U; i2 < kTableEntryCount; ++i2) {
            if (((srcPd[i2] & kFlagPresent) == 0ULL) || ((srcPd[i2] & kFlagHugePage) != 0ULL))
                continue;
            uint64_t* srcPt = tablePtr(srcPd[i2] & kPageAddressMask);
            if (srcPt == nullptr)
                continue;
            const ClonePtIndices indices { i3, i2, pdBaseVirt | (static_cast<uint64_t>(i2) << 21U) };
            if (!clonePtLeaves(srcPt, ctx, indices, cursors, onLeaf))
                return false;
        }
        dstPdpt = cursors.dstPdpt;
        return true;
    }

    /// @brief Indices and virtual base identifying one Page Table during cloning.
    struct ClonePtIndices {
        /// @brief Active `PDPT` slot index.
        size_t i3;
        /// @brief Active Page Directory slot index.
        size_t i2;
        /// @brief Base virtual address of this Page Table.
        uint64_t ptBaseVirt;
    };

    /// @brief Allocate destination `PDPT`, `PD`, and `PT` tables when missing for a cloned leaf.
    /// @param ctx Destination `PML4` slot context.
    /// @param indices Active `PDPT` and `PD` slot indices.
    /// @param cursors Lazily populated destination `PDPT` and `PD` pointers.
    /// @param dstPt Lazily populated destination `PT` pointer.
    /// @return True when all three destination tables exist.
    bool ensureCloneTables(const CloneRootContext& ctx, const ClonePtIndices& indices, CloneTableCursors& cursors,
        uint64_t*& dstPt) const noexcept
    {
        constexpr uint64_t kUpperFlags = kFlagPresent | kFlagWritable | kFlagUser;
        if (cursors.dstPdpt == nullptr) {
            cursors.dstPdpt = ensureChildTable(ctx.dstPml4Phys, ctx.i4, kUpperFlags);
            if (cursors.dstPdpt == nullptr)
                return false;
        }
        if (cursors.dstPd == nullptr) {
            cursors.dstPd = ensureChildTable(ctx.dstPml4[ctx.i4] & kPageAddressMask, indices.i3, kUpperFlags);
            if (cursors.dstPd == nullptr)
                return false;
        }
        if (dstPt == nullptr) {
            dstPt = ensureChildTable(cursors.dstPdpt[indices.i3] & kPageAddressMask, indices.i2, kUpperFlags);
            if (dstPt == nullptr)
                return false;
        }
        return true;
    }

    /// @brief Clone present 4 kB leaves inside one Page Table.
    /// @tparam LeafCloneFn Leaf cloning callback type.
    /// @param srcPt Virtual pointer to the source Page Table.
    /// @param ctx Destination `PML4` slot and filter context.
    /// @param indices Active `PDPT` and `PD` indices and virtual base.
    /// @param cursors Lazily allocated destination `PDPT` and `PD` pointers.
    /// @param onLeaf Callback updating child and parent PTEs.
    /// @return True on success, or false on allocation or callback failure.
    template <typename LeafCloneFn>
    bool clonePtLeaves(uint64_t* srcPt, const CloneRootContext& ctx, const ClonePtIndices& indices,
        CloneTableCursors& cursors, LeafCloneFn&& onLeaf) const noexcept
    {
        uint64_t* dstPt = nullptr;
        for (size_t i1 = 0U; i1 < kTableEntryCount; ++i1) {
            const uint64_t pte = srcPt[i1];
            if ((pte & kFlagPresent) == 0ULL)
                continue;
            const uint64_t virt = indices.ptBaseVirt | (static_cast<uint64_t>(i1) << 12U);
            if ((virt == ctx.filter.skipVirtPage)
                || ((virt >= ctx.filter.skipRangeStart) && (virt < ctx.filter.skipRangeEnd)))
                continue;
            if (!ensureCloneTables(ctx, indices, cursors, dstPt))
                return false;
            uint64_t dstPte        = 0ULL;
            uint64_t updatedSrcPte = pte;
            if (!onLeaf(pte & kPageAddressMask, pte & ~kPageAddressMask, dstPte, updatedSrcPte))
                return false;
            dstPt[i1] = dstPte;
            if (updatedSrcPte != pte)
                srcPt[i1] = updatedSrcPte;
        }
        return true;
    }

    /// @brief Free all Page Directories, Page Tables, and leaf frames beneath one `PDPT`.
    /// @param pdptPhys Physical address of the `PDPT` frame to free.
    /// @param baseVirt Base virtual address of the `PDPT`.
    /// @param skipVirtStart Inclusive start of virtual range excluded from leaf freeing.
    /// @param skipVirtEnd Exclusive end of virtual range excluded from leaf freeing.
    void destroyPdpt(uint64_t pdptPhys, uint64_t baseVirt, uint64_t skipVirtStart, uint64_t skipVirtEnd) const noexcept
    {
        uint64_t* pdpt = tablePtr(pdptPhys);
        if (pdpt != nullptr) {
            for (size_t i3 = 0U; i3 < kTableEntryCount; ++i3) {
                if (((pdpt[i3] & kFlagPresent) == 0ULL) || ((pdpt[i3] & kFlagHugePage) != 0ULL))
                    continue;
                destroyPd(pdpt[i3] & kPageAddressMask, baseVirt | (static_cast<uint64_t>(i3) << 30U), skipVirtStart,
                    skipVirtEnd);
            }
        }
        (void)m_backend.freeFrame(pdptPhys);
    }

    /// @brief Free all Page Tables and leaf frames beneath one Page Directory.
    /// @param pdPhys Physical address of the Page Directory frame to free.
    /// @param baseVirt Base virtual address of the Page Directory.
    /// @param skipVirtStart Inclusive start of virtual range excluded from leaf freeing.
    /// @param skipVirtEnd Exclusive end of virtual range excluded from leaf freeing.
    void destroyPd(uint64_t pdPhys, uint64_t baseVirt, uint64_t skipVirtStart, uint64_t skipVirtEnd) const noexcept
    {
        uint64_t* pd = tablePtr(pdPhys);
        if (pd != nullptr) {
            for (size_t i2 = 0U; i2 < kTableEntryCount; ++i2) {
                if (((pd[i2] & kFlagPresent) == 0ULL) || ((pd[i2] & kFlagHugePage) != 0ULL))
                    continue;
                destroyPt(pd[i2] & kPageAddressMask, baseVirt | (static_cast<uint64_t>(i2) << 21U), skipVirtStart,
                    skipVirtEnd);
            }
        }
        (void)m_backend.freeFrame(pdPhys);
    }

    /// @brief Free all non-excluded 4 kB leaf frames inside one Page Table and free the table itself.
    /// @param ptPhys Physical address of the Page Table frame to free.
    /// @param baseVirt Base virtual address of the Page Table.
    /// @param skipVirtStart Inclusive start of virtual range excluded from leaf freeing.
    /// @param skipVirtEnd Exclusive end of virtual range excluded from leaf freeing.
    void destroyPt(uint64_t ptPhys, uint64_t baseVirt, uint64_t skipVirtStart, uint64_t skipVirtEnd) const noexcept
    {
        uint64_t* pt = tablePtr(ptPhys);
        if (pt != nullptr) {
            for (size_t i1 = 0U; i1 < kTableEntryCount; ++i1) {
                const uint64_t leafPhys = pt[i1] & kPageAddressMask;
                if (leafPhys == 0ULL)
                    continue;
                const uint64_t virt = baseVirt | (static_cast<uint64_t>(i1) << 12U);
                if ((virt < skipVirtStart) || (virt >= skipVirtEnd))
                    (void)m_backend.freeFrame(leafPhys);
            }
        }
        (void)m_backend.freeFrame(ptPhys);
    }
    /// @brief Extract the 9-bit PML4 index from a virtual address.
    /// @param virt Virtual byte address.
    /// @return Table index in range 0 to 511.
    static constexpr size_t pml4Index(uint64_t virt) noexcept
    {
        return static_cast<size_t>((virt >> 39U) & 0x1FFU);
    }

    /// @brief Extract the 9-bit Page Directory Pointer Table (PDPT) index from a virtual address.
    /// @param virt Virtual byte address.
    /// @return Table index in range 0 to 511.
    static constexpr size_t pdptIndex(uint64_t virt) noexcept
    {
        return static_cast<size_t>((virt >> 30U) & 0x1FFU);
    }

    /// @brief Extract the 9-bit Page Directory (PD) index from a virtual address.
    /// @param virt Virtual byte address.
    /// @return Table index in range 0 to 511.
    static constexpr size_t pdIndex(uint64_t virt) noexcept
    {
        return static_cast<size_t>((virt >> 21U) & 0x1FFU);
    }

    /// @brief Extract the 9-bit Page Table (PT) index from a virtual address.
    /// @param virt Virtual byte address.
    /// @return Table index in range 0 to 511.
    static constexpr size_t ptIndex(uint64_t virt) noexcept
    {
        return static_cast<size_t>((virt >> 12U) & 0x1FFU);
    }

    /// @brief Convert a table physical address into an accessible pointer via Backend::physToVirt.
    /// @param tablePhys Physical address of the page table frame.
    /// @return Pointer to the 512-entry 64-bit table array.
    uint64_t* tablePtr(uint64_t tablePhys) const noexcept
    {
        return static_cast<uint64_t*>(m_backend.physToVirt(tablePhys));
    }

    /// @brief Read the physical target address stored in a table slot.
    /// @param tablePhys Physical address of the parent table.
    /// @param index Slot index inside the parent table.
    /// @return Physical address masked with kPageAddressMask.
    uint64_t tableEntryPhys(uint64_t tablePhys, size_t index) const noexcept
    {
        return tablePtr(tablePhys)[index] & kPageAddressMask;
    }

    /// @brief Return an existing child table or allocate a zeroed frame for it.
    /// @param parentPhys Physical address of the parent table.
    /// @param index Slot index inside the parent table.
    /// @param leafFlags Leaf flags used only to propagate kFlagUser to intermediate entries.
    /// @return Virtual pointer to the child table, or nullptr on allocation failure.
    uint64_t* ensureChildTable(uint64_t parentPhys, size_t index, uint64_t leafFlags) const noexcept
    {
        uint64_t* parent = tablePtr(parentPhys);
        if ((parent[index] & kFlagPresent) == 0ULL) {
            const uint64_t childPhys = m_backend.allocateZeroedFrame();
            if (childPhys == 0ULL)
                return nullptr;
            const uint64_t upperFlags = kFlagPresent | kFlagWritable | (leafFlags & kFlagUser);
            parent[index]             = (childPhys & kPageAddressMask) | upperFlags;
        } else if ((leafFlags & kFlagUser) != 0ULL) {
            parent[index] |= kFlagUser;
        }
        // else: intentionally unhandled
        return tablePtr(parent[index] & kPageAddressMask);
    }

    /// @brief Frame allocator and physical-to-virtual translation backend.
    Backend& m_backend;
};

} // namespace victorios::mm
