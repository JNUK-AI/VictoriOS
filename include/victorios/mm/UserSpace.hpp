#pragma once

#include "victorios/elf/Elf64.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/mm/PageTable.hpp"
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
    /// @param virtBase 4 KiB-aligned canonical lower-half virtual start address.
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
    /// @param stackTop 4 KiB-aligned exclusive upper address of the user stack.
    /// @param pageCount Number of 4 KiB stack pages to map (guard page stays unmapped below).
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
    /// @return True when all loadable segments map inside canonical user memory, or false on error.
    bool loadElf64WithInfo(uint64_t userPml4Phys, victorios::types::Span<const uint8_t> elfImage,
        ElfLoadInfo& outInfo, uint64_t loadBias = 0ULL) noexcept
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

                for (uint64_t pageVirt = pageStart; pageVirt < pageEnd; pageVirt += kPageSize4K) {
                    OwnedFrame ownedFrame = allocateOwnedFrame();
                    if (!ownedFrame) {
                        ok = false;
                        return;
                    }

                    const uint64_t pageLimit = pageVirt + kPageSize4K;
                    const uint64_t copyStart = segDataStart > pageVirt ? segDataStart : pageVirt;
                    const uint64_t copyEnd = segDataEnd < pageLimit ? segDataEnd : pageLimit;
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

                    if (!m_mapper.mapPage4K(userPml4Phys, pageVirt, ownedFrame.get(), flags)) {
                        ok = false;
                        return;
                    }
                    (void)ownedFrame.release();
                }
            });

        if (parseErr != victorios::elf::ParseError::Ok || !ok)
            return false;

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
    /// @param virtBase 4 KiB-aligned target address inside [kUserIpcBufferBase, kUserIpcBufferLimit).
    /// @param physBase 4 KiB-aligned starting physical address of the backing MemoryFrame.
    /// @param sizeBytes Byte length of the physical region rounded up to 4 KiB pages.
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
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 KiB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 KiB pages.
    /// @param writable True for writable pages.
    /// @param executable True for executable pages (rejected when writable is true).
    /// @return True when all requested pages map cleanly, or false on W^X violation or error.
    bool mapAnonymousRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        bool writable, bool executable) noexcept
    {
        if (userPml4Phys == 0ULL || sizeBytes == 0ULL || (writable && executable))
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL)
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
            OwnedFrame ownedFrame = allocateOwnedFrame();
            if (!ownedFrame || !m_mapper.mapPage4K(userPml4Phys, virtBase + off, ownedFrame.get(), flags))
                return false;
            (void)ownedFrame.release();
        }
        return true;
    }

    /// @brief Unmap anonymous user pages inside `[kUserMmapBase, kUserMmapLimit)` and free their frames.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 KiB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 KiB pages.
    /// @return True when all covered pages unmapped cleanly and released any retained frame references.
    bool unmapAnonymousRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes) noexcept
    {
        if (userPml4Phys == 0ULL || sizeBytes == 0ULL || (virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;
        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            uint64_t phys = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.translate(userPml4Phys, virtBase + off, phys, flags))
                return false;
            if (!m_mapper.unmapPage4KAndGetPhys(userPml4Phys, virtBase + off, phys))
                return false;
            if constexpr (CowPageFrameBackend<Backend>) {
                (void)m_backend.freeFrame(phys);
            } else if ((flags & kFlagShared) == 0ULL) {
                (void)m_backend.freeFrame(phys);
            }
        }
        return true;
    }

    /// @brief Update protection flags on user pages inside the anonymous `mmap` window.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 KiB-aligned starting virtual address inside the mmap window.
    /// @param sizeBytes Positive byte length rounded up to 4 KiB pages.
    /// @param prot Protection mask (`1` read, `2` write, `4` execute, `0` none).
    /// @return True when every covered page was present and updated cleanly.
    bool protectRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t sizeBytes,
        uint32_t prot) noexcept
        requires CowPageFrameBackend<Backend>
    {
        if (userPml4Phys == 0ULL || sizeBytes == 0ULL || (virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;

        for (uint64_t off = 0ULL; off < spanBytes; off += kPageSize4K) {
            const uint64_t pageVirt = virtBase + off;
            uint64_t phys = 0ULL;
            uint64_t flags = 0ULL;
            if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, phys, flags))
                return false;

            const bool wantsWrite = (prot & 2U) != 0U;
            if (wantsWrite && (flags & kFlagCow) != 0ULL
                && !resolveCowFault(userPml4Phys, pageVirt))
                return false;
            if (!m_mapper.peekLeaf4K(userPml4Phys, pageVirt, phys, flags))
                return false;

            uint64_t newFlags = kFlagUser;
            if (wantsWrite)
                newFlags |= kFlagWritable;
            if ((prot & 4U) == 0U)
                newFlags |= kFlagNoExecute;
            if ((flags & kFlagShared) != 0ULL)
                newFlags |= kFlagShared;
            if (prot != 0U)
                newFlags |= kFlagPresent;
            if (!m_mapper.updateLeaf4KFlags(userPml4Phys, pageVirt, phys, newFlags))
                return false;
        }
        return true;
    }

    /// @brief Map existing physical frames as `MAP_SHARED` pages inside the anonymous mmap window.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 KiB-aligned starting virtual address inside the mmap window.
    /// @param physBase 4 KiB-aligned starting physical address of the shared backing frames.
    /// @param sizeBytes Positive byte length rounded up to 4 KiB pages.
    /// @param writable True to map pages writable (`PROT_WRITE`); always NX and shared.
    /// @return True when all pages map cleanly with User + NX + shared flags (plus `kFlagWritable` when `writable`).
    bool mapSharedPhysRegion(uint64_t userPml4Phys, uint64_t virtBase, uint64_t physBase,
        uint64_t sizeBytes, bool writable = true) noexcept
    {
        if (userPml4Phys == 0ULL || physBase == 0ULL || sizeBytes == 0ULL)
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL || (physBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        const uint64_t spanBytes = alignUp(sizeBytes);
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;
        uint64_t flags = kFlagUser | kFlagNoExecute | kFlagShared;
        if (writable)
            flags |= kFlagWritable;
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
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtBase 4 KiB-aligned starting virtual address inside the mmap window.
    /// @param physPages Array of 4 KiB-aligned physical frame addresses; zero entries are left unmapped.
    /// @param arrayLen Number of valid entries in `physPages`; pages past it stay unmapped.
    /// @param pageCount Number of pages in the mapping.
    /// @param writable True to map pages writable (`PROT_WRITE`); always NX and shared.
    /// @return True when all listed pages map cleanly with User + NX + shared flags (plus `kFlagWritable` when `writable`).
    bool mapSharedPhysArray(uint64_t userPml4Phys, uint64_t virtBase, const uint64_t* physPages,
        uint64_t arrayLen, uint64_t pageCount, bool writable = true) noexcept
    {
        if (userPml4Phys == 0ULL || physPages == nullptr || pageCount == 0ULL)
            return false;
        if ((virtBase & (kPageSize4K - 1ULL)) != 0ULL)
            return false;
        const uint64_t spanBytes = pageCount * kPageSize4K;
        if (virtBase < kUserMmapBase || virtBase >= kUserMmapLimit
            || spanBytes > (kUserMmapLimit - virtBase))
            return false;
        uint64_t flags = kFlagUser | kFlagNoExecute | kFlagShared;
        if (writable)
            flags |= kFlagWritable;
        for (uint64_t i = 0ULL; i < pageCount; ++i) {
            const uint64_t phys = i < arrayLen ? physPages[i] : 0ULL;
            if (phys == 0ULL)
                continue;
            if ((phys & (kPageSize4K - 1ULL)) != 0ULL)
                return false;
            if constexpr (CowPageFrameBackend<Backend>) {
                if (!m_backend.retainFrame(phys))
                    return false;
            }
            if (!m_mapper.mapPage4K(userPml4Phys, virtBase + i * kPageSize4K, phys, flags)) {
                if constexpr (CowPageFrameBackend<Backend>)
                    (void)m_backend.freeFrame(phys);
                return false;
            }
        }
        return true;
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
    /// @param skipVirtPage Single 4 KiB virtual page excluded from cloning (`IPC` client buffer).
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
    /// @param skipVirtPage Single 4 KiB virtual page excluded from cloning (`IPC` client buffer).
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

        bool ok = true;
        m_mapper.forEachLeaf4K(srcPml4Phys, kKernelPml4StartIndex,
            [&](uint64_t virt, uint64_t srcPhys, uint64_t flags) {
                if (!ok || virt == skipVirtPage
                    || (virt >= kUserIpcBufferBase && virt < kUserIpcBufferLimit))
                    return;

                if (!m_backend.retainFrame(srcPhys)) {
                    ok = false;
                    return;
                }
                OwnedFrame retainedFrame(srcPhys, FrameDeleter { &m_backend });

                const bool isShared = (flags & kFlagShared) != 0ULL;
                const bool trackCow = !isShared && (flags & (kFlagWritable | kFlagCow)) != 0ULL;
                const uint64_t mappedFlags = trackCow
                    ? ((flags & ~(kFlagPresent | kFlagWritable)) | kFlagCow)
                    : (flags & ~kFlagPresent);

                if (!m_mapper.mapPage4K(dstPml4, virt, srcPhys, mappedFlags)) {
                    ok = false;
                    return;
                }
                (void)retainedFrame.release();

                if (trackCow && !m_mapper.updateLeaf4K(srcPml4Phys, virt, srcPhys, mappedFlags)) {
                    ok = false;
                    return;
                }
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

    /// @brief Map a 4 KiB physical frame into the shared user buffer window with Write-XOR-Execute permissions.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtAddr 4 KiB-aligned target address inside [kUserIpcBufferBase, kUserIpcBufferLimit).
    /// @param physAddr 4 KiB-aligned physical address of the backing MemoryFrame.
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

    /// @brief Unmap a previously mapped 4 KiB shared user buffer page.
    /// @param userPml4Phys Physical address of the target user PML4 table.
    /// @param virtAddr 4 KiB-aligned virtual address inside [kUserIpcBufferBase, kUserIpcBufferLimit).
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
        /// @param phys 4 KiB-aligned physical frame address to release.
        void operator()(uint64_t phys) const noexcept
        {
            if (backend != nullptr && phys != 0ULL)
                (void)backend->freeFrame(phys);
        }
    };

    /// @brief Move-only guard owning a physical 4 KiB frame until mapped into page tables.
    using OwnedFrame = victorios::types::OwnedResource<uint64_t, FrameDeleter, 0ULL>;

    /// @brief Allocate one zeroed physical frame wrapped in an OwnedFrame guard.
    /// @return OwnedFrame managing the allocated physical frame, or empty on exhaustion.
    OwnedFrame allocateOwnedFrame() noexcept
    {
        return OwnedFrame(m_backend.allocateZeroedFrame(), FrameDeleter { &m_backend });
    }

    /// @brief Align a byte size upward to a 4 KiB page boundary.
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
