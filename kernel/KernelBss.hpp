#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/boot/BootInfo.hpp"
#include "victorios/elf/ExecOps.hpp"
#include "victorios/ipc/CNode.hpp"
#include "victorios/mm/EdacPageTracker.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/mm/SharedRegion.hpp"
#include "victorios/smp/SpinLock.hpp"
#include "victorios/smp/TlbShootdown.hpp"
#include "victorios/sys/RedundancyGroup.hpp"
#include "victorios/sys/VotedVfsProxy.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Zero-initialised `.bss` storage, guarded stack templates, and cache-flush policy for the microkernel.
namespace victorios::kernel {

/// @brief Maximum concurrently allocated Ring-3 forked child threads.
/// @satisfies VICTORIOS-SMP-001-22
inline constexpr size_t kMaxForkThreads = 128U;

/// @brief Maximum dynamic Ring-3 child threads creatable via `SyscallNumber::ProcSpawn`.
/// @satisfies VICTORIOS-SMP-001-22
inline constexpr size_t kMaxSpawnedUserThreads = 192U;

/// @brief Convert any object pointer into its numeric 64-bit virtual address.
/// @param ptr Pointer to convert.
/// @return 64-bit virtual address.
/// @satisfies VICTORIOS-SMP-001-22
inline uint64_t ptrToAddr(const void* ptr) noexcept
{
    return static_cast<uint64_t>(__builtin_bit_cast(uintptr_t, ptr));
}

/// @brief Page-aligned kernel or `IST` stack preceded by a 4 kB unmapped guard page.
/// @tparam UsableBytes Byte size of the usable stack region above the guard page.
/// @satisfies VICTORIOS-SMP-001-22
template <size_t UsableBytes> struct alignas(4096) GuardedStack {
    /// @brief Guard page unmapped during early boot to trap stack overflows.
    uint8_t guard[4096] {};
    /// @brief Usable downward-growing stack storage.
    uint8_t stack[UsableBytes] {};

    /// @brief Return the virtual address of the 4 kB guard page.
    /// @return Page-aligned guard virtual address.
    uint64_t guardAddr() const noexcept
    {
        return ptrToAddr(guard);
    }

    /// @brief Return the usable stack capacity in bytes.
    /// @return Byte size excluding the guard page.
    static constexpr size_t usableSize() noexcept
    {
        return UsableBytes;
    }

    /// @brief Return the initial top-of-stack address.
    /// @return Exclusive upper address of the usable stack region.
    uint64_t top() const noexcept
    {
        return ptrToAddr(stack + UsableBytes);
    }
};

/// @brief Hardware cache-line flush policy using `clflush` and `mfence` across a 4 kB page.
/// @satisfies VICTORIOS-SMP-001-22
struct X86CacheFlushPolicy {
    /// @brief Evict all 64 cache lines covering a 4 kB page so subsequent reads reach `DRAM`.
    /// @param pagePtr Page-aligned virtual pointer to flush.
    static void flushPage4K(const void* pagePtr) noexcept
    {
        if (pagePtr == nullptr) {
            return;
        }
        const uint8_t* const bytes = static_cast<const uint8_t*>(pagePtr);
        for (size_t off = 0U; off < victorios::mm::kPageSize4K; off += 64U) {
            asm volatile("clflush (%0)" : : "r"(bytes + off) : "memory");
        }
        asm volatile("mfence" : : : "memory");
    }
};

static_assert(victorios::mm::CacheFlushPolicy<X86CacheFlushPolicy>);

/// @brief Maximum tracked user pages inside the global kernel `EDAC` page tracker.
/// @satisfies VICTORIOS-SMP-001-22
inline constexpr size_t kEdacMaxTrackedPages = 512U;

/// @brief Zero-initialised storage for live Active-Standby `blk.elf` failover and respawn.
/// @satisfies VICTORIOS-SMP-001-22
struct BlkStandbyStorage {
    /// @brief Guarded 32 kB Ring-0 kernel stack for the Hot-Standby `blk.elf` replica.
    GuardedStack<32768> kernelStack {};
    /// @brief Thread control block for the live Hot-Standby `blk.elf` replica.
    victorios::sched::ThreadControlBlock thread {};
    /// @brief Root capability table for the output-gated Hot-Standby `blk.elf` replica.
    victorios::ipc::CNode cnode {};
    /// @brief Endpoint ID serving live `blk.elf` requests after failover promotion.
    uint64_t liveEpId { 0ULL };
    /// @brief Private closed-gate endpoint ID keeping Hot-Standby `blk.elf` quiescent.
    uint64_t standbyEpId { 0ULL };
    /// @brief Block server boot module descriptor retained for bounded respawn.
    const victorios::boot::BootModule* mod { nullptr };
    /// @brief Shared `vfs`-to-`blk` IPC buffer frame ID retained for respawn.
    uint64_t vfsFrameId { 0ULL };
    /// @brief Read-only ramdisk frame ID retained for fault-injection mode parsing.
    uint64_t ramdiskFrameId { 0ULL };
    /// @brief Atomic mirror of `blkFailover.isActive()` for lockless observer checks.
    uint8_t activeAtomic { 0U };
    /// @brief Atomic mirror of `blkFailover.isPromoted()` for lockless observer checks.
    uint8_t promotedAtomic { 0U };
    /// @brief Atomic mirror of `blkFailover.activeSlot()` (`0` or `1`).
    uint8_t activeSlotAtomic { 0U };
    /// @brief Atomic flag signalling pending failover from Primary to Standby `blk.elf`.
    uint8_t failoverPending { 0U };
    /// @brief Atomic flag requesting bounded Hot-Standby `blk.elf` respawn after promotion.
    uint8_t respawnPending { 0U };
};

/// @brief Zero-initialised large kernel buffers stored in `.bss` to keep `kernel.elf` compact.
/// @satisfies VICTORIOS-SMP-001-22
struct KernelBssStorage {
    /// @brief Static 64 kB physical frame bitmap fallback covering up to 2 GB of physical memory.
    alignas(16) uint8_t pmmBitmap[65536] {};
    /// @brief Static 64 kB permanent bad-frame quarantine bitmap covering up to 2 GB of physical memory.
    alignas(16) uint8_t pmmQuarantineBitmap[65536] {};
    /// @brief Static 16-bit per-frame reference count fallback covering up to 512 MB of shared `CoW` memory.
    alignas(16) uint16_t pmmRefCounts[131072] {};
    /// @brief Global software `EDAC` page tracker storing `CRC32C`, `SECDED`, and replica metadata.
    victorios::mm::EdacPageTracker<kEdacMaxTrackedPages, X86CacheFlushPolicy> edacTracker {};
    /// @brief Global `(V, K, S)` redundancy group supervisor table.
    victorios::sys::RedundancyGroupTable<victorios::sys::kMaxRedundancyGroups> redundancyTable {};

    /// @brief Guarded 16 kB Ring-0 kernel stack for bootstrap thread exception entry.
    GuardedStack<16384> bootstrapRsp0Stack {};
    /// @brief Guarded 16 kB kernel stack for preemptive worker thread A.
    GuardedStack<16384> workerAStack {};
    /// @brief Guarded 16 kB kernel stack for preemptive worker thread B.
    GuardedStack<16384> workerBStack {};
    /// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 smoke test thread.
    GuardedStack<16384> userKernelStack {};
    /// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 init server thread.
    GuardedStack<16384> initKernelStack {};
    /// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 client thread.
    GuardedStack<16384> clientKernelStack {};
    /// @brief Guarded 16 kB Ring-0 kernel stacks for the six Milestone 5 (M5) Ring-3 threads.
    GuardedStack<16384> m5KernelStacks[6] {};
    /// @brief Guarded 32 kB Ring-0 kernel stacks for one Milestone 6 (`M6`) pass.
    GuardedStack<32768> m6KernelStacks[7] {};
    /// @brief Guarded 32 kB Ring-0 kernel stack for the live `drv.elf` Hot-Standby replica.
    GuardedStack<32768> drvStandbyKernelStack {};
    /// @brief Live Active-Standby `blk.elf` failover, stack, and capability state.
    BlkStandbyStorage blkStandby {};
    /// @brief Guarded 32 kB Ring-0 kernel stacks for extra voted `net.elf` replicas (`1..3`).
    GuardedStack<32768> votedNetKernelStacks[3] {};
    /// @brief Thread control blocks for extra voted `net.elf` replicas (`1..3`).
    victorios::sched::ThreadControlBlock votedNetThreads[3] {};
    /// @brief Root capability tables for extra voted `net.elf` replicas (`1..3`).
    victorios::ipc::CNode votedNetCNodes[3] {};
    /// @brief Private `SharedIpcBuffer` physical addresses indexed by `[replica][worker]`.
    uint64_t votedNetBufPhys[4][victorios::ipc::kMaxServerWorkers] {};
    /// @brief Registered `ObjectTable` frame IDs for `votedNetBufPhys`.
    uint64_t votedNetBufFrameIds[4][victorios::ipc::kMaxServerWorkers] {};
    /// @brief Private per-replica endpoint IDs for voted `net.elf` replicas (`0..3`).
    uint64_t votedNetEpIds[4] {};
    /// @brief Guarded 32 kB Ring-0 kernel stacks for extra replicated `vfs.elf` slots (`1..3`).
    GuardedStack<32768> votedVfsKernelStacks[3] {};
    /// @brief Thread control blocks for extra replicated `vfs.elf` slots (`1..3`).
    victorios::sched::ThreadControlBlock votedVfsThreads[3] {};
    /// @brief Root capability tables for extra replicated `vfs.elf` slots (`1..3`).
    victorios::ipc::CNode votedVfsCNodes[3] {};
    /// @brief Private `posix -> vfs` `SharedIpcBuffer` physical addresses per replica (`0..3`).
    uint64_t votedVfsBufPhys[4] {};
    /// @brief Registered `ObjectTable` frame IDs for `votedVfsBufPhys`.
    uint64_t votedVfsBufFrameIds[4] {};
    /// @brief Private `vfs -> drv` `SharedIpcBuffer` physical addresses per replica (`0..3`).
    uint64_t votedVfsDrvBufPhys[4] {};
    /// @brief Registered `ObjectTable` frame IDs for `votedVfsDrvBufPhys`.
    uint64_t votedVfsDrvBufFrameIds[4] {};
    /// @brief Private `vfs -> blk` `SharedIpcBuffer` physical addresses per replica (`0..3`).
    uint64_t votedVfsBlkBufPhys[4] {};
    /// @brief Registered `ObjectTable` frame IDs for `votedVfsBlkBufPhys`.
    uint64_t votedVfsBlkBufFrameIds[4] {};
    /// @brief Private per-replica endpoint IDs for replicated `vfs.elf` slots (`0..3`).
    uint64_t votedVfsEpIds[4] {};
    /// @brief Per-round outbound `drv.elf`/`blk.elf` replay log for replicated `vfs.elf`.
    victorios::sys::VfsOutboundReplayLog<> votedVfsOutboundLog {};
    /// @brief Companion reply payload buffers backing `votedVfsOutboundLog`.
    alignas(16) uint8_t votedVfsOutboundData[64][victorios::ipc::kIpcDataMax] {};
    /// @brief Guarded 16 kB Ring-0 kernel stacks for dynamic ProcSpawn threads.
    GuardedStack<16384> spawnedKernelStacks[kMaxSpawnedUserThreads] {};
    /// @brief Guarded 32 kB Ring-0 kernel stacks for forked Ring-3 child threads.
    GuardedStack<32768> forkKernelStacks[kMaxForkThreads] {};
    /// @brief Guarded 16 kB Ring-0 kernel stacks for Application Processor (`AP`) idle loops.
    GuardedStack<16384> apKernelStacks[victorios::smp::kMaxSmpCpus] {};
    /// @brief Guarded per-CPU Interrupt Stack Table 1 stacks for double-fault (`#DF`) isolation.
    GuardedStack<16384> cpuIst1Stacks[victorios::smp::kMaxSmpCpus] {};
    /// @brief Guarded per-CPU Interrupt Stack Table 2 stacks for Non-Maskable Interrupt (`#NMI`).
    GuardedStack<16384> cpuIst2Stacks[victorios::smp::kMaxSmpCpus] {};
    /// @brief Guarded per-CPU Interrupt Stack Table 3 stacks for Machine Check (`#MC`) isolation.
    GuardedStack<16384> cpuIst3Stacks[victorios::smp::kMaxSmpCpus] {};
    /// @brief Guarded per-CPU Interrupt Stack Table 4 stacks for debug trap (`#DB`) isolation.
    GuardedStack<16384> cpuIst4Stacks[victorios::smp::kMaxSmpCpus] {};

    /// @brief Per-CPU static fallback frame buffers for `VmCreateSharedCap` and `VmMapShared`.
    uint64_t sharedCapScratchFrames[victorios::smp::kMaxSmpCpus][victorios::mm::kFallbackSharedRegionPages] {};
    /// @brief Root capability tables assigned to forked Ring-3 child threads.
    victorios::ipc::CNode forkCNodes[kMaxForkThreads] {};
    /// @brief Static fallback Ring-0 scratch buffer holding a copied `ExecImage` payload (`4 MB`).
    alignas(16) uint8_t execElfBuf[victorios::abi::kFallbackExecImageBytes] {};
    /// @brief Shared cache of immutable read-only frames for ramdisk `ET_DYN` `ELF64` binaries.
    victorios::mm::ElfRoPageCache ramdiskElfRoCache {};
};

} // namespace victorios::kernel
