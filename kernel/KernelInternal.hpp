#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/arch/x86_64/Descriptors.hpp"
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
#include "victorios/sys/SignalState.hpp"
#include "victorios/sys/SignalSyscallOps.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Forward declaration of the freestanding kernel `memset` helper.
extern "C" void* memset(void* dst, int value, size_t count);

/// @brief Load the Global Descriptor Table (GDT) and Task State Segment (TSS) selector.
/// @param gdtr Pointer to a packed GdtDescriptor structure.
/// @param tssSelector 16-bit TSS segment selector inside the GDT.
extern "C" void loadGdtAndTss(const void* gdtr, uint16_t tssSelector);

/// @brief Load the Interrupt Descriptor Table (IDT) register.
/// @param idtr Pointer to a packed IdtDescriptor structure.
extern "C" void loadIdt(const void* idtr);

/// @brief Save callee-saved registers on oldRsp and switch execution to newRsp.
/// @param oldRsp Output pointer receiving the outgoing stack pointer.
/// @param newRsp Incoming thread stack pointer.
extern "C" void switchContext(uint64_t* oldRsp, uint64_t newRsp);

/// @brief Initial Ring-0 thread trampoline exported by ContextSwitch.S.
extern "C" void kernelThreadTrampoline();

/// @brief Drop CPU privilege level from Ring 0 to Ring 3 via iretq.
/// @param userRip Canonical lower-half instruction pointer.
/// @param userRsp Canonical lower-half stack pointer.
/// @param userFsBase Canonical lower-half `IA32_FS_BASE` register value.
extern "C" [[noreturn]] void enterUserspace(uint64_t userRip, uint64_t userRsp, uint64_t userFsBase);

/// @brief Unmapped 4 kB guard page placed directly below the bootstrap kernel stack in `Start.S`.
extern "C" const uint8_t kernel_stack_guard[];

/// @brief Fast x86_64 syscall entry stub exported by Syscall.S.
extern "C" void syscallEntry();

/// @brief Restore saved child `SyscallFrame` and return 0 to Ring 3 via `sysretq`.
/// @param forkFrameAddr Kernel stack address holding the child `SyscallFrame`.
extern "C" [[noreturn]] void forkReturnSysret(uint64_t forkFrameAddr);

/// @brief Restore all Ring-3 registers via `iretq` when returning from a signal handler.
/// @param interruptFramePtr Kernel stack address holding the prepared `InterruptFrame`.
extern "C" [[noreturn]] void sigReturnIretq(uint64_t interruptFramePtr);

/// @brief Copy bytes across the Ring-0/Ring-3 boundary with `#PF` fixup and optional `SMAP`.
/// @param dst Destination virtual pointer.
/// @param src Source virtual pointer.
/// @param len Byte count to copy.
/// @param useSmap Non-zero when `CR4.SMAP` requires `stac`/`clac` bracketing.
/// @return Non-zero on full copy, or zero when a page fault occurs.
extern "C" uint64_t userCopyBytesAsm(void* dst, const void* src, size_t len, uint64_t useSmap);

/// @brief Load one 32-bit word from Ring 3 with `#PF` fixup and optional `SMAP`.
/// @param userPtr Canonical Ring-3 pointer to read.
/// @param outVal Kernel destination pointer receiving the loaded 32-bit word.
/// @param useSmap Non-zero when `CR4.SMAP` requires `stac`/`clac` bracketing.
/// @return Non-zero on success, or zero when a page fault occurs.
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
/// @param cpuId Logical CPU index assigned to this Application Processor.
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

/// @brief Maximum concurrently allocated Ring-3 forked child threads.
inline constexpr size_t kMaxForkThreads = 128U;

/// @brief Maximum page count accepted by `VmMapShared` frame arrays (1 MB).
inline constexpr uint64_t kMaxSharedMapPages = 256ULL;

/// @brief Maximum dynamic Ring-3 child threads creatable via SyscallNumber::ProcSpawn.
inline constexpr size_t kMaxSpawnedUserThreads = 192U;

/// @brief Maximum per-process signal tables tracked by the microkernel.
inline constexpr size_t kMaxSignalTables = 144U;

/// @brief Maximum queued user address spaces awaiting deferred frame reclamation.
inline constexpr size_t kMaxPendingDestroyPml4s = 128U;

/// @brief Maximum demand-paged Ring-3 stack growth window below kUserStackTop (2 MB).
inline constexpr uint64_t kMaxUserStackBytes = 2ULL * 1024ULL * 1024ULL;

/// @brief Maximum hardware `PCID` slots tracked per logical CPU.
inline constexpr size_t kTrackedPcidCount = 136U;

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

/// @brief Convert a numeric virtual address into a typed mutable pointer.
/// @tparam T Target pointee type.
/// @param addr Canonical 64-bit virtual address.
/// @return Typed pointer at `addr`.
template <typename T> inline T* addrToPtr(uint64_t addr) noexcept
{
    return __builtin_bit_cast(T*, static_cast<uintptr_t>(addr));
}

/// @brief Convert a numeric virtual address into a typed read-only pointer.
/// @tparam T Target pointee type.
/// @param addr Canonical 64-bit virtual address.
/// @return Typed const pointer at `addr`.
template <typename T> inline const T* addrToConstPtr(uint64_t addr) noexcept
{
    return __builtin_bit_cast(const T*, static_cast<uintptr_t>(addr));
}

/// @brief Convert any object pointer into its numeric 64-bit virtual address.
/// @param ptr Pointer to convert.
/// @return 64-bit virtual address.
inline uint64_t ptrToAddr(const void* ptr) noexcept
{
    return static_cast<uint64_t>(__builtin_bit_cast(uintptr_t, ptr));
}

/// @brief Convert any function pointer into its numeric 64-bit virtual address.
/// @tparam Fn Function pointer type.
/// @param fn Function pointer to convert.
/// @return 64-bit virtual address.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates fn through volatile pointer
template <typename Fn> inline uint64_t funcToAddr(Fn fn) noexcept
{
    return static_cast<uint64_t>(__builtin_bit_cast(uintptr_t, fn));
}

/// @brief Interrupt-masking policy for `IrqSpinLock` using `x86_64` `RFLAGS.IF`.
struct X86IrqPolicy {
    /// @brief Save `RFLAGS` and disable maskable hardware interrupts.
    /// @return Saved `RFLAGS` register value.
    static uint64_t saveAndDisable() noexcept
    {
        uint64_t flags = 0ULL;
        asm volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
        return flags;
    }

    /// @brief Restore `IF` when it was set in `flags`.
    /// @param flags Previously saved `RFLAGS` register value.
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
inline const victorios::hal::SerialConsole<victorios::hal::X86PortIo> g_console { };

/// @brief Page-frame backend for PageTableMapper backed by PhysicalAllocator and Higher-Half Direct Map (HHDM).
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

/// @brief Read-only physical memory reader translating `ACPI` table addresses via `HHDM`.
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

/// @brief Scope-bound physical frame deleter returning frames to PhysicalAllocator.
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

/// @brief Heap page provider backed by PageTableMapper and KernelPageBackend.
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
};

static_assert(victorios::mm::HeapPageProvider<KernelHeapProvider>);

/// @brief Page-aligned kernel or `IST` stack preceded by a 4 kB unmapped guard page.
/// @tparam UsableBytes Byte size of the usable stack region above the guard page.
template <size_t UsableBytes> struct alignas(4096) GuardedStack {
    /// @brief Guard page unmapped during early boot to trap stack overflows.
    uint8_t guard[4096] { };
    /// @brief Usable downward-growing stack storage.
    uint8_t stack[UsableBytes] { };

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

/// @brief Zero-initialised large kernel buffers stored in `.bss` to keep `kernel.elf` compact.
struct KernelBssStorage {
    /// @brief Static 64 kB physical frame bitmap fallback covering up to 2 GB of physical memory.
    alignas(16) uint8_t pmmBitmap[65536] { };
    /// @brief Static 16-bit per-frame reference count fallback covering up to 512 MB of shared `CoW` memory.
    alignas(16) uint16_t pmmRefCounts[131072] { };

    /// @brief Guarded 16 kB Ring-0 kernel stack for bootstrap thread exception entry.
    GuardedStack<16384> bootstrapRsp0Stack { };
    /// @brief Guarded 16 kB kernel stack for preemptive worker thread A.
    GuardedStack<16384> workerAStack { };
    /// @brief Guarded 16 kB kernel stack for preemptive worker thread B.
    GuardedStack<16384> workerBStack { };
    /// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 smoke test thread.
    GuardedStack<16384> userKernelStack { };
    /// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 init server thread.
    GuardedStack<16384> initKernelStack { };
    /// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 client thread.
    GuardedStack<16384> clientKernelStack { };
    /// @brief Guarded 16 kB Ring-0 kernel stacks for the six Milestone 5 (M5) Ring-3 threads.
    GuardedStack<16384> m5KernelStacks[6] { };
    /// @brief Guarded 32 kB Ring-0 kernel stacks for one Milestone 6 (`M6`) pass.
    GuardedStack<32768> m6KernelStacks[7] { };
    /// @brief Guarded 16 kB Ring-0 kernel stacks for dynamic ProcSpawn threads.
    GuardedStack<16384> spawnedKernelStacks[kMaxSpawnedUserThreads] { };
    /// @brief Guarded 32 kB Ring-0 kernel stacks for forked Ring-3 child threads.
    GuardedStack<32768> forkKernelStacks[kMaxForkThreads] { };
    /// @brief Guarded 16 kB Ring-0 kernel stacks for Application Processor (`AP`) idle loops.
    GuardedStack<16384> apKernelStacks[victorios::smp::kMaxSmpCpus] { };
    /// @brief Guarded per-CPU Interrupt Stack Table 1 stacks for double-fault (`#DF`) isolation.
    GuardedStack<4096> cpuIst1Stacks[victorios::smp::kMaxSmpCpus] { };
    /// @brief Guarded per-CPU Interrupt Stack Table 2 stacks for Non-Maskable Interrupt (`#NMI`).
    GuardedStack<4096> cpuIst2Stacks[victorios::smp::kMaxSmpCpus] { };
    /// @brief Guarded per-CPU Interrupt Stack Table 3 stacks for Machine Check (`#MC`) isolation.
    GuardedStack<4096> cpuIst3Stacks[victorios::smp::kMaxSmpCpus] { };
    /// @brief Guarded per-CPU Interrupt Stack Table 4 stacks for debug trap (`#DB`) isolation.
    GuardedStack<4096> cpuIst4Stacks[victorios::smp::kMaxSmpCpus] { };

    /// @brief Per-CPU off-stack frame buffers for `VmCreateSharedCap` and `VmMapShared`.
    uint64_t sharedCapScratchFrames[victorios::smp::kMaxSmpCpus][victorios::mm::kMaxSharedRegionPages] { };
    /// @brief Root capability tables assigned to forked Ring-3 child threads.
    victorios::ipc::CNode forkCNodes[kMaxForkThreads] { };
    /// @brief Ring-0 scratch buffer holding the copied `ExecImage` payload.
    alignas(16) uint8_t execElfBuf[victorios::abi::kMaxExecImageBytes] { };
    /// @brief Shared cache of immutable read-only frames for ramdisk `ET_DYN` `ELF64` binaries.
    victorios::mm::ElfRoPageCache ramdiskElfRoCache { };
};

/// @brief Encapsulated mutable state of the freestanding x86_64 microkernel.
struct KernelState {
    /// @brief Global interrupt-safe lock protecting process signal tables and slot arrays.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L1_ProcessTable, X86IrqPolicy> signalLock { };
    /// @brief Non-IRQ spinlock serialising `handleExecImage` scratch buffers with `IF=1`.
    victorios::smp::SpinLock<victorios::smp::LockLevel::L1_ProcessTable> execLock { };
    /// @brief Non-IRQ spinlock serialising `TLB` shootdown initiators across cores.
    victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace> tlbShootdownLock { };
    /// @brief Cache-line-aligned striped non-IRQ spinlocks protecting user address-space mutations (`IF=1`).
    alignas(64) victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace> vmLocks[kVmLockStripeCount] { };
    /// @brief Monotonic epoch incremented whenever a thread exits or a `PML4` queues for reclamation.
    alignas(64) uint64_t reclaimEpoch { 0ULL };
    /// @brief Latest reclamation epoch fully drained by `reclaimPendingAddressSpaces()`.
    uint64_t reclaimedEpoch { 0ULL };
    /// @brief Global interrupt-safe lock protecting IPC endpoints, shared regions, and futex state.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L3_EndpointAndFutex, X86IrqPolicy> ipcLock { };
    /// @brief Per-endpoint interrupt-safe `L3` locks reducing cross-core `IPC` contention.
    alignas(64) victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L3_EndpointAndFutex,
        X86IrqPolicy> endpointLocks[victorios::ipc::kMaxEndpoints] { };
    /// @brief Global interrupt-safe lock protecting `scheduler`.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L4_Scheduler, X86IrqPolicy> schedLock { };
    /// @brief Global interrupt-safe lock protecting `PhysicalAllocator` mutations.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L6_PhysicalAllocator, X86IrqPolicy> pmmLock { };
    /// @brief Global interrupt-safe lock protecting `ioApic` and pending IRQ counters.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> ioApicLock { };
    /// @brief Global interrupt-safe lock protecting `entropyPool`.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> entropyLock { };
    /// @brief Global interrupt-safe lock protecting kernel `CLOCK_REALTIME` offsets.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> wallClockLock { };
    /// @brief Global interrupt-safe lock serialising `WriteDebug` console output across cores.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> consoleLock { };
    /// @brief Interrupt-safe spinlock used for the boot-time `SMP` contention self-test.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L4_Scheduler, X86IrqPolicy> smpTestLock { };

    /// @brief Global `HHDM` virtual base offset for physical `ACPI` table reads.
    uint64_t kernelHhdmOffset { 0ULL };
    /// @brief Active kernel root PML4 physical address.
    uint64_t kernelPml4Phys { 0ULL };
    /// @brief Active KernelPageBackend pointer available to syscallDispatch for frame mapping.
    KernelPageBackend* activePageBackend { nullptr };

    /// @brief Allocation flags tracking active slots inside spawnedThreads.
    bool spawnedSlotUsed[kMaxSpawnedUserThreads] { };
    /// @brief Pool of per-process POSIX signal action and timer tables.
    victorios::sys::ProcessSignalTable signalTables[kMaxSignalTables] { };
    /// @brief Per-process monotonic `VmMap` allocation cursors indexed by `signalTableIdx`.
    uint64_t processNextMmapAddr[kMaxSignalTables] { };
    /// @brief Per-process `RLIMIT_AS` value in bytes (`kRlimInfinity` when unlimited).
    uint64_t processRlimitAs[kMaxSignalTables] { };
    /// @brief Per-process Ring-0 hard ceiling for `RLIMIT_AS` in bytes.
    uint64_t processRlimitAsMax[kMaxSignalTables] { };
    /// @brief Per-process bytes currently mapped through `VmMap`/`VmMapShared`.
    uint64_t processMappedBytes[kMaxSignalTables] { };
    /// @brief Per-process `RLIMIT_MEMLOCK` value in bytes (`kRlimInfinity` when unlimited).
    uint64_t processRlimitMemlock[kMaxSignalTables] { };
    /// @brief Per-process Ring-0 hard ceiling for `RLIMIT_MEMLOCK` in bytes.
    uint64_t processRlimitMemlockMax[kMaxSignalTables] { };
    /// @brief Per-process `MCL_FUTURE` flag enforcing `RLIMIT_MEMLOCK` on future mappings.
    bool processMlockFuture[kMaxSignalTables] { };
    /// @brief Allocation flags tracking active entries in signalTables.
    bool signalTableUsed[kMaxSignalTables] { };
    /// @brief Read-only view of the preloaded `ramdisk.tar` boot module for fast kernel `execve`.
    victorios::types::Span<const uint8_t> ramdiskTarSpan { };
    /// @brief Deferred user PML4 physical addresses queued for reclamation after CR3 switch.
    uint64_t pendingDestroyPml4s[kMaxPendingDestroyPml4s] { };

    /// @brief Pool of Thread Control Blocks for Ring-3 threads created via ForkProcess.
    victorios::sched::ThreadControlBlock forkThreads[kMaxForkThreads] { };
    /// @brief Allocation flags tracking active slots inside forkThreads.
    bool forkSlotUsed[kMaxForkThreads] { };

    /// @brief Physical addresses of shared client-to-POSIX 4 kB IPC buffers.
    uint64_t clientPoolFrames[kMaxClientPoolSlots] { };
    /// @brief Registered ObjectTable frame identifiers matching clientPoolFrames.
    uint64_t clientPoolFrameIds[kMaxClientPoolSlots] { };
    /// @brief Kernel ownership flags tracking allocated entries in `clientPoolFrames`.
    bool clientSlotInUse[kMaxClientPoolSlots] { };

    /// @brief Saved ObjectTable endpoint identifier for the active POSIX server.
    uint64_t posixEpIdGlobal { 0ULL };
    /// @brief Monotonic counter ordering threads that block on a futex.
    uint64_t futexSeqCounter { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `e1000` `MMIO` aperture.
    uint64_t nicMmioFrameId { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `e1000` `DMA` buffer pool.
    uint64_t nicDmaFrameId { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `AHCI` `MMIO` aperture.
    uint64_t blkMmioFrameId { 0ULL };
    /// @brief Registered ObjectTable frame identifier for the `AHCI` `DMA` buffer pool.
    uint64_t blkDmaFrameId { 0ULL };

    /// @brief Global Intel VT-d `IOMMU` controller instance.
    victorios::hal::IommuVtd<victorios::hal::VolatileMmio> iommu { };
    /// @brief True after Intel VT-d `DMA` translation is active without faults.
    bool iommuReady { false };
    /// @brief Physical base address of the active Intel VT-d root table.
    uint64_t iommuRootPhys { 0ULL };

    /// @brief Per-CPU Task State Segments (`TSS`) loaded during boot and `AP` bring-up.
    alignas(16) victorios::arch::x86_64::Tss64 cpuTss[victorios::smp::kMaxSmpCpus] { };
    /// @brief Per-CPU Global Descriptor Tables (`GDT`) loaded during boot and `AP` bring-up.
    alignas(16) victorios::arch::x86_64::GdtTable cpuGdt[victorios::smp::kMaxSmpCpus] { };
    /// @brief Kernel 256-entry Interrupt Descriptor Table (IDT) loaded during boot.
    alignas(16) victorios::arch::x86_64::IdtTable idt { };
    /// @brief Per-CPU `GS` scratch structures referenced by Swap GS Base (`SWAPGS`).
    alignas(16) victorios::abi::PerCpuData perCpu[victorios::smp::kMaxSmpCpus] { };

    /// @brief Shared permanently-retained zero page mapped `CoW` for pure-zero `.bss` pages.
    uint64_t zeroPagePhys { 0ULL };
    /// @brief Shared permanently-retained read-only `vDSO` clock page physical address.
    uint64_t vdsoPagePhys { 0ULL };

    /// @brief Dedicated idle Thread Control Blocks for Application Processors (`AP`).
    victorios::sched::ThreadControlBlock apIdleThreads[victorios::smp::kMaxSmpCpus] { };
    /// @brief Outgoing thread awaiting `onCpu` release after `switchContext()` on each CPU.
    alignas(64) victorios::sched::ThreadControlBlock* cpuPendingRelease[victorios::smp::kMaxSmpCpus] { };
    /// @brief Non-zero while `AP` cores actively schedule Ring-3 user threads.
    volatile uint32_t apSchedulingEnabled { 0U };
    /// @brief Per-CPU flag set while an `AP` core waits halted in its idle loop.
    alignas(64) volatile uint8_t apCpuIdle[victorios::smp::kMaxSmpCpus] { };
    /// @brief Round-robin cursor assigning initial `affinityCpu` for forked/spawned user threads.
    volatile uint32_t nextUserCpuRr { 1U };
    /// @brief Count of context switches into Ring-3 user threads executed on `AP` cores.
    volatile uint64_t apUserSwitches { 0ULL };

    /// @brief Mapping from hardware `LAPIC` ID to logical CPU index.
    uint8_t lapicToCpuId[256] { };
    /// @brief Hardware `LAPIC` ID stored per logical CPU index.
    uint8_t cpuLapicIds[victorios::smp::kMaxSmpCpus] { };
    /// @brief Atomic online flags indexed by logical CPU identifier.
    volatile uint8_t cpuOnline[victorios::smp::kMaxSmpCpus] { };
    /// @brief Per-CPU count of received reschedule inter-processor interrupts (`IPI`).
    volatile uint64_t cpuRescheduleIpiCount[victorios::smp::kMaxSmpCpus] { };
    /// @brief Number of logical CPUs currently online.
    volatile uint32_t onlineCpuCount { 0U };
    /// @brief Number of enabled CPUs reported by `ACPI` `MADT`.
    uint32_t configuredCpuCount { 1U };
    /// @brief Global synchronous `TLB` shootdown coordination state.
    victorios::smp::TlbShootdownState tlbShootdown { };

    /// @brief Last loaded `CR3` physical root per logical CPU for shootdown filtering.
    alignas(64) uint64_t cpuActiveCr3[victorios::smp::kMaxSmpCpus] { };
    /// @brief Last written `IA32_FS_BASE` value per logical CPU.
    alignas(64) uint64_t cpuActiveFsBase[victorios::smp::kMaxSmpCpus] { };
    /// @brief Valid flags indicating `cpuActiveFsBase` matches hardware `IA32_FS_BASE`.
    alignas(64) bool cpuActiveFsBaseValid[victorios::smp::kMaxSmpCpus] { };
    /// @brief True when `CPUID` advertises `PCID` and `CR4.PCIDE` is enabled.
    bool hasPcid { false };
    /// @brief Per-CPU cached physical PML4 associated with each tracked `PCID` slot.
    alignas(64) uint64_t cpuPcidCr3[victorios::smp::kMaxSmpCpus][kTrackedPcidCount] { };
    /// @brief Per-CPU thread currently owning hardware `FPU`/`SSE` register state.
    alignas(64) victorios::sched::ThreadControlBlock* cpuFpuOwner[victorios::smp::kMaxSmpCpus] { };

    /// @brief Global kernel entropy pool backing `SyscallNumber::GetEntropy`.
    victorios::sys::EntropyPool entropyPool { };
    /// @brief Non-zero when `CPUID` reports `RDRAND` instruction support.
    bool hasRdrand { false };
    /// @brief Non-zero when `CPUID` reports `RDSEED` instruction support.
    bool hasRdseed { false };
    /// @brief Lock-free timestamp jitter accumulator mixed by hardware interrupts.
    uint64_t irqJitterAccum { 0ULL };
    /// @brief Monotonic count of interrupt jitter samples folded into `irqJitterAccum`.
    uint64_t irqJitterCount { 0ULL };

    /// @brief Flag signalling online `AP` cores to execute the `SMP` spinlock self-test.
    volatile uint32_t smpLockTestActive { 0U };
    /// @brief Count of CPUs that completed the `SMP` spinlock contention self-test.
    volatile uint32_t smpLockTestFinishedCpus { 0U };
    /// @brief Shared counter incremented under `smpTestLock` during the `SMP` self-test.
    volatile uint64_t smpTestSharedCounter { 0ULL };

    /// @brief Global round-robin thread scheduler.
    victorios::sched::Scheduler scheduler { };
    /// @brief Thread Control Block (TCB) for the bootstrap thread.
    victorios::sched::ThreadControlBlock bootstrapThread { };
    /// @brief Thread Control Block for preemptive worker thread A.
    victorios::sched::ThreadControlBlock workerAThread { };
    /// @brief Thread Control Block for preemptive worker thread B.
    victorios::sched::ThreadControlBlock workerBThread { };
    /// @brief Thread Control Block for the Ring-3 smoke test thread.
    victorios::sched::ThreadControlBlock userThread { };
    /// @brief Global registry of kernel Endpoint and shared MemoryFrame objects.
    victorios::ipc::ObjectTable objectTable { };
    /// @brief Global registry of capability-backed shared physical frame arrays.
    victorios::mm::SharedRegionTable<> sharedRegions { };

    /// @brief Root capability table owned by init.elf.
    victorios::ipc::CNode initCNode { };
    /// @brief Root capability table owned by client.elf.
    victorios::ipc::CNode clientCNode { };
    /// @brief Root capability tables owned by drv, blk, vfs, net, posix, and m5client.
    victorios::ipc::CNode m5CNodes[6] { };
    /// @brief Root capability tables owned by Milestone 6 (`M6`) server and client threads.
    victorios::ipc::CNode m6CNodes[7] { };
    /// @brief Thread Control Block for the Ring-3 init server thread.
    victorios::sched::ThreadControlBlock initThread { };
    /// @brief Thread Control Block for the Ring-3 client thread.
    victorios::sched::ThreadControlBlock clientThread { };
    /// @brief Thread Control Blocks for drv, blk, vfs, net, posix, and m5client.
    victorios::sched::ThreadControlBlock m5Threads[6] { };
    /// @brief Dedicated Thread Control Blocks for one `M6` pass.
    victorios::sched::ThreadControlBlock m6Threads[7] { };
    /// @brief Pool of Thread Control Blocks for Ring-3 threads created via ProcSpawn.
    victorios::sched::ThreadControlBlock spawnedThreads[kMaxSpawnedUserThreads] { };
    /// @brief Number of threads allocated from spawnedThreads.
    size_t spawnedThreadCount { 0U };
    /// @brief Next monotonic thread identifier assigned by ProcSpawn.
    uint64_t nextUserTid { 100ULL };

    /// @brief Active Local Advanced Programmable Interrupt Controller (`LAPIC`) driver instance.
    victorios::hal::LocalApic<victorios::hal::VolatileMmio> lapic { };
    /// @brief Active IOAPIC driver instance.
    victorios::hal::IoApic<victorios::hal::VolatileMmio> ioApic { };
    /// @brief True once `ioApic` has mapped and initialised hardware redirection pins.
    bool ioApicReady { false };
    /// @brief Assigned Global System Interrupt (`GSI`) number for the `e1000` `NIC`.
    uint32_t nicIrqGsi { UINT32_MAX };
    /// @brief Unconsumed hardware interrupt counts indexed by `GSI`.
    volatile uint64_t irqPendingCount[victorios::arch::x86_64::kMaxIoApicIrqs] { };
    /// @brief Total hardware interrupts observed per `GSI`.
    volatile uint64_t irqTotalCount[victorios::arch::x86_64::kMaxIoApicIrqs] { };

    /// @brief Count of Copy-on-Write (`CoW`) page faults resolved since boot.
    volatile uint64_t cowFaultCount { 0ULL };
    /// @brief Count of process clones performed using `cloneUserSpaceCow()`.
    volatile uint64_t cowForkCount { 0ULL };
    /// @brief Count of int3 breakpoint exceptions caught by the IDT handler.
    volatile uint64_t breakpointCount { 0ULL };
    /// @brief Count of periodic LAPIC timer interrupts handled on vector 32.
    volatile uint64_t timerTicks { 0ULL };
    /// @brief Whole-second offset added to monotonic ticks to form kernel `CLOCK_REALTIME`.
    int64_t realtimeSecOffset { 1700000000LL };
    /// @brief Sub-second nanosecond offset (`0..999999999`) for `CLOCK_REALTIME`.
    int64_t realtimeNsecOffset { 0LL };

    /// @brief Flag enabling preemptive scheduler context switches on timer ticks.
    volatile bool preemptEnabled { false };
    /// @brief Iteration counter incremented by worker thread A.
    volatile uint64_t workerACount { 0ULL };
    /// @brief Iteration counter incremented by worker thread B.
    volatile uint64_t workerBCount { 0ULL };

    /// @brief Flag enabling canonical line editing inside interactive QEMU sessions.
    bool interactiveConsole { false };
    /// @brief Line buffer holding edited serial input bytes before delivery.
    char consoleLineBuf[256] { };
    /// @brief Total valid byte count buffered in `consoleLineBuf`.
    size_t consoleLineLen { 0U };
    /// @brief Next unread byte offset inside `consoleLineBuf`.
    size_t consoleLinePos { 0U };
    /// @brief Flag indicating a complete line is ready for `ReadConsole`.
    bool consoleLineReady { false };
    /// @brief Flag disabling canonical line editing and echo for raw terminal tools.
    bool consoleRawMode { false };
    /// @brief Small raw-mode input buffer filled during console readiness polls.
    char consoleRawBuf[32] { };
    /// @brief Total buffered byte count inside `consoleRawBuf`.
    size_t consoleRawCount { 0U };
    /// @brief Next unread offset inside `consoleRawBuf`.
    size_t consoleRawPos { 0U };

    /// @brief Flag set when the Ring-3 smoke test thread invokes kSysExit.
    volatile bool userExited { false };
    /// @brief Exit status passed by the Ring-3 smoke test thread to kSysExit.
    volatile int64_t userExitCode { -1LL };
};

/// @brief Select the `L2` address-space spinlock stripe owning `pml4Phys`.
/// @param pml4Phys Physical root `PML4` address of the target address space.
/// @return Reference to the stripe spinlock.
inline victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace>& vmLockForPml4(uint64_t pml4Phys) noexcept
{
    return kernelState().vmLocks[(pml4Phys >> 12U) & (kVmLockStripeCount - 1U)];
}

/// @brief Query the logical CPU identifier for the executing core via `%gs:16`.
/// @return Logical CPU index in `[0, kMaxSmpCpus)`.
inline uint32_t currentCpuId() noexcept
{
    if (__atomic_load_n(&kernelState().onlineCpuCount, __ATOMIC_ACQUIRE) <= 1U) {
        return 0U;
    }
    uint64_t id = 0ULL;
    asm volatile("mov %%gs:16, %0" : "=r"(id));
    return id < victorios::smp::kMaxSmpCpus ? static_cast<uint32_t>(id) : 0U;
}

/// @brief Parameters required to initialise a Ring-3 boot module thread.
struct UserModuleInitSpec {
    /// @brief Unique non-zero thread identifier.
    uint64_t tid { 0ULL };
    /// @brief Physical base of the higher-half kernel PML4 table.
    uint64_t kernelPml4 { 0ULL };
    /// @brief BootModule describing the ELF64 binary in memory.
    const victorios::boot::BootModule* mod { nullptr };
    /// @brief Root capability node owned by this thread.
    victorios::ipc::CNode* cnode { nullptr };
    /// @brief Exclusive upper address of the Ring-0 kernel stack.
    uint64_t kernelStackTop { 0ULL };
};

/// @brief Saved general-purpose and control registers for signal frame construction.
struct SignalSavedRegs {
    /// @brief Saved RAX register.
    uint64_t rax { 0ULL };
    /// @brief Saved RBX register.
    uint64_t rbx { 0ULL };
    /// @brief Saved RCX register.
    uint64_t rcx { 0ULL };
    /// @brief Saved RDX register.
    uint64_t rdx { 0ULL };
    /// @brief Saved RSI register.
    uint64_t rsi { 0ULL };
    /// @brief Saved RDI register.
    uint64_t rdi { 0ULL };
    /// @brief Saved RBP register.
    uint64_t rbp { 0ULL };
    /// @brief Saved R8 register.
    uint64_t r8 { 0ULL };
    /// @brief Saved R9 register.
    uint64_t r9 { 0ULL };
    /// @brief Saved R10 register.
    uint64_t r10 { 0ULL };
    /// @brief Saved R11 register.
    uint64_t r11 { 0ULL };
    /// @brief Saved R12 register.
    uint64_t r12 { 0ULL };
    /// @brief Saved R13 register.
    uint64_t r13 { 0ULL };
    /// @brief Saved R14 register.
    uint64_t r14 { 0ULL };
    /// @brief Saved R15 register.
    uint64_t r15 { 0ULL };
    /// @brief Saved RIP instruction pointer.
    uint64_t rip { 0ULL };
    /// @brief Saved RFLAGS processor flags.
    uint64_t rflags { 0ULL };
    /// @brief Saved RSP user stack pointer.
    uint64_t rsp { 0ULL };
};

/// @brief Output addresses written when constructing a Ring-3 signal frame.
struct SignalFrameOut {
    /// @brief Ring-3 address of the signal frame base.
    uint64_t frameAddr { 0ULL };
    /// @brief Ring-3 address of the `siginfo_t` structure.
    uint64_t infoAddr { 0ULL };
    /// @brief Ring-3 address of the `ucontext_t` structure.
    uint64_t uctxAddr { 0ULL };
};

/// @brief Configuration bundle for launching a Milestone 6 (`M6`) server and program pass.
struct M6ProgramConfig {
    /// @brief Driver server boot module.
    const victorios::boot::BootModule* drvMod { nullptr };
    /// @brief Block server boot module.
    const victorios::boot::BootModule* blkMod { nullptr };
    /// @brief Virtual File System (`VFS`) server boot module.
    const victorios::boot::BootModule* vfsMod { nullptr };
    /// @brief Network server boot module.
    const victorios::boot::BootModule* netMod { nullptr };
    /// @brief POSIX server boot module.
    const victorios::boot::BootModule* posixMod { nullptr };
    /// @brief Init supervisor boot module.
    const victorios::boot::BootModule* initMod { nullptr };
    /// @brief ObjectTable frame identifier for the ramdisk module.
    uint64_t ramdiskFrameId { 0ULL };
    /// @brief ELF64 image span of the initial program to execute.
    victorios::types::Span<const uint8_t> elfSpan { };
    /// @brief Initial `argv` string views.
    victorios::types::Span<const victorios::types::StringView> argv { };
    /// @brief Initial `envp` string views.
    victorios::types::Span<const victorios::types::StringView> envp { };
};

// ---------------------------------------------------------------------------
// KernelIrq.cpp: clocks, console, entropy, halt, and interrupt dispatch
// ---------------------------------------------------------------------------

/// @brief Read current `CLOCK_REALTIME` seconds and nanoseconds from ticks and wall-clock offset.
/// @param outSec Output seconds since `1970-01-01T00:00:00Z`.
/// @param outNsec Output nanoseconds within the second (`0..999999999`).
void readKernelRealtime(int64_t& outSec, int64_t& outNsec) noexcept;

/// @brief Publish current monotonic and wall-clock time to the shared read-only `vDSO` page.
/// @param ticks Monotonic kernel timer tick snapshot.
void publishVdsoClockUnlocked(uint64_t ticks) noexcept;

/// @brief Lock `wallClockLock` and publish `vDSO` clock state safely.
/// @param ticks Monotonic kernel timer tick snapshot.
void publishVdsoClock(uint64_t ticks) noexcept;

/// @brief Update the kernel `CLOCK_REALTIME` offset relative to current monotonic ticks.
/// @param targetSec Non-negative Coordinated Universal Time (`UTC`) seconds.
/// @param targetNsec Nanoseconds within the second (`0..999999999`).
void setKernelRealtime(int64_t targetSec, int64_t targetNsec) noexcept;

/// @brief Poll canonical line input into `consoleLineBuf` and report end-of-file when `Ctrl-D` arrives.
/// @param outEof Output true when `Ctrl-D` ends input on an empty line.
void pollCanonicalConsoleInput(bool& outEof) noexcept;

/// @brief Print an unsigned 32-bit integer in decimal to `COM1`.
/// @param value Decimal value to print.
void writeDecimalU32(uint32_t value) noexcept;

/// @brief Halt the CPU forever with interrupts disabled.
[[noreturn]] void haltForever() noexcept;

/// @brief Write the QEMU isa-debug-exit status code and halt the machine.
/// @param exitCode Byte code to write to kQemuDebugExitPort.
[[noreturn]] void shutdownWithExitCode(uint8_t exitCode) noexcept;

/// @brief Read one 64-bit random word using `CPUID`-verified `RDSEED` or `RDRAND`.
/// @param out Output random 64-bit value.
/// @return True when hardware supplied a valid random word.
bool readHardwareRandom64(uint64_t& out) noexcept;

/// @brief Read the current `RDTSC` timestamp counter value.
/// @return 64-bit timestamp counter reading.
uint64_t readTsc64() noexcept;

/// @brief Fold interrupt arrival timestamp jitter into `irqJitterAccum` without locks.
void mixInterruptJitter() noexcept;

/// @brief Seed the global kernel `ChaCha20` `CSPRNG` from `BootInfo`, hardware randomness, and jitter.
/// @param bootInfo Optional validated bootloader handoff structure.
void seedKernelEntropy(const victorios::boot::BootInfo* bootInfo) noexcept;

/// @brief Fill `dst[0..len)` from the kernel `ChaCha20` `CSPRNG` under `entropyLock`.
/// @param dst Destination kernel buffer.
/// @param len Byte length (`<= kMaxGetEntropyBytes`).
/// @return True when random bytes were generated cleanly.
bool kernelRandomBytes(uint8_t* dst, size_t len) noexcept;

/// @brief Return one 64-bit random integer from the kernel `ChaCha20` `CSPRNG`.
/// @return Fresh 64-bit random value.
uint64_t kernelRandomU64() noexcept;

/// @brief Compute a page-aligned randomized anonymous `mmap` or position-independent base address.
/// @return Randomized virtual base inside `[kUserMmapBase, kUserMmapBase + 64 GB)`.
uint64_t randomizeMmapBase() noexcept;

/// @brief Compute a page-aligned randomized Ring-3 stack top inside the demand-growth window.
/// @return Randomized exclusive upper stack address.
uint64_t randomizeUserStackTop() noexcept;

// ---------------------------------------------------------------------------
// KernelSmp.cpp: MSR, CR3/PCID, CPU security, FPU, TLB shootdowns, AP bring-up
// ---------------------------------------------------------------------------

/// @brief Read a 64-bit Model-Specific Register (MSR).
/// @param msr 32-bit MSR address.
/// @return 64-bit MSR value.
uint64_t readMsr(uint32_t msr) noexcept;

/// @brief Write a 64-bit value to a Model-Specific Register (MSR).
/// @param msr 32-bit MSR address.
/// @param value 64-bit value to write.
void writeMsr(uint32_t msr, uint64_t value) noexcept;

/// @brief Clear cached `PCID` mappings matching `pml4` (or all when `pml4` is zero or kernel).
/// @param pml4 Physical root PML4 address invalidated, or zero for all entries.
void invalidatePcidCache(uint64_t pml4) noexcept;

/// @brief Load `CR3` (with `PCID` `NOFLUSH` when valid) and publish the active root.
/// @param targetPml4 Physical base address of the target PML4 table.
/// @param pcid Optional 12-bit hardware `PCID` (`0` when unassigned).
/// @param forceFlush True to force a `TLB` flush even when `PCID` already matches `targetPml4`.
void loadCr3AndTrack(uint64_t targetPml4, uint16_t pcid = 0U, bool forceFlush = true) noexcept;

/// @brief Write `IA32_FS_BASE` only when it differs from the per-CPU cached value.
/// @param fsBase Canonical lower-half `FS` base value to load.
void writeFsBaseIfNeeded(uint64_t fsBase) noexcept;

/// @brief Load CR3 when the target PML4 differs from the currently active page table root.
/// @param targetPml4 Physical base address of the target PML4 table.
/// @param pcid Optional 12-bit hardware `PCID` (`0` when unassigned).
void switchAddressSpaceIfNeeded(uint64_t targetPml4, uint16_t pcid = 0U) noexcept;

/// @brief Enable `CR0.WP`, `EFER.NXE`, `CR4.SMEP`, `CR4.SMAP`, and `CR4.UMIP` when supported.
void enableCpuSecurityFeatures() noexcept;

/// @brief Enable `x87` and `SSE2` in `CR0`/`CR4`, restricting `XCR0` to `0x3`.
void enableSse2() noexcept;

/// @brief Set `CR0.TS` so any unexpected `FPU`/`SSE` instruction traps `#NM`.
void setCr0Ts() noexcept;

/// @brief Clear `CR0.TS` enabling `FPU`/`SSE` register access.
void clearCr0Ts() noexcept;

/// @brief Clear any per-CPU lazy `FPU` ownership pointer referencing `thread`.
/// @param thread Thread control block exiting or being reclaimed.
void discardFpuOwnerIfMatching(victorios::sched::ThreadControlBlock* thread) noexcept;

/// @brief Activate or lazily defer hardware `FPU`/`SSE` ownership for `next`.
/// @param cpuId Current logical CPU index.
/// @param next Incoming thread scheduled on `cpuId`.
void activateFpuForThread(uint32_t cpuId, victorios::sched::ThreadControlBlock* next) noexcept;

/// @brief Invalidate a page range (or full `CR3`) locally and across matching peer CPUs.
/// @param targetCr3 Physical `CR3` owning modified mappings, or zero for all CPUs.
/// @param virtualStart Canonical virtual start address, or zero for a full `TLB` flush.
/// @param pageCount Positive count of contiguous 4 kB pages to invalidate.
void broadcastTlbShootdownRange(uint64_t targetCr3, uint64_t virtualStart, uint64_t pageCount) noexcept;

/// @brief Invalidate one page (or full `CR3` when zero) locally and across all online `AP` cores.
/// @param virtualAddress Canonical virtual page address, or zero for a full `TLB` flush.
void broadcastTlbShootdown(uint64_t virtualAddress) noexcept;

/// @brief Wait approximately `iterations` pause cycles for `AP` startup delays.
/// @param iterations Bounded pause loop count.
void spinDelay(uint64_t iterations) noexcept;

/// @brief Send a reschedule `IPI` to all online Application Processors (`AP`).
void kickAllAps() noexcept;

/// @brief Send a reschedule `IPI` to an idle CPU best suited to run `target`.
/// @param target Optional newly runnable thread (`nullptr` wakes any idle peer CPU).
void kickIdleCpuForThread(const victorios::sched::ThreadControlBlock* target) noexcept;

/// @brief Send a reschedule `IPI` to any idle peer CPU when `AP` scheduling is active.
void kickIdleApIfNeeded() noexcept;

/// @brief Discover and boot enabled Application Processors (`AP`) from `ACPI` `MADT`.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Active physical page backend.
/// @param madtInfo Parsed `ACPI` `MADT` table.
/// @param runSelfTests True to execute boot-time `SMP` shootdown and lock contention tests.
void bringUpSmpProcessors(victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend,
    const victorios::hal::MadtInfo& madtInfo, bool runSelfTests) noexcept;

// ---------------------------------------------------------------------------
// KernelMm.cpp: user-copy, address-space lifecycle, VM syscalls, page faults
// ---------------------------------------------------------------------------

/// @brief Map the permanent read-only `vDSO` clock page into `userPml4Phys`.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param userPml4Phys Physical root `PML4` address of the target user process.
/// @return True when mapped read-only with user and no-execute flags.
bool mapVdsoIntoUserSpace(
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, uint64_t userPml4Phys) noexcept;

/// @brief Copy `len` bytes from Ring-3 address `uSrc` into kernel buffer `kDst`.
/// @param kDst Non-null kernel destination pointer.
/// @param uSrc Canonical Ring-3 source virtual address.
/// @param len Byte length to copy.
/// @return True when all bytes copied cleanly without faulting.
bool copyFromUser(void* kDst, uint64_t uSrc, size_t len) noexcept;

/// @brief Copy `len` bytes from kernel buffer `kSrc` into Ring-3 address `uDst`.
/// @param uDst Canonical Ring-3 destination virtual address.
/// @param kSrc Non-null kernel source pointer.
/// @param len Byte length to copy.
/// @return True when all bytes copied cleanly without faulting.
bool copyToUser(uint64_t uDst, const void* kSrc, size_t len) noexcept;

/// @brief Copy one trivially copyable value from Ring 3 into kernel memory.
/// @tparam T Object type copied from user memory.
/// @param out Destination object in kernel memory.
/// @param uSrc Canonical Ring-3 source virtual address.
/// @return True when the entire object copied cleanly.
template <typename T> inline bool copyFromUserObj(T& out, uint64_t uSrc) noexcept
{
    return copyFromUser(&out, uSrc, sizeof(T));
}

/// @brief Copy one trivially copyable value from kernel memory into Ring 3.
/// @tparam T Object type copied to user memory.
/// @param uDst Canonical Ring-3 destination virtual address.
/// @param val Source object in kernel memory.
/// @return True when the entire object copied cleanly.
template <typename T> inline bool copyToUserObj(uint64_t uDst, const T& val) noexcept
{
    return copyToUser(uDst, &val, sizeof(T));
}

/// @brief Copy a bounded null-terminated string from Ring 3 into kernel buffer `kDst`.
/// @param uSrc Canonical Ring-3 starting address of the C string.
/// @param kDst Destination kernel buffer receiving the null-terminated string.
/// @param kCap Capacity of `kDst` in bytes (must be positive).
/// @param outLen Output length excluding the trailing null terminator.
/// @return True when copied without faulting.
bool copyUserCString(uint64_t uSrc, char* kDst, size_t kCap, size_t& outLen) noexcept;

/// @brief Safely load one aligned 32-bit word from Ring 3 with `#PF` fixup.
/// @param uAddr Canonical Ring-3 address.
/// @param outVal Destination 32-bit value in kernel memory.
/// @return True when loaded cleanly without faulting.
bool loadUserU32(uint64_t uAddr, uint32_t& outVal) noexcept;

/// @brief Queue a user `PML4` for deferred reclamation (caller holds `signalLock`).
/// @param pml4 Physical root `PML4` address to enqueue.
void enqueueDestroyPml4Unlocked(uint64_t pml4) noexcept;

/// @brief Queue a user `PML4` for deferred reclamation under `signalLock`.
/// @param pml4 Physical root `PML4` address to enqueue.
void enqueueDestroyPml4(uint64_t pml4) noexcept;

/// @brief Reclaim deferred user address spaces no longer referenced by any active thread.
void reclaimPendingAddressSpaces() noexcept;

/// @brief Verify that `[addr, addr + size)` is user-mapped (and optionally writable) in `pml4Phys`.
/// @param pml4Phys Physical root `PML4` address.
/// @param addr Starting Ring-3 virtual address.
/// @param size Byte length of the range.
/// @param requireWrite True to require writable mappings.
/// @return True when every page in the range satisfies the mapping permissions.
bool checkUserMapped(uint64_t pml4Phys, uint64_t addr, size_t size, bool requireWrite) noexcept;

/// @brief Break any `CoW` read-only pages in `[addr, addr + size)` before kernel writes.
/// @param pml4Phys Physical root `PML4` address.
/// @param addr Starting Ring-3 virtual address.
/// @param size Byte length of the range.
/// @return True when every page is mapped writable after resolution.
bool ensureUserPagesWritable(uint64_t pml4Phys, uint64_t addr, size_t size) noexcept;

/// @brief Dispatch virtual memory, frame mapping, and resource-limit syscalls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when the syscall number was handled by the memory subsystem.
bool dispatchMmSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;

/// @brief Resolve a `#PF` exception including `userCopy` fixups, `CoW`, and stack demand paging.
/// @param frame Saved interrupt frame for the `#PF`.
/// @return True when handled cleanly, or false when fatal.
bool handlePageFaultInterrupt(victorios::arch::x86_64::InterruptFrame* frame) noexcept;

/// @brief Locate a usable physical memory region for early PMM metadata arrays.
/// @param bootInfo Validated boot handoff descriptor.
/// @param requiredBytes Minimum byte size required.
/// @param excludeBase Physical base of an already-claimed metadata region, or zero.
/// @param excludeLen Byte length of the excluded region.
/// @return 4 kB-aligned physical address, or zero when unavailable.
uint64_t findUsableMetadataRegion(const victorios::boot::BootInfo* bootInfo, uint64_t requiredBytes,
    uint64_t excludeBase, uint64_t excludeLen) noexcept;

/// @brief Unmap all 4 kB guard pages beneath static kernel and `IST` stacks.
/// @param mapper Kernel page table mapper.
void unmapKernelStackGuards(victorios::mm::PageTableMapper<KernelPageBackend>& mapper) noexcept;

// ---------------------------------------------------------------------------
// KernelSched.cpp: context switch, thread entries, signals, and reaping
// ---------------------------------------------------------------------------

/// @brief Release the outgoing thread's `onCpu` flag once safely off its kernel stack.
void finishContextSwitch() noexcept;

/// @brief Switch TSS rsp0, per-CPU stack, CR3, GS/FS base, lazy `FPU`, and CPU context.
/// @param prev Outgoing thread receiving the saved stack pointer.
/// @param next Incoming thread selected by the scheduler.
void switchToThread(victorios::sched::ThreadControlBlock* prev, victorios::sched::ThreadControlBlock* next) noexcept;

/// @brief Yield to the next runnable thread after blocking inside a system call.
/// @param cur Blocked thread yielding execution inside syscallDispatch.
/// @param voluntaryYield True when triggered by a voluntary `sched_yield`.
void switchAfterIpcBlock(victorios::sched::ThreadControlBlock* cur, bool voluntaryYield = false) noexcept;

/// @brief Ring-0 bootstrap wrapper preparing MSRs and `sysretq` state for a forked child thread.
/// @param threadPtr Numeric pointer to the forked ThreadControlBlock.
/// @return Never returns; enters Ring 3 through forkReturnSysret().
int64_t forkChildEntry(uint64_t threadPtr) noexcept;

/// @brief Preemptive worker thread routine counting kRequiredWorkerIterations yields.
/// @param workerId Worker identifier (0 for thread A, 1 for thread B).
/// @return Zero exit status on completion.
int64_t workerThreadEntry(uint64_t workerId) noexcept;

/// @brief Ring-0 bootstrap wrapper that prepares GS MSRs and enters Ring 3 via iretq.
/// @param threadPtr Numeric pointer to the ThreadControlBlock entering Ring 3.
/// @return Never returns normally; Ring-3 threads exit via kSysExit.
int64_t userThreadEntry(uint64_t threadPtr) noexcept;

/// @brief Release any dynamic `forkSlotUsed` entry matching `tid` (caller holds `signalLock`).
/// @param tid Exited child thread identifier.
void releaseForkSlotByTidUnlocked(uint64_t tid) noexcept;

/// @brief Release any dynamic `forkSlotUsed` entry matching `tid` under `signalLock`.
/// @param tid Exited child thread identifier.
void releaseForkSlotByTid(uint64_t tid) noexcept;

/// @brief Allocate and initialise a fresh per-process signal table (caller holds `signalLock`).
/// @return Signal table index, or `UINT32_MAX` when exhausted.
uint32_t allocateSignalTableUnlocked() noexcept;

/// @brief Allocate and initialise a fresh per-process signal table under `signalLock`.
/// @return Signal table index, or `UINT32_MAX` when exhausted.
uint32_t allocateSignalTable() noexcept;

/// @brief Wake a parent thread blocked in `WaitTid` for `childTid` (caller holds `schedLock`).
/// @param parentTid Parent thread identifier.
/// @param childTid Exiting child thread identifier.
/// @return Pointer to woken parent thread, or nullptr.
victorios::sched::ThreadControlBlock* wakeWaitingParentUnlocked(uint64_t parentTid, uint64_t childTid) noexcept;

/// @brief Sum user and total CPU ticks across all threads sharing `signalTableIdx`.
/// @param signalTableIdx Target process signal table index.
/// @param userOut Output accumulated user ticks.
/// @param totalOut Output accumulated total ticks.
void sumCpuTicksForSignalTable(uint32_t signalTableIdx, uint64_t& userOut, uint64_t& totalOut) noexcept;

/// @brief Check whether `cur` has an unmasked pending signal that interrupts blocking syscalls.
/// @param cur Active thread control block.
/// @return True when an interrupting signal is pending.
bool hasInterruptingPending(const victorios::sched::ThreadControlBlock* cur) noexcept;

/// @brief Deliver `SIGCHLD` to the parent process of `cur` when applicable.
/// @param cur Exiting or stopped child thread.
/// @param cldCode POSIX `si_code` value such as `CLD_EXITED` or `CLD_KILLED`.
void notifyParentSigchld(const victorios::sched::ThreadControlBlock* cur, int32_t cldCode) noexcept;

/// @brief Wake blocked threads belonging to `signalTableIdx` when signal `sig` becomes pending.
/// @param signalTableIdx Target process signal table index.
/// @param sig Signal number.
void wakeThreadsForSignal(uint32_t signalTableIdx, int32_t sig) noexcept;

/// @brief Stop all threads sharing `cur`'s thread group with `exitCode`.
/// @param cur Initiating thread.
/// @param exitCode Process exit status.
void terminateThreadGroup(victorios::sched::ThreadControlBlock* cur, int64_t exitCode) noexcept;

/// @brief Construct a Ring-3 signal handler frame on the target stack.
/// @param cur Target thread receiving the signal.
/// @param sigInfo Pending signal information.
/// @param act Signal action configuration.
/// @param regs Saved register snapshot to preserve across the signal handler.
/// @param out Output Ring-3 addresses for frame, siginfo, and ucontext.
/// @return True when the signal frame was written cleanly.
bool setupUserSignalFrame(victorios::sched::ThreadControlBlock* cur, const victorios::sys::PendingSigInfo& sigInfo,
    const victorios::sys::KernelSigAction& act, const SignalSavedRegs& regs, SignalFrameOut& out) noexcept;

/// @brief Deliver any pending unmasked signal when returning from a syscall.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @param ioRax In/out syscall return value in `RAX`.
void deliverPendingSignalFromSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& ioRax) noexcept;

/// @brief Deliver any pending unmasked signal when returning from an interrupt.
/// @param cur Active user thread.
/// @param frame Saved interrupt frame.
void deliverPendingSignalFromInterrupt(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame) noexcept;

/// @brief Dispatch POSIX signal and interval-timer syscalls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when the syscall number was handled by the signal subsystem.
bool dispatchSignalSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;

// ---------------------------------------------------------------------------
// KernelIpc.cpp: endpoint resolution, IPC syscalls, capabilities, and futex
// ---------------------------------------------------------------------------

/// @brief Translate an Endpoint result code to a signed system call errno return value.
/// @param res Status returned by Endpoint::send, receive, call, or reply.
/// @return Signed errno value matching Syscall.hpp conventions.
constexpr int64_t mapIpcError(victorios::ipc::IpcResult res) noexcept
{
    switch (res) {
    case victorios::ipc::IpcResult::Delivered:
    case victorios::ipc::IpcResult::Blocked:
        return 0LL;
    case victorios::ipc::IpcResult::PermissionDenied:
        return victorios::abi::kErrPermission;
    case victorios::ipc::IpcResult::QueueFull:
        return victorios::abi::kErrBusy;
    default:
        return victorios::abi::kErrInvalidArg;
    }
}

/// @brief Look up and validate an Endpoint capability inside the current thread CNode.
/// @param cur Current ThreadControlBlock issuing the IPC system call.
/// @param capSlot Capability slot index inside cur->rootCNode.
/// @param requiredRights Permission bitmask required by the requested operation.
/// @param outErr Signed errno returned to Ring 3 when lookup or rights check fails.
/// @return Valid Capability pointer on success, or nullptr on error.
const victorios::ipc::Capability* resolveEndpointCap(const victorios::sched::ThreadControlBlock* cur, uint64_t capSlot,
    uint32_t requiredRights, int64_t& outErr) noexcept;

/// @brief Dispatch IPC, capability, and futex system calls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when the syscall number was handled by the IPC subsystem.
bool dispatchIpcSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;

// ---------------------------------------------------------------------------
// KernelExec.cpp: ELF loading, exec, fork, clone, spawn, and M6 launch
// ---------------------------------------------------------------------------

/// @brief Choose a randomised position-independent executable (`PIE`) load bias for `ET_DYN` images, or zero for
/// `ET_EXEC`.
/// @param elfSpan Raw ELF64 image bytes.
/// @param outBias Output page-aligned load bias.
/// @return True when the ELF64 header type was parsed cleanly.
bool computeInitialImageLoadBias(victorios::types::Span<const uint8_t> elfSpan, uint64_t& outBias) noexcept;

/// @brief Prepare a ThreadControlBlock for an ELF64 module loaded into a fresh Ring-3 space.
/// @param thread Target ThreadControlBlock to initialise.
/// @param userSpace Address space helper wrapping KernelPageBackend.
/// @param spec Module, capability, and stack configuration.
/// @return True when ELF64 loading, stack mapping, and TCB preparation succeeded.
bool initUserModuleThread(victorios::sched::ThreadControlBlock& thread,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const UserModuleInitSpec& spec) noexcept;

/// @brief Resolve a ramdisk path to its embedded ELF64 byte span inside `ramdiskTarSpan`.
/// @param rawPath Requested executable path.
/// @param outSpan Output byte span when found.
/// @return True when a matching tar entry was found.
bool resolveTarElfSpan(victorios::types::StringView rawPath, victorios::types::Span<const uint8_t>& outSpan) noexcept;

/// @brief Check whether `cur` is the privileged `drv.elf` server thread.
/// @param cur Thread control block to inspect.
/// @return True when `cur` is the driver server.
bool isDrvServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept;

/// @brief Check whether `cur` is the privileged `posix.elf` server thread.
/// @param cur Thread control block to inspect.
/// @return True when `cur` is the POSIX server.
bool isPosixServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept;

/// @brief Execute `SyscallNumber::ExecImage` replacing the current process image.
/// @param cur Active thread invoking `ExecImage`.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleExecImage(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Execute `SyscallNumber::ForkProcess` cloning the current user process via `CoW`.
/// @param cur Active thread invoking `ForkProcess`.
/// @param frame Saved syscall register frame.
/// @return Child thread identifier in parent, or negative kernel errno.
int64_t handleForkProcess(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Execute `SyscallNumber::ProcSpawn` creating a new Ring-3 child thread.
/// @param cur Active thread invoking `ProcSpawn`.
/// @param frame Saved syscall register frame.
/// @return New thread identifier on success, or negative kernel errno.
int64_t handleProcSpawn(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Launch the Milestone 6 (`M6`) server ensemble and execute the configured program.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param cfg Boot module, ramdisk, and initial command-line configuration.
/// @return True when the launched program completed cleanly.
bool runM6Program(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const M6ProgramConfig& cfg) noexcept;

} // namespace victorios::kernel
