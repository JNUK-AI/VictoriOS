#pragma once

#include "KernelBss.hpp"

#include "victorios/abi/Syscall.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/arch/x86_64/Descriptors.hpp"
#include "victorios/arch/x86_64/MachineCheck.hpp"
#include "victorios/boot/BootInfo.hpp"
#include "victorios/elf/ExecOps.hpp"
#include "victorios/elf/UserStack.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/hal/AcpiMadt.hpp"
#include "victorios/hal/AhciBlock.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/hal/E1000Nic.hpp"
#include "victorios/hal/IoApic.hpp"
#include "victorios/hal/IommuVtd.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/hal/Pci.hpp"
#include "victorios/hal/PortIo.hpp"
#include "victorios/hal/SerialConsole.hpp"
#include "victorios/ipc/CNode.hpp"
#include "victorios/ipc/Capability.hpp"
#include "victorios/ipc/Endpoint.hpp"
#include "victorios/ipc/ObjectTable.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/ipc/SyscallOps.hpp"
#include "victorios/mm/EdacCodecs.hpp"
#include "victorios/mm/EdacConfig.hpp"
#include "victorios/mm/EdacPageTracker.hpp"
#include "victorios/mm/EdacStepState.hpp"
#include "victorios/mm/KernelHeap.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/mm/PhysicalAllocator.hpp"
#include "victorios/mm/SharedRegion.hpp"
#include "victorios/mm/UserSpace.hpp"
#include "victorios/mm/VmSyscallOps.hpp"
#include "victorios/mm/Zeroize.hpp"
#include "victorios/sched/Scheduler.hpp"
#include "victorios/sched/Thread.hpp"
#include "victorios/smp/SpinLock.hpp"
#include "victorios/smp/TlbShootdown.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/sys/Entropy.hpp"
#include "victorios/sys/InitSupervision.hpp"
#include "victorios/sys/RedundancyGroup.hpp"
#include "victorios/sys/SignalState.hpp"
#include "victorios/sys/SignalSyscallOps.hpp"
#include "victorios/sys/StandbyFailover.hpp"
#include "victorios/sys/VotedIpcProxy.hpp"
#include "victorios/sys/VotedVfsProxy.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Forward declaration of the freestanding kernel `memset` helper. @satisfies VICTORIOS-SMP-001-05
extern "C" void* memset(void* dst, int value, size_t count);

/// @brief Load the Global Descriptor Table (GDT) and Task State Segment (TSS) selector.
/// @param gdtr Pointer to a packed GdtDescriptor structure.
/// @param tssSelector 16-bit TSS segment selector inside the GDT. @satisfies VICTORIOS-SMP-001-05
extern "C" void loadGdtAndTss(const void* gdtr, uint16_t tssSelector);

/// @brief Load the Interrupt Descriptor Table (IDT) register.
/// @param idtr Pointer to a packed IdtDescriptor structure. @satisfies VICTORIOS-SMP-001-05
extern "C" void loadIdt(const void* idtr);

/// @brief Save callee-saved registers on oldRsp and switch execution to newRsp.
/// @param oldRsp Output pointer receiving the outgoing stack pointer.
/// @param newRsp Incoming thread stack pointer. @satisfies VICTORIOS-SMP-001-05
extern "C" void switchContext(uint64_t* oldRsp, uint64_t newRsp);

/// @brief Initial Ring-0 thread trampoline exported by ContextSwitch.S. @satisfies VICTORIOS-SMP-001-05
extern "C" void kernelThreadTrampoline();

/// @brief Drop CPU privilege level from Ring 0 to Ring 3 via iretq.
/// @param userRip Canonical lower-half instruction pointer.
/// @param userRsp Canonical lower-half stack pointer.
/// @param userFsBase Canonical lower-half `IA32_FS_BASE` register value. @satisfies VICTORIOS-SMP-001-05
extern "C" [[noreturn]] void enterUserspace(uint64_t userRip, uint64_t userRsp, uint64_t userFsBase);

/// @brief Unmapped 4 kB guard page placed directly below the bootstrap kernel stack in `Start.S`.
extern "C" const uint8_t kernel_stack_guard[];

/// @brief Fast x86_64 syscall entry stub exported by Syscall.S. @satisfies VICTORIOS-SMP-001-05
extern "C" void syscallEntry();

/// @brief Restore saved child `SyscallFrame` and return 0 to Ring 3 via `sysretq`.
/// @param forkFrameAddr Kernel stack address holding the child `SyscallFrame`. @satisfies VICTORIOS-SMP-001-05
extern "C" [[noreturn]] void forkReturnSysret(uint64_t forkFrameAddr);

/// @brief Restore all Ring-3 registers via `iretq` when returning from a signal handler.
/// @param interruptFramePtr Kernel stack address holding the prepared `InterruptFrame`. @satisfies VICTORIOS-SMP-001-05
extern "C" [[noreturn]] void sigReturnIretq(uint64_t interruptFramePtr);

/// @brief Copy bytes across the Ring-0/Ring-3 boundary with `#PF` fixup and optional `SMAP`.
/// @param dst Destination virtual pointer.
/// @param src Source virtual pointer.
/// @param len Byte count to copy.
/// @param useSmap Non-zero when `CR4.SMAP` requires `stac`/`clac` bracketing.
/// @return Non-zero on full copy, or zero when a page fault occurs. @satisfies VICTORIOS-SMP-001-05
extern "C" uint64_t userCopyBytesAsm(void* dst, const void* src, size_t len, uint64_t useSmap);

/// @brief Load one 32-bit word from Ring 3 with `#PF` fixup and optional `SMAP`.
/// @param userPtr Canonical Ring-3 pointer to read.
/// @param outVal Kernel destination pointer receiving the loaded 32-bit word.
/// @param useSmap Non-zero when `CR4.SMAP` requires `stac`/`clac` bracketing.
/// @return Non-zero on success, or zero when a page fault occurs. @satisfies VICTORIOS-SMP-001-13
extern "C" uint64_t userLoadU32Asm(const uint32_t* userPtr, uint32_t* outVal, uint64_t useSmap);

/// @brief Start of the faulting instruction window inside `userCopyBytesAsm`.
extern "C" const uint8_t userCopyFaultBegin[];

/// @brief Exclusive end of the faulting instruction window inside `userCopyBytesAsm`.
extern "C" const uint8_t userCopyFaultEnd[];

/// @brief Fixup landing label invoked on `#PF` inside `userCopyBytesAsm`.
extern "C" const uint8_t userCopyFaultLanding[];

/// @brief Start of the faulting instruction window inside `userLoadU32Asm`.
extern "C" const uint8_t userLoad32FaultBegin[];

/// @brief Exclusive end of the faulting instruction window inside `userLoadU32Asm`.
extern "C" const uint8_t userLoad32FaultEnd[];

/// @brief Fixup landing label invoked on `#PF` inside `userLoadU32Asm`.
extern "C" const uint8_t userLoad32FaultLanding[];

/// @brief Non-zero after `CR4.SMAP` is enabled so `Interrupts.S` clears `AC` on entry.
// misra-cpp23-exempt: MISRA-M23-015 (constexpr-cpp23) - assembly ABI symbol
extern "C" uint8_t g_smapEnabled;

/// @brief Start symbol of the embedded Ring-3 smoke test payload in UserSmokeTest.S.
extern "C" const uint8_t userSmokeStart[];

/// @brief End symbol of the embedded Ring-3 smoke test payload in UserSmokeTest.S.
extern "C" const uint8_t userSmokeEnd[];

/// @brief Start symbol of the Application Processor (`AP`) real-mode trampoline in ApTrampoline.S.
extern "C" const uint8_t apTrampolineStart[];

/// @brief End symbol of the Application Processor (`AP`) real-mode trampoline in ApTrampoline.S.
extern "C" const uint8_t apTrampolineEnd[];

/// @brief Array of 256 assembly interrupt stub entry addresses exported by Interrupts.S.
extern "C" const uint64_t isrStubTable[victorios::arch::x86_64::kIdtEntryCount];

/// @brief Application Processor entry point invoked by the real-mode trampoline.
/// @param cpuId Logical CPU index assigned to this Application Processor. @satisfies VICTORIOS-SMP-001-13
extern "C" [[noreturn]] void apKernelEntry(uint64_t cpuId);

/// @brief Core microkernel state, memory management, scheduling, IPC, and dispatch routines.
namespace victorios::kernel {

/// @brief Minimum periodic timer interrupts verified during Milestone 2 boot self-test.
inline constexpr uint64_t kRequiredTimerTicks = 5ULL;
/// @brief Minimum iterations required from each preempted worker thread in Milestone 3.
inline constexpr uint64_t kRequiredWorkerIterations = 3ULL;
/// @brief Initial countdown value loaded into the Local Advanced Programmable Interrupt Controller (LAPIC) timer.
inline constexpr uint32_t kInitialTimerCount = 625000U;
/// @brief Kernel timer tick rate in hertz, shared with `libc` through the ABI header.
inline constexpr uint64_t kTimerHz = victorios::abi::kTimerHz;
/// @brief Nanoseconds per kernel timer tick.
inline constexpr uint64_t kNsPerTick = victorios::abi::kNsPerTick;
/// @brief Maximum 4 kB pages reserved for the kernel heap window.
inline constexpr size_t kMaxHeapPages = 256U;
/// @brief Number of striped `L2` address-space spinlocks indexed by `(pml4Phys >> 12) & 15`.
inline constexpr size_t kVmLockStripeCount = 16U;
/// @brief Maximum pooled Ring-3 shared client buffer slots for forked POSIX processes.
inline constexpr size_t kMaxClientPoolSlots = 128U;
/// @brief Maximum page count accepted by `VmMapShared` frame arrays (1 MB).
inline constexpr uint64_t kMaxSharedMapPages = 256ULL;
/// @brief Maximum per-process signal tables tracked by the microkernel.
inline constexpr size_t kMaxSignalTables = 160U;
/// @brief Maximum queued user address spaces awaiting deferred frame reclamation.
inline constexpr size_t kMaxPendingDestroyPml4s = 128U;
/// @brief Maximum demand-paged Ring-3 stack growth window below kUserStackTop (2 MB).
inline constexpr uint64_t kMaxUserStackBytes = 2ULL * 1024ULL * 1024ULL;
/// @brief Maximum hardware `PCID` slots tracked per logical CPU.
inline constexpr size_t kTrackedPcidCount = 152U;
/// @brief Physical address of the `AP` real-mode bootstrap trampoline page.
inline constexpr uint64_t kApTrampolinePhys = 0x8000ULL;
/// @brief Physical address of the `AP` bootstrap mailbox inside the trampoline page.
inline constexpr uint64_t kApMailboxPhys = 0x8F00ULL;
/// @brief Number of locked counter increments executed per CPU in the `SMP` self-test.
inline constexpr uint64_t kSmpLockTestIterations = 1000ULL;
/// @brief Maximum argument or environment strings copied by `ExecImage`.
inline constexpr size_t kMaxExecArgs = 32U;
/// @brief Maximum byte length per `argv` or `envp` string copied by `ExecImage`.
inline constexpr size_t kMaxExecStrLen = 512U;

/// @brief Convert a numeric virtual address into a typed mutable pointer. @tparam T Target pointee type.
/// @param addr Canonical 64-bit virtual address. @return Typed pointer at `addr`. @satisfies VICTORIOS-SMP-001-13
template <typename T> inline T* addrToPtr(uint64_t addr) noexcept
{
    return __builtin_bit_cast(T*, static_cast<uintptr_t>(addr));
}
/// @brief Convert a numeric virtual address into a typed read-only pointer. @tparam T Target pointee type.
/// @param addr Canonical 64-bit virtual address. @return Typed const pointer at `addr`. @satisfies VICTORIOS-SMP-001-13
template <typename T> inline const T* addrToConstPtr(uint64_t addr) noexcept
{
    return __builtin_bit_cast(const T*, static_cast<uintptr_t>(addr));
}
/// @brief Convert any function pointer into its numeric 64-bit virtual address. @tparam Fn Function pointer type.
/// @param fn Function pointer to convert. @return 64-bit virtual address. @satisfies VICTORIOS-SMP-001-13
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates fn through volatile pointer
template <typename Fn> inline uint64_t funcToAddr(Fn fn) noexcept
{
    return static_cast<uint64_t>(__builtin_bit_cast(uintptr_t, fn));
}
/// @brief Interrupt-masking policy for `IrqSpinLock` using `x86_64` `RFLAGS.IF`. @satisfies VICTORIOS-SMP-001-13
struct X86IrqPolicy {
    /// @brief Save `RFLAGS` and disable maskable hardware interrupts. @return Saved `RFLAGS` register value.
    static uint64_t saveAndDisable() noexcept
    {
        uint64_t flags = 0ULL;
        asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
        return flags;
    }
    /// @brief Restore `IF` when it was set in `flags`. @param flags Previously saved `RFLAGS` register value.
    static void restore(uint64_t flags) noexcept
    {
        if ((flags & (1ULL << 9U)) != 0ULL) {
            asm volatile("sti" : : : "memory");
        }
    }
};

static_assert(victorios::smp::IrqStatePolicy<X86IrqPolicy>);
/// @brief Forward declaration of the global kernel state container.
struct KernelState;
/// @brief Forward declaration of the zero-initialised `.bss` buffer container.
struct KernelBssStorage;
/// @brief Return the single mutable `KernelState` instance owned by the microkernel.
/// @return Reference to the global `KernelState`.
KernelState& kernelState() noexcept;
/// @brief Return the single zero-initialised `.bss` buffer container owned by the microkernel.
/// @return Reference to the global `KernelBssStorage`.
KernelBssStorage& kernelBss() noexcept;
/// @brief Shared Communication Port 1 (COM1) serial console instance for early and fault logging.
inline const victorios::hal::SerialConsole<victorios::hal::X86PortIo> g_console {};
/// @brief Page-frame backend for PageTableMapper backed by PhysicalAllocator and Higher-Half Direct Map (HHDM).
/// @satisfies VICTORIOS-SMP-001-13
struct KernelPageBackend {
    /// @brief Target physical memory allocator instance (guaranteed non-null).
    victorios::types::NotNull<victorios::mm::PhysicalAllocator*> allocator;
    /// @brief Virtual base offset of the Higher-Half Direct Map.
    uint64_t hhdmOffset { 0ULL };
    /// @brief Number of contiguous 4 kB pages backing one `SharedIpcBuffer`.
    static constexpr size_t kIpcBufferPages = sizeof(victorios::ipc::SharedIpcBuffer) / victorios::mm::kPageSize4K;
    /// @brief Allocate and zero one 4 kB physical frame.
    /// @return Physical frame address, or zero on exhaustion.
    uint64_t allocateZeroedFrame() const noexcept;
    /// @brief Allocate one 4 kB physical frame without zeroing (for full-page overwrites).
    /// @return Physical frame address, or zero on exhaustion.
    uint64_t allocateRawFrame() const noexcept;
    /// @brief Allocate and zero contiguous 4 kB frames for one `SharedIpcBuffer`.
    /// @return Physical base address of the zeroed region, or zero on exhaustion.
    uint64_t allocateZeroedIpcBuffer() const noexcept;
    /// @brief Zero every 4 kB page backing a contiguous `SharedIpcBuffer` region.
    /// @param physBase 4 kB-aligned physical base address of the IPC buffer.
    void zeroizeIpcBuffer(uint64_t physBase) const noexcept;
    /// @brief Return one 4 kB physical frame to the PhysicalAllocator.
    /// @param phys Physical frame address to release.
    /// @return True when released cleanly, or false on error.
    bool freeFrame(uint64_t phys) const noexcept;
    /// @brief Convert a physical byte address to its HHDM virtual pointer.
    /// @param phys Physical byte address.
    /// @return HHDM virtual pointer.
    void* physToVirt(uint64_t phys) const noexcept
    {
        return addrToPtr<void>(phys + hhdmOffset);
    }

    /// @brief Increment the reference count of an allocated frame for Copy-on-Write (`CoW`) sharing.
    /// @param phys 4 kB-aligned physical frame address.
    /// @return True when reference counting increments cleanly.
    bool retainFrame(uint64_t phys) const noexcept;

    /// @brief Query the active reference count of a physical 4 kB frame.
    /// @param phys 4 kB-aligned physical frame address.
    /// @return Current reference count, or zero when unallocated.
    uint16_t frameRefCount(uint64_t phys) const noexcept;
};

static_assert(victorios::mm::CowPageFrameBackend<KernelPageBackend>);

/// @brief Return the global Higher-Half Direct Map (`HHDM`) virtual base offset.
/// @return HHDM base virtual address, or zero before initialisation.
uint64_t kernelHhdmOffset() noexcept;

/// @brief Read-only physical memory reader translating `ACPI` table addresses via `HHDM`. @satisfies
/// VICTORIOS-SMP-001-13
struct KernelPhysReader {
    /// @brief Convert a lower-4 GB physical address to a read-only `HHDM` pointer.
    /// @param phys Physical address to inspect.
    /// @return Read-only virtual pointer, or nullptr when zero or uninitialised.
    static const void* readPtr(uint64_t phys) noexcept
    {
        const uint64_t hhdm = kernelHhdmOffset();
        if ((phys == 0ULL) || (hhdm == 0ULL)) {
            return nullptr;
        }
        return addrToConstPtr<void>(phys + hhdm);
    }
};

static_assert(victorios::hal::PhysReadBackend<KernelPhysReader>);

/// @brief Scope-bound physical frame deleter returning frames to PhysicalAllocator. @satisfies VICTORIOS-SMP-001-13
struct KernelPmmFrameDeleter {
    /// @brief Target allocator that owns the frame pool.
    victorios::mm::PhysicalAllocator* allocator { nullptr };

    /// @brief Return `phys` to `allocator` when both are valid.
    /// @param phys 4 kB-aligned physical frame address.
    void operator()(uint64_t phys) const noexcept
    {
        if ((allocator != nullptr) && (phys != 0ULL)) {
            (void)allocator->freeFrame(phys);
        }
    }
};

/// @brief Heap page provider backed by PageTableMapper and KernelPageBackend. @satisfies VICTORIOS-SMP-001-14
struct KernelHeapProvider {
    /// @brief Active PageTableMapper instance (guaranteed non-null).
    victorios::types::NotNull<victorios::mm::PageTableMapper<KernelPageBackend>*> mapper;
    /// @brief Active KernelPageBackend instance (guaranteed non-null).
    victorios::types::NotNull<KernelPageBackend*> backend;
    /// @brief Physical address of the active Page Map Level 4 (PML4) root table.
    uint64_t pml4Phys { 0ULL };

    /// @brief Allocate a physical frame and map it at virtualAddress with writable non-executable flags.
    /// @param virtualAddress 4 kB-aligned heap virtual page address.
    /// @return True when the page maps cleanly, or false on allocation failure.
    bool mapHeapPage(uint64_t virtualAddress) const noexcept
    {
        if (pml4Phys == 0ULL) {
            return false;
        }
        const uint64_t phys = backend->allocateZeroedFrame();
        if (phys == 0ULL) {
            return false;
        }
        victorios::types::OwnedResource<uint64_t, KernelPmmFrameDeleter, 0ULL> ownedFrame(
            phys, KernelPmmFrameDeleter { backend->allocator.get() });
        if (!mapper->mapPage4K(
                pml4Phys, virtualAddress, phys, victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute)) {
            return false;
        }
        asm volatile("invlpg (%0)" : : "r"(virtualAddress) : "memory");
        (void)ownedFrame.release();
        return true;
    }

    /// @brief Unmap a heap page and release its backing frame during partial-expansion rollback.
    /// @param virtualAddress 4 kB-aligned heap virtual page address to roll back.
    void unmapHeapPage(uint64_t virtualAddress) const noexcept
    {
        if (pml4Phys == 0ULL) {
            return;
        }
        uint64_t phys  = 0ULL;
        uint64_t flags = 0ULL;
        if (mapper->translate(pml4Phys, virtualAddress, phys, flags) && mapper->unmapPage4K(pml4Phys, virtualAddress)) {
            asm volatile("invlpg (%0)" : : "r"(virtualAddress) : "memory");
            (void)backend->freeFrame(phys);
        }
    }
};

static_assert(victorios::mm::HeapPageProvider<KernelHeapProvider>);

/// @brief Encapsulated mutable state of the freestanding x86_64 microkernel. @satisfies VICTORIOS-SMP-001-14
struct KernelState {
    /// @brief Global interrupt-safe lock protecting process signal tables and slot arrays.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L1_ProcessTable, X86IrqPolicy> signalLock {};
    /// @brief Non-IRQ spinlock serialising `handleExecImage` scratch buffers with `IF=1`.
    victorios::smp::SpinLock<victorios::smp::LockLevel::L1_ProcessTable> execLock {};
    /// @brief Per-CPU non-IRQ locks guarding `sharedCapScratchFrames` while keeping `IF=1`.
    victorios::smp::SpinLock<victorios::smp::LockLevel::L1_ProcessTable>
        sharedScratchLocks[victorios::smp::kMaxSmpCpus] {};
    /// @brief Non-IRQ spinlock serialising `TLB` shootdown initiators across cores (`L2b`).
    victorios::smp::SpinLock<victorios::smp::LockLevel::L2b_TlbShootdown> tlbShootdownLock {};
    /// @brief Cache-line-aligned striped non-IRQ spinlocks protecting user address-space mutations (`IF=1`).
    alignas(64) victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace> vmLocks[kVmLockStripeCount] {};
    /// @brief Monotonic epoch incremented whenever a thread exits or a `PML4` queues for reclamation.
    alignas(64) uint64_t reclaimEpoch { 0ULL };
    /// @brief Latest reclamation epoch fully drained by `reclaimPendingAddressSpaces()`.
    uint64_t reclaimedEpoch { 0ULL };
    /// @brief Global interrupt-safe lock protecting IPC endpoints, shared regions, and futex state.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L3_EndpointAndFutex, X86IrqPolicy> ipcLock {};
    /// @brief Per-endpoint interrupt-safe `L3` locks reducing cross-core `IPC` contention.
    alignas(64) victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L3_EndpointAndFutex,
        X86IrqPolicy> endpointLocks[victorios::ipc::kMaxEndpoints] {};
    /// @brief Global interrupt-safe lock protecting `scheduler`.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L4_Scheduler, X86IrqPolicy> schedLock {};
    /// @brief Global interrupt-safe lock protecting shared `CNode` capability tables (`L5`).
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L5_KernelHeap, X86IrqPolicy> cnodeLock {};
    /// @brief Global interrupt-safe lock protecting software `EDAC` tracker state (`L5`).
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L5_KernelHeap, X86IrqPolicy> edacLock {};
    /// @brief Active software `EDAC` runtime configuration parsed from `/etc/edac.conf`.
    victorios::mm::EdacRuntimeConfig edacConfig {};
    /// @brief `SECDED`-protected Ring-0 integrity canary checked during periodic scrubs.
    victorios::mm::EccProtected<uint64_t> edacKernelCanary VICTORIOS_GUARDED_BY(edacLock) {};
    /// @brief Per-thread single-step windows tracking unsealed `strict_trap` pages.
    victorios::mm::EdacStepWindow edacStepWindows[victorios::sched::kMaxThreads] {};
    /// @brief Round-robin cursor into `KernelBssStorage::edacTracker` for background scrubbing.
    size_t edacScrubCursor VICTORIOS_GUARDED_BY(edacLock) { 0U };
    /// @brief True once `initEdacSubsystem()` has attached quarantine storage and loaded config.
    bool edacInitialized { false };
    /// @brief Global interrupt-safe lock protecting `(V, K, S)` redundancy group state (`L5`).
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L5_KernelHeap, X86IrqPolicy> redundancyLock {};
    /// @brief Active redundancy runtime configuration parsed from `/etc/redundancy.conf`.
    victorios::sys::RedundancyRuntimeConfig redundancyConfig {};
    /// @brief True once `initRedundancySubsystem()` has populated configured groups.
    bool redundancyInitialized { false };
    /// @brief Thread control block for the live Hot-Standby `drv.elf` replica.
    victorios::sched::ThreadControlBlock drvStandbyThread {};
    /// @brief Root capability table for the output-gated Hot-Standby `drv.elf` replica.
    victorios::ipc::CNode drvStandbyCNode {};
    /// @brief Endpoint ID serving live `drv.elf` requests after failover promotion.
    uint64_t drvLiveEpId { 0ULL };
    /// @brief Private closed-gate endpoint ID keeping Hot-Standby `drv.elf` quiescent.
    uint64_t drvStandbyEpId { 0ULL };
    /// @brief Driver boot module descriptor retained for bounded Hot-Standby respawn.
    const victorios::boot::BootModule* drvStandbyMod { nullptr };
    /// @brief Shared `vfs`-to-`drv` IPC buffer frame ID retained for Hot-Standby respawn.
    uint64_t drvVfsFrameId { 0ULL };
    /// @brief Read-only ramdisk frame ID retained for Hot-Standby respawn.
    uint64_t drvRamdiskFrameId { 0ULL };
    /// @brief Active-Standby `drv.elf` failover state machine (guarded by `redundancyLock`).
    victorios::sys::StandbyFailoverController drvFailover VICTORIOS_GUARDED_BY(redundancyLock) {};
    /// @brief Active-Standby `blk.elf` failover state machine (guarded by `redundancyLock`).
    victorios::sys::StandbyFailoverController blkFailover VICTORIOS_GUARDED_BY(redundancyLock) {};
    /// @brief Atomic mirror of `drvFailover.isActive()` for lockless observer checks.
    uint8_t drvStandbyActiveAtomic { 0U };
    /// @brief Atomic mirror of `drvFailover.isPromoted()` for lockless observer checks.
    uint8_t drvStandbyPromotedAtomic { 0U };
    /// @brief Atomic mirror of `drvFailover.activeSlot()` (`0` or `1`).
    uint8_t drvActiveSlotAtomic { 0U };
    /// @brief Atomic flag signalling pending `EDAC` `UE` cutover from Primary to Standby `drv.elf`.
    uint8_t drvFailoverPending { 0U };
    /// @brief Atomic flag requesting bounded Hot-Standby respawn after promotion.
    uint8_t drvRespawnPending { 0U };
    /// @brief Remaining sequential scrub faults for `LiveFaultInjectMode::DoubleScrub`.
    uint8_t drvDoubleScrubRemaining { 0U };
    /// @brief Armed live Primary `drv.elf` `EDAC` fault-injection mode from `etc/edac_fault_inject`.
    victorios::sys::LiveFaultInjectMode drvLiveFaultInjectMode { victorios::sys::LiveFaultInjectMode::None };
    /// @brief Pure proxy controller supervising live voted `net.elf` replicas (`group 4`).
    victorios::sys::VotedIpcProxy votedNetProxy VICTORIOS_GUARDED_BY(redundancyLock) {};
    /// @brief Front-door endpoint ID shared by `posix.elf` when calling voted `net.elf`.
    uint64_t votedNetFrontDoorEpId { 0ULL };
    /// @brief Caller-side `posix.elf` shared `IPC` buffer physical addresses per worker slot.
    uint64_t votedNetCallerBufPhys[victorios::ipc::kMaxServerWorkers] {};
    /// @brief Shared entropy seed replayed to every voted `net.elf` replica for determinism.
    uint8_t votedNetEntropySeed[victorios::sys::kEntropyKeyBytes] {};
    /// @brief Atomic flag indicating live multi-replica `net.elf` voting is active.
    uint8_t votedNetActiveAtomic { 0U };
    /// @brief Atomic CAS lock linearising state-machine replication rounds across cores.
    uint8_t votedNetRoundLock { 0U };
    /// @brief Atomic bitmask of dissenting voted `net.elf` slots awaiting teardown.
    uint8_t votedNetPendingQuarantineMask { 0U };
    /// @brief Atomic count of active voted `net.elf` replicas (`0`, `3`, or `4`).
    uint8_t votedNetReplicaCountAtomic { 0U };
    /// @brief Pure proxy controller supervising replicated `vfs.elf` (`group 3`).
    victorios::sys::VotedVfsProxy votedVfsProxy VICTORIOS_GUARDED_BY(redundancyLock) {};
    /// @brief Front-door endpoint ID shared by `posix.elf` when calling replicated `vfs.elf`.
    uint64_t votedVfsFrontDoorEpId { 0ULL };
    /// @brief Outbound proxy endpoint ID intercepting `vfs.elf -> drv.elf` calls.
    uint64_t votedVfsDrvProxyEpId { 0ULL };
    /// @brief Outbound proxy endpoint ID intercepting `vfs.elf -> blk.elf` calls.
    uint64_t votedVfsBlkProxyEpId { 0ULL };
    /// @brief Real downstream `drv.elf` endpoint object ID.
    uint64_t votedVfsRealDrvEpId { 0ULL };
    /// @brief Real downstream `blk.elf` endpoint object ID.
    uint64_t votedVfsRealBlkEpId { 0ULL };
    /// @brief Real `vfs -> drv` shared buffer physical address.
    uint64_t votedVfsRealDrvBufPhys { 0ULL };
    /// @brief Real `vfs -> blk` shared buffer physical address.
    uint64_t votedVfsRealBlkBufPhys { 0ULL };
    /// @brief Caller-side `posix.elf` shared `IPC` buffer physical addresses per worker slot.
    uint64_t votedVfsCallerBufPhys[victorios::ipc::kMaxServerWorkers] {};
    /// @brief Shared entropy seed replayed to every replicated `vfs.elf` slot.
    uint8_t votedVfsEntropySeed[victorios::sys::kEntropyKeyBytes] {};
    /// @brief Frozen `CLOCK_REALTIME` seconds sampled at the start of a voted VFS round.
    int64_t votedVfsRoundWallSec { 0LL };
    /// @brief Frozen `CLOCK_REALTIME` nanoseconds sampled at the start of a voted VFS round.
    int64_t votedVfsRoundWallNsec { 0LL };
    /// @brief Atomic flag indicating live replicated `vfs.elf` IPC is active.
    uint8_t votedVfsActiveAtomic { 0U };
    /// @brief Atomic count of active replicated `vfs.elf` slots (`0` or `2..4`).
    uint8_t votedVfsReplicaCountAtomic { 0U };
    /// @brief Atomic CAS lock linearising replicated `vfs.elf` rounds across cores.
    uint8_t votedVfsRoundLock { 0U };
    /// @brief Atomic CAS lock serialising startup mount outbound calls across replicas.
    uint8_t votedVfsOutboundLock { 0U };
    /// @brief Atomic flag indicating a voted `vfs.elf` front-door round is in progress.
    uint8_t votedVfsRoundActive { 0U };
    /// @brief Atomic flag selecting the round leader that hits real `drv.elf`/`blk.elf`.
    uint8_t votedVfsIsLeader { 0U };
    /// @brief Atomic flag indicating `VfsOp::Shutdown` fan-out is active.
    uint8_t votedVfsShutdownInProgress { 0U };
    /// @brief Atomic flag indicating wall-clock reads return the frozen round timestamp.
    uint8_t votedVfsWallClockFrozen { 0U };
    /// @brief Atomic bitmask of dissenting or faulted `vfs.elf` slots awaiting teardown.
    uint8_t votedVfsPendingQuarantineMask { 0U };
    /// @brief Physical `PML4` of the single `vfs.elf` replica currently executing inside a round.
    uint64_t votedVfsActiveSlotPml4 { 0ULL };
    /// @brief Global interrupt-safe lock protecting `PhysicalAllocator` mutations.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L6_PhysicalAllocator, X86IrqPolicy> pmmLock {};
    /// @brief Global interrupt-safe lock protecting `ioApic` and pending IRQ counters.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> ioApicLock {};
    /// @brief Global interrupt-safe lock protecting `entropyPool`.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> entropyLock {};
    /// @brief Global interrupt-safe lock protecting kernel `CLOCK_REALTIME` offsets.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> wallClockLock {};
    /// @brief Global interrupt-safe lock serialising `WriteDebug` console output across cores.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> consoleLock {};
    /// @brief Interrupt-safe spinlock used for the boot-time `SMP` contention self-test.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L4_Scheduler, X86IrqPolicy> smpTestLock {};

    /// @brief Global `HHDM` virtual base offset for physical `ACPI` table reads.
    uint64_t kernelHhdmOffset { 0ULL };
    /// @brief Active kernel root PML4 physical address.
    uint64_t kernelPml4Phys { 0ULL };
    /// @brief Active KernelPageBackend pointer available to syscallDispatch for frame mapping.
    KernelPageBackend* activePageBackend { nullptr };

    /// @brief Allocation flags tracking active slots inside spawnedThreads.
    bool spawnedSlotUsed[kMaxSpawnedUserThreads] {};
    /// @brief Pool of per-process POSIX signal action and timer tables.
    victorios::sys::ProcessSignalTable signalTables[kMaxSignalTables] {};
    /// @brief Per-process monotonic `VmMap` allocation cursors indexed by `signalTableIdx`.
    uint64_t processNextMmapAddr[kMaxSignalTables] {};
    /// @brief Per-process `RLIMIT_AS` value in bytes (`kRlimInfinity` when unlimited).
    uint64_t processRlimitAs[kMaxSignalTables] {};
    /// @brief Per-process Ring-0 hard ceiling for `RLIMIT_AS` in bytes.
    uint64_t processRlimitAsMax[kMaxSignalTables] {};
    /// @brief Per-process bytes currently mapped through `VmMap`/`VmMapShared`.
    uint64_t processMappedBytes[kMaxSignalTables] {};
    /// @brief Per-process `RLIMIT_MEMLOCK` value in bytes (`kRlimInfinity` when unlimited).
    uint64_t processRlimitMemlock[kMaxSignalTables] {};
    /// @brief Per-process Ring-0 hard ceiling for `RLIMIT_MEMLOCK` in bytes.
    uint64_t processRlimitMemlockMax[kMaxSignalTables] {};
    /// @brief Per-process `MCL_FUTURE` flag enforcing `RLIMIT_MEMLOCK` on future mappings.
    bool processMlockFuture[kMaxSignalTables] {};
    /// @brief Allocation flags tracking active entries in signalTables.
    bool signalTableUsed[kMaxSignalTables] {};
    /// @brief Read-only view of the preloaded `ramdisk.tar` boot module for fast kernel `execve`.
    victorios::types::Span<const uint8_t> ramdiskTarSpan {};
    /// @brief Deferred user PML4 physical addresses queued for reclamation after CR3 switch.
    uint64_t pendingDestroyPml4s[kMaxPendingDestroyPml4s] {};

    /// @brief Pool of Thread Control Blocks for Ring-3 threads created via ForkProcess.
    victorios::sched::ThreadControlBlock forkThreads[kMaxForkThreads] {};
    /// @brief Allocation flags tracking active slots inside forkThreads.
    bool forkSlotUsed[kMaxForkThreads] {};

    /// @brief Physical addresses of shared client-to-POSIX 4 kB IPC buffers.
    uint64_t clientPoolFrames[kMaxClientPoolSlots] {};
    /// @brief Registered ObjectTable frame identifiers matching clientPoolFrames.
    uint64_t clientPoolFrameIds[kMaxClientPoolSlots] {};
    /// @brief Kernel ownership flags tracking allocated entries in `clientPoolFrames`.
    bool clientSlotInUse[kMaxClientPoolSlots] VICTORIOS_GUARDED_BY(signalLock) {};

    /// @brief Saved ObjectTable endpoint identifier for the active POSIX server.
    uint64_t posixEpIdGlobal { 0ULL };
    /// @brief Monotonic counter ordering threads that block on a futex.
    uint64_t futexSeqCounter VICTORIOS_GUARDED_BY(ipcLock) { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `e1000` `MMIO` aperture.
    uint64_t nicMmioFrameId { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `e1000` `DMA` buffer pool.
    uint64_t nicDmaFrameId { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `AHCI` `MMIO` aperture.
    uint64_t blkMmioFrameId { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `AHCI` `DMA` buffer pool.
    uint64_t blkDmaFrameId { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `UEFI` `GOP` linear framebuffer `MMIO` aperture.
    /// @satisfies VICTORIOS-VTY-002-02
    uint64_t fbMmioFrameId { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the read-only 4 kB framebuffer metadata page.
    /// @satisfies VICTORIOS-VTY-002-02
    uint64_t fbInfoFrameId { 0ULL };
    /// @brief Pointer to the active `ExecImage` staging buffer (`HHDM` dynamic or `.bss` fallback).
    uint8_t* execStagingPtr { nullptr };
    /// @brief Byte capacity of `execStagingPtr`, at least `kFallbackExecImageBytes`.
    uint64_t execStagingCap { 0ULL };

    /// @brief Global Intel VT-d `IOMMU` controller instances for all discovered `DRHD` units.
    victorios::hal::IommuVtd<victorios::hal::VolatileMmio> iommus[victorios::hal::kMaxDmarUnits] {};
    /// @brief Number of initialised Intel VT-d `DRHD` units in `iommus`.
    size_t iommuCount { 0U };
    /// @brief True after Intel VT-d `DMA` translation is active without faults.
    bool iommuReady { false };
    /// @brief Physical base address of the active Intel VT-d root table.
    uint64_t iommuRootPhys { 0ULL };

    /// @brief Per-CPU Task State Segments (`TSS`) loaded during boot and `AP` bring-up.
    alignas(16) victorios::arch::x86_64::Tss64 cpuTss[victorios::smp::kMaxSmpCpus] {};
    /// @brief Per-CPU Global Descriptor Tables (`GDT`) loaded during boot and `AP` bring-up.
    alignas(16) victorios::arch::x86_64::GdtTable cpuGdt[victorios::smp::kMaxSmpCpus] {};
    /// @brief Kernel 256-entry Interrupt Descriptor Table (IDT) loaded during boot.
    alignas(16) victorios::arch::x86_64::IdtTable idt {};
    /// @brief Per-CPU `GS` scratch structures referenced by Swap GS Base (`SWAPGS`).
    alignas(16) victorios::abi::PerCpuData perCpu[victorios::smp::kMaxSmpCpus] {};

    /// @brief Shared permanently-retained zero page mapped `CoW` for pure-zero `.bss` pages.
    uint64_t zeroPagePhys { 0ULL };
    /// @brief Shared permanently-retained read-only `vDSO` clock page physical address.
    uint64_t vdsoPagePhys { 0ULL };

    /// @brief Dedicated idle Thread Control Blocks for Application Processors (`AP`).
    victorios::sched::ThreadControlBlock apIdleThreads[victorios::smp::kMaxSmpCpus] {};
    /// @brief Outgoing thread awaiting `onCpu` release after `switchContext()` on each CPU.
    alignas(64) victorios::sched::ThreadControlBlock* cpuPendingRelease[victorios::smp::kMaxSmpCpus] {};
    /// @brief Non-zero while `AP` cores actively schedule Ring-3 user threads.
    volatile uint32_t apSchedulingEnabled { 0U };
    /// @brief Per-CPU flag set while an `AP` core waits halted in its idle loop.
    alignas(64) volatile uint8_t apCpuIdle[victorios::smp::kMaxSmpCpus] {};
    /// @brief Round-robin cursor assigning initial `affinityCpu` for forked/spawned user threads.
    volatile uint32_t nextUserCpuRr { 1U };
    /// @brief Count of context switches into Ring-3 user threads executed on `AP` cores.
    volatile uint64_t apUserSwitches { 0ULL };

    /// @brief Mapping from hardware `LAPIC` ID to logical CPU index.
    uint8_t lapicToCpuId[256] {};
    /// @brief Hardware `LAPIC` ID stored per logical CPU index.
    uint8_t cpuLapicIds[victorios::smp::kMaxSmpCpus] {};
    /// @brief Atomic online flags indexed by logical CPU identifier.
    volatile uint8_t cpuOnline[victorios::smp::kMaxSmpCpus] {};
    /// @brief Per-CPU count of received reschedule inter-processor interrupts (`IPI`).
    volatile uint64_t cpuRescheduleIpiCount[victorios::smp::kMaxSmpCpus] {};
    /// @brief Number of logical CPUs currently online.
    volatile uint32_t onlineCpuCount { 0U };
    /// @brief Number of enabled CPUs reported by `ACPI` `MADT`.
    uint32_t configuredCpuCount { 1U };
    /// @brief Global synchronous `TLB` shootdown coordination state.
    victorios::smp::TlbShootdownState tlbShootdown {};

    /// @brief Last loaded `CR3` physical root per logical CPU for shootdown filtering.
    alignas(64) uint64_t cpuActiveCr3[victorios::smp::kMaxSmpCpus] {};
    /// @brief Last written `IA32_FS_BASE` value per logical CPU.
    alignas(64) uint64_t cpuActiveFsBase[victorios::smp::kMaxSmpCpus] {};
    /// @brief Valid flags indicating `cpuActiveFsBase` matches hardware `IA32_FS_BASE`.
    alignas(64) bool cpuActiveFsBaseValid[victorios::smp::kMaxSmpCpus] {};
    /// @brief True when `CPUID` advertises `PCID` and `CR4.PCIDE` is enabled.
    bool hasPcid { false };
    /// @brief Per-CPU cached physical PML4 associated with each tracked `PCID` slot.
    alignas(64) uint64_t cpuPcidCr3[victorios::smp::kMaxSmpCpus][kTrackedPcidCount] {};
    /// @brief Per-CPU thread currently owning hardware `FPU`/`SSE` register state.
    alignas(64) victorios::sched::ThreadControlBlock* cpuFpuOwner[victorios::smp::kMaxSmpCpus] {};

    /// @brief Global kernel entropy pool backing `SyscallNumber::GetEntropy`.
    victorios::sys::EntropyPool entropyPool VICTORIOS_GUARDED_BY(entropyLock) {};
    /// @brief Non-zero when `CPUID` reports `RDRAND` instruction support.
    bool hasRdrand { false };
    /// @brief Non-zero when `CPUID` reports `RDSEED` instruction support.
    bool hasRdseed { false };
    /// @brief Global lock-free timestamp jitter accumulator mixed by hardware interrupts.
    uint64_t irqJitterAccum { 0ULL };
    /// @brief Monotonic count of interrupt jitter samples folded into `irqJitterAccum`.
    uint64_t irqJitterCount { 0ULL };
    /// @brief Flag signalling online `AP` cores to execute the `SMP` spinlock self-test.
    volatile uint32_t smpLockTestActive { 0U };
    /// @brief Count of CPUs that completed the `SMP` spinlock contention self-test.
    volatile uint32_t smpLockTestFinishedCpus { 0U };
    /// @brief Shared counter incremented under `smpTestLock` during the `SMP` self-test.
    volatile uint64_t smpTestSharedCounter VICTORIOS_GUARDED_BY(smpTestLock) { 0ULL };

    /// @brief Active global round-robin thread scheduler.
    victorios::sched::Scheduler scheduler {};
    /// @brief Per-CPU active scratch frame-pointer buffers (pool-backed or static fallback).
    uint64_t* sharedScratchPtrs[victorios::smp::kMaxSmpCpus] {};
    /// @brief Thread Control Block (TCB) for the bootstrap thread.
    victorios::sched::ThreadControlBlock bootstrapThread {};
    /// @brief Thread Control Block for preemptive worker thread A.
    victorios::sched::ThreadControlBlock workerAThread {};
    /// @brief Thread Control Block for preemptive worker thread B.
    victorios::sched::ThreadControlBlock workerBThread {};
    /// @brief Thread Control Block for the Ring-3 smoke test thread.
    victorios::sched::ThreadControlBlock userThread {};
    /// @brief Global registry of kernel Endpoint and shared MemoryFrame objects.
    victorios::ipc::ObjectTable objectTable {};
    /// @brief Global registry of capability-backed shared physical frame arrays.
    victorios::mm::SharedRegionTable<> sharedRegions {};

    /// @brief Root capability table owned by init.elf.
    victorios::ipc::CNode initCNode {};
    /// @brief Root capability table owned by client.elf.
    victorios::ipc::CNode clientCNode {};
    /// @brief Root capability tables owned by drv, blk, vfs, net, posix, and m5client.
    victorios::ipc::CNode m5CNodes[6] {};
    /// @brief Root capability tables owned by Milestone 6 (`M6`) server and client threads.
    victorios::ipc::CNode m6CNodes[7] {};
    /// @brief Thread Control Block for the Ring-3 init server thread.
    victorios::sched::ThreadControlBlock initThread {};
    /// @brief Thread Control Block for the Ring-3 client thread.
    victorios::sched::ThreadControlBlock clientThread {};
    /// @brief Thread Control Blocks for drv, blk, vfs, net, posix, and m5client.
    victorios::sched::ThreadControlBlock m5Threads[6] {};
    /// @brief Dedicated Thread Control Blocks for one `M6` pass.
    victorios::sched::ThreadControlBlock m6Threads[7] {};
    /// @brief Pool of Thread Control Blocks for Ring-3 threads created via ProcSpawn.
    victorios::sched::ThreadControlBlock spawnedThreads[kMaxSpawnedUserThreads] {};
    /// @brief Number of threads allocated from spawnedThreads.
    size_t spawnedThreadCount { 0U };
    /// @brief Next monotonic thread identifier assigned by ProcSpawn.
    uint64_t nextUserTid { 100ULL };
    /// @brief Active Local Advanced Programmable Interrupt Controller (`LAPIC`) driver instance.
    victorios::hal::LocalApic<victorios::hal::VolatileMmio> lapic {};
    /// @brief Active IOAPIC router spanning discovered controllers.
    victorios::hal::IoApicRouter<victorios::hal::VolatileMmio> ioApic {};
    /// @brief True once `ioApic` has mapped and initialised hardware redirection pins.
    bool ioApicReady { false };
    /// @brief Assigned Global System Interrupt (`GSI`) number for the `e1000` `NIC`.
    uint32_t nicIrqGsi { UINT32_MAX };
    /// @brief Bitmask of `IRQ` indices (`32..62`) delivered via standard `PCI` `MSI`.
    uint64_t msiAllocatedMask { 0ULL };
    /// @brief Count of discovered supported `NIC` ports (`0..4`).
    uint8_t discoveredNicCount { 0U };
    /// @brief Selected active `NIC` port index (`0..3`).
    uint8_t activeNicPortIndex { 0U };
    /// @brief Cumulative hardware-forwarded corrected `ECC` error count from `drv.elf`.
    uint64_t hwEdacForwardedCe { 0ULL };
    /// @brief Unconsumed hardware interrupt counts indexed by `GSI`.
    volatile uint64_t irqPendingCount[victorios::arch::x86_64::kMaxIoApicIrqs] {};
    /// @brief Total hardware interrupts observed per `GSI`.
    volatile uint64_t irqTotalCount[victorios::arch::x86_64::kMaxIoApicIrqs] {};
    /// @brief Count of Copy-on-Write (`CoW`) page faults resolved since boot.
    volatile uint64_t cowFaultCount { 0ULL };
    /// @brief Count of process clones performed using `cloneUserSpaceCow()`.
    volatile uint64_t cowForkCount { 0ULL };
    /// @brief Count of int3 breakpoint exceptions caught by the IDT handler.
    volatile uint64_t breakpointCount { 0ULL };
    /// @brief Count of periodic LAPIC timer interrupts handled on vector 32.
    volatile uint64_t timerTicks { 0ULL };
    /// @brief Whole-second offset added to monotonic ticks to form kernel `CLOCK_REALTIME`.
    int64_t realtimeSecOffset VICTORIOS_GUARDED_BY(wallClockLock) { 1700000000LL };
    /// @brief Sub-second nanosecond offset (`0..999999999`) for `CLOCK_REALTIME`.
    int64_t realtimeNsecOffset VICTORIOS_GUARDED_BY(wallClockLock) { 0LL };
    /// @brief Flag enabling preemptive scheduler context switches on timer ticks.
    volatile bool preemptEnabled { false };
    /// @brief Iteration counter incremented by worker thread A.
    volatile uint64_t workerACount { 0ULL };
    /// @brief Iteration counter incremented by worker thread B.
    volatile uint64_t workerBCount { 0ULL };
    /// @brief Flag enabling canonical line editing inside interactive QEMU sessions.
    bool interactiveConsole { false };
    /// @brief Line buffer holding edited serial input bytes before delivery.
    char consoleLineBuf[256] {};
    /// @brief Total valid byte count buffered in `consoleLineBuf`.
    size_t consoleLineLen { 0U };
    /// @brief Next unread byte offset inside `consoleLineBuf`.
    size_t consoleLinePos { 0U };
    /// @brief Flag indicating a complete line is ready for `ReadConsole`.
    bool consoleLineReady { false };
    /// @brief Flag disabling canonical line editing and echo for raw terminal tools.
    bool consoleRawMode { false };
    /// @brief Small raw-mode input buffer filled during console readiness polls.
    char consoleRawBuf[32] {};
    /// @brief Total buffered byte count inside `consoleRawBuf`.
    size_t consoleRawCount { 0U };
    /// @brief Next unread offset inside `consoleRawBuf`.
    size_t consoleRawPos { 0U };
    /// @brief Flag set when the Ring-3 smoke test thread invokes kSysExit.
    volatile bool userExited { false };
    /// @brief Exit status passed by the Ring-3 smoke test thread to kSysExit.
    volatile int64_t userExitCode { -1LL };
};
/// @brief Select the `L2` address-space spinlock stripe owning `pml4Phys`. @param pml4Phys Root `PML4`. @return Lock.
/// @satisfies VICTORIOS-SMP-001-14
inline victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace>& vmLockForPml4(uint64_t pml4Phys) noexcept
{
    return kernelState().vmLocks[(pml4Phys >> 12U) & (kVmLockStripeCount - 1U)];
}
/// @brief Query the logical CPU identifier for the executing core through `%gs:16`. @return CPU index. @satisfies
/// VICTORIOS-SMP-001-14
inline uint32_t currentCpuId() noexcept
{
    if (__atomic_load_n(&kernelState().onlineCpuCount, __ATOMIC_ACQUIRE) <= 1U) {
        return 0U;
    }
    uint64_t id = 0ULL;
    asm volatile("mov %%gs:16, %0" : "=r"(id));
    return id < victorios::smp::kMaxSmpCpus ? static_cast<uint32_t>(id) : 0U;
}
/// @brief Write a null-terminated kernel log string to `COM1` under `consoleLock`. @param text Log string.
/// @satisfies VICTORIOS-SMP-001-14
inline void writeKernelConsole(const char* text) noexcept
{
    victorios::smp::ScopedLockGuard conGuard(kernelState().consoleLock);
    g_console.writeString(text);
}
} // namespace victorios::kernel
