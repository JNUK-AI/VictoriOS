#pragma once

#include "victorios/mm/PageTableWalk.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Concept-parameterised Page Map Level 4 (`PML4`), Page-Directory-Pointer Table (`PDPT`), and Page Table (`PT`)
/// mapper.
/// @tparam Backend Frame allocator and physical-to-virtual translator satisfying PageFrameBackend.
/// @satisfies VICTORIOS-SEC-MEM-001-01
template <PageFrameBackend Backend> class PageTableMapper {
public:
    /// @brief Construct a PageTableMapper bound to a frame backend reference.
    /// @param backend Backend instance that supplies zeroed page-table frames.
    explicit constexpr PageTableMapper(Backend& backend) noexcept
        : m_backend(backend)
        , m_walker(backend)
    {
    }

    /// @brief Map a 4 kB virtual page to a physical frame with explicit permission flags.
    /// @param pml4Phys Physical address of the root Page Map Level 4 (PML4) table.
    /// @param virt 4 kB-aligned canonical virtual byte address.
    /// @param phys 4 kB-aligned physical byte address.
    /// @param flags Leaf page flags enforcing Write-XOR-Execute (W^X).
    /// @return True on success, or false on unaligned, non-canonical, W^X-violating, or exhausted calls.
    bool mapPage4K(uint64_t pml4Phys, uint64_t virt, uint64_t phys, uint64_t flags) const noexcept
    {
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt) || !Walker::isWxSafeLeafFlags(flags)
            || ((virt & (kPageSize4K - 1ULL)) != 0ULL) || ((phys & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        uint64_t* pdpt = m_walker.ensureChildTable(pml4Phys, Walker::pml4Index(virt), flags);
        if (pdpt == nullptr)
            return false;

        const uint64_t pdptPhys = m_walker.tableEntryPhys(pml4Phys, Walker::pml4Index(virt));
        uint64_t* pd            = m_walker.ensureChildTable(pdptPhys, Walker::pdptIndex(virt), flags);
        if (pd == nullptr)
            return false;

        const uint64_t pdPhys = m_walker.tableEntryPhys(pdptPhys, Walker::pdptIndex(virt));
        uint64_t* pt          = m_walker.ensureChildTable(pdPhys, Walker::pdIndex(virt), flags);
        if (pt == nullptr)
            return false;

        pt[Walker::ptIndex(virt)] = (phys & kPageAddressMask) | (flags | kFlagPresent);
        return true;
    }

    /// @brief Map a 4 kB page while caching the leaf page table across contiguous 2 MB ranges.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 4 kB-aligned canonical virtual byte address.
    /// @param phys 4 kB-aligned physical byte address.
    /// @param flags Leaf page flags enforcing Write-XOR-Execute (W^X).
    /// @param cache Mutable cache holding the active 2 MB base and leaf page table pointer.
    /// @return True on success, or false on unaligned, non-canonical, W^X-violating, or exhausted calls.
    bool mapPage4KCached(
        uint64_t pml4Phys, uint64_t virt, uint64_t phys, uint64_t flags, LeafTableCache& cache) const noexcept
    {
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt) || !Walker::isWxSafeLeafFlags(flags)
            || ((virt & (kPageSize4K - 1ULL)) != 0ULL) || ((phys & (kPageSize4K - 1ULL)) != 0ULL))
            return false;
        const uint64_t pdBase = virt & ~(kPageSize2M - 1ULL);
        if ((pdBase != cache.pdVirt) || (cache.pt == nullptr)) {
            uint64_t* pdpt = m_walker.ensureChildTable(pml4Phys, Walker::pml4Index(virt), flags);
            if (pdpt == nullptr)
                return false;
            const uint64_t pdptPhys = m_walker.tableEntryPhys(pml4Phys, Walker::pml4Index(virt));
            uint64_t* pd            = m_walker.ensureChildTable(pdptPhys, Walker::pdptIndex(virt), flags);
            if (pd == nullptr)
                return false;
            const uint64_t pdPhys = m_walker.tableEntryPhys(pdptPhys, Walker::pdptIndex(virt));
            uint64_t* pt          = m_walker.ensureChildTable(pdPhys, Walker::pdIndex(virt), flags);
            if (pt == nullptr)
                return false;
            cache.pdVirt = pdBase;
            cache.pt     = pt;
        }
        cache.pt[Walker::ptIndex(virt)] = (phys & kPageAddressMask) | (flags | kFlagPresent);
        return true;
    }

    /// @brief Map a 2 MB huge page at the Page Directory (PD) level.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt 2 MB-aligned canonical virtual byte address.
    /// @param phys 2 MB-aligned physical byte address.
    /// @param flags Leaf page flags enforcing Write-XOR-Execute (W^X).
    /// @return True on success, or false on unaligned, non-canonical, W^X-violating, or exhausted calls.
    bool mapPage2M(uint64_t pml4Phys, uint64_t virt, uint64_t phys, uint64_t flags) const noexcept
    {
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt) || !Walker::isWxSafeLeafFlags(flags)
            || ((virt & (kPageSize2M - 1ULL)) != 0ULL) || ((phys & (kPageSize2M - 1ULL)) != 0ULL))
            return false;

        uint64_t* pdpt = m_walker.ensureChildTable(pml4Phys, Walker::pml4Index(virt), flags);
        if (pdpt == nullptr)
            return false;

        const uint64_t pdptPhys = m_walker.tableEntryPhys(pml4Phys, Walker::pml4Index(virt));
        uint64_t* pd            = m_walker.ensureChildTable(pdptPhys, Walker::pdptIndex(virt), flags);
        if (pd == nullptr)
            return false;

        pd[Walker::pdIndex(virt)] = (phys & kPageAddressMask) | (flags | kFlagPresent | kFlagHugePage);
        return true;
    }

    /// @brief Split a present 2 MB huge-page entry into 512 present 4 kB page-table entries.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt Virtual address inside the 2 MB huge page to split.
    /// @return True when the 2 MB entry was split cleanly; false when absent or already 4 kB.
    bool splitPage2M(uint64_t pml4Phys, uint64_t virt) const noexcept
    {
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt))
            return false;

        const uint64_t* pml4 = m_walker.tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[Walker::pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = m_walker.tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[Walker::pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        uint64_t* pd       = m_walker.tablePtr(pdpte & kPageAddressMask);
        const size_t idx   = Walker::pdIndex(virt);
        const uint64_t pde = pd[idx];
        if (((pde & kFlagPresent) == 0ULL) || ((pde & kFlagHugePage) == 0ULL))
            return false;

        const uint64_t ptPhys = m_backend.allocateZeroedFrame();
        if (ptPhys == 0ULL)
            return false;

        const uint64_t basePhys  = pde & kPageAddressMask;
        const uint64_t leafFlags = (pde & ~kPageAddressMask) & ~kFlagHugePage;
        uint64_t* pt             = m_walker.tablePtr(ptPhys);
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
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt) || ((virt & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        uint64_t* pt = resolvePt4K(pml4Phys, virt);
        if (pt == nullptr)
            return false;
        const size_t idx = Walker::ptIndex(virt);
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
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt) || ((virt & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        uint64_t* pt = resolvePt4K(pml4Phys, virt);
        if (pt == nullptr)
            return false;
        const size_t idx        = Walker::ptIndex(virt);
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
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt) || !Walker::isWxSafeLeafFlags(flags)
            || ((virt & (kPageSize4K - 1ULL)) != 0ULL) || ((phys & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        uint64_t* pt = resolvePt4K(pml4Phys, virt);
        if (pt == nullptr)
            return false;
        const size_t idx = Walker::ptIndex(virt);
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
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt) || !Walker::isWxSafeLeafFlags(flags)
            || ((virt & (kPageSize4K - 1ULL)) != 0ULL) || ((phys & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        uint64_t* pt = resolvePt4K(pml4Phys, virt);
        if (pt == nullptr)
            return false;
        const size_t idx = Walker::ptIndex(virt);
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
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt) || ((virt & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        const uint64_t* pt = resolvePt4K(pml4Phys, virt);
        if (pt == nullptr)
            return false;
        const uint64_t pte = pt[Walker::ptIndex(virt)];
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
        if ((pml4Phys == 0ULL) || !Walker::isCanonical48(virt))
            return false;

        const uint64_t* pml4 = m_walker.tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[Walker::pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pdpt = m_walker.tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[Walker::pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return false;

        const uint64_t* pd = m_walker.tablePtr(pdpte & kPageAddressMask);
        const uint64_t pde = pd[Walker::pdIndex(virt)];
        if ((pde & kFlagPresent) == 0ULL)
            return false;

        if ((pde & kFlagHugePage) != 0ULL) {
            outPhys  = (pde & kPageAddressMask) | (virt & (kPageSize2M - 1ULL));
            outFlags = pde & ~kPageAddressMask;
            return true;
        }

        const uint64_t* pt = m_walker.tablePtr(pde & kPageAddressMask);
        const uint64_t pte = pt[Walker::ptIndex(virt)];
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
            m_walker.tablePtr(pml4Phys)[index] = 0ULL;
    }

    /// @brief Invoke callback(virt, phys, flags) for every present 4 kB leaf in [0, maxPml4Index).
    /// @tparam Callback Functor accepting (uint64_t virt, uint64_t phys, uint64_t flags).
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param maxPml4Index Exclusive upper PML4 slot index bound.
    /// @param callback Invoked once per mapped 4 kB leaf page.
    template <typename Callback>
    void forEachLeaf4K(uint64_t pml4Phys, size_t maxPml4Index, Callback&& callback) const noexcept
    {
        m_walker.forEachLeaf4K(pml4Phys, maxPml4Index, callback);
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
        return m_walker.cloneLowerHalfLeaves(srcPml4Phys, dstPml4Phys, filter, onLeaf);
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
        return m_walker.destroyLowerHalf(pml4Phys, maxPml4Index, skipVirtStart, skipVirtEnd);
    }

private:
    /// @brief Shorthand alias for the underlying 4-level page-table walker type.
    using Walker = PageTableWalker<Backend>;

    /// @brief Walk PML4/PDPT/PD down to the 4 kB leaf page table covering `virt`.
    /// @param pml4Phys Physical address of the root PML4 table.
    /// @param virt Canonical virtual address.
    /// @return Pointer to the leaf PT, or `nullptr` when absent or backed by a 2 MB page.
    uint64_t* resolvePt4K(uint64_t pml4Phys, uint64_t virt) const noexcept
    {
        const uint64_t* pml4 = m_walker.tablePtr(pml4Phys);
        const uint64_t pml4e = pml4[Walker::pml4Index(virt)];
        if ((pml4e & kFlagPresent) == 0ULL)
            return nullptr;
        const uint64_t* pdpt = m_walker.tablePtr(pml4e & kPageAddressMask);
        const uint64_t pdpte = pdpt[Walker::pdptIndex(virt)];
        if ((pdpte & kFlagPresent) == 0ULL)
            return nullptr;
        const uint64_t* pd = m_walker.tablePtr(pdpte & kPageAddressMask);
        const uint64_t pde = pd[Walker::pdIndex(virt)];
        if (((pde & kFlagPresent) == 0ULL) || ((pde & kFlagHugePage) != 0ULL))
            return nullptr;
        return m_walker.tablePtr(pde & kPageAddressMask);
    }

    /// @brief Frame allocator and physical-to-virtual translation backend.
    Backend& m_backend;
    /// @brief Underlying 4-level page-table walker.
    Walker m_walker;
};

/// @brief Clear physical address bits `[51:12]` on non-present `PTE` values to block `L1TF` speculation.
/// @param pte Raw page-table entry value.
/// @return Original `pte` when present, or address-masked entry when non-present.
/// @satisfies VICTORIOS-ARCH-002-03
constexpr uint64_t maskL1tfNonPresentPte(uint64_t pte) noexcept
{
    if ((pte & kFlagPresent) != 0ULL) {
        return pte;
    }
    return pte & ~kPageAddressMask;
}

/// @brief Encode a hardware `CET` shadow-stack leaf `PTE` (`P=1`, `W=0`, `D=1`, `NX=1`).
/// @param phys 4 kB-aligned physical address backing the shadow-stack page.
/// @param user True to grant Ring-3 access (`kFlagUser`).
/// @return Encoded shadow-stack `PTE` value.
/// @satisfies VICTORIOS-ARCH-002-03
constexpr uint64_t encodeShadowStackPte(uint64_t phys, bool user) noexcept
{
    uint64_t flags = kFlagPresent | kFlagDirty | kFlagNoExecute;
    if (user) {
        flags |= kFlagUser;
    }
    return (phys & kPageAddressMask) | flags;
}

/// @brief Write a 4-bit Intel `PKU` protection key into `PTE` bits `[62:59]`.
/// @param pte Mutable leaf page-table entry value.
/// @param pkey Protection key index in `[0, 15]`.
/// @return True when `pkey` was valid and written.
/// @satisfies VICTORIOS-ARCH-002-03
constexpr bool encodePkuKeyPte(uint64_t& pte, uint8_t pkey) noexcept
{
    if (pkey >= 16U) {
        return false;
    }
    constexpr uint64_t kPkeyMask = 0xFULL << 59U;
    pte                          = (pte & ~kPkeyMask) | (static_cast<uint64_t>(pkey) << 59U);
    return true;
}

} // namespace victorios::mm
