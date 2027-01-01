#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/CNode.hpp"
#include "victorios/ipc/Capability.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/mm/SharedRegion.hpp"
#include "victorios/mm/UserSpace.hpp"
#include "victorios/sched/Thread.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure kernel virtual-memory syscall validators, limit guards, and page-fault classifiers.
namespace victorios::mm {

/// @brief Process virtual-memory accounting and resource limits checked before new mappings.
/// @satisfies VICTORIOS-CORE-002-02
struct ProcessVmLimits {
    /// @brief Current byte count of tracked user mappings for the process.
    uint64_t mappedBytes { 0ULL };
    /// @brief Soft `RLIMIT_AS` byte ceiling (`~0ULL` means unlimited).
    uint64_t rlimitAs { ~0ULL };
    /// @brief Soft `RLIMIT_MEMLOCK` byte ceiling (`~0ULL` means unlimited).
    uint64_t rlimitMemlock { ~0ULL };
    /// @brief True when `MCL_FUTURE` enforces `rlimitMemlock` on future mappings.
    bool mlockFuture { false };
};

/// @brief Parsed and validated parameters for a `VmMapShared` request.
/// @satisfies VICTORIOS-CORE-002-02
struct VmMapSharedRequest {
    /// @brief Lower 3-bit protection mask (`1=R`, `2=W`, `4=X`) obeying `W^X`.
    uint64_t protBits { 0ULL };
    /// @brief Starting 4 kB page offset inside the shared region.
    uint64_t pageOffset { 0ULL };
    /// @brief Page-aligned mapping byte length.
    uint64_t alignedBytes { 0ULL };
    /// @brief Number of 4 kB pages covered by `alignedBytes`.
    uint64_t pageCount { 0ULL };
    /// @brief Required `MemoryFrame` capability rights for this mapping.
    uint32_t neededRights { 0U };
};

/// @brief Signal number and `si_code` produced for an unresolved Ring-3 page fault.
/// @satisfies VICTORIOS-CORE-002-02
struct PageFaultSignal {
    /// @brief Target POSIX signal number (`kAbiSigSegv` or `kAbiSigBus`).
    int32_t sigNum { victorios::abi::kAbiSigSegv };
    /// @brief Signal fault code (`1` for unmapped, `2` for permission or bus error).
    int32_t sigCode { 1 };
};

/// @brief Enforce `RLIMIT_AS` and `MCL_FUTURE` ceilings without 64-bit integer wraparound.
/// @satisfies `VICTORIOS-MM-003`
/// @param limits Process virtual-memory accounting and limit ceilings.
/// @param alignedBytes Page-aligned byte length of the candidate mapping.
/// @return Zero on success, `kErrNoMem`, or `kErrAgain`.
constexpr int64_t checkVmResourceLimits(const ProcessVmLimits& limits, uint64_t alignedBytes) noexcept
{
    if ((limits.rlimitAs != ~0ULL)
        && ((alignedBytes > limits.rlimitAs) || (limits.mappedBytes > limits.rlimitAs - alignedBytes))) {
        return victorios::abi::kErrNoMem;
    }
    if (limits.mlockFuture && (limits.rlimitMemlock != ~0ULL)
        && ((alignedBytes > limits.rlimitMemlock) || (limits.mappedBytes > limits.rlimitMemlock - alignedBytes))) {
        return victorios::abi::kErrAgain;
    }
    return 0LL;
}

/// @brief Reserve the next bump-allocated user mapping address within `[kUserMmapBase, kUserMmapLimit)`.
/// @satisfies `VICTORIOS-MM-003`
/// @param nextMmapAddr In/out process bump cursor.
/// @param alignedBytes Positive page-aligned mapping length in bytes.
/// @param ioVirtBase In/out caller-requested or newly reserved virtual base address.
/// @return Zero on success, or `kErrNoMem` when the bump region lacks space.
constexpr int64_t reserveMmapBumpAddress(uint64_t& nextMmapAddr, uint64_t alignedBytes, uint64_t& ioVirtBase) noexcept
{
    if (ioVirtBase != 0ULL)
        return 0LL;
    if (alignedBytes == 0ULL)
        return victorios::abi::kErrNoMem;
    const uint64_t candidate = (nextMmapAddr == 0ULL) ? kUserMmapBase : nextMmapAddr;
    if ((candidate < kUserMmapBase) || (candidate >= kUserMmapLimit) || (alignedBytes > (kUserMmapLimit - candidate))) {
        return victorios::abi::kErrNoMem;
    }
    ioVirtBase   = candidate;
    nextMmapAddr = candidate + alignedBytes;
    return 0LL;
}

/// @brief Validate `VmMapShared` length, protection flags (`W^X`), and page offset without overflow.
/// @satisfies `VICTORIOS-MM-003`
/// @param mapLen Requested mapping byte length.
/// @param protAndOffset Packed `protBits | (pageOffset << 32)` argument.
/// @param outReq Output parsed and validated request descriptor.
/// @return Zero on success, or `kErrInvalidArg`.
constexpr int64_t parseVmMapSharedArgs(uint64_t mapLen, uint64_t protAndOffset, VmMapSharedRequest& outReq) noexcept
{
    outReq                          = VmMapSharedRequest {};
    const uint64_t protBits         = protAndOffset & 0x7ULL;
    const uint64_t pageOffset       = protAndOffset >> 32U;
    constexpr uint64_t kMaxMmapSpan = kUserMmapLimit - kUserMmapBase;
    if ((mapLen == 0ULL) || (mapLen > kMaxMmapSpan) || ((protAndOffset & 0xFFFFFFF8ULL) != 0ULL)
        || ((protBits & 6ULL) == 6ULL))
        return victorios::abi::kErrInvalidArg;
    const uint64_t alignedBytes = (mapLen + (kPageSize4K - 1ULL)) & ~(kPageSize4K - 1ULL);
    outReq.protBits             = protBits;
    outReq.pageOffset           = pageOffset;
    outReq.alignedBytes         = alignedBytes;
    outReq.pageCount            = alignedBytes / kPageSize4K;

    outReq.neededRights = ((protBits & 2ULL) != 0ULL) ? (victorios::ipc::kRightRead | victorios::ipc::kRightWrite)
                                                      : victorios::ipc::kRightRead;
    return 0LL;
}

/// @brief Minimum free boot memory required to reserve the dynamic `256 MB` shared-region frame pool (`128 MB`).
/// @satisfies VICTORIOS-CORE-002-02
inline constexpr uint64_t kMinSharedRegionPoolRamBytes = 128ULL * 1024ULL * 1024ULL;

/// @brief Select the active per-region page ceiling from free boot memory.
/// @satisfies VICTORIOS-CORE-002-02
/// @param freeBytes Free physical memory available during kernel boot.
/// @return `kMaxSharedRegionPages` when memory allows, or `kFallbackSharedRegionPages`.
constexpr size_t selectSharedRegionMaxPages(uint64_t freeBytes) noexcept
{
    return freeBytes >= kMinSharedRegionPoolRamBytes ? kMaxSharedRegionPages : kFallbackSharedRegionPages;
}

/// @brief Validate `VmCreateSharedCap` virtual range, dynamic page limit, and destination `CNode` slot.
/// @satisfies VICTORIOS-CORE-002-02
/// @param rootCNode Caller root `CNode` pointer.
/// @param virtBase Page-aligned virtual start address inside the user `mmap` window.
/// @param pageCount Requested number of 4 kB pages (`1..maxRegionPages`).
/// @param dstCapSlot Raw 64-bit destination capability slot index.
/// @param maxRegionPages Active shared-region page ceiling (`<= kMaxSharedRegionPages`).
/// @return Zero on success, `kErrBadCap`, or `kErrInvalidArg`.
constexpr int64_t validateVmCreateSharedCapArgsWithLimit(const victorios::ipc::CNode* rootCNode, uint64_t virtBase,
    uint64_t pageCount, uint64_t dstCapSlot, uint64_t maxRegionPages) noexcept
{
    if (rootCNode == nullptr)
        return victorios::abi::kErrBadCap;
    if ((maxRegionPages == 0ULL) || (maxRegionPages > kMaxSharedRegionPages) || (pageCount == 0ULL)
        || (pageCount > maxRegionPages) || ((virtBase & (kPageSize4K - 1ULL)) != 0ULL) || (virtBase < kUserMmapBase)
        || (virtBase >= kUserMmapLimit) || (pageCount > ((kUserMmapLimit - virtBase) / kPageSize4K))) {
        return victorios::abi::kErrInvalidArg;
    }
    if ((dstCapSlot >= victorios::ipc::kCNodeSlots)
        || (rootCNode->lookup(static_cast<uint32_t>(dstCapSlot)) != nullptr))
        return victorios::abi::kErrInvalidArg;
    return 0LL;
}

/// @brief Validate `VmCreateSharedCap` virtual range, page count, and 64-bit destination `CNode` slot.
/// @satisfies `VICTORIOS-MM-003`
/// @param rootCNode Caller root `CNode` pointer.
/// @param virtBase Page-aligned virtual start address inside the user `mmap` window.
/// @param pageCount Requested number of 4 kB pages (`1..kMaxSharedRegionPages`).
/// @param dstCapSlot Raw 64-bit destination capability slot index.
/// @return Zero on success, `kErrBadCap`, or `kErrInvalidArg`.
constexpr int64_t validateVmCreateSharedCapArgs(
    const victorios::ipc::CNode* rootCNode, uint64_t virtBase, uint64_t pageCount, uint64_t dstCapSlot) noexcept
{
    return validateVmCreateSharedCapArgsWithLimit(rootCNode, virtBase, pageCount, dstCapSlot, kMaxSharedRegionPages);
}

/// @brief Record a canonical, overflow-safe file-backed virtual memory area on `thread`.
/// @satisfies `VICTORIOS-MM-003`
/// @param thread Target Ring-3 thread control block.
/// @param virtStart Non-zero canonical user starting address.
/// @param length Positive byte length of the mapping.
/// @param fileSize Backing file byte size for `SIGBUS` classification.
/// @return Zero on success, `kErrBadCap`, `kErrInvalidArg`, or `kErrNoMem`.
constexpr int64_t registerFileBackedVma(
    victorios::sched::ThreadControlBlock& thread, uint64_t virtStart, uint64_t length, uint64_t fileSize) noexcept
{
    if (!thread.isUser)
        return victorios::abi::kErrBadCap;
    if ((virtStart == 0ULL) || (length == 0ULL) || (virtStart >= kUserCanonicalLimit)
        || (length > (kUserCanonicalLimit - virtStart))) {
        return victorios::abi::kErrInvalidArg;
    }
    constexpr size_t kVmaCount = sizeof(thread.vmas) / sizeof(thread.vmas[0]);
    for (size_t i = 0U; i < kVmaCount; ++i) {
        if ((thread.vmas[i].virtStart == 0ULL) && (thread.vmas[i].length == 0ULL)) {
            thread.vmas[i].virtStart  = virtStart;
            thread.vmas[i].length     = length;
            thread.vmas[i].fileSize   = fileSize;
            thread.vmas[i].fileBacked = true;
            return 0LL;
        }
    }
    return victorios::abi::kErrNoMem;
}

/// @brief Classify an unresolved Ring-3 page fault as `SIGSEGV` or `SIGBUS` without address wraparound.
/// @satisfies `VICTORIOS-MM-003`
/// @param thread Active Ring-3 thread control block holding file-backed `VMA` records.
/// @param cr2 Faulting virtual address from `CR2`.
/// @param errorCode Hardware page-fault error code.
/// @return Signal number and `si_code` to enqueue on the thread.
constexpr PageFaultSignal classifyUserPageFault(
    const victorios::sched::ThreadControlBlock& thread, uint64_t cr2, uint64_t errorCode) noexcept
{
    PageFaultSignal result { victorios::abi::kAbiSigSegv, (errorCode & 1ULL) != 0ULL ? 2 : 1 };
    for (const victorios::sched::ThreadControlBlock::VmaEntry& vma : thread.vmas) {
        if (!vma.fileBacked || (cr2 < vma.virtStart))
            continue;
        const uint64_t relOff = cr2 - vma.virtStart;
        if (relOff >= vma.length)
            continue;
        if (vma.fileSize <= UINT64_MAX - (kPageSize4K - 1ULL)) {
            const uint64_t eofPage = (vma.fileSize + (kPageSize4K - 1ULL)) & ~(kPageSize4K - 1ULL);
            if (relOff >= eofPage) {
                result.sigNum  = victorios::abi::kAbiSigBus;
                result.sigCode = 2;
            }
        }
        break;
    }
    return result;
}

/// @brief Subtract `unmappedPages * kPageSize4K` from `currentBytes` with zero-clamping and overflow safety.
/// @satisfies `VICTORIOS-MM-003`
/// @param currentBytes Existing tracked mapped byte count.
/// @param unmappedPages Count of 4 kB pages removed.
/// @return Updated tracked mapped byte count (`<= currentBytes`).
constexpr uint64_t saturatingSubMappedBytes(uint64_t currentBytes, uint64_t unmappedPages) noexcept
{
    if (unmappedPages > UINT64_MAX / kPageSize4K)
        return 0ULL;
    const uint64_t unmappedBytes = unmappedPages * kPageSize4K;
    return currentBytes >= unmappedBytes ? (currentBytes - unmappedBytes) : 0ULL;
}

/// @brief Return true when `virtAddr` targets the permanent read-only `vDSO` clock page.
/// @satisfies `VICTORIOS-MM-003`
/// @param virtAddr Candidate Ring-3 virtual address.
/// @return True when `virtAddr` equals `kUserVdsoPageAddr`.
constexpr bool isProtectedVdsoAddress(uint64_t virtAddr) noexcept
{
    return virtAddr == kUserVdsoPageAddr;
}

/// @brief Return true when `[virtAddr, virtAddr + sizeBytes)` overlaps the protected `vDSO` page.
/// @satisfies `VICTORIOS-MM-003`
/// @param virtAddr Starting Ring-3 virtual address.
/// @param sizeBytes Byte length of the target mapping range.
/// @return True when any byte overlaps `[kUserVdsoPageAddr, kUserVdsoPageAddr + kPageSize4K)`.
constexpr bool overlapsProtectedVdso(uint64_t virtAddr, uint64_t sizeBytes) noexcept
{
    if (sizeBytes == 0ULL)
        return isProtectedVdsoAddress(virtAddr);
    const uint64_t vdsoEnd = kUserVdsoPageAddr + kPageSize4K;
    if (virtAddr >= vdsoEnd)
        return false;
    if (virtAddr >= kUserVdsoPageAddr)
        return true;
    return (sizeBytes > (kUserVdsoPageAddr - virtAddr));
}

/// @brief Validate an explicit fixed `VmMapShared` base address before reservation or shootdown.
/// @satisfies `VICTORIOS-MM-003`
/// @param virtBase Requested fixed base (`0` requests bump allocation).
/// @param alignedBytes Page-aligned mapping byte length.
/// @return Zero on success, `kErrPermission` on `vDSO` overlap, or `kErrInvalidArg` on bad range.
constexpr int64_t validateFixedUserMmapRange(uint64_t virtBase, uint64_t alignedBytes) noexcept
{
    if (virtBase == 0ULL)
        return 0LL;
    if (overlapsProtectedVdso(virtBase, alignedBytes))
        return victorios::abi::kErrPermission;
    if (((virtBase & (kPageSize4K - 1ULL)) != 0ULL) || (alignedBytes == 0ULL) || (virtBase < kUserMmapBase)
        || (virtBase >= kUserMmapLimit) || (alignedBytes > (kUserMmapLimit - virtBase))) {
        return victorios::abi::kErrInvalidArg;
    }
    return 0LL;
}

} // namespace victorios::mm
