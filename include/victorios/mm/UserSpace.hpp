#pragma once

#include "victorios/mm/UserSpaceCow.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Helper for constructing isolated Ring-3 Page Map Level 4 (`PML4`) address spaces.
/// @tparam Backend Frame allocator and physical-to-virtual translator satisfying PageFrameBackend.
/// @satisfies VICTORIOS-MM-002-01
template <PageFrameBackend Backend> class UserAddressSpace {
public:
    /// @brief Construct a UserAddressSpace builder bound to a frame backend.
    /// @param backend Frame backend used to allocate and access page tables and user pages.
    explicit constexpr UserAddressSpace(Backend& backend) noexcept
        : m_backend(backend)
        , m_mapper(backend)
        , m_cow(backend, m_mapper)
    {
    }

    /// @brief Allocate a new user PML4 table and clone upper-half kernel entries [256..511].
    /// @param kernelPml4Phys Physical address of the kernel root PML4 table.
    /// @return Physical address of the new user PML4 table, or zero on error or exhaustion.
    uint64_t create(uint64_t kernelPml4Phys) const noexcept
    {
        if (kernelPml4Phys == 0ULL)
            return 0ULL;

        OwnedFrame<Backend> ownedPml4 = m_cow.allocateOwnedFrame();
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
        if ((userPml4Phys == 0ULL) || code.empty() || ((virtBase & (kPageSize4K - 1ULL)) != 0ULL))
            return false;

        const uint64_t spanBytes = alignUp(static_cast<uint64_t>(code.size()));
        if ((virtBase > kUserCanonicalLimit) || (spanBytes > kUserCanonicalLimit - virtBase))
            return false;

        size_t copied = 0U;
        for (uint64_t offset = 0ULL; offset < spanBytes; offset += kPageSize4K) {
            OwnedFrame<Backend> ownedFrame = m_cow.allocateOwnedFrame();
            if (!ownedFrame) {
                m_cow.rollbackNewUserRange(userPml4Phys, virtBase, offset);
                return false;
            }
            auto* dst = static_cast<uint8_t*>(m_backend.physToVirt(ownedFrame.get()));
            if (dst == nullptr) {
                m_cow.rollbackNewUserRange(userPml4Phys, virtBase, offset);
                return false;
            }
            const size_t remaining = code.size() - copied;
            const size_t chunk     = remaining < kPageSize4K ? remaining : kPageSize4K;
            for (size_t i = 0U; i < chunk; ++i)
                dst[i] = code[copied + i];
            copied += chunk;
            if (!m_mapper.mapPage4K(userPml4Phys, virtBase + offset, ownedFrame.get(), kFlagUser)) {
                m_cow.rollbackNewUserRange(userPml4Phys, virtBase, offset);
                return false;
            }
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
            OwnedFrame<Backend> ownedFrame = m_cow.allocateOwnedFrame();
            if (!ownedFrame) {
                m_cow.rollbackNewUserRange(userPml4Phys, stackBottom, virt - stackBottom);
                return false;
            }
            if (!m_mapper.mapPage4K(userPml4Phys, virt, ownedFrame.get(), kFlagWritable | kFlagUser | kFlagNoExecute)) {
                m_cow.rollbackNewUserRange(userPml4Phys, stackBottom, virt - stackBottom);
                return false;
            }
            (void)ownedFrame.release();
        }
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
        bool anyExisting     = false;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            uint64_t tmpPhys  = 0ULL;
            uint64_t tmpFlags = 0ULL;
            if (m_mapper.peekLeaf4K(userPml4Phys, spec.virtBase + off, tmpPhys, tmpFlags)) {
                anyExisting = true;
                break;
            }
        }
        if (!anyExisting) {
            for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
                OwnedFrame<Backend> ownedFrame = m_cow.allocateOwnedFrame();
                if (!ownedFrame || !m_mapper.mapPage4K(userPml4Phys, spec.virtBase + off, ownedFrame.get(), flags)) {
                    m_cow.rollbackNewUserRange(userPml4Phys, spec.virtBase, off);
                    return false;
                }
                (void)ownedFrame.release();
            }
            return true;
        }
        return mapAnonymousFixedRegion(userPml4Phys, spec, spanBytes, flags, shootdownFn);
    }

    /// @brief Map zeroed anonymous user pages inside `[kUserMmapBase, kUserMmapLimit)` with W^X.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param spec Virtual base, byte size, and W^X permissions.
    /// @return True when all requested pages map cleanly, or false on W^X violation or error.
    bool mapAnonymousRegion(uint64_t userPml4Phys, const AnonymousRegionSpec& spec) const noexcept
    {
        return mapAnonymousRegion(userPml4Phys, spec, [](uint64_t) noexcept {});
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
        uint64_t spanBytes = 0ULL;
        if (!validateMmapWindow(userPml4Phys, virtBase, sizeBytes, spanBytes)
            || rangeHasRelroSealedLeaf(userPml4Phys, virtBase, spanBytes))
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
            } else {
                if ((flags & kFlagShared) == 0ULL)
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
        RangeShootdownFn&& shootdownRangeFn, uint64_t* outUnmappedPages = nullptr) const noexcept
    {
        if (outUnmappedPages != nullptr)
            *outUnmappedPages = 0ULL;
        uint64_t spanBytes = 0ULL;
        if (!validateMmapWindow(userPml4Phys, virtBase, sizeBytes, spanBytes)
            || rangeHasRelroSealedLeaf(userPml4Phys, virtBase, spanBytes))
            return false;

        UnmapBatch batch {};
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
        return unmapAnonymousRegion(userPml4Phys, virtBase, sizeBytes, [](uint64_t) noexcept {});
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
        return m_cow.protectRegion(userPml4Phys, virtBase, sizeBytes, prot, shootdownFn, outPermDenied);
    }

    /// @brief Check whether a leaf page allows changing permissions to `baseProt` / `wantsWrite`.
    /// @param flags Existing page table leaf flags.
    /// @param baseProt Requested base protection bits (`1` read, `2` write, `4` execute).
    /// @param wantsWrite True when `PROT_WRITE` is requested.
    /// @return True when Read-Only Relocations (RELRO) sealing and shared-mapping ceilings permit the change.
    static constexpr bool isProtectLeafPermitted(uint64_t flags, uint32_t baseProt, bool wantsWrite) noexcept
    {
        return UserSpaceCowOps<Backend>::isProtectLeafPermitted(flags, baseProt, wantsWrite);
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
        if (!protectRegion(userPml4Phys, virtBase, sizeBytes, prot, [](uint64_t) noexcept {}, outPermDenied))
            return false;
        shootdownRangeFn(virtBase, alignUp(sizeBytes) / kPageSize4K);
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
        return protectRegion(userPml4Phys, virtBase, sizeBytes, prot, [](uint64_t) noexcept {});
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages inside the anonymous mmap window.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 kB-aligned starting virtual address inside the mmap window.
    /// @param physBase 4 kB-aligned starting physical address of the shared backing frames.
    /// @param sizeBytes Positive byte length rounded up to 4 kB pages.
    /// @param writable True to map pages writable (`PROT_WRITE`); always NX and shared.
    /// @return True when all pages map cleanly with User + NX + shared flags.
    bool mapSharedPhysRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t physBase, uint64_t sizeBytes,
        bool writable = true) const noexcept
    {
        uint64_t spanBytes = 0ULL;
        if ((physBase == 0ULL) || ((physBase & (kPageSize4K - 1ULL)) != 0ULL)
            || !validateMmapWindow(userPml4Phys, virtBase, sizeBytes, spanBytes)
            || rangeHasRelroSealedLeaf(userPml4Phys, virtBase, spanBytes))
            return false;

        const uint64_t flags = buildUserMmapFlags(writable, false, true, writable);
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            if (!mapRetainedSharedPage(userPml4Phys, virtBase + off, physBase + off, flags)) {
                m_cow.rollbackNewUserRange(userPml4Phys, virtBase, off);
                return false;
            }
        }
        return true;
    }

    /// @brief Count existing leaf mappings inside `[virtBase, virtBase + spanBytes)`.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param virtBase 4 kB-aligned starting virtual address.
    /// @param spanBytes Page-aligned byte length to scan.
    /// @return Count of mapped pages inside the range.
    uint64_t countMappedLeaves(uint64_t userPml4Phys, uint64_t virtBase, uint64_t spanBytes) const noexcept
    {
        return m_cow.countMappedLeaves(userPml4Phys, virtBase, spanBytes);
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
        if (!validateSharedPhysArraySpec(userPml4Phys, spec)
            || rangeHasRelroSealedLeaf(userPml4Phys, spec.virtBase, spec.pageCount * kPageSize4K)) {
            return false;
        }
        const uint64_t flags = buildUserMmapFlags(spec.writable, spec.executable, true, spec.maxWritable);
        if (spec.pageCount <= 256ULL) {
            return mapSharedPhysArrayAtomic(userPml4Phys, spec, flags, shootdownFn);
        }
        for (uint64_t i = 0ULL; i < spec.pageCount; ++i) {
            const uint64_t phys = i < spec.arrayLen ? spec.physPages[i] : 0ULL;
            if (phys == 0ULL) {
                continue;
            }
            if (((phys & (kPageSize4K - 1ULL)) != 0ULL)
                || !mapOneSharedArrayPage(userPml4Phys, spec.virtBase + i * kPageSize4K, phys, flags, shootdownFn)) {
                m_cow.rollbackNewUserRange(userPml4Phys, spec.virtBase, i * kPageSize4K);
                return false;
            }
        }
        return true;
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages from an explicit frame list.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param spec Virtual base, physical frame array, page count, and W^X permissions.
    /// @return True when all listed pages map cleanly with W^X and shared flags.
    bool mapSharedPhysArray(uint64_t userPml4Phys, const SharedPhysArraySpec& spec) const noexcept
    {
        return mapSharedPhysArray(userPml4Phys, spec, [](uint64_t) noexcept {});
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
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        auto cleanupFn = [&]() noexcept { (void)destroyUserSpace(dstPml4); };
        victorios::types::ScopeExit cleanup(victorios::types::move(cleanupFn));

        bool ok = true;
        m_mapper.forEachLeaf4K(
            srcPml4Phys, kKernelPml4StartIndex, [&](uint64_t virt, uint64_t srcPhys, uint64_t flags) {
                if (!ok || (virt == skipVirtPage) || ((virt >= kUserIpcBufferBase) && (virt < kUserIpcBufferLimit)))
                    return;
                if (!m_cow.cloneLeafPageCopy(dstPml4, virt, srcPhys, flags))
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
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        auto cleanupFn = [&]() noexcept { (void)destroyUserSpace(dstPml4); };
        victorios::types::ScopeExit cleanup(victorios::types::move(cleanupFn));

        if (!m_cow.cloneLowerHalfCow(srcPml4Phys, dstPml4, skipVirtPage))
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
        return m_cow.resolveCowFault(userPml4Phys, faultAddr);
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

        const uint64_t flags = kFlagUser | kFlagNoExecute | (writable ? kFlagWritable : 0ULL);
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
    /// @brief Bounded batch of unmapped leaf frames awaiting one range TLB shootdown.
    /// @satisfies VICTORIOS-MM-002-01
    struct UnmapBatch {
        /// @brief Maximum frames buffered before flushing one range shootdown.
        static constexpr size_t kCapacity = 64U;
        /// @brief Buffered physical frame addresses.
        uint64_t phys[kCapacity] {};
        /// @brief Buffered prior leaf flags.
        uint64_t flags[kCapacity] {};
        /// @brief Number of valid buffered entries.
        size_t count { 0U };
        /// @brief First virtual page in the active batch.
        uint64_t firstVa { 0ULL };
        /// @brief Last virtual page in the active batch.
        uint64_t lastVa { 0ULL };
    };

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

    /// @brief Forward leaf-flag encoding to `UserSpaceCowOps`.
    /// @param writable True to set `kFlagWritable`.
    /// @param executable True to omit `kFlagNoExecute`.
    /// @param shared True to set `kFlagShared`.
    /// @param maxWritable True to set `kFlagSharedMaxWrite`.
    /// @return Encoded leaf flag bitmask.
    static constexpr uint64_t buildUserMmapFlags(bool writable, bool executable, bool shared, bool maxWritable) noexcept
    {
        return UserSpaceCowOps<Backend>::buildUserMmapFlags(writable, executable, shared, maxWritable);
    }

    /// @brief Forward upward 4 kB page alignment to `UserSpaceCowOps`.
    /// @param bytes Input byte length.
    /// @return Page-aligned byte length greater than or equal to bytes.
    static constexpr uint64_t alignUp(uint64_t bytes) noexcept
    {
        return UserSpaceCowOps<Backend>::alignUp(bytes);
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
        } else {
            if ((oldFlags & kFlagShared) == 0ULL)
                (void)m_backend.freeFrame(oldPhys);
        }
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
            } else {
                if ((batch.flags[i] & kFlagShared) == 0ULL)
                    (void)m_backend.freeFrame(batch.phys[i]);
            }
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

    /// @brief Forward `RELRO`-seal scan helper to `UserSpaceCowOps`.
    /// @param userPml4Phys Target user PML4 physical address.
    /// @param virtBase Page-aligned starting virtual address.
    /// @param spanBytes Page-aligned byte length to scan.
    /// @return True when any covered page carries `kFlagRelroSealed`.
    bool rangeHasRelroSealedLeaf(uint64_t userPml4Phys, uint64_t virtBase, uint64_t spanBytes) const noexcept
    {
        return m_cow.rangeHasRelroSealedLeaf(userPml4Phys, virtBase, spanBytes);
    }

    /// @brief Atomically map up to 256 shared array pages, rolling back all changes on failure.
    /// @tparam ShootdownFn Shootdown callback type.
    /// @param userPml4Phys Target user PML4 physical address.
    /// @param spec Shared physical frame array specification.
    /// @param flags Target leaf flags.
    /// @param shootdownFn Callback invoked for displaced leaves after commit.
    /// @return True when all pages map cleanly.
    template <typename ShootdownFn>
    bool mapSharedPhysArrayAtomic(uint64_t userPml4Phys, const SharedPhysArraySpec& spec, uint64_t flags,
        ShootdownFn&& shootdownFn) const noexcept
    {
        uint64_t savedPtes[256] {};
        const size_t count = static_cast<size_t>(spec.pageCount);
        for (size_t i = 0U; i < count; ++i) {
            const uint64_t phys = static_cast<uint64_t>(i) < spec.arrayLen ? spec.physPages[i] : 0ULL;
            if (phys == 0ULL) {
                continue;
            }
            const uint64_t pageVirt = spec.virtBase + (static_cast<uint64_t>(i) * kPageSize4K);
            uint64_t oldPhys        = 0ULL;
            uint64_t oldFlags       = 0ULL;
            const bool hadLeaf      = m_mapper.peekLeaf4K(userPml4Phys, pageVirt, oldPhys, oldFlags);
            savedPtes[i]            = hadLeaf ? ((oldPhys & kPageAddressMask) | (oldFlags & ~kPageAddressMask)) : 0ULL;
            if (((phys & (kPageSize4K - 1ULL)) != 0ULL)
                || !mapRetainedSharedPage(userPml4Phys, pageVirt, phys, flags)) {
                m_cow.restoreSavedRawPtes(userPml4Phys, spec.virtBase, savedPtes, i);
                return false;
            }
        }
        for (size_t i = 0U; i < count; ++i) {
            const uint64_t oldPte = savedPtes[i];
            if ((oldPte & kPageAddressMask) != 0ULL) {
                releaseDisplacedLeaf(spec.virtBase + (static_cast<uint64_t>(i) * kPageSize4K),
                    oldPte & kPageAddressMask, oldPte & ~kPageAddressMask, shootdownFn);
            }
        }
        return true;
    }

    /// @brief Atomically remap an anonymous region overlapping existing leaf entries.
    /// @tparam ShootdownFn Callable invoked as `shootdownFn(pageVirt)` before freeing displaced frames.
    /// @param userPml4Phys Physical root PML4 of the user address space.
    /// @param spec Virtual base, byte size, and permissions.
    /// @param spanBytes Page-aligned region size in bytes.
    /// @param flags Target leaf flags enforcing W^X.
    /// @param shootdownFn Callback invoked for each displaced leaf page after commit.
    /// @return True when all pages remap cleanly, or false with rollback applied.
    template <typename ShootdownFn>
    bool mapAnonymousFixedRegion(uint64_t userPml4Phys, const AnonymousRegionSpec& spec, uint64_t spanBytes,
        uint64_t flags, ShootdownFn&& shootdownFn) const noexcept
    {
        if (rangeHasRelroSealedLeaf(userPml4Phys, spec.virtBase, spanBytes)) {
            return false;
        }
        constexpr size_t kChunkPages = 256U;
        const size_t totalPages      = static_cast<size_t>(spanBytes / kPageSize4K);
        size_t donePages             = 0U;
        while (donePages < totalPages) {
            const size_t chunk    = (totalPages - donePages) < kChunkPages ? (totalPages - donePages) : kChunkPages;
            const uint64_t baseVa = spec.virtBase + (static_cast<uint64_t>(donePages) * kPageSize4K);
            uint64_t savedPtes[kChunkPages] {};
            for (size_t i = 0U; i < chunk; ++i) {
                const uint64_t pageVirt = baseVa + (static_cast<uint64_t>(i) * kPageSize4K);
                uint64_t oldPhys        = 0ULL;
                uint64_t oldFlags       = 0ULL;
                const bool hadLeaf      = m_mapper.peekLeaf4K(userPml4Phys, pageVirt, oldPhys, oldFlags);
                const uint64_t oldPte
                    = hadLeaf ? ((oldPhys & kPageAddressMask) | (oldFlags & ~kPageAddressMask)) : 0ULL;
                savedPtes[i] = oldPte;

                OwnedFrame<Backend> ownedFrame = m_cow.allocateOwnedFrame();
                if (!ownedFrame || !m_mapper.mapPage4K(userPml4Phys, pageVirt, ownedFrame.get(), flags)) {
                    m_cow.restoreSavedRawPtes(userPml4Phys, baseVa, savedPtes, i);
                    return false;
                }
                (void)ownedFrame.release();
            }
            for (size_t i = 0U; i < chunk; ++i) {
                const uint64_t oldPte = savedPtes[i];
                if ((oldPte & kPageAddressMask) != 0ULL) {
                    releaseDisplacedLeaf(baseVa + (static_cast<uint64_t>(i) * kPageSize4K), oldPte & kPageAddressMask,
                        oldPte & ~kPageAddressMask, shootdownFn);
                }
            }
            donePages += chunk;
        }
        return true;
    }

    /// @brief Frame allocator and translation backend.
    Backend& m_backend;
    /// @brief 4-level page table mapper operating on m_backend.
    PageTableMapper<Backend> m_mapper;
    /// @brief Copy-on-Write, protection, cloning, and rollback helper.
    UserSpaceCowOps<Backend> m_cow;
};

} // namespace victorios::mm
