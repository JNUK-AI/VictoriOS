#include "victorios/abi/Syscall.hpp"
#include "victorios/abi/Vdso.hpp"
#include "victorios/arch/x86_64/Descriptors.hpp"
#include "victorios/boot/BootInfo.hpp"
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
#include "victorios/mm/KernelHeap.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/mm/PhysicalAllocator.hpp"
#include "victorios/mm/SharedRegion.hpp"
#include "victorios/mm/UserSpace.hpp"
#include "victorios/mm/Zeroize.hpp"
#include "victorios/sched/Scheduler.hpp"
#include "victorios/sched/Thread.hpp"
#include "victorios/smp/SpinLock.hpp"
#include "victorios/smp/TlbShootdown.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/sys/Entropy.hpp"
#include "victorios/sys/InitSupervision.hpp"
#include "victorios/sys/SignalState.hpp"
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
extern "C" [[noreturn]] void enterUserspace(uint64_t userRip, uint64_t userRsp,
    uint64_t userFsBase);

/// @brief Unmapped 4 kB guard page placed directly below the bootstrap kernel stack in `Start.S`.
extern "C" uint8_t kernel_stack_guard[];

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
extern "C" uint8_t g_smapEnabled = 0U;

/// @brief Start symbol of the embedded Ring-3 smoke test payload in UserSmokeTest.S.
extern "C" const uint8_t userSmokeStart[];

/// @brief End symbol of the embedded Ring-3 smoke test payload in UserSmokeTest.S.
extern "C" const uint8_t userSmokeEnd[];

/// @brief Start symbol of the Application Processor (`AP`) real-mode trampoline in ApTrampoline.S.
extern "C" const uint8_t apTrampolineStart[];

/// @brief End symbol of the Application Processor (`AP`) real-mode trampoline in ApTrampoline.S.
extern "C" const uint8_t apTrampolineEnd[];

/// @brief Array of 256 assembly interrupt stub entry addresses exported by Interrupts.S.
extern "C" const uint64_t isrStubTable[victorios::arch::kIdtEntryCount];

/// @brief Core microkernel entry, memory setup, scheduler, syscall dispatch, and self-test routines.
namespace victorios::kernel {

/// @brief Minimum periodic timer interrupts verified during Milestone 2 boot self-test.
inline constexpr uint64_t kRequiredTimerTicks = 5ULL;

/// @brief Minimum iterations required from each preempted worker thread in Milestone 3.
inline constexpr uint64_t kRequiredWorkerIterations = 3ULL;

/// @brief Initial countdown value loaded into the Local Advanced Programmable Interrupt Controller (LAPIC) timer.
/// @note At the effective 62.5 MHz LAPIC clock (divide-by-16) this yields a 10 ms tick (`kTimerHz` = 100 Hz).
inline constexpr uint32_t kInitialTimerCount = 625000U;

/// @brief Kernel timer tick rate in hertz, shared with `libc` through the ABI header.
inline constexpr uint64_t kTimerHz = victorios::abi::kTimerHz;
/// @brief Nanoseconds per kernel timer tick.
inline constexpr uint64_t kNsPerTick = victorios::abi::kNsPerTick;

/// @brief Maximum 4 kB pages reserved for the kernel heap window.
inline constexpr size_t kMaxHeapPages = 256U;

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
        if ((flags & (1ULL << 9U)) != 0ULL)
            asm volatile("sti" : : : "memory");
    }
};

static_assert(victorios::smp::IrqStatePolicy<X86IrqPolicy>);

/// @brief Global interrupt-safe lock protecting process signal tables and slot arrays.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L1_ProcessTable, X86IrqPolicy>
    g_signalLock;

/// @brief Non-IRQ spinlock serialising `TLB` shootdown initiators across cores.
inline victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace>
    g_tlbShootdownLock;

/// @brief Number of striped `L2` address-space spinlocks indexed by `(pml4Phys >> 12) & 15`.
inline constexpr size_t kVmLockStripeCount = 16U;

/// @brief Cache-line-aligned striped non-IRQ spinlocks protecting user address-space mutations (`IF=1`).
alignas(64) inline victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace> g_vmLocks[kVmLockStripeCount] { };

/// @brief Select the `L2` address-space spinlock stripe owning `pml4Phys`.
/// @param pml4Phys Physical root `PML4` address of the target address space.
/// @return Reference to the stripe spinlock.
inline victorios::smp::SpinLock<victorios::smp::LockLevel::L2_AddressSpace>&
vmLockForPml4(uint64_t pml4Phys) noexcept
{
    return g_vmLocks[(pml4Phys >> 12U) & (kVmLockStripeCount - 1U)];
}

/// @brief Monotonic epoch incremented whenever a thread exits or a `PML4` queues for reclamation.
alignas(64) inline uint64_t g_reclaimEpoch = 0ULL;

/// @brief Latest reclamation epoch fully drained by `reclaimPendingAddressSpaces()`.
inline uint64_t g_reclaimedEpoch = 0ULL;

/// @brief Global interrupt-safe lock protecting IPC endpoints, shared regions, and futex state.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L3_EndpointAndFutex, X86IrqPolicy>
    g_ipcLock;

/// @brief Per-endpoint interrupt-safe `L3` locks reducing cross-core `IPC` contention.
alignas(64) inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L3_EndpointAndFutex,
    X86IrqPolicy> g_endpointLocks[victorios::ipc::kMaxEndpoints];

/// @brief Global interrupt-safe lock protecting `g_scheduler`.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L4_Scheduler, X86IrqPolicy>
    g_schedLock;

/// @brief Global interrupt-safe lock protecting `PhysicalAllocator` mutations.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L6_PhysicalAllocator, X86IrqPolicy>
    g_pmmLock;

/// @brief Global interrupt-safe lock protecting `g_ioApic` and pending IRQ counters.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy>
    g_ioApicLock;

/// @brief Global interrupt-safe lock protecting `g_entropyPool`.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy>
    g_entropyLock;

/// @brief Global interrupt-safe lock protecting kernel `CLOCK_REALTIME` offsets.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy>
    g_wallClockLock;

/// @brief Global interrupt-safe lock serialising `WriteDebug` console output across cores.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy>
    g_consoleLock;

/// @brief Page-frame backend for PageTableMapper backed by PhysicalAllocator and Higher-Half Direct Map (HHDM).
struct KernelPageBackend {
    /// @brief Active PhysicalAllocator instance.
    /// @brief Target physical memory allocator instance (guaranteed non-null).
    victorios::types::NotNull<victorios::mm::PhysicalAllocator*> allocator;
    /// @brief Virtual base offset of the Higher-Half Direct Map.
    uint64_t hhdmOffset { 0ULL };

    /// @brief Allocate and zero one 4 kB physical frame.
    /// @return Physical frame address, or zero on exhaustion.
    uint64_t allocateZeroedFrame() noexcept
    {
        uint64_t phys = 0ULL;
        {
            victorios::smp::ScopedLockGuard guard(g_pmmLock);
            phys = allocator->allocateFrame();
        }
        if (phys == 0ULL)
            return 0ULL;
        victorios::mm::zeroizePage4K(physToVirt(phys));
        return phys;
    }

    /// @brief Allocate one 4 kB physical frame without zeroing (for full-page overwrites).
    /// @return Physical frame address, or zero on exhaustion.
    uint64_t allocateRawFrame() noexcept
    {
        victorios::smp::ScopedLockGuard guard(g_pmmLock);
        return allocator->allocateFrame();
    }

    /// @brief Number of contiguous 4 kB pages backing one `SharedIpcBuffer`.
    static constexpr size_t kIpcBufferPages = sizeof(victorios::ipc::SharedIpcBuffer) / victorios::mm::kPageSize4K;

    /// @brief Allocate and zero contiguous 4 kB frames for one `SharedIpcBuffer`.
    /// @return Physical base address of the zeroed region, or zero on exhaustion.
    uint64_t allocateZeroedIpcBuffer() noexcept
    {
        uint64_t phys = 0ULL;
        {
            victorios::smp::ScopedLockGuard guard(g_pmmLock);
            phys = allocator->allocateContiguousFrames(kIpcBufferPages);
        }
        if (phys == 0ULL)
            return 0ULL;
        zeroizeIpcBuffer(phys);
        return phys;
    }

    /// @brief Zero every 4 kB page backing a contiguous `SharedIpcBuffer` region.
    /// @param physBase 4 kB-aligned physical base address of the IPC buffer.
    void zeroizeIpcBuffer(uint64_t physBase) noexcept
    {
        for (size_t i = 0U; i < kIpcBufferPages; ++i) {
            void* page = physToVirt(physBase + static_cast<uint64_t>(i) * victorios::mm::kPageSize4K);
            if (page != nullptr)
                victorios::mm::zeroizePage4K(page);
        }
    }

    /// @brief Return one 4 kB physical frame to the PhysicalAllocator.
    /// @param phys Physical frame address to release.
    /// @return True when released cleanly, or false on error.
    bool freeFrame(uint64_t phys) noexcept
    {
        victorios::smp::ScopedLockGuard guard(g_pmmLock);
        return allocator->freeFrame(phys);
    }

    /// @brief Convert a physical byte address to its HHDM virtual pointer.
    /// @param phys Physical byte address.
    /// @return HHDM virtual pointer.
    void* physToVirt(uint64_t phys) noexcept
    {
        return reinterpret_cast<void*>(phys + hhdmOffset);
    }

    /// @brief Increment the reference count of an allocated frame for Copy-on-Write (`CoW`) sharing.
    /// @param phys 4 kB-aligned physical frame address.
    /// @return True when reference counting increments cleanly.
    bool retainFrame(uint64_t phys) noexcept
    {
        victorios::smp::ScopedLockGuard guard(g_pmmLock);
        return allocator->retainFrame(phys);
    }

    /// @brief Query the active reference count of a physical 4 kB frame.
    /// @param phys 4 kB-aligned physical frame address.
    /// @return Current reference count, or zero when unallocated.
    uint16_t frameRefCount(uint64_t phys) const noexcept
    {
        victorios::smp::ScopedLockGuard guard(g_pmmLock);
        return allocator->frameRefCount(phys);
    }
};

static_assert(victorios::mm::CowPageFrameBackend<KernelPageBackend>);

/// @brief Global `HHDM` virtual base offset for physical `ACPI` table reads.
inline uint64_t g_kernelHhdmOffset = 0ULL;

/// @brief Read-only physical memory reader translating `ACPI` table addresses via `HHDM`.
struct KernelPhysReader {
    /// @brief Convert a lower-4 GB physical address to a read-only `HHDM` pointer.
    /// @param phys Physical address to inspect.
    /// @return Read-only virtual pointer, or nullptr when zero or uninitialized.
    static const void* readPtr(uint64_t phys) noexcept
    {
        if (phys == 0ULL || g_kernelHhdmOffset == 0ULL)
            return nullptr;
        return reinterpret_cast<const void*>(phys + g_kernelHhdmOffset);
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
        if (allocator != nullptr && phys != 0ULL)
            (void)allocator->freeFrame(phys);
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
    bool mapHeapPage(uint64_t virtualAddress) noexcept
    {
        if (pml4Phys == 0ULL)
            return false;
        const uint64_t phys = backend->allocateZeroedFrame();
        if (phys == 0ULL)
            return false;
        victorios::types::OwnedResource<uint64_t, KernelPmmFrameDeleter, 0ULL> ownedFrame(
            phys, KernelPmmFrameDeleter { backend->allocator.get() });
        if (!mapper->mapPage4K(pml4Phys, virtualAddress, phys,
                victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute))
            return false;
        asm volatile("invlpg (%0)" : : "r"(virtualAddress) : "memory");
        (void)ownedFrame.release();
        return true;
    }
};

static_assert(victorios::mm::HeapPageProvider<KernelHeapProvider>);

/// @brief Page-aligned kernel or `IST` stack preceded by a 4 kB unmapped guard page.
/// @tparam UsableBytes Byte size of the usable stack region above the guard page.
template <size_t UsableBytes>
struct alignas(4096) GuardedStack {
    /// @brief Guard page unmapped during early boot to trap stack overflows.
    uint8_t guard[4096] { };
    /// @brief Usable downward-growing stack storage.
    uint8_t stack[UsableBytes] { };

    /// @brief Return the virtual address of the 4 kB guard page.
    /// @return Page-aligned guard virtual address.
    uint64_t guardAddr() const noexcept { return reinterpret_cast<uint64_t>(guard); }

    /// @brief Return the usable stack base pointer.
    /// @return Pointer to the lowest usable byte of the stack.
    uint8_t* data() noexcept { return stack; }

    /// @brief Return the usable stack capacity in bytes.
    /// @return Byte size excluding the guard page.
    static constexpr size_t usableSize() noexcept { return UsableBytes; }

    /// @brief Return the initial top-of-stack address.
    /// @return Exclusive upper address of the usable stack region.
    uint64_t top() const noexcept { return reinterpret_cast<uint64_t>(stack + UsableBytes); }
};

/// @brief Static 64 kB physical frame bitmap fallback covering up to 2 GB of physical memory.
alignas(16) inline uint8_t g_pmmBitmap[65536] { };

/// @brief Static 16-bit per-frame reference count fallback covering up to 512 MB of shared `CoW` memory.
alignas(16) inline uint16_t g_pmmRefCounts[131072] { };

/// @brief Guarded 16 kB Ring-0 kernel stack for bootstrap thread exception entry.
inline GuardedStack<16384> g_bootstrapRsp0Stack { };

/// @brief Guarded 16 kB kernel stack for preemptive worker thread A.
inline GuardedStack<16384> g_workerAStack { };

/// @brief Guarded 16 kB kernel stack for preemptive worker thread B.
inline GuardedStack<16384> g_workerBStack { };

/// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 smoke test thread.
inline GuardedStack<16384> g_userKernelStack { };

/// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 init server thread.
inline GuardedStack<16384> g_initKernelStack { };

/// @brief Guarded 16 kB Ring-0 kernel stack for the Ring-3 client thread.
inline GuardedStack<16384> g_clientKernelStack { };

/// @brief Guarded 16 kB Ring-0 kernel stacks for the six Milestone 5 (M5) Ring-3 threads.
inline GuardedStack<16384> g_m5KernelStacks[6] { };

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

/// @brief Guarded 16 kB Ring-0 kernel stacks for dynamic ProcSpawn threads.
inline GuardedStack<16384> g_spawnedKernelStacks[kMaxSpawnedUserThreads] { };

/// @brief Allocation flags tracking active slots inside g_spawnedThreads.
inline bool g_spawnedSlotUsed[kMaxSpawnedUserThreads] { };

/// @brief Pool of per-process POSIX signal action and timer tables.
inline victorios::sys::ProcessSignalTable g_signalTables[kMaxSignalTables] { };

/// @brief Per-process monotonic `VmMap` allocation cursors indexed by `signalTableIdx`.
inline uint64_t g_processNextMmapAddr[kMaxSignalTables] { };

/// @brief Per-process `RLIMIT_AS` value in bytes (`kRlimInfinity` when unlimited).
inline uint64_t g_processRlimitAs[kMaxSignalTables] { };

/// @brief Per-process Ring-0 hard ceiling for `RLIMIT_AS` in bytes.
inline uint64_t g_processRlimitAsMax[kMaxSignalTables] { };

/// @brief Per-process bytes currently mapped through `VmMap`/`VmMapShared`.
inline uint64_t g_processMappedBytes[kMaxSignalTables] { };

/// @brief Per-process `RLIMIT_MEMLOCK` value in bytes (`kRlimInfinity` when unlimited).
inline uint64_t g_processRlimitMemlock[kMaxSignalTables] { };

/// @brief Per-process Ring-0 hard ceiling for `RLIMIT_MEMLOCK` in bytes.
inline uint64_t g_processRlimitMemlockMax[kMaxSignalTables] { };

/// @brief Per-CPU off-stack frame buffers for `VmCreateSharedCap` and `VmMapShared`.
inline uint64_t g_sharedCapScratchFrames[victorios::smp::kMaxSmpCpus][victorios::mm::kMaxSharedRegionPages] { };

/// @brief Per-process `MCL_FUTURE` flag: new mappings must fit `RLIMIT_MEMLOCK` or fail with `EAGAIN`.
inline bool g_processMlockFuture[kMaxSignalTables] { };

/// @brief Allocation flags tracking active entries in g_signalTables.
inline bool g_signalTableUsed[kMaxSignalTables] { };

/// @brief Read-only view of the preloaded `ramdisk.tar` boot module for fast kernel `execve`.
inline victorios::types::Span<const uint8_t> g_ramdiskTarSpan { };

/// @brief Deferred user PML4 physical addresses queued for reclamation after CR3 switch.
inline uint64_t g_pendingDestroyPml4s[kMaxPendingDestroyPml4s] { };

/// @brief Guarded 32 kB Ring-0 kernel stacks for forked Ring-3 child threads.
inline GuardedStack<32768> g_forkKernelStacks[kMaxForkThreads] { };

/// @brief Root capability tables assigned to forked Ring-3 child threads.
inline victorios::ipc::CNode g_forkCNodes[kMaxForkThreads] { };

/// @brief Pool of Thread Control Blocks for Ring-3 threads created via ForkProcess.
inline victorios::sched::ThreadControlBlock g_forkThreads[kMaxForkThreads] { };

/// @brief Allocation flags tracking active slots inside g_forkThreads.
inline bool g_forkSlotUsed[kMaxForkThreads] { };

/// @brief Physical addresses of shared client-to-POSIX 4 kB Inter-Process Communication (`IPC`) buffers.
inline uint64_t g_clientPoolFrames[kMaxClientPoolSlots] { };

/// @brief Registered ObjectTable frame identifiers matching g_clientPoolFrames.
inline uint64_t g_clientPoolFrameIds[kMaxClientPoolSlots] { };

/// @brief Kernel ownership flags tracking allocated entries in `g_clientPoolFrames`.
inline bool g_clientSlotInUse[kMaxClientPoolSlots] { };

/// @brief Saved ObjectTable endpoint identifier for the active POSIX server.
inline uint64_t g_posixEpIdGlobal = 0ULL;

/// @brief Monotonic counter ordering threads that block on a futex.
inline uint64_t g_futexSeqCounter = 0ULL;

/// @brief Registered ObjectTable frame identifier for the `e1000` `MMIO` aperture.
inline uint64_t g_nicMmioFrameId = 0ULL;

/// @brief Registered ObjectTable frame identifier for the `e1000` `DMA` buffer pool.
inline uint64_t g_nicDmaFrameId = 0ULL;

/// @brief Registered ObjectTable frame identifier for the `AHCI` `MMIO` aperture.
inline uint64_t g_blkMmioFrameId = 0ULL;

/// @brief Registered ObjectTable frame identifier for the `AHCI` `DMA` buffer pool.
inline uint64_t g_blkDmaFrameId = 0ULL;

/// @brief Global Intel VT-d `IOMMU` controller instance.
inline victorios::hal::IommuVtd<victorios::hal::VolatileMmio> g_iommu;

/// @brief True after Intel VT-d `DMA` translation is active without faults.
inline bool g_iommuReady = false;

/// @brief Physical base address of the active Intel VT-d root table.
inline uint64_t g_iommuRootPhys = 0ULL;

/// @brief Per-CPU Task State Segments (`TSS`) loaded during boot and `AP` bring-up.
alignas(16) inline victorios::arch::Tss64 g_cpuTss[victorios::smp::kMaxSmpCpus] { };

/// @brief Per-CPU Global Descriptor Tables (`GDT`) loaded during boot and `AP` bring-up.
alignas(16) inline victorios::arch::GdtTable g_cpuGdt[victorios::smp::kMaxSmpCpus] { };

/// @brief Kernel 256-entry Interrupt Descriptor Table (IDT) loaded during boot.
alignas(16) inline victorios::arch::IdtTable g_idt { };

/// @brief Per-CPU `GS` scratch structures referenced by Swap GS Base (`SWAPGS`).
alignas(16) inline victorios::abi::PerCpuData g_perCpu[victorios::smp::kMaxSmpCpus] { };

/// @brief Guarded per-CPU Interrupt Stack Table 1 stacks for double-fault (`#DF`) isolation.
inline GuardedStack<4096> g_cpuIst1Stacks[victorios::smp::kMaxSmpCpus] { };

/// @brief Guarded per-CPU Interrupt Stack Table 2 stacks for Non-Maskable Interrupt (`#NMI`).
inline GuardedStack<4096> g_cpuIst2Stacks[victorios::smp::kMaxSmpCpus] { };

/// @brief Guarded per-CPU Interrupt Stack Table 3 stacks for Machine Check (`#MC`) isolation.
inline GuardedStack<4096> g_cpuIst3Stacks[victorios::smp::kMaxSmpCpus] { };

/// @brief Guarded per-CPU Interrupt Stack Table 4 stacks for debug trap (`#DB`) isolation.
inline GuardedStack<4096> g_cpuIst4Stacks[victorios::smp::kMaxSmpCpus] { };

/// @brief Ring-0 scratch buffer holding the copied `ExecImage` payload to avoid `SMAP` and `TOCTOU` races.
alignas(16) inline uint8_t g_execElfBuf[victorios::abi::kMaxExecImageBytes] { };
/// @brief Shared cache of immutable read-only frames for ramdisk `ET_DYN` `ELF64` binaries.
inline victorios::mm::ElfRoPageCache g_ramdiskElfRoCache { };

/// @brief Shared permanently-retained zero page mapped `CoW` for pure-zero `.bss` pages.
inline uint64_t g_zeroPagePhys = 0ULL;

/// @brief Shared permanently-retained read-only `vDSO` clock page physical address.
inline uint64_t g_vdsoPagePhys = 0ULL;

/// @brief Non-IRQ spinlock serialising `handleExecImage` scratch buffers with `IF=1`.
inline victorios::smp::SpinLock<victorios::smp::LockLevel::L1_ProcessTable>
    g_execLock;

/// @brief Dedicated idle Thread Control Blocks for Application Processors (`AP`).
inline victorios::sched::ThreadControlBlock g_apIdleThreads[victorios::smp::kMaxSmpCpus] { };

/// @brief Outgoing thread awaiting `onCpu` release after `switchContext()` on each CPU.
alignas(64) inline victorios::sched::ThreadControlBlock* g_cpuPendingRelease[victorios::smp::kMaxSmpCpus] { };

/// @brief Non-zero while `AP` cores actively schedule Ring-3 user threads.
inline volatile uint32_t g_apSchedulingEnabled = 0U;

/// @brief Per-CPU flag set while an `AP` core waits halted in its idle loop.
alignas(64) inline volatile uint8_t g_apCpuIdle[victorios::smp::kMaxSmpCpus] { };

/// @brief Round-robin cursor assigning initial `affinityCpu` for forked/spawned user threads.
inline volatile uint32_t g_nextUserCpuRr = 1U;

/// @brief Count of context switches into Ring-3 user threads executed on `AP` cores.
inline volatile uint64_t g_apUserSwitches = 0ULL;

/// @brief Guarded 16 kB Ring-0 kernel stacks for Application Processor (`AP`) idle loops.
inline GuardedStack<16384> g_apKernelStacks[victorios::smp::kMaxSmpCpus] { };

/// @brief Mapping from hardware `LAPIC` ID to logical CPU index.
inline uint8_t g_lapicToCpuId[256] { };

/// @brief Hardware `LAPIC` ID stored per logical CPU index.
inline uint8_t g_cpuLapicIds[victorios::smp::kMaxSmpCpus] { };

/// @brief Atomic online flags indexed by logical CPU identifier.
inline volatile uint8_t g_cpuOnline[victorios::smp::kMaxSmpCpus] { };

/// @brief Per-CPU count of received reschedule inter-processor interrupts (`IPI`).
inline volatile uint64_t g_cpuRescheduleIpiCount[victorios::smp::kMaxSmpCpus] { };

/// @brief Number of logical CPUs currently online.
inline volatile uint32_t g_onlineCpuCount = 0U;

/// @brief Number of enabled CPUs reported by `ACPI` `MADT`.
inline uint32_t g_configuredCpuCount = 1U;

/// @brief Global synchronous `TLB` shootdown coordination state.
inline victorios::smp::TlbShootdownState g_tlbShootdown { };

/// @brief Last loaded `CR3` physical root per logical CPU for shootdown filtering.
alignas(64) inline uint64_t g_cpuActiveCr3[victorios::smp::kMaxSmpCpus] { };

/// @brief Last written `IA32_FS_BASE` value per logical CPU.
alignas(64) inline uint64_t g_cpuActiveFsBase[victorios::smp::kMaxSmpCpus] { };

/// @brief Valid flags indicating `g_cpuActiveFsBase` matches hardware `IA32_FS_BASE`.
alignas(64) inline bool g_cpuActiveFsBaseValid[victorios::smp::kMaxSmpCpus] { };

/// @brief Maximum hardware `PCID` slots tracked per logical CPU (`0` unused, `1..6` servers, `7..134` users).
inline constexpr size_t kTrackedPcidCount = 136U;

/// @brief True when `CPUID` advertises `PCID` and `CR4.PCIDE` is enabled.
inline bool g_hasPcid = false;

/// @brief Per-CPU cached physical PML4 associated with each tracked `PCID` slot.
alignas(64) inline uint64_t g_cpuPcidCr3[victorios::smp::kMaxSmpCpus][kTrackedPcidCount] { };

/// @brief Per-CPU thread currently owning hardware `FPU`/`SSE` register state.
alignas(64) inline victorios::sched::ThreadControlBlock* g_cpuFpuOwner[victorios::smp::kMaxSmpCpus] { };

/// @brief Global kernel entropy pool backing `SyscallNumber::GetEntropy`.
inline victorios::sys::EntropyPool g_entropyPool { };

/// @brief Non-zero when `CPUID` reports `RDRAND` instruction support.
inline bool g_hasRdrand = false;

/// @brief Non-zero when `CPUID` reports `RDSEED` instruction support.
inline bool g_hasRdseed = false;

/// @brief Lock-free timestamp jitter accumulator mixed by hardware interrupts.
inline uint64_t g_irqJitterAccum = 0ULL;

/// @brief Monotonic count of interrupt jitter samples folded into `g_irqJitterAccum`.
inline uint64_t g_irqJitterCount = 0ULL;

/// @brief Interrupt-safe spinlock used for the boot-time `SMP` contention self-test.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L4_Scheduler, X86IrqPolicy>
    g_smpTestLock;

/// @brief Flag signalling online `AP` cores to execute the `SMP` spinlock self-test.
inline volatile uint32_t g_smpLockTestActive = 0U;

/// @brief Count of CPUs that completed the `SMP` spinlock contention self-test.
inline volatile uint32_t g_smpLockTestFinishedCpus = 0U;

/// @brief Shared counter incremented under `g_smpTestLock` during the `SMP` self-test.
inline volatile uint64_t g_smpTestSharedCounter = 0ULL;

/// @brief Physical address of the `AP` real-mode bootstrap trampoline page.
inline constexpr uint64_t kApTrampolinePhys = 0x8000ULL;

/// @brief Physical address of the `AP` bootstrap mailbox inside the trampoline page.
inline constexpr uint64_t kApMailboxPhys = 0x8F00ULL;

/// @brief Number of locked counter increments executed per CPU in the `SMP` self-test.
inline constexpr uint64_t kSmpLockTestIterations = 1000ULL;

/// @brief Bootstrap reference to the BSP `TSS` slot.
inline auto& g_tss = g_cpuTss[0];

/// @brief Bootstrap reference to the BSP `GDT` slot.
inline auto& g_gdt = g_cpuGdt[0];

/// @brief Active kernel root PML4 physical address.
inline uint64_t g_kernelPml4Phys = 0ULL;

/// @brief Global round-robin thread scheduler.
inline victorios::sched::Scheduler g_scheduler;

/// @brief Thread Control Block (TCB) for the bootstrap thread.
inline victorios::sched::ThreadControlBlock g_bootstrapThread { };

/// @brief Thread Control Block for preemptive worker thread A.
inline victorios::sched::ThreadControlBlock g_workerAThread { };

/// @brief Thread Control Block for preemptive worker thread B.
inline victorios::sched::ThreadControlBlock g_workerBThread { };

/// @brief Thread Control Block for the Ring-3 smoke test thread.
inline victorios::sched::ThreadControlBlock g_userThread { };

/// @brief Global registry of kernel Endpoint and shared MemoryFrame objects.
inline victorios::ipc::ObjectTable g_objectTable;

/// @brief Global registry of capability-backed shared physical frame arrays.
inline victorios::mm::SharedRegionTable<> g_sharedRegions;

/// @brief Active KernelPageBackend pointer available to syscallDispatch for frame mapping.
inline KernelPageBackend* g_activePageBackend = nullptr;

/// @brief Root capability table owned by init.elf.
inline victorios::ipc::CNode g_initCNode;

/// @brief Root capability table owned by client.elf.
inline victorios::ipc::CNode g_clientCNode;

/// @brief Root capability tables owned by drv.elf, blk.elf, vfs.elf, net.elf, posix.elf, and m5client.elf.
inline victorios::ipc::CNode g_m5CNodes[6] { };

/// @brief Thread Control Block for the Ring-3 init server thread.
inline victorios::sched::ThreadControlBlock g_initThread { };

/// @brief Thread Control Block for the Ring-3 client thread.
inline victorios::sched::ThreadControlBlock g_clientThread { };

/// @brief Thread Control Blocks for drv.elf, blk.elf, vfs.elf, net.elf, posix.elf, and m5client.elf.
inline victorios::sched::ThreadControlBlock g_m5Threads[6] { };

/// @brief Dedicated Thread Control Blocks for one `M6` server, client, and supervisor boot pass.
inline victorios::sched::ThreadControlBlock g_m6Threads[7] { };

/// @brief Pool of Thread Control Blocks for Ring-3 threads created via ProcSpawn.
inline victorios::sched::ThreadControlBlock g_spawnedThreads[kMaxSpawnedUserThreads] { };

/// @brief Number of threads allocated from g_spawnedThreads.
inline size_t g_spawnedThreadCount = 0U;

/// @brief Next monotonic thread identifier assigned by ProcSpawn.
inline uint64_t g_nextUserTid = 100ULL;

/// @brief Active Local Advanced Programmable Interrupt Controller (APIC) driver instance.
inline victorios::hal::LocalApic<victorios::hal::VolatileMmio> g_lapic;

/// @brief Active Input/Output Advanced Programmable Interrupt Controller (`IOAPIC`) driver instance.
inline victorios::hal::IoApic<victorios::hal::VolatileMmio> g_ioApic;

/// @brief True once `g_ioApic` has mapped and initialised hardware redirection pins.
inline bool g_ioApicReady = false;

/// @brief Assigned Global System Interrupt (`GSI`) number for the `e1000` `NIC`, or invalid when absent.
inline uint32_t g_nicIrqGsi = UINT32_MAX;

/// @brief Unconsumed hardware interrupt counts indexed by `GSI`.
inline volatile uint64_t g_irqPendingCount[victorios::arch::kMaxIoApicIrqs] { };

/// @brief Total hardware interrupts observed per `GSI`.
inline volatile uint64_t g_irqTotalCount[victorios::arch::kMaxIoApicIrqs] { };

/// @brief Count of Copy-on-Write (`CoW`) page faults resolved since boot.
inline volatile uint64_t g_cowFaultCount = 0ULL;

/// @brief Count of process clones performed using `cloneUserSpaceCow()`.
inline volatile uint64_t g_cowForkCount = 0ULL;

/// @brief Count of int3 breakpoint exceptions caught by the IDT handler.
inline volatile uint64_t g_breakpointCount = 0ULL;

/// @brief Count of periodic LAPIC timer interrupts handled on vector 32.
inline volatile uint64_t g_timerTicks = 0ULL;

/// @brief Whole-second offset added to monotonic ticks to form kernel `CLOCK_REALTIME`.
inline int64_t g_realtimeSecOffset = 1700000000LL;

/// @brief Sub-second nanosecond offset (`0..999999999`) added to monotonic ticks for `CLOCK_REALTIME`.
inline int64_t g_realtimeNsecOffset = 0LL;

/// @brief Read current `CLOCK_REALTIME` seconds and nanoseconds from ticks and wall-clock offset.
/// @param outSec Output seconds since `1970-01-01T00:00:00Z`.
/// @param outNsec Output nanoseconds within the second (`0..999999999`).
inline void readKernelRealtime(int64_t& outSec, int64_t& outNsec) noexcept
{
    victorios::smp::ScopedLockGuard guard(g_wallClockLock);
    const uint64_t ticks = g_timerTicks;
    const int64_t monoSec = static_cast<int64_t>(ticks / kTimerHz);
    const int64_t monoNsec = static_cast<int64_t>((ticks % kTimerHz) * kNsPerTick);
    int64_t sec = g_realtimeSecOffset + monoSec;
    int64_t nsec = g_realtimeNsecOffset + monoNsec;
    if (nsec >= 1000000000LL) {
        nsec -= 1000000000LL;
        sec += 1LL;
    }
    if (sec < 0LL) {
        sec = 0LL;
        nsec = 0LL;
    }
    outSec = sec;
    outNsec = nsec;
}

/// @brief Publish current monotonic and wall-clock time to the shared read-only `vDSO` page (caller holds `g_wallClockLock`).
/// @param ticks Monotonic kernel timer tick snapshot.
inline void publishVdsoClockUnlocked(uint64_t ticks) noexcept
{
    if (g_vdsoPagePhys == 0ULL || g_activePageBackend == nullptr)
        return;
    auto* page = static_cast<victorios::abi::VdsoClockData*>(
        g_activePageBackend->physToVirt(g_vdsoPagePhys));
    if (page == nullptr)
        return;
    const int64_t monoSec = static_cast<int64_t>(ticks / kTimerHz);
    const int64_t monoNsec = static_cast<int64_t>((ticks % kTimerHz) * kNsPerTick);
    int64_t sec = g_realtimeSecOffset + monoSec;
    int64_t nsec = g_realtimeNsecOffset + monoNsec;
    if (nsec >= 1000000000LL) {
        nsec -= 1000000000LL;
        sec += 1LL;
    }
    if (sec < 0LL) {
        sec = 0LL;
        nsec = 0LL;
    }
    victorios::abi::vdsoWriteBegin(*page);
    page->magic = victorios::abi::kVdsoMagic;
    page->version = victorios::abi::kVdsoVersion;
    page->timerTicks = ticks;
    page->timerHz = kTimerHz;
    page->wallSecBase = sec;
    page->wallNsecBase = nsec;
    page->wallTickBase = ticks;
    page->tscFreqHz = 0ULL;
    page->onlineCpus = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_RELAXED);
    victorios::abi::vdsoWriteEnd(*page);
}

/// @brief Lock `g_wallClockLock` and publish `vDSO` clock state safely.
/// @param ticks Monotonic kernel timer tick snapshot.
inline void publishVdsoClock(uint64_t ticks) noexcept
{
    victorios::smp::ScopedLockGuard guard(g_wallClockLock);
    publishVdsoClockUnlocked(ticks);
}

/// @brief Map the permanent read-only `vDSO` clock page into `userPml4Phys`.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param userPml4Phys Physical root `PML4` address of the target user process.
/// @return True when mapped read-only with user and no-execute flags.
inline bool mapVdsoIntoUserSpace(
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    uint64_t userPml4Phys) noexcept
{
    if (g_vdsoPagePhys == 0ULL)
        return true;
    return userSpace.mapSharedRegion(userPml4Phys, victorios::mm::kUserVdsoPageAddr,
        g_vdsoPagePhys, victorios::mm::kPageSize4K, false);
}

/// @brief Update the kernel `CLOCK_REALTIME` offset relative to current monotonic ticks.
/// @param targetSec Non-negative Coordinated Universal Time (`UTC`) seconds.
/// @param targetNsec Nanoseconds within the second (`0..999999999`).
inline void setKernelRealtime(int64_t targetSec, int64_t targetNsec) noexcept
{
    victorios::smp::ScopedLockGuard guard(g_wallClockLock);
    const uint64_t ticks = g_timerTicks;
    const int64_t monoSec = static_cast<int64_t>(ticks / kTimerHz);
    const int64_t monoNsec = static_cast<int64_t>((ticks % kTimerHz) * kNsPerTick);
    int64_t diffSec = targetSec - monoSec;
    int64_t diffNsec = targetNsec - monoNsec;
    if (diffNsec < 0LL) {
        diffNsec += 1000000000LL;
        diffSec -= 1LL;
    }
    g_realtimeSecOffset = diffSec;
    g_realtimeNsecOffset = diffNsec;
    publishVdsoClockUnlocked(ticks);
}

/// @brief Flag enabling preemptive scheduler context switches on timer ticks.
inline volatile bool g_preemptEnabled = false;

/// @brief Iteration counter incremented by worker thread A.
inline volatile uint64_t g_workerACount = 0ULL;

/// @brief Iteration counter incremented by worker thread B.
inline volatile uint64_t g_workerBCount = 0ULL;

/// @brief Flag enabling canonical line editing inside interactive QEMU sessions.
inline bool g_interactiveConsole = false;

/// @brief Line buffer holding edited serial input bytes before delivery.
inline char g_consoleLineBuf[256] { };

/// @brief Total valid byte count buffered in `g_consoleLineBuf`.
inline size_t g_consoleLineLen = 0U;

/// @brief Next unread byte offset inside `g_consoleLineBuf`.
inline size_t g_consoleLinePos = 0U;

/// @brief Flag indicating a complete line is ready for `ReadConsole`.
inline bool g_consoleLineReady = false;

/// @brief Flag disabling canonical line editing and echo for raw terminal tools.
inline bool g_consoleRawMode = false;

/// @brief Small raw-mode input buffer filled during console readiness polls.
inline char g_consoleRawBuf[32] { };

/// @brief Total buffered byte count inside `g_consoleRawBuf`.
inline size_t g_consoleRawCount = 0U;

/// @brief Next unread offset inside `g_consoleRawBuf`.
inline size_t g_consoleRawPos = 0U;

/// @brief Flag set when the Ring-3 smoke test thread invokes kSysExit.
inline volatile bool g_userExited = false;

/// @brief Exit status passed by the Ring-3 smoke test thread to kSysExit.
inline volatile int64_t g_userExitCode = -1LL;

/// @brief Shared Communication Port 1 (COM1) serial console instance for early and fault logging.
inline const victorios::hal::SerialConsole<victorios::hal::X86PortIo> g_console;

/// @brief Poll canonical line input into `g_consoleLineBuf` and report end-of-file when `Ctrl-D` arrives.
/// @param outEof Output true when `Ctrl-D` ends input on an empty line.
inline void pollCanonicalConsoleInput(bool& outEof) noexcept
{
    outEof = false;
    if (g_consoleLineReady)
        return;
    char ch = '\0';
    while (g_console.tryReadChar(ch)) {
        const uint8_t uch = static_cast<uint8_t>(ch);
        if (ch == '\n' || ch == '\r') {
            g_console.writeChar('\n');
            if (g_consoleLineLen < sizeof(g_consoleLineBuf))
                g_consoleLineBuf[g_consoleLineLen++] = '\n';
            g_consoleLineReady = true;
            break;
        }
        if (uch == 0x7FU || ch == '\b') {
            if (g_consoleLineLen > 0U) {
                --g_consoleLineLen;
                g_console.writeString("\b \b");
            }
            continue;
        }
        if (uch == 0x04U && g_consoleLineLen == 0U) {
            outEof = true;
            break;
        }
        if (uch == 0x03U) {
            g_console.writeString("^C\n");
            g_consoleLineLen = 0U;
            g_consoleLinePos = 0U;
            g_consoleLineBuf[g_consoleLineLen++] = '\n';
            g_consoleLineReady = true;
            break;
        }
        if ((uch >= 0x20U || ch == '\t') && (g_consoleLineLen + 2U < sizeof(g_consoleLineBuf))) {
            g_consoleLineBuf[g_consoleLineLen++] = ch;
            g_console.writeChar(ch);
        }
    }
}

/// @brief Halt the CPU forever with interrupts disabled.
[[noreturn]] inline void haltForever() noexcept
{
    for (;;) {
        asm volatile("cli; hlt");
    }
}

/// @brief Write the QEMU isa-debug-exit status code and halt the machine.
/// @param exitCode Byte code to write to kQemuDebugExitPort.
[[noreturn]] inline void shutdownWithExitCode(uint8_t exitCode) noexcept
{
    victorios::hal::X86PortIo::writeByte(victorios::hal::kQemuDebugExitPort, exitCode);
    haltForever();
}

/// @brief Read a 64-bit Model-Specific Register (MSR).
/// @param msr 32-bit MSR address.
/// @return 64-bit MSR value.
inline uint64_t readMsr(uint32_t msr) noexcept
{
    uint32_t low = 0U;
    uint32_t high = 0U;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(msr));
    return (static_cast<uint64_t>(high) << 32U) | low;
}

/// @brief Write a 64-bit value to a Model-Specific Register (MSR).
/// @param msr 32-bit MSR address.
/// @param value 64-bit value to write.
inline void writeMsr(uint32_t msr, uint64_t value) noexcept
{
    const uint32_t low = static_cast<uint32_t>(value);
    const uint32_t high = static_cast<uint32_t>(value >> 32U);
    asm volatile("wrmsr" : : "a"(low), "d"(high), "c"(msr));
}

/// @brief Clear cached `PCID` mappings matching `pml4` (or all when `pml4` is zero or kernel).
/// @param pml4 Physical root PML4 address invalidated, or zero for all entries.
inline void invalidatePcidCache(uint64_t pml4) noexcept
{
    const bool all = (pml4 == 0ULL || pml4 == g_kernelPml4Phys);
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        for (size_t p = 1U; p < kTrackedPcidCount; ++p) {
            if (all || g_cpuPcidCr3[cpu][p] == pml4)
                __atomic_store_n(&g_cpuPcidCr3[cpu][p], 0ULL, __ATOMIC_RELEASE);
        }
    }
}

/// @brief Load `CR3` (with `PCID` `NOFLUSH` when valid) and publish the active root.
/// @param targetPml4 Physical base address of the target PML4 table.
/// @param pcid Optional 12-bit hardware `PCID` (`0` when unassigned).
/// @param forceFlush True to force a `TLB` flush even when `PCID` already matches `targetPml4`.
inline void loadCr3AndTrack(uint64_t targetPml4, uint16_t pcid = 0U, bool forceFlush = true) noexcept
{
    const uint64_t purePml4 = targetPml4 & ~0xFFFULL;
    uint32_t cpuId = 0U;
    if (__atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE) > 1U) {
        uint64_t id = 0ULL;
        asm volatile("mov %%gs:16, %0" : "=r"(id));
        cpuId = id < victorios::smp::kMaxSmpCpus ? static_cast<uint32_t>(id) : 0U;
    }
    __atomic_store_n(&g_cpuActiveCr3[cpuId], purePml4, __ATOMIC_SEQ_CST);
    if (g_hasPcid && pcid > 0U && pcid < kTrackedPcidCount) {
        const uint64_t cached = __atomic_load_n(&g_cpuPcidCr3[cpuId][pcid], __ATOMIC_SEQ_CST);
        if (!forceFlush && cached == purePml4) {
            const uint64_t cr3Val = purePml4 | static_cast<uint64_t>(pcid) | (1ULL << 63U);
            asm volatile("mov %0, %%cr3" : : "r"(cr3Val) : "memory");
            return;
        }
        __atomic_store_n(&g_cpuPcidCr3[cpuId][pcid], purePml4, __ATOMIC_SEQ_CST);
        const uint64_t cr3Val = purePml4 | static_cast<uint64_t>(pcid);
        asm volatile("mov %0, %%cr3" : : "r"(cr3Val) : "memory");
        return;
    }
    asm volatile("mov %0, %%cr3" : : "r"(purePml4) : "memory");
}

/// @brief Write `IA32_FS_BASE` only when it differs from the per-CPU cached value.
/// @param fsBase Canonical lower-half `FS` base value to load.
inline void writeFsBaseIfNeeded(uint64_t fsBase) noexcept
{
    uint32_t cpuId = 0U;
    if (__atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE) > 1U) {
        uint64_t id = 0ULL;
        asm volatile("mov %%gs:16, %0" : "=r"(id));
        cpuId = id < victorios::smp::kMaxSmpCpus ? static_cast<uint32_t>(id) : 0U;
    }
    if (g_cpuActiveFsBaseValid[cpuId] && g_cpuActiveFsBase[cpuId] == fsBase)
        return;
    writeMsr(victorios::abi::kMsrFsBase, fsBase);
    g_cpuActiveFsBase[cpuId] = fsBase;
    g_cpuActiveFsBaseValid[cpuId] = true;
}

/// @brief Load CR3 when the target PML4 differs from the currently active page table root.
/// @param targetPml4 Physical base address of the target PML4 table.
/// @param pcid Optional 12-bit hardware `PCID` (`0` when unassigned).
inline void switchAddressSpaceIfNeeded(uint64_t targetPml4, uint16_t pcid = 0U) noexcept
{
    if (targetPml4 == 0ULL)
        return;
    const uint64_t purePml4 = targetPml4 & ~0xFFFULL;
    uint32_t cpuId = 0U;
    if (__atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE) > 1U) {
        uint64_t id = 0ULL;
        asm volatile("mov %%gs:16, %0" : "=r"(id));
        cpuId = id < victorios::smp::kMaxSmpCpus ? static_cast<uint32_t>(id) : 0U;
    }
    const uint64_t cachedCr3 = __atomic_load_n(&g_cpuActiveCr3[cpuId], __ATOMIC_RELAXED);
    if (cachedCr3 == purePml4)
        return;
    if (cachedCr3 == 0ULL) {
        uint64_t activeCr3 = 0ULL;
        asm volatile("mov %%cr3, %0" : "=r"(activeCr3));
        if ((activeCr3 & ~0xFFFULL & ~(1ULL << 63U)) == purePml4)
            return;
    }
    loadCr3AndTrack(purePml4, pcid, false);
}

/// @brief Print an unsigned 32-bit integer in decimal to `COM1`.
/// @param value Decimal value to print.
inline void writeDecimalU32(uint32_t value) noexcept
{
    char buf[12] { };
    size_t len = 0U;
    if (value == 0U) {
        g_console.writeChar('0');
        return;
    }
    while (value > 0U && len < sizeof(buf)) {
        buf[len++] = static_cast<char>('0' + (value % 10U));
        value /= 10U;
    }
    while (len > 0U)
        g_console.writeChar(buf[--len]);
}

/// @brief Query the logical CPU identifier for the executing core via `%gs:16`.
/// @return Logical CPU index in `[0, kMaxSmpCpus)`.
inline uint32_t currentCpuId() noexcept
{
    if (__atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE) <= 1U)
        return 0U;
    uint64_t id = 0ULL;
    asm volatile("mov %%gs:16, %0" : "=r"(id));
    return id < victorios::smp::kMaxSmpCpus ? static_cast<uint32_t>(id) : 0U;
}

/// @brief Enable `CR0.WP`, `EFER.NXE`, `CR4.SMEP`, `CR4.SMAP`, and `CR4.UMIP` when supported.
inline void enableCpuSecurityFeatures() noexcept
{
    uint64_t cr0 = 0ULL;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= (1ULL << 16U); // CR0.WP
    asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");

    writeMsr(victorios::abi::kMsrEfer,
        readMsr(victorios::abi::kMsrEfer) | victorios::abi::kEferNxeBit);

    uint32_t maxLeaf = 0U;
    uint32_t dummyB = 0U;
    uint32_t dummyC = 0U;
    uint32_t dummyD = 0U;
    asm volatile("cpuid" : "=a"(maxLeaf), "=b"(dummyB), "=c"(dummyC), "=d"(dummyD) : "a"(0U), "c"(0U));
    if (maxLeaf >= 1U) {
        uint32_t eax1 = 1U;
        uint32_t ebx1 = 0U;
        uint32_t ecx1 = 0U;
        uint32_t edx1 = 0U;
        asm volatile("cpuid" : "+a"(eax1), "=b"(ebx1), "+c"(ecx1), "=d"(edx1));
        g_hasRdrand = (ecx1 & (1U << 30U)) != 0U;
        if ((ecx1 & (1U << 17U)) != 0U) {
            uint64_t activeCr3 = 0ULL;
            asm volatile("mov %%cr3, %0" : "=r"(activeCr3));
            if ((activeCr3 & 0xFFFULL) == 0ULL) {
                uint64_t cr4 = 0ULL;
                asm volatile("mov %%cr4, %0" : "=r"(cr4));
                cr4 |= (1ULL << 17U); // CR4.PCIDE
                asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
                g_hasPcid = true;
            }
        }
    }
    if (maxLeaf >= 7U) {
        uint32_t eax7 = 7U;
        uint32_t ebx7 = 0U;
        uint32_t ecx7 = 0U;
        uint32_t edx7 = 0U;
        asm volatile("cpuid" : "+a"(eax7), "=b"(ebx7), "+c"(ecx7), "=d"(edx7));
        g_hasRdseed = (ebx7 & (1U << 18U)) != 0U;
        uint64_t cr4 = 0ULL;
        asm volatile("mov %%cr4, %0" : "=r"(cr4));
        bool updated = false;
        if ((ecx7 & (1U << 2U)) != 0U) {
            cr4 |= (1ULL << 11U); // CR4.UMIP
            updated = true;
        }
        if ((ebx7 & (1U << 7U)) != 0U) {
            cr4 |= (1ULL << 20U); // CR4.SMEP
            updated = true;
        }
        if ((ebx7 & (1U << 20U)) != 0U) {
            cr4 |= (1ULL << 21U); // CR4.SMAP
            g_smapEnabled = 1U;
            updated = true;
        }
        if (updated)
            asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
    }
}

/// @brief Read one 64-bit random word using `CPUID`-verified `RDSEED` or `RDRAND`.
/// @param out Output random 64-bit value.
/// @return True when hardware supplied a valid random word.
inline bool readHardwareRandom64(uint64_t& out) noexcept
{
    if (g_hasRdseed) {
        for (uint32_t attempt = 0U; attempt < 8U; ++attempt) {
            uint64_t val = 0ULL;
            uint8_t ok = 0U;
            asm volatile("rdseed %0; setc %1" : "=r"(val), "=qm"(ok));
            if (ok != 0U) {
                out = val;
                return true;
            }
        }
    }
    if (g_hasRdrand) {
        for (uint32_t attempt = 0U; attempt < 10U; ++attempt) {
            uint64_t val = 0ULL;
            uint8_t ok = 0U;
            asm volatile("rdrand %0; setc %1" : "=r"(val), "=qm"(ok));
            if (ok != 0U) {
                out = val;
                return true;
            }
        }
    }
    return false;
}

/// @brief Read the current `RDTSC` timestamp counter value.
/// @return 64-bit timestamp counter reading.
inline uint64_t readTsc64() noexcept
{
    uint32_t lo = 0U;
    uint32_t hi = 0U;
    asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<uint64_t>(hi) << 32U) | static_cast<uint64_t>(lo);
}

/// @brief Fold interrupt arrival timestamp jitter into `g_irqJitterAccum` without locks.
inline void mixInterruptJitter() noexcept
{
    const uint64_t tsc = readTsc64();
    const uint64_t cnt = __atomic_fetch_add(&g_irqJitterCount, 1ULL, __ATOMIC_RELAXED);
    const uint64_t mixed = (tsc ^ (tsc << 13U) ^ (tsc >> 7U)) + cnt * 0x9E3779B97F4A7C15ULL;
    __atomic_fetch_xor(&g_irqJitterAccum, mixed, __ATOMIC_RELAXED);
}

/// @brief Seed the global kernel `ChaCha20` `CSPRNG` from `BootInfo`, hardware randomness, and jitter.
/// @param bootInfo Optional validated bootloader handoff structure.
inline void seedKernelEntropy(const victorios::boot::BootInfo* bootInfo) noexcept
{
    victorios::smp::ScopedLockGuard entropyGuard(g_entropyLock);
    if (bootInfo != nullptr) {
        g_entropyPool.reseedBytes(bootInfo->bootEntropy, sizeof(bootInfo->bootEntropy));
        const uint64_t meta[3] {
            bootInfo->pml4PhysicalBase,
            bootInfo->acpiRsdpPhysical,
            bootInfo->totalUsableBytes,
        };
        g_entropyPool.reseedBytes(reinterpret_cast<const uint8_t*>(meta), sizeof(meta));
    }
    uint64_t hwWords[4] { };
    for (size_t i = 0U; i < 4U; ++i) {
        uint64_t val = 0ULL;
        if (readHardwareRandom64(val))
            hwWords[i] = val;
        else
            hwWords[i] = readTsc64();
    }
    g_entropyPool.reseedBytes(reinterpret_cast<const uint8_t*>(hwWords), sizeof(hwWords));
    victorios::mm::zeroizeBytes(hwWords, sizeof(hwWords));
}

/// @brief Fill `dst[0..len)` from the kernel `ChaCha20` `CSPRNG` under `g_entropyLock`.
/// @param dst Destination kernel buffer.
/// @param len Byte length (`<= kMaxGetEntropyBytes`).
/// @return True when random bytes were generated cleanly.
inline bool kernelRandomBytes(uint8_t* dst, size_t len) noexcept
{
    uint64_t extra[5] {
        readTsc64(),
        g_timerTicks,
        __atomic_load_n(&g_irqJitterAccum, __ATOMIC_RELAXED),
        __atomic_load_n(&g_irqJitterCount, __ATOMIC_RELAXED),
        0ULL,
    };
    uint64_t hwWord = 0ULL;
    if (readHardwareRandom64(hwWord))
        extra[4] = hwWord;

    bool filled = false;
    {
        victorios::smp::ScopedLockGuard entropyGuard(g_entropyLock);
        g_entropyPool.reseedBytes(reinterpret_cast<const uint8_t*>(extra), sizeof(extra));
        filled = g_entropyPool.fillBytes(dst, len);
    }
    victorios::mm::zeroizeBytes(extra, sizeof(extra));
    return filled;
}

/// @brief Return one 64-bit random integer from the kernel `ChaCha20` `CSPRNG`.
/// @return Fresh 64-bit random value.
inline uint64_t kernelRandomU64() noexcept
{
    uint64_t val = 0ULL;
    (void)kernelRandomBytes(reinterpret_cast<uint8_t*>(&val), sizeof(val));
    return val;
}

/// @brief Compute a page-aligned randomized anonymous `mmap` or position-independent base address.
/// @return Randomized virtual base inside `[kUserMmapBase, kUserMmapBase + 64 GB)`.
inline uint64_t randomizeMmapBase() noexcept
{
    const uint64_t pageOffset = kernelRandomU64() & 0xFFFFFFULL;
    return victorios::mm::kUserMmapBase + (pageOffset << 12U);
}

/// @brief Compute a page-aligned randomized Ring-3 stack top inside the demand-growth window.
/// @return Randomized exclusive upper stack address in `[kUserStackTop - 252 kB, kUserStackTop]`.
inline uint64_t randomizeUserStackTop() noexcept
{
    const uint64_t slidePages = kernelRandomU64() & 0x3FULL;
    return victorios::mm::kUserStackTop - (slidePages * victorios::mm::kPageSize4K);
}

/// @brief Copy `len` bytes from Ring-3 address `uSrc` into kernel buffer `kDst`.
/// @param kDst Non-null kernel destination pointer.
/// @param uSrc Canonical Ring-3 source virtual address.
/// @param len Byte length to copy.
/// @return True when all bytes copied cleanly without faulting.
inline bool copyFromUser(void* kDst, uint64_t uSrc, size_t len) noexcept
{
    if (kDst == nullptr)
        return false;
    if (len == 0U)
        return true;
    if (!victorios::abi::isCanonicalUserAddress(uSrc)
        || static_cast<uint64_t>(len) > (victorios::mm::kUserCanonicalLimit - uSrc))
        return false;
    return userCopyBytesAsm(kDst, reinterpret_cast<const void*>(static_cast<uintptr_t>(uSrc)),
               len, static_cast<uint64_t>(g_smapEnabled))
        != 0ULL;
}

/// @brief Copy `len` bytes from kernel buffer `kSrc` into Ring-3 address `uDst`.
/// @param uDst Canonical Ring-3 destination virtual address.
/// @param kSrc Non-null kernel source pointer.
/// @param len Byte length to copy.
/// @return True when all bytes copied cleanly without faulting.
inline bool copyToUser(uint64_t uDst, const void* kSrc, size_t len) noexcept
{
    if (kSrc == nullptr)
        return false;
    if (len == 0U)
        return true;
    if (!victorios::abi::isCanonicalUserAddress(uDst)
        || static_cast<uint64_t>(len) > (victorios::mm::kUserCanonicalLimit - uDst))
        return false;
    return userCopyBytesAsm(reinterpret_cast<void*>(static_cast<uintptr_t>(uDst)), kSrc,
               len, static_cast<uint64_t>(g_smapEnabled))
        != 0ULL;
}

/// @brief Copy one trivially copyable value from Ring 3 into kernel memory.
/// @tparam T Object type copied from user memory.
/// @param out Destination object in kernel memory.
/// @param uSrc Canonical Ring-3 source virtual address.
/// @return True when the entire object copied cleanly.
template <typename T>
inline bool copyFromUserObj(T& out, uint64_t uSrc) noexcept
{
    return copyFromUser(&out, uSrc, sizeof(T));
}

/// @brief Copy one trivially copyable value from kernel memory into Ring 3.
/// @tparam T Object type copied to user memory.
/// @param uDst Canonical Ring-3 destination virtual address.
/// @param val Source object in kernel memory.
/// @return True when the entire object copied cleanly.
template <typename T>
inline bool copyToUserObj(uint64_t uDst, const T& val) noexcept
{
    return copyToUser(uDst, &val, sizeof(T));
}

/// @brief Copy a bounded null-terminated string from Ring 3 into kernel buffer `kDst`.
/// @param uSrc Canonical Ring-3 starting address of the C string.
/// @param kDst Destination kernel buffer receiving the null-terminated string.
/// @param kCap Capacity of `kDst` in bytes (must be positive).
/// @param outLen Output length excluding the trailing null terminator.
/// @return True when copied without faulting.
inline bool copyUserCString(uint64_t uSrc, char* kDst, size_t kCap, size_t& outLen) noexcept
{
    outLen = 0U;
    if (kDst == nullptr || kCap == 0U || !victorios::abi::isCanonicalUserAddress(uSrc))
        return false;
    size_t len = 0U;
    while (len + 1U < kCap) {
        char ch = '\0';
        if (!copyFromUser(&ch, uSrc + static_cast<uint64_t>(len), 1U))
            return false;
        if (ch == '\0')
            break;
        kDst[len++] = ch;
    }
    kDst[len] = '\0';
    outLen = len;
    return true;
}

/// @brief Safely load one aligned 32-bit word from Ring 3 with `#PF` fixup.
/// @param uAddr Canonical Ring-3 address.
/// @param outVal Destination 32-bit value in kernel memory.
/// @return True when loaded cleanly without faulting.
inline bool loadUserU32(uint64_t uAddr, uint32_t& outVal) noexcept
{
    if (!victorios::abi::isCanonicalUserAddress(uAddr)
        || sizeof(uint32_t) > (victorios::mm::kUserCanonicalLimit - uAddr))
        return false;
    return userLoadU32Asm(reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(uAddr)),
               &outVal, static_cast<uint64_t>(g_smapEnabled))
        != 0ULL;
}

/// @brief Invalidate a page range (or full `CR3`) locally and across matching peer CPUs.
/// @param targetCr3 Physical `CR3` owning modified mappings, or `g_kernelPml4Phys`/zero for all CPUs.
/// @param virtualStart Canonical virtual start address, or zero for a full `TLB` flush.
/// @param pageCount Positive count of contiguous 4 kB pages to invalidate.
inline void broadcastTlbShootdownRange(uint64_t targetCr3, uint64_t virtualStart,
    uint64_t pageCount) noexcept
{
    constexpr uint64_t kFullFlushPageThreshold = 32ULL;
    const uint64_t effectivePages = pageCount > 0ULL ? pageCount : 1ULL;
    const uint64_t alignedVa = virtualStart & ~(victorios::mm::kPageSize4K - 1ULL);

    if (virtualStart == 0ULL || effectivePages >= kFullFlushPageThreshold) {
        invalidatePcidCache(targetCr3);
        uint64_t cr3 = 0ULL;
        asm volatile("mov %%cr3, %0" : "=r"(cr3));
        cr3 &= ~(1ULL << 63U);
        asm volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
    } else {
        for (uint64_t i = 0ULL; i < effectivePages; ++i)
            asm volatile("invlpg (%0)" : : "r"(alignedVa + i * victorios::mm::kPageSize4K) : "memory");
    }

    const uint32_t online = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
    if (online <= 1U)
        return;

    asm volatile("mfence" : : : "memory");
    const uint32_t selfCpu = currentCpuId();
    const bool broadcastAll = (targetCr3 == 0ULL || targetCr3 == g_kernelPml4Phys);
    uint32_t targetMask = 0U;
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if (cpu == selfCpu || __atomic_load_n(&g_cpuOnline[cpu], __ATOMIC_ACQUIRE) == 0U)
            continue;
        if (broadcastAll
            || __atomic_load_n(&g_cpuActiveCr3[cpu], __ATOMIC_SEQ_CST) == targetCr3) {
            targetMask |= (1U << cpu);
        } else if (g_hasPcid && targetCr3 != 0ULL) {
            for (size_t p = 1U; p < kTrackedPcidCount; ++p) {
                if (__atomic_load_n(&g_cpuPcidCr3[cpu][p], __ATOMIC_SEQ_CST) == targetCr3)
                    __atomic_store_n(&g_cpuPcidCr3[cpu][p], 0ULL, __ATOMIC_SEQ_CST);
            }
        }
    }
    if (targetMask == 0U)
        return;

    // Keep interrupts enabled while acquiring g_tlbShootdownLock so peer shootdown IPIs still run.
    victorios::smp::ScopedLockGuard shootGuard(g_tlbShootdownLock);
    if (!g_tlbShootdown.begin(selfCpu, targetMask, targetCr3, alignedVa, effectivePages))
        return;

    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((targetMask & (1U << cpu)) != 0U)
            g_lapic.sendFixedIpi(g_cpuLapicIds[cpu], victorios::arch::kVectorIpiTlbShootdown);
    }

    constexpr uint64_t kMaxWaitSpins = 5000000ULL;
    for (uint64_t spin = 0ULL; spin < kMaxWaitSpins; ++spin) {
        if (g_tlbShootdown.isComplete())
            break;
        asm volatile("pause");
    }
    if (!g_tlbShootdown.finish())
        (void)g_tlbShootdown.abort();
}

/// @brief Invalidate one page (or full `CR3` when zero) locally and across all online `AP` cores.
/// @param virtualAddress Canonical virtual page address, or zero for a full `TLB` flush.
inline void broadcastTlbShootdown(uint64_t virtualAddress) noexcept
{
    broadcastTlbShootdownRange(g_kernelPml4Phys, virtualAddress, 1ULL);
}

/// @brief Wait approximately `iterations` pause cycles for `AP` startup delays.
/// @param iterations Bounded pause loop count.
inline void spinDelay(uint64_t iterations) noexcept
{
    for (uint64_t i = 0ULL; i < iterations; ++i)
        asm volatile("pause");
}

/// @brief Enable `x87` and `SSE2` in `CR0`/`CR4`, restricting `XCR0` to `0x3` to prevent `AVX` leakage.
inline void enableSse2() noexcept
{
    uint64_t cr0 = 0ULL;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    // Clear both CR0.EM (bit 2) and CR0.TS (bit 3) and set CR0.MP (bit 1).
    cr0 &= ~((1ULL << 2U) | (1ULL << 3U));
    cr0 |= (1ULL << 1U);
    asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");

    uint64_t cr4 = 0ULL;
    asm volatile("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ULL << 9U) | (1ULL << 10U);

    uint32_t eax = 1U;
    uint32_t ebx = 0U;
    uint32_t ecx = 0U;
    uint32_t edx = 0U;
    asm volatile("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx) : "c"(0U));
    const bool hasXsave = (ecx & (1U << 26U)) != 0U;
    if (hasXsave)
        cr4 |= (1ULL << 18U);
    asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");

    if (hasXsave) {
        // Restrict XCR0 to x87 | SSE (0x3) until per-thread xsave64/xrstor64 buffers exist.
        const uint32_t xcrLow = 0x3U;
        const uint32_t xcrHigh = 0U;
        asm volatile("xsetbv" : : "a"(xcrLow), "d"(xcrHigh), "c"(0U) : "memory");
    }

    uint32_t mxcsr = 0x1F80U;
    asm volatile("fninit; ldmxcsr %0" : : "m"(mxcsr));
}

/// @brief Set `CR0.TS` so any unexpected `FPU`/`SSE` instruction traps `#NM`.
inline void setCr0Ts() noexcept
{
    uint64_t cr0 = 0ULL;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    if ((cr0 & (1ULL << 3U)) == 0ULL) {
        cr0 |= (1ULL << 3U);
        asm volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");
    }
}

/// @brief Clear `CR0.TS` enabling `FPU`/`SSE` register access.
inline void clearCr0Ts() noexcept
{
    asm volatile("clts" : : : "memory");
}

/// @brief Clear any per-CPU lazy `FPU` ownership pointer referencing `thread`.
/// @param thread Thread control block exiting or being reclaimed.
inline void discardFpuOwnerIfMatching(const victorios::sched::ThreadControlBlock* thread) noexcept
{
    if (thread == nullptr)
        return;
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if (__atomic_load_n(&g_cpuFpuOwner[cpu], __ATOMIC_ACQUIRE) == thread) {
            __atomic_store_n(&g_cpuFpuOwner[cpu], nullptr, __ATOMIC_RELEASE);
            const_cast<victorios::sched::ThreadControlBlock*>(thread)->fpuOwnerCpu = -1;
        }
    }
}

/// @brief Activate or lazily defer hardware `FPU`/`SSE` ownership for `next`.
/// @param cpuId Current logical CPU index.
/// @param next Incoming thread scheduled on `cpuId`.
inline void activateFpuForThread(uint32_t cpuId,
    victorios::sched::ThreadControlBlock* next) noexcept
{
    if (next == nullptr || !next->isUser || next->isProtectedServer) {
        setCr0Ts();
        return;
    }
    victorios::sched::ThreadControlBlock* owner
        = __atomic_load_n(&g_cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE);
    if (owner == next) {
        clearCr0Ts();
        return;
    }
    clearCr0Ts();
    if (owner != nullptr && owner->isUser) {
        asm volatile("fxsave64 %0" : "=m"(owner->fxState));
        owner->hasFxState = true;
        owner->fpuOwnerCpu = -1;
    }
    if (next->hasFxState) {
        asm volatile("fxrstor64 %0" : : "m"(next->fxState));
    } else {
        victorios::mm::zeroizeFxState(next->fxState);
        asm volatile("fxrstor64 %0" : : "m"(next->fxState));
    }
    next->fpuOwnerCpu = static_cast<int8_t>(cpuId);
    __atomic_store_n(&g_cpuFpuOwner[cpuId], next, __ATOMIC_RELEASE);
}

/// @brief Send a reschedule `IPI` to all online Application Processors (`AP`).
inline void kickAllAps() noexcept
{
    const uint32_t online = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
    if (online <= 1U)
        return;
    const uint32_t selfCpu = currentCpuId();
    for (uint32_t cpu = 1U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if (cpu == selfCpu || __atomic_load_n(&g_cpuOnline[cpu], __ATOMIC_ACQUIRE) == 0U)
            continue;
        g_lapic.sendFixedIpi(g_cpuLapicIds[cpu], victorios::arch::kVectorIpiReschedule);
    }
}

/// @brief Send a reschedule `IPI` to an idle CPU best suited to run `target`.
/// @param target Optional newly runnable thread (`nullptr` wakes any idle peer CPU).
inline void kickIdleCpuForThread(const victorios::sched::ThreadControlBlock* target) noexcept
{
    if (__atomic_load_n(&g_apSchedulingEnabled, __ATOMIC_ACQUIRE) == 0U)
        return;
    const uint32_t online = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
    if (online <= 1U)
        return;
    const uint32_t selfCpu = currentCpuId();
    if (target != nullptr && target->pinToBsp) {
        if (selfCpu != 0U && __atomic_load_n(&g_apCpuIdle[0], __ATOMIC_ACQUIRE) != 0U)
            g_lapic.sendFixedIpi(g_cpuLapicIds[0], victorios::arch::kVectorIpiReschedule);
        return;
    }
    if (target != nullptr) {
        const uint32_t pref = target->affinityCpu % online;
        if (pref != selfCpu && pref < victorios::smp::kMaxSmpCpus
            && __atomic_load_n(&g_cpuOnline[pref], __ATOMIC_ACQUIRE) != 0U
            && __atomic_load_n(&g_apCpuIdle[pref], __ATOMIC_ACQUIRE) != 0U) {
            g_lapic.sendFixedIpi(g_cpuLapicIds[pref], victorios::arch::kVectorIpiReschedule);
            return;
        }
        if (pref == selfCpu && g_scheduler.cpuQueueCount(selfCpu) <= 1U)
            return;
    }
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if (cpu == selfCpu || __atomic_load_n(&g_cpuOnline[cpu], __ATOMIC_ACQUIRE) == 0U)
            continue;
        if (__atomic_load_n(&g_apCpuIdle[cpu], __ATOMIC_ACQUIRE) != 0U) {
            g_lapic.sendFixedIpi(g_cpuLapicIds[cpu], victorios::arch::kVectorIpiReschedule);
            return;
        }
    }
}

/// @brief Send a reschedule `IPI` to any idle peer CPU when `AP` scheduling is active.
inline void kickIdleApIfNeeded() noexcept { kickIdleCpuForThread(nullptr); }

/// @brief Release the outgoing thread's `onCpu` flag once safely off its kernel stack.
inline void finishContextSwitch() noexcept
{
    const uint32_t cpuId = currentCpuId();
    victorios::sched::ThreadControlBlock* released = g_cpuPendingRelease[cpuId];
    if (released != nullptr) {
        g_cpuPendingRelease[cpuId] = nullptr;
        __atomic_store_n(&released->onCpu, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    }
}

/// @brief Switch TSS rsp0, per-CPU stack, CR3, GS/FS base, lazy `FPU`, and CPU context.
/// @param prev Outgoing thread receiving the saved stack pointer.
/// @param next Incoming thread selected by the scheduler.
inline void switchToThread(victorios::sched::ThreadControlBlock* prev,
    victorios::sched::ThreadControlBlock* next) noexcept
{
    if (prev == nullptr || next == nullptr || next == prev)
        return;
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    const uint32_t cpuId = currentCpuId();
    if (__atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE) > 1U
        && prev->isUser && !prev->isProtectedServer
        && __atomic_load_n(&g_cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE) == prev) {
        // Defer FPU flush when blocking into a same-CPU -mno-sse system server.
        const bool deferFlush = next->isProtectedServer
            && prev->state == victorios::sched::ThreadState::Blocked;
        if (deferFlush) {
            prev->fpuOwnerCpu = static_cast<int8_t>(cpuId);
            setCr0Ts();
        } else {
            clearCr0Ts();
            asm volatile("fxsave64 %0" : "=m"(prev->fxState));
            prev->hasFxState = true;
            prev->fpuOwnerCpu = -1;
            __atomic_store_n(&g_cpuFpuOwner[cpuId], nullptr, __ATOMIC_RELEASE);
            setCr0Ts();
        }
    }
    if (cpuId != 0U && next->isUser)
        __atomic_fetch_add(&g_apUserSwitches, 1ULL, __ATOMIC_RELAXED);
    g_cpuPendingRelease[cpuId] = (!prev->isCpuIdle) ? prev : nullptr;
    if (next->kernelStackTop != 0ULL) {
        g_cpuTss[cpuId].rsp0 = next->kernelStackTop;
        g_perCpu[cpuId].kernelRsp = next->kernelStackTop;
    }
    switchAddressSpaceIfNeeded(next->pml4Physical, next->pcid);
    if (next->isUser)
        writeFsBaseIfNeeded(next->fsBase);
    activateFpuForThread(cpuId, next);
    switchContext(&prev->savedRsp, next->savedRsp);
    finishContextSwitch();
    X86IrqPolicy::restore(savedIrq);
}

/// @brief Ring-0 bootstrap wrapper preparing MSRs and `sysretq` state for a forked child thread.
/// @param threadPtr Numeric pointer to the forked ThreadControlBlock.
/// @return Never returns; enters Ring 3 through forkReturnSysret().
inline int64_t forkChildEntry(uint64_t threadPtr) noexcept
{
    auto* thread = reinterpret_cast<victorios::sched::ThreadControlBlock*>(
        static_cast<uintptr_t>(threadPtr));
    if (thread == nullptr || thread->forkFrameAddr == 0ULL)
        haltForever();
    asm volatile("cli");
    finishContextSwitch();
    const uint32_t cpuId = currentCpuId();
    writeMsr(victorios::abi::kMsrGsBase, reinterpret_cast<uint64_t>(&g_perCpu[cpuId]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);
    writeFsBaseIfNeeded(thread->fsBase);
    activateFpuForThread(cpuId, thread);
    forkReturnSysret(thread->forkFrameAddr);
}

/// @brief Preemptive worker thread routine counting kRequiredWorkerIterations yields.
/// @param workerId Worker identifier (0 for thread A, 1 for thread B).
/// @return Zero exit status on completion.
inline int64_t workerThreadEntry(uint64_t workerId) noexcept
{
    finishContextSwitch();
    for (uint64_t iter = 0ULL; iter < kRequiredWorkerIterations; ++iter) {
        if (workerId == 0ULL)
            g_workerACount = g_workerACount + 1ULL;
        else
            g_workerBCount = g_workerBCount + 1ULL;
        asm volatile("hlt");
    }
    return 0LL;
}

/// @brief Ring-0 bootstrap wrapper that prepares GS MSRs and enters Ring 3 via iretq.
/// @param threadPtr Numeric pointer to the ThreadControlBlock entering Ring 3.
/// @return Never returns normally; Ring-3 threads exit via kSysExit.
inline int64_t userThreadEntry(uint64_t threadPtr) noexcept
{
    auto* thread = reinterpret_cast<victorios::sched::ThreadControlBlock*>(
        static_cast<uintptr_t>(threadPtr));
    if (thread == nullptr)
        haltForever();
    asm volatile("cli");
    finishContextSwitch();
    const uint32_t cpuId = currentCpuId();
    activateFpuForThread(cpuId, thread);
    writeMsr(victorios::abi::kMsrGsBase, 0ULL);
    writeMsr(victorios::abi::kMsrKernelGsBase, reinterpret_cast<uint64_t>(&g_perCpu[cpuId]));
    g_cpuActiveFsBase[cpuId] = thread->fsBase;
    g_cpuActiveFsBaseValid[cpuId] = true;
    enterUserspace(thread->userEntry, thread->userStackTop, thread->fsBase);
}

/// @brief Translate an Endpoint result code to a signed system call errno return value.
/// @param res Status returned by Endpoint::send, receive, call, or reply.
/// @return Signed errno value matching Syscall.hpp conventions.
constexpr int64_t mapIpcError(victorios::ipc::IpcResult res) noexcept
{
    using namespace victorios::abi;
    using namespace victorios::ipc;
    switch (res) {
    case IpcResult::Delivered:
    case IpcResult::Blocked:
        return 0LL;
    case IpcResult::PermissionDenied:
        return kErrPermission;
    case IpcResult::QueueFull:
        return kErrBusy;
    case IpcResult::InvalidArg:
    case IpcResult::NoWaiter:
    default:
        return kErrInvalidArg;
    }
}

/// @brief Yield to the next runnable thread after blocking inside a system call.
/// @param cur Blocked thread yielding execution inside syscallDispatch.
/// @param voluntaryYield True when triggered by a voluntary `sched_yield`.
inline void switchAfterIpcBlock(victorios::sched::ThreadControlBlock* cur,
    bool voluntaryYield = false) noexcept
{
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        next = g_scheduler.scheduleNextForCpu(currentCpuId(), voluntaryYield);
    }
    if (next != nullptr && next != cur)
        switchToThread(cur, next);
    X86IrqPolicy::restore(savedIrq);
}

/// @brief Look up and validate an Endpoint capability inside the current thread CNode.
/// @param cur Current ThreadControlBlock issuing the Inter-Process Communication (IPC) system call.
/// @param capSlot Capability slot index inside cur->rootCNode.
/// @param requiredRights Permission bitmask required by the requested operation.
/// @param outErr Signed errno returned to Ring 3 when lookup or rights check fails.
/// @return Valid Capability pointer on success, or nullptr on error.
inline const victorios::ipc::Capability* resolveEndpointCap(const victorios::sched::ThreadControlBlock* cur,
    uint64_t capSlot, uint32_t requiredRights, int64_t& outErr) noexcept
{
    if (cur == nullptr || cur->rootCNode == nullptr) {
        outErr = victorios::abi::kErrBadCap;
        return nullptr;
    }
    const auto* cap = cur->rootCNode->lookup(static_cast<uint32_t>(capSlot));
    if (cap == nullptr || cap->kind != victorios::ipc::CapabilityKind::Endpoint) {
        outErr = victorios::abi::kErrBadCap;
        return nullptr;
    }
    if (!cap->hasRights(requiredRights)) {
        outErr = victorios::abi::kErrPermission;
        return nullptr;
    }
    return cap;
}

/// @brief Choose a randomized position-independent executable (PIE) load bias for `ET_DYN` images, or zero for `ET_EXEC`.
/// @param elfSpan Raw ELF64 image bytes.
/// @param outBias Output page-aligned load bias.
/// @return True when the ELF64 header type was parsed cleanly.
inline bool computeInitialImageLoadBias(
    victorios::types::Span<const uint8_t> elfSpan, uint64_t& outBias) noexcept
{
    uint16_t objectType = victorios::elf::kObjectTypeExec;
    if (victorios::elf::Elf64Parser::readObjectType(elfSpan, objectType)
        != victorios::elf::ParseError::Ok) {
        outBias = 0ULL;
        return false;
    }
    outBias = (objectType == victorios::elf::kObjectTypeDyn) ? randomizeMmapBase() : 0ULL;
    return true;
}

/// @brief Prepare a ThreadControlBlock for an ELF64 module loaded into a fresh Ring-3 space with optional address space layout randomization (ASLR).
/// @param thread Target ThreadControlBlock to initialise.
/// @param tid Unique non-zero thread identifier.
/// @param userSpace Address space helper wrapping KernelPageBackend.
/// @param kernelPml4 Physical base of the higher-half kernel PML4 table.
/// @param mod BootModule describing the ELF64 binary in physical/HHDM memory.
/// @param cnode Root capability node owned by this thread.
/// @param kernelStack Pointer to 16 kB Ring-0 stack storage.
/// @param kernelStackBytes Byte size of kernelStack.
/// @return True when ELF64 loading, stack mapping, and TCB preparation succeeded.
inline bool initUserModuleThread(victorios::sched::ThreadControlBlock& thread, uint64_t tid,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, uint64_t kernelPml4,
    const victorios::boot::BootModule* mod, victorios::ipc::CNode* cnode, uint8_t* kernelStack,
    size_t kernelStackBytes) noexcept
{
    if (mod == nullptr || cnode == nullptr || kernelStack == nullptr)
        return false;

    const uint64_t userPml4 = userSpace.create(kernelPml4);
    const victorios::types::Span<const uint8_t> elfSpan(
        reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(mod->virtualAddress)),
        static_cast<size_t>(mod->sizeBytes));
    uint64_t loadBias = 0ULL;
    victorios::mm::ElfLoadInfo info { };
    if (userPml4 == 0ULL
        || !computeInitialImageLoadBias(elfSpan, loadBias)
        || !userSpace.loadElf64WithInfo(userPml4, elfSpan, info, loadBias)
        || !userSpace.mapUserStack(userPml4, victorios::mm::kUserStackTop, 8U)
        || !mapVdsoIntoUserSpace(userSpace, userPml4))
        return false;

    thread = victorios::sched::ThreadControlBlock { };
    thread.tid = tid;
    thread.tgid = tid;
    thread.isUser = true;
    thread.pml4Physical = userPml4;
    thread.userEntry = info.entryAddress;
    thread.userStackTop = victorios::mm::kUserStackTop - 8ULL;
    thread.nextMmapAddr = loadBias != 0ULL
        ? (loadBias + info.spanSize + 16ULL * victorios::mm::kPageSize4K)
        : 0ULL;
    thread.rootCNode = cnode;
    thread.kernelStackTop = reinterpret_cast<uint64_t>(kernelStack + kernelStackBytes);
    thread.savedRsp = victorios::sched::prepareKernelThreadStack(
        thread.kernelStackTop,
        reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
        reinterpret_cast<uint64_t>(&userThreadEntry),
        reinterpret_cast<uint64_t>(&thread));
    return thread.savedRsp != 0ULL;
}

/// @brief Maximum argument or environment strings copied by `ExecImage`.
inline constexpr size_t kMaxExecArgs = 32U;

/// @brief Maximum byte length per `argv` or `envp` string copied by `ExecImage`.
inline constexpr size_t kMaxExecStrLen = 512U;

/// @brief Release any dynamic `g_forkSlotUsed` entry matching `tid` (caller holds `g_signalLock`).
/// @param tid Exited child thread identifier.
inline void releaseForkSlotByTidUnlocked(uint64_t tid) noexcept
{
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        if (g_forkSlotUsed[i] && g_forkThreads[i].tid == tid) {
            g_forkSlotUsed[i] = false;
            return;
        }
    }
}

/// @brief Release any dynamic g_forkSlotUsed entry matching tid once reaped by a parent.
/// @param tid Exited child thread identifier.
inline void releaseForkSlotByTid(uint64_t tid) noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
    releaseForkSlotByTidUnlocked(tid);
}

/// @brief Allocate an unused per-process signal table slot (caller holds `g_signalLock`).
/// @return Slot index in `[0, kMaxSignalTables)`, or `0` as fallback when exhausted.
inline uint32_t allocateSignalTableUnlocked() noexcept
{
    for (uint32_t i = 0U; i < static_cast<uint32_t>(kMaxSignalTables); ++i) {
        if (!g_signalTableUsed[i]) {
            g_signalTableUsed[i] = true;
            g_signalTables[i].resetAll();
            g_processNextMmapAddr[i] = randomizeMmapBase();
            // Match the default RLIMIT_AS reported by the posix server.
            g_processRlimitAs[i] = victorios::abi::kDefaultRlimitAs;
            g_processRlimitAsMax[i] = ~0ULL /* kRlimInfinity */;
            g_processMappedBytes[i] = 0ULL;
            g_processRlimitMemlock[i] = ~0ULL /* kRlimInfinity */;
            g_processRlimitMemlockMax[i] = ~0ULL /* kRlimInfinity */;
            g_processMlockFuture[i] = false;
            return i;
        }
    }
    return 0U;
}

/// @brief Allocate an unused per-process signal table slot in `g_signalTables`.
/// @return Slot index in `[0, kMaxSignalTables)`, or `0` as fallback when exhausted.
inline uint32_t allocateSignalTable() noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
    return allocateSignalTableUnlocked();
}

/// @brief Queue a user root PML4 physical address for reclamation (caller holds `g_signalLock`).
/// @param pml4 Physical address of the exited user PML4 table.
inline void enqueueDestroyPml4Unlocked(uint64_t pml4) noexcept
{
    if (pml4 == 0ULL || pml4 == g_kernelPml4Phys)
        return;
    invalidatePcidCache(pml4);
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        if (g_pendingDestroyPml4s[i] == pml4)
            return;
    }
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        if (g_pendingDestroyPml4s[i] == 0ULL) {
            g_pendingDestroyPml4s[i] = pml4;
            __atomic_fetch_add(&g_reclaimEpoch, 1ULL, __ATOMIC_RELEASE);
            return;
        }
    }
}

/// @brief Queue a user root PML4 physical address for deferred frame reclamation.
/// @param pml4 Physical address of the exited user PML4 table.
inline void enqueueDestroyPml4(uint64_t pml4) noexcept
{
    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
    enqueueDestroyPml4Unlocked(pml4);
}

/// @brief Wake any parent blocked in `WaitTid` matching `(parentTid, childTid)`.
/// @param parentTid Parent thread identifier recorded on the exiting child.
/// @param childTid Exiting child thread identifier.
/// @return Optional woken parent thread pointer for `kickIdleCpuForThread`.
inline victorios::sched::ThreadControlBlock* wakeWaitingParentUnlocked(
    uint64_t parentTid, uint64_t childTid) noexcept
{
    if (parentTid == victorios::sched::kInvalidTid)
        return nullptr;
    auto* parent = g_scheduler.findThread(parentTid);
    if (parent != nullptr && parent->state == victorios::sched::ThreadState::Blocked
        && parent->waitingForChild
        && (parent->waitTargetTid == victorios::sched::kInvalidTid
            || parent->waitTargetTid == childTid)) {
        parent->waitingForChild = false;
        parent->waitTargetTid = victorios::sched::kInvalidTid;
        (void)g_scheduler.wakeThreadDirect(parent);
        return parent;
    }
    return nullptr;
}

/// @brief Reclaim finished worker slots, unused signal tables, and queued user address spaces.
inline void reclaimPendingAddressSpaces() noexcept
{
    const uint64_t epoch = __atomic_load_n(&g_reclaimEpoch, __ATOMIC_ACQUIRE);
    if (epoch == __atomic_load_n(&g_reclaimedEpoch, __ATOMIC_ACQUIRE))
        return;
    uint64_t activeCr3 = 0ULL;
    asm volatile("mov %%cr3, %0" : "=r"(activeCr3));
    const uint64_t pureActiveCr3 = activeCr3 & ~0xFFFULL & ~(1ULL << 63U);
    uint64_t toDestroy[kMaxPendingDestroyPml4s] { };
    size_t destroyCount = 0U;
    bool stillPending = false;
    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        auto* cur = g_scheduler.currentThreadForCpu(currentCpuId());
        for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
            if (g_spawnedSlotUsed[i] && &g_spawnedThreads[i] != cur
                && g_spawnedThreads[i].state == victorios::sched::ThreadState::Exited
                && __atomic_load_n(&g_spawnedThreads[i].onCpu, __ATOMIC_ACQUIRE) == 0U) {
                discardFpuOwnerIfMatching(&g_spawnedThreads[i]);
                (void)g_objectTable.unlinkThreadFromAllEndpoints(&g_spawnedThreads[i]);
                (void)g_scheduler.removeExitedThread(g_spawnedThreads[i].tid);
                g_spawnedSlotUsed[i] = false;
            }
        }
        for (size_t i = 0U; i < kMaxForkThreads; ++i) {
            if (g_forkSlotUsed[i] && &g_forkThreads[i] != cur
                && g_forkThreads[i].state == victorios::sched::ThreadState::Exited
                && __atomic_load_n(&g_forkThreads[i].onCpu, __ATOMIC_ACQUIRE) == 0U) {
                auto* parent = g_scheduler.findThread(g_forkThreads[i].parentTid);
                if (parent == nullptr || parent->state == victorios::sched::ThreadState::Exited) {
                    discardFpuOwnerIfMatching(&g_forkThreads[i]);
                    (void)g_objectTable.unlinkThreadFromAllEndpoints(&g_forkThreads[i]);
                    (void)g_scheduler.removeExitedThread(g_forkThreads[i].tid);
                    g_forkSlotUsed[i] = false;
                }
            }
        }
        if (g_activePageBackend != nullptr) {
            const size_t tcount = g_scheduler.threadCount();
            for (uint32_t s = 1U; s < static_cast<uint32_t>(kMaxClientPoolSlots); ++s) {
                if (!g_clientSlotInUse[s])
                    continue;
                bool slotReferenced = false;
                for (size_t t = 0U; t < tcount; ++t) {
                    auto* thr = g_scheduler.threadAt(t);
                    if (thr != nullptr && thr->isUser
                        && thr->state != victorios::sched::ThreadState::Unused
                        && thr->state != victorios::sched::ThreadState::Exited
                        && thr->clientSlot == s) {
                        slotReferenced = true;
                        break;
                    }
                }
                if (!slotReferenced) {
                    if (g_clientPoolFrames[s] != 0ULL && g_activePageBackend != nullptr)
                        g_activePageBackend->zeroizeIpcBuffer(g_clientPoolFrames[s]);
                    g_clientSlotInUse[s] = false;
                }
            }
        }

        if (g_activePageBackend != nullptr) {
            for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
                const uint64_t pml4 = g_pendingDestroyPml4s[i];
                if (pml4 == 0ULL || pml4 == pureActiveCr3)
                    continue;
                bool inUse = false;
                for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
                    if (__atomic_load_n(&g_cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U
                        && __atomic_load_n(&g_cpuActiveCr3[cpu], __ATOMIC_SEQ_CST) == pml4) {
                        inUse = true;
                        break;
                    }
                }
                const size_t count = g_scheduler.threadCount();
                if (!inUse) {
                    for (size_t t = 0U; t < count; ++t) {
                        auto* thr = g_scheduler.threadAt(t);
                        if (thr != nullptr && thr->state != victorios::sched::ThreadState::Unused
                            && thr->state != victorios::sched::ThreadState::Exited
                            && thr->pml4Physical == pml4) {
                            inUse = true;
                            break;
                        }
                    }
                }
                if (inUse) {
                    stillPending = true;
                    continue;
                }
                for (size_t t = 0U; t < count; ++t) {
                    auto* thr = g_scheduler.threadAt(t);
                    if (thr != nullptr && thr->pml4Physical == pml4)
                        thr->pml4Physical = 0ULL;
                }
                toDestroy[destroyCount++] = pml4;
                g_pendingDestroyPml4s[i] = 0ULL;
            }
        }

        for (uint32_t s = 0U; s < static_cast<uint32_t>(kMaxSignalTables); ++s) {
            if (!g_signalTableUsed[s])
                continue;
            bool sigInUse = false;
            const size_t count = g_scheduler.threadCount();
            for (size_t t = 0U; t < count; ++t) {
                auto* thr = g_scheduler.threadAt(t);
                if (thr != nullptr && thr->isUser
                    && thr->state != victorios::sched::ThreadState::Unused
                    && thr->state != victorios::sched::ThreadState::Exited
                    && thr->signalTableIdx == s) {
                    sigInUse = true;
                    break;
                }
            }
            if (!sigInUse)
                g_signalTableUsed[s] = false;
        }
        if (!stillPending)
            __atomic_store_n(&g_reclaimedEpoch, epoch, __ATOMIC_RELEASE);
    }

    if (g_activePageBackend == nullptr)
        return;
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
    for (size_t i = 0U; i < destroyCount; ++i)
        (void)userSpace.destroyUserSpace(toDestroy[i]);
}

/// @brief Verify every page covering `[addr, addr + size)` is mapped with user access in `pml4Phys`.
/// @param pml4Phys Physical root PML4 of the target user space.
/// @param addr Starting canonical Ring-3 virtual address.
/// @param size Positive byte length to verify.
/// @param requireWrite True when kernel plans to write through the mapping.
/// @return True when all pages are present and satisfy permissions.
inline bool checkUserMapped(uint64_t pml4Phys, uint64_t addr, size_t size,
    bool requireWrite) noexcept
{
    if (pml4Phys == 0ULL || size == 0ULL || !victorios::abi::isCanonicalUserAddress(addr))
        return false;
    if (static_cast<uint64_t>(size) > (victorios::mm::kUserCanonicalLimit - addr))
        return false;
    if (g_activePageBackend == nullptr)
        return false;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
    const uint64_t pageStart = addr & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t pageEnd = (addr + static_cast<uint64_t>(size) + victorios::mm::kPageSize4K - 1ULL)
        & ~(victorios::mm::kPageSize4K - 1ULL);
    for (uint64_t v = pageStart; v < pageEnd; v += victorios::mm::kPageSize4K) {
        uint64_t phys = 0ULL;
        uint64_t flags = 0ULL;
        if (!mapper.translate(pml4Phys, v, phys, flags))
            return false;
        if ((flags & victorios::mm::kFlagUser) == 0ULL)
            return false;
        if (requireWrite && (flags & victorios::mm::kFlagWritable) == 0ULL)
            return false;
    }
    return true;
}

/// @brief Map `[addr, addr + size)` writable in `pml4Phys` and grow demand stack pages.
/// @param pml4Phys Physical root PML4 of the target user space.
/// @param addr Starting canonical Ring-3 virtual address.
/// @param size Positive byte length to map writable.
/// @return True when all pages are present and writable.
inline bool ensureUserPagesWritable(uint64_t pml4Phys, uint64_t addr, size_t size) noexcept
{
    if (pml4Phys == 0ULL || size == 0ULL || !victorios::abi::isCanonicalUserAddress(addr)
        || g_activePageBackend == nullptr)
        return false;
    if (static_cast<uint64_t>(size) > (victorios::mm::kUserCanonicalLimit - addr))
        return false;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
    const uint64_t stackMin = victorios::mm::kUserStackTop - kMaxUserStackBytes;
    const uint64_t pageStart = addr & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t pageEnd = (addr + static_cast<uint64_t>(size) + victorios::mm::kPageSize4K - 1ULL)
        & ~(victorios::mm::kPageSize4K - 1ULL);
    for (uint64_t v = pageStart; v < pageEnd; v += victorios::mm::kPageSize4K) {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(pml4Phys));
        uint64_t phys = 0ULL;
        uint64_t flags = 0ULL;
        if (mapper.translate(pml4Phys, v, phys, flags)) {
            if ((flags & victorios::mm::kFlagUser) == 0ULL)
                return false;
            if ((flags & victorios::mm::kFlagWritable) == 0ULL) {
                if ((flags & victorios::mm::kFlagCow) != 0ULL) {
                    victorios::mm::UserAddressSpace<KernelPageBackend> cowSpace(*g_activePageBackend);
                    if (!cowSpace.resolveCowFault(pml4Phys, v))
                        return false;
                    broadcastTlbShootdownRange(pml4Phys, v, 1ULL);
                    __atomic_fetch_add(&g_cowFaultCount, 1ULL, __ATOMIC_RELAXED);
                    continue;
                }
                return false;
            }
            continue;
        }
        if (v < stackMin || v >= victorios::mm::kUserStackTop)
            return false;
        const uint64_t framePhys = g_activePageBackend->allocateZeroedFrame();
        if (framePhys == 0ULL
            || !mapper.mapPage4K(pml4Phys, v, framePhys,
                victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute))
            return false;
        asm volatile("invlpg (%0)" : : "r"(v) : "memory");
    }
    return true;
}

/// @brief Sum user and total CPU ticks across all threads bound to a signal table.
/// @param signalTableIdx Target process signal table index.
/// @param userOut Output user `CPU` tick sum.
/// @param totalOut Output user plus system `CPU` tick sum.
inline void sumCpuTicksForSignalTable(uint32_t signalTableIdx, uint64_t& userOut, uint64_t& totalOut) noexcept
{
    userOut = 0ULL;
    totalOut = 0ULL;
    victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
    const size_t n = g_scheduler.threadCount();
    for (size_t i = 0U; i < n; ++i) {
        auto* t = g_scheduler.threadAt(i);
        if (t == nullptr || t->signalTableIdx != signalTableIdx)
            continue;
        userOut = userOut + t->userTicks;
        totalOut = totalOut + t->userTicks + t->sysTicks;
    }
}

/// @brief Check whether `cur` has a pending signal that must interrupt a blocking wait.
/// @param cur Thread control block to inspect.
/// @return True when an unblocked pending signal would run a handler or end the process.
inline bool hasInterruptingPending(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    using namespace victorios::sys;
    if (cur == nullptr || cur->signalTableIdx >= kMaxSignalTables)
        return false;
    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
    const ProcessSignalTable& tbl = g_signalTables[cur->signalTableIdx];
    const uint64_t pending = (cur->sigPending | tbl.processPendingMask()) & ~cur->sigMask;
    for (int32_t sig = 1; sig <= kMaxSignalNumber; ++sig) {
        if ((pending & signalBit(sig)) == 0ULL)
            continue;
        const KernelSigAction act = tbl.getAction(sig);
        if (act.handler == kSigActionIgnore)
            continue;
        if (act.handler == kSigActionDefault
            && !ProcessSignalTable::defaultTerminates(sig) && !ProcessSignalTable::defaultStops(sig))
            continue;
        return true;
    }
    return false;
}

/// @brief Forward declaration for waking threads blocked on a signal.
inline void wakeThreadsForSignal(uint32_t signalTableIdx, int32_t sig) noexcept;

/// @brief Notify a process parent with `SIGCHLD` for stop or continue events.
/// @param cur Child thread changing state.
/// @param cldCode `CLD_STOPPED` (`5`) or `CLD_CONTINUED` (`6`).
inline void notifyParentSigchld(victorios::sched::ThreadControlBlock* cur, int32_t cldCode) noexcept
{
    if (cur == nullptr || cur->parentTid == victorios::sched::kInvalidTid)
        return;
    uint32_t parentSigIdx = static_cast<uint32_t>(kMaxSignalTables);
    uint64_t childPid = 0ULL;
    {
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        auto* parent = g_scheduler.findThread(cur->parentTid);
        if (parent == nullptr || !parent->isUser
            || parent->state == victorios::sched::ThreadState::Exited
            || parent->signalTableIdx >= kMaxSignalTables)
            return;
        parentSigIdx = parent->signalTableIdx;
        childPid = cur->tgid != 0ULL ? cur->tgid : cur->tid;
    }
    bool shouldWake = false;
    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        auto& parentTbl = g_signalTables[parentSigIdx];
        if ((cldCode == 5 || cldCode == 6)
            && (parentTbl.getAction(victorios::sys::kSigNumChld).flags
                   & victorios::sys::kSigFlagNoCldStop)
                != 0U)
            return;
        victorios::sys::PendingSigInfo chld { };
        chld.sig = victorios::sys::kSigNumChld;
        chld.code = cldCode;
        chld.pid = static_cast<int32_t>(childPid);
        (void)parentTbl.enqueueSignal(chld);
        shouldWake = true;
    }
    if (shouldWake)
        wakeThreadsForSignal(parentSigIdx, victorios::sys::kSigNumChld);
}

/// @brief Wake blocked threads in a signal table when an unblocked or awaited signal arrives.
/// @param signalTableIdx Target process signal table index.
/// @param sig Delivered POSIX signal number in `[1, 64]`.
inline void wakeThreadsForSignal(uint32_t signalTableIdx, int32_t sig) noexcept
{
    const uint64_t bit = victorios::sys::signalBit(sig);
    if (bit == 0ULL)
        return;
    victorios::sched::ThreadControlBlock* resumedLeader = nullptr;
    bool wokeSigWait = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        // SIGCONT resumes every thread of the process stopped by a stop signal
        // and discards any pending stop signals for that process.
        if (sig == victorios::sys::kSigNumCont) {
            const uint64_t stopBits = victorios::sys::signalBit(victorios::sys::kSigNumStop)
                | victorios::sys::signalBit(victorios::sys::kSigNumTstp)
                | victorios::sys::signalBit(victorios::sys::kSigNumTtin)
                | victorios::sys::signalBit(victorios::sys::kSigNumTtou);
            const size_t n = g_scheduler.threadCount();
            for (size_t i = 0U; i < n; ++i) {
                auto* t = g_scheduler.threadAt(i);
                if (t != nullptr && t->signalTableIdx == signalTableIdx) {
                    t->sigPending &= ~stopBits;
                    if (t->stoppedBySignal) {
                        t->stoppedBySignal = false;
                        if (resumedLeader == nullptr)
                            resumedLeader = t;
                        if (t->state == victorios::sched::ThreadState::Blocked)
                            (void)g_scheduler.wakeThread(t->tid);
                    }
                }
            }
        } else if (victorios::sys::ProcessSignalTable::defaultStops(sig)) {
            const uint64_t contBit = victorios::sys::signalBit(victorios::sys::kSigNumCont);
            const size_t n = g_scheduler.threadCount();
            for (size_t i = 0U; i < n; ++i) {
                auto* t = g_scheduler.threadAt(i);
                if (t != nullptr && t->signalTableIdx == signalTableIdx)
                    t->sigPending &= ~contBit;
            }
        }
        const size_t count = g_scheduler.threadCount();
        for (size_t i = 0U; i < count; ++i) {
            auto* t = g_scheduler.threadAt(i);
            if (t == nullptr || !t->isUser || t->state != victorios::sched::ThreadState::Blocked
                || t->signalTableIdx != signalTableIdx)
                continue;
            if (t->waitingSigWait && (t->sigWaitSet & bit) != 0ULL) {
                t->sleepDeadlineTick = 0ULL;
                (void)g_scheduler.wakeThread(t->tid);
                wokeSigWait = true;
                break;
            }
            if ((t->sigMask & bit) == 0ULL || sig == victorios::sys::kSigNumKill) {
                if (t->inSigSuspend || t->futexKey != 0ULL || t->waitingIrq || t->waitingForChild) {
                    t->wakeInterrupted = true;
                    t->futexKey = 0ULL;
                    t->waitingIrq = false;
                    t->waitingForChild = false;
                    t->waitTargetTid = victorios::sched::kInvalidTid;
                    t->sleepDeadlineTick = 0ULL;
                    (void)g_scheduler.wakeThreadDirect(t);
                }
            }
        }
    }
    if (resumedLeader != nullptr)
        notifyParentSigchld(resumedLeader, 6);
    (void)wokeSigWait;
}

/// @brief Stop all threads sharing `cur->tgid`, signal parent `SIGCHLD`, and enqueue address space reclamation.
/// @param cur Active thread triggering process termination.
/// @param exitCode Signed exit status recorded on every thread in the group.
inline void terminateThreadGroup(victorios::sched::ThreadControlBlock* cur, int64_t exitCode) noexcept
{
    if (cur == nullptr)
        return;
    uint32_t parentSigIdx = static_cast<uint32_t>(kMaxSignalTables);
    victorios::sched::ThreadControlBlock* wokenParent = nullptr;
    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        const uint64_t leaderTid = cur->tgid != victorios::sched::kInvalidTid ? cur->tgid : cur->tid;
        const uint64_t pml4 = cur->pml4Physical;
        const size_t count = g_scheduler.threadCount();
        for (size_t i = 0U; i < count; ++i) {
            auto* t = g_scheduler.threadAt(i);
            if (t == nullptr || !t->isUser || t->state == victorios::sched::ThreadState::Unused)
                continue;
            const uint64_t tLeader = t->tgid != victorios::sched::kInvalidTid ? t->tgid : t->tid;
            if (t == cur || tLeader == leaderTid) {
                if (t->state != victorios::sched::ThreadState::Exited) {
                    t->exitCode = exitCode;
                    t->state = victorios::sched::ThreadState::Exited;
                }
                t->futexKey = 0ULL;
                t->waitingIrq = false;
                t->waitingSigWait = false;
                t->waitingForChild = false;
                t->waitTargetTid = victorios::sched::kInvalidTid;
                t->sleepDeadlineTick = 0ULL;
                (void)g_objectTable.unlinkThreadFromAllEndpoints(t);
            }
        }
        wokenParent = wakeWaitingParentUnlocked(cur->parentTid, leaderTid);
        if (cur->parentTid != victorios::sched::kInvalidTid) {
            auto* parent = g_scheduler.findThread(cur->parentTid);
            if (parent != nullptr && parent->isUser
                && parent->state != victorios::sched::ThreadState::Exited
                && parent->signalTableIdx < kMaxSignalTables) {
                victorios::sys::PendingSigInfo chld { };
                chld.sig = victorios::sys::kSigNumChld;
                chld.code = 1;
                chld.pid = static_cast<int32_t>(leaderTid);
                (void)g_signalTables[parent->signalTableIdx].enqueueSignal(chld);
                parentSigIdx = parent->signalTableIdx;
            }
        }
        enqueueDestroyPml4Unlocked(pml4);
        __atomic_fetch_add(&g_reclaimEpoch, 1ULL, __ATOMIC_RELEASE);
    }
    if (wokenParent != nullptr)
        kickIdleCpuForThread(wokenParent);
    if (parentSigIdx < kMaxSignalTables)
        wakeThreadsForSignal(parentSigIdx, victorios::sys::kSigNumChld);
}

/// @brief Populate a Ring-3 `UserSignalFrame` on user stack and compute handler entry arguments.
/// @param cur Active thread receiving the signal.
/// @param info Delivered signal metadata.
/// @param act Installed KernelSigAction for `info.sig`.
/// @param savedRax Saved RAX value restored on `SigReturn`.
/// @param savedRbx Saved RBX value.
/// @param savedRcx Saved RCX value.
/// @param savedRdx Saved RDX value.
/// @param savedRsi Saved RSI value.
/// @param savedRdi Saved RDI value.
/// @param savedRbp Saved RBP value.
/// @param savedR8 Saved R8 value.
/// @param savedR9 Saved R9 value.
/// @param savedR10 Saved R10 value.
/// @param savedR11 Saved R11 value.
/// @param savedR12 Saved R12 value.
/// @param savedR13 Saved R13 value.
/// @param savedR14 Saved R14 value.
/// @param savedR15 Saved R15 value.
/// @param savedRip Saved instruction pointer.
/// @param savedRflags Saved processor flags.
/// @param savedRsp Saved stack pointer.
/// @param outFrameAddr Output aligned frame address loaded into user RSP.
/// @param outInfoAddr Output `siginfo_t*` passed in RDI/RSI.
/// @param outUctxAddr Output `ucontext_t*` passed in RDX.
/// @return True when the frame mapped and populated cleanly.
inline bool setupUserSignalFrame(victorios::sched::ThreadControlBlock* cur,
    const victorios::sys::PendingSigInfo& info, const victorios::sys::KernelSigAction& act,
    uint64_t savedRax, uint64_t savedRbx, uint64_t savedRcx, uint64_t savedRdx,
    uint64_t savedRsi, uint64_t savedRdi, uint64_t savedRbp, uint64_t savedR8,
    uint64_t savedR9, uint64_t savedR10, uint64_t savedR11, uint64_t savedR12,
    uint64_t savedR13, uint64_t savedR14, uint64_t savedR15, uint64_t savedRip,
    uint64_t savedRflags, uint64_t savedRsp, uint64_t& outFrameAddr,
    uint64_t& outInfoAddr, uint64_t& outUctxAddr) noexcept
{
    using namespace victorios::sys;
    if (cur == nullptr || !victorios::abi::isCanonicalUserAddress(act.handler)
        || !victorios::abi::isCanonicalUserAddress(act.restorer))
        return false;

    const uint64_t frameAddr = ProcessSignalTable::computeSignalFrameAddr(
        savedRsp, cur->altStackBase, cur->altStackSize, cur->altStackFlags, act.flags);
    if (frameAddr == 0ULL
        || !ensureUserPagesWritable(cur->pml4Physical, frameAddr, sizeof(UserSignalFrame)))
        return false;

    // Track alternate-stack residency so sigaltstack reports SS_ONSTACK and
    // rejects changes while a handler runs on the alternate stack.
    const uint32_t prevAltFlags = cur->altStackFlags;
    const uint32_t prevAltDepth = cur->altStackDepth;
    const bool usesAltStack = (act.flags & victorios::sys::kSigFlagOnStack) != 0U
        && (cur->altStackFlags & victorios::sys::kAltStackDisable) == 0U
        && cur->altStackBase != 0ULL
        && cur->altStackSize >= sizeof(UserSignalFrame) + 64ULL
        && frameAddr >= cur->altStackBase
        && frameAddr < cur->altStackBase + cur->altStackSize;
    if (usesAltStack) {
        cur->altStackFlags |= victorios::sys::kAltStackOnStack;
        ++cur->altStackDepth;
    }

    UserSignalFrame localUf { };
    auto* uf = &localUf;
    memset(uf, 0, sizeof(UserSignalFrame));
    uf->restorerAddr = act.restorer;
    uf->r15 = savedR15;
    uf->r14 = savedR14;
    uf->r13 = savedR13;
    uf->r12 = savedR12;
    uf->r11 = savedR11;
    uf->r10 = savedR10;
    uf->r9 = savedR9;
    uf->r8 = savedR8;
    uf->rbp = savedRbp;
    uf->rdi = savedRdi;
    uf->rsi = savedRsi;
    uf->rdx = savedRdx;
    uf->rcx = savedRcx;
    uf->rbx = savedRbx;
    uf->rax = savedRax;
    uf->rip = savedRip;
    uf->rflags = savedRflags;
    uf->rsp = savedRsp;
    uf->savedSigMask = cur->inSigSuspend ? cur->sigSuspendSavedMask : cur->sigMask;
    uf->savedInSigSuspend = cur->inSigSuspend ? 1ULL : 0ULL;

    auto* siInts = reinterpret_cast<int32_t*>(uf->sigInfoBytes);
    siInts[0] = info.sig;
    siInts[1] = 0;
    siInts[2] = info.code;
    if (info.sig == kSigNumSegv || info.sig == kSigNumIll || info.sig == kSigNumFpe) {
        *reinterpret_cast<uint64_t*>(uf->sigInfoBytes + 16U) = info.valueOrAddr;
    } else {
        *reinterpret_cast<int32_t*>(uf->sigInfoBytes + 16U) = info.pid;
        *reinterpret_cast<uint64_t*>(uf->sigInfoBytes + 24U) = info.valueOrAddr;
    }

    auto* gregs = reinterpret_cast<uint64_t*>(uf->ucontextBytes + 40U);
    gregs[0] = savedR8;
    gregs[1] = savedR9;
    gregs[2] = savedR10;
    gregs[3] = savedR11;
    gregs[4] = savedR12;
    gregs[5] = savedR13;
    gregs[6] = savedR14;
    gregs[7] = savedR15;
    gregs[8] = savedRdi;
    gregs[9] = savedRsi;
    gregs[10] = savedRbp;
    gregs[11] = savedRbx;
    gregs[12] = savedRdx;
    gregs[13] = savedRax;
    gregs[14] = savedRcx;
    gregs[15] = savedRsp;
    gregs[16] = savedRip;
    gregs[17] = savedRflags;
    *reinterpret_cast<uint64_t*>(uf->ucontextBytes + 296U) = uf->savedSigMask;

    if (!copyToUserObj(frameAddr, localUf)) {
        cur->altStackFlags = prevAltFlags;
        cur->altStackDepth = prevAltDepth;
        return false;
    }

    cur->inSigSuspend = false;
    cur->sigMask = (cur->sigMask | act.mask)
        & ~(signalBit(kSigNumKill) | signalBit(kSigNumStop));
    if ((act.flags & kSigFlagNoDefer) == 0U)
        cur->sigMask |= signalBit(info.sig);
    if ((act.flags & kSigFlagResetHand) != 0U && cur->signalTableIdx < kMaxSignalTables) {
        KernelSigAction resetAct { };
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        (void)g_signalTables[cur->signalTableIdx].setAction(info.sig, resetAct);
    }

    outFrameAddr = frameAddr;
    outInfoAddr = frameAddr + offsetof(UserSignalFrame, sigInfoBytes);
    outUctxAddr = frameAddr + offsetof(UserSignalFrame, ucontextBytes);
    return true;
}

/// @brief Check and deliver one pending signal before returning from a system call.
/// @param cur Active caller ThreadControlBlock.
/// @param frame Saved `SyscallFrame` updated when invoking a Ring-3 handler.
/// @param ioRax System call return value saved into `UserSignalFrame` on delivery.
inline void deliverPendingSignalFromSyscall(victorios::sched::ThreadControlBlock* cur,
    victorios::abi::SyscallFrame* frame, int64_t& ioRax) noexcept
{
    using namespace victorios::sys;
    if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables)
        return;

    const uint64_t fastPend = __atomic_load_n(&cur->sigPending, __ATOMIC_RELAXED)
        | g_signalTables[cur->signalTableIdx].processPendingMaskAtomic();
    if ((fastPend & ~__atomic_load_n(&cur->sigMask, __ATOMIC_RELAXED)) == 0ULL)
        return;

    for (;;) {
        PendingSigInfo info { };
        KernelSigAction act { };
        bool hasSig = false;
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            ProcessSignalTable& tbl = g_signalTables[cur->signalTableIdx];
            if (tbl.popDeliverable(cur->sigPending, ~cur->sigMask, info, cur->tid)) {
                act = tbl.getAction(info.sig);
                hasSig = true;
            }
        }
        if (!hasSig)
            break;
        if (act.handler == kSigActionIgnore)
            continue;
        if (act.handler == kSigActionDefault) {
            if (ProcessSignalTable::defaultStops(info.sig)) {
                // Stop the thread until a SIGCONT clears the flag.
                cur->stoppedBySignal = true;
                notifyParentSigchld(cur, 5);
                {
                    victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                    (void)g_scheduler.blockThread(cur);
                }
                switchAfterIpcBlock(cur);
                return;
            }
            if (info.sig == kSigNumCont) {
                wakeThreadsForSignal(cur->signalTableIdx, kSigNumCont);
                continue;
            }
            if (!ProcessSignalTable::defaultTerminates(info.sig))
                continue;
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(info.sig));
            asm volatile("cli" : : : "memory");
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                next = g_scheduler.scheduleNextForCpu(currentCpuId());
            }
            switchToThread(cur, next);
            haltForever();
        }
        uint64_t frameAddr = 0ULL;
        uint64_t infoAddr = 0ULL;
        uint64_t uctxAddr = 0ULL;
        if (!setupUserSignalFrame(cur, info, act, static_cast<uint64_t>(ioRax), frame->rbx,
                frame->userRip, frame->arg2, frame->arg1, frame->arg0, frame->rbp, frame->arg4,
                frame->arg5, frame->arg3, frame->userRflags, frame->r12, frame->r13, frame->r14,
                frame->r15, frame->userRip, frame->userRflags, frame->userRsp, frameAddr,
                infoAddr, uctxAddr)) {
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(kSigNumSegv));
            asm volatile("cli" : : : "memory");
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                next = g_scheduler.scheduleNextForCpu(currentCpuId());
            }
            switchToThread(cur, next);
            haltForever();
        }
        frame->userRip = act.handler;
        frame->userRsp = frameAddr;
        frame->arg0 = static_cast<uint64_t>(info.sig);
        frame->arg1 = (act.flags & kSigFlagSigInfo) != 0U ? infoAddr : 0ULL;
        frame->arg2 = (act.flags & kSigFlagSigInfo) != 0U ? uctxAddr : 0ULL;
        ioRax = 0LL;
        return;
    }
    if (cur->inSigSuspend) {
        cur->sigMask = cur->sigSuspendSavedMask;
        cur->inSigSuspend = false;
    }
}

/// @brief Check and deliver one pending signal before returning from a Ring-3 hardware interrupt.
/// @param cur Active Ring-3 ThreadControlBlock.
/// @param frame Saved `InterruptFrame` updated when invoking a Ring-3 handler.
inline void deliverPendingSignalFromInterrupt(victorios::sched::ThreadControlBlock* cur,
    victorios::arch::InterruptFrame* frame) noexcept
{
    using namespace victorios::sys;
    if (cur == nullptr || !cur->isUser || (frame->cs & 3ULL) != 3ULL
        || cur->signalTableIdx >= kMaxSignalTables)
        return;

    for (;;) {
        PendingSigInfo info { };
        KernelSigAction act { };
        bool hasSig = false;
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            ProcessSignalTable& tbl = g_signalTables[cur->signalTableIdx];
            if (tbl.popDeliverable(cur->sigPending, ~cur->sigMask, info, cur->tid)) {
                act = tbl.getAction(info.sig);
                hasSig = true;
            }
        }
        if (!hasSig)
            break;
        if (act.handler == kSigActionIgnore)
            continue;
        if (act.handler == kSigActionDefault) {
            if (ProcessSignalTable::defaultStops(info.sig)) {
                // Stop the thread until a SIGCONT clears the flag.
                cur->stoppedBySignal = true;
                notifyParentSigchld(cur, 5);
                const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
                victorios::sched::ThreadControlBlock* next = nullptr;
                {
                    victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                    (void)g_scheduler.blockThread(cur);
                    next = g_scheduler.scheduleNextForCpu(currentCpuId());
                }
                switchToThread(cur, next);
                X86IrqPolicy::restore(savedIrq);
                return;
            }
            if (info.sig == kSigNumCont) {
                wakeThreadsForSignal(cur->signalTableIdx, kSigNumCont);
                continue;
            }
            if (!ProcessSignalTable::defaultTerminates(info.sig))
                continue;
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(info.sig));
            asm volatile("cli" : : : "memory");
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                next = g_scheduler.scheduleNextForCpu(currentCpuId());
            }
            switchToThread(cur, next);
            haltForever();
        }
        uint64_t frameAddr = 0ULL;
        uint64_t infoAddr = 0ULL;
        uint64_t uctxAddr = 0ULL;
        if (!setupUserSignalFrame(cur, info, act, frame->rax, frame->rbx, frame->rcx,
                frame->rdx, frame->rsi, frame->rdi, frame->rbp, frame->r8, frame->r9,
                frame->r10, frame->r11, frame->r12, frame->r13, frame->r14, frame->r15,
                frame->rip, frame->rflags, frame->rsp, frameAddr, infoAddr, uctxAddr)) {
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(kSigNumSegv));
            asm volatile("cli" : : : "memory");
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                next = g_scheduler.scheduleNextForCpu(currentCpuId());
            }
            switchToThread(cur, next);
            haltForever();
        }
        frame->rip = act.handler;
        frame->rsp = frameAddr;
        frame->rdi = static_cast<uint64_t>(info.sig);
        frame->rsi = (act.flags & kSigFlagSigInfo) != 0U ? infoAddr : 0ULL;
        frame->rdx = (act.flags & kSigFlagSigInfo) != 0U ? uctxAddr : 0ULL;
        return;
    }
}

/// @brief Copy a null-terminated array of canonical user strings into kernel storage.
/// @param arrayAddr Canonical Ring-3 pointer to a null-terminated `const char* const*` array.
/// @param storage Destination 2D array receiving null-terminated strings.
/// @param views Output StringView slice pointing to copied strings inside storage.
/// @param maxCount Maximum entry count fitting inside storage.
/// @param outCount Output number of strings copied cleanly.
/// @return True when arrayAddr is null or copied without invalid user pointer dereferences.
inline bool copyUserStringArray(uint64_t arrayAddr, char storage[][kMaxExecStrLen],
    victorios::types::StringView* views, size_t maxCount, size_t& outCount) noexcept
{
    outCount = 0U;
    if (arrayAddr == 0ULL)
        return true;
    if (!victorios::abi::isCanonicalUserAddress(arrayAddr))
        return false;

    for (size_t i = 0U; i < maxCount; ++i) {
        const uint64_t ptrAddr = arrayAddr + static_cast<uint64_t>(i) * sizeof(uint64_t);
        uint64_t strAddr = 0ULL;
        if (!copyFromUserObj(strAddr, ptrAddr))
            return false;
        if (strAddr == 0ULL)
            return true;

        size_t len = 0U;
        if (!copyUserCString(strAddr, storage[i], kMaxExecStrLen, len))
            return false;
        views[i] = victorios::types::StringView(storage[i], len);
        ++outCount;
    }
    return true;
}

/// @brief Resolve an ELF64 executable payload directly from `g_ramdiskTarSpan` following symlinks.
/// @param rawPath Canonical user path string such as `"/bin/sh"`.
/// @param outSpan Output byte slice pointing to the verified ELF64 image inside `ramdisk.tar`.
/// @return True when a valid ELF64 file was found inside `g_ramdiskTarSpan`.
inline bool resolveTarElfSpan(
    victorios::types::StringView rawPath, victorios::types::Span<const uint8_t>& outSpan) noexcept
{
    if (g_ramdiskTarSpan.empty() || rawPath.empty())
        return false;

    char current[256] { };
    size_t curLen = 0U;
    size_t start = 0U;
    while (start < rawPath.size() && rawPath[start] == '/')
        ++start;
    for (size_t i = start; i < rawPath.size() && curLen + 1U < sizeof(current); ++i)
        current[curLen++] = rawPath[i];
    current[curLen] = '\0';

    for (size_t hop = 0U; hop < 5U && curLen > 0U; ++hop) {
        victorios::fs::TarEntryView entry { };
        if (!victorios::fs::TarArchive::findEntry(
                g_ramdiskTarSpan, victorios::types::StringView(current, curLen), entry)) {
            return false;
        }
        if (entry.isDirectory)
            return false;
        if (!entry.isSymlink) {
            if (entry.data.size() < 64U || entry.data[0] != 0x7FU || entry.data[1] != 'E'
                || entry.data[2] != 'L' || entry.data[3] != 'F') {
                return false;
            }
            outSpan = entry.data;
            return true;
        }
        const victorios::types::StringView target = entry.linkTarget;
        if (target.empty())
            return false;

        char next[256] { };
        size_t nextLen = 0U;
        if (target[0] == '/') {
            size_t tStart = 0U;
            while (tStart < target.size() && target[tStart] == '/')
                ++tStart;
            for (size_t i = tStart; i < target.size() && nextLen + 1U < sizeof(next); ++i)
                next[nextLen++] = target[i];
        } else {
            size_t slash = curLen;
            while (slash > 0U && current[slash - 1U] != '/')
                --slash;
            for (size_t i = 0U; i < slash && nextLen + 1U < sizeof(next); ++i)
                next[nextLen++] = current[i];
            for (size_t i = 0U; i < target.size() && nextLen + 1U < sizeof(next); ++i)
                next[nextLen++] = target[i];
        }
        if (nextLen == 0U || nextLen >= sizeof(current))
            return false;
        for (size_t i = 0U; i < nextLen; ++i)
            current[i] = next[i];
        current[nextLen] = '\0';
        curLen = nextLen;
    }
    return false;
}

/// @brief Return true when `cur` is the privileged `drv.elf` device server thread.
/// @param cur Calling ThreadControlBlock pointer.
/// @return True when `cur` matches the `M5` or `M6` driver server thread.
inline bool isDrvServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    return cur == &g_m6Threads[0] || cur == &g_m5Threads[0];
}

/// @brief Return true when `cur` is the privileged `posix.elf` personality server or its worker.
/// @param cur Calling ThreadControlBlock pointer.
/// @return True when `cur` matches the `M5`/`M6` POSIX server leader or a spawned peer worker.
inline bool isPosixServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept
{
    if (cur == nullptr || !cur->isProtectedServer)
        return false;
    if (cur == &g_m6Threads[4] || cur == &g_m5Threads[4])
        return true;
    const uint64_t m6Tid = g_m6Threads[4].tid;
    return m6Tid != victorios::sched::kInvalidTid && cur->tgid == m6Tid
        && cur->pml4Physical == g_m6Threads[4].pml4Physical;
}

/// @brief Handle `ExecImage`: replace cur address space with ELF64 image and System V stack.
/// @param cur Active caller ThreadControlBlock entering a new executable.
/// @param frame Saved `SyscallFrame` updated with new RIP and RSP on success.
/// @return Zero on success, or negative errno on validation or memory failure.
inline int64_t handleExecImage(victorios::sched::ThreadControlBlock* cur,
    victorios::abi::SyscallFrame* frame) noexcept
{
    using namespace victorios::abi;
    using namespace victorios::elf;
    using namespace victorios::ipc;
    using namespace victorios::mm;
    using namespace victorios::kernel;

    if (cur == nullptr || g_activePageBackend == nullptr)
        return kErrBadCap;

    // Privileged control path for `posix.elf` to arm or consume verified `setuid`/`setgid` exec.
    if (frame->arg1 == UINT64_MAX) {
        if (!isPosixServerThread(cur))
            return kErrPerm;
        uint8_t digest[victorios::sys::kSha256DigestBytes] { };
        if (frame->arg3 != 0ULL
            && !copyFromUser(digest, frame->arg2, sizeof(digest)))
            return kErrFault;
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        auto* target = g_scheduler.findThread(frame->arg0);
        if (target == nullptr || !target->isUser
            || target->state == victorios::sched::ThreadState::Exited)
            return kErrSrch;
        target->pendingSecureExec = (frame->arg3 != 0ULL);
        target->execVerified = false;
        for (size_t i = 0U; i < sizeof(digest); ++i)
            target->expectedExecDigest[i] = frame->arg3 != 0ULL ? digest[i] : 0U;
        return 0LL;
    }
    if (frame->arg1 == UINT64_MAX - 1ULL) {
        if (!isPosixServerThread(cur))
            return kErrPerm;
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        auto* target = g_scheduler.findThread(frame->arg0);
        if (target == nullptr || !target->isUser)
            return kErrSrch;
        const bool verified = target->execVerified;
        target->execVerified = false;
        return verified ? 1LL : 0LL;
    }

    // Fast read-only probe confirming an unmodified ramdisk ELF image of matching byte size.
    if (frame->arg1 == UINT64_MAX - 2ULL) {
        char pathBuf[256] { };
        size_t pathLen = 0U;
        if (!copyUserCString(frame->arg0, pathBuf, sizeof(pathBuf), pathLen))
            return kErrFault;
        victorios::types::Span<const uint8_t> elfSpan { };
        if (!resolveTarElfSpan(victorios::types::StringView(pathBuf, pathLen), elfSpan)
            || elfSpan.size() != frame->arg2) {
            return kErrNoEnt;
        }
        return 0LL;
    }

    uint64_t newPml4 = 0ULL;
    uint64_t entryPoint = 0ULL;
    uint64_t loadCursor = 0ULL;
    uint64_t initialRsp = 0ULL;
    {
        victorios::smp::ScopedLockGuard execGuard(g_execLock);
        victorios::types::Span<const uint8_t> elfSpan { };
        const bool mainFromRamdisk = (frame->arg1 == 0ULL);
        if (mainFromRamdisk) {
            char pathBuf[256] { };
            size_t pathLen = 0U;
            if (!copyUserCString(frame->arg0, pathBuf, sizeof(pathBuf), pathLen))
                return kErrFault;
            if (!resolveTarElfSpan(victorios::types::StringView(pathBuf, pathLen), elfSpan))
                return kErrNoEnt;
        } else {
            if (!isValidUserRange(frame->arg0, frame->arg1, kMaxExecImageBytes))
                return kErrFault;
            if (!copyFromUser(g_execElfBuf, frame->arg0, static_cast<size_t>(frame->arg1)))
                return kErrFault;
            elfSpan = victorios::types::Span<const uint8_t>(
                g_execElfBuf, static_cast<size_t>(frame->arg1));
        }

        static char argvBuf[kMaxExecArgs][kMaxExecStrLen];
        static char envpBuf[kMaxExecArgs][kMaxExecStrLen];
        victorios::types::StringView argvViews[kMaxExecArgs] { };
        victorios::types::StringView envpViews[kMaxExecArgs] { };
        size_t argc = 0U;
        size_t envc = 0U;
        if (!copyUserStringArray(frame->arg2, argvBuf, argvViews, kMaxExecArgs, argc)
            || !copyUserStringArray(frame->arg3, envpBuf, envpViews, kMaxExecArgs, envc))
            return kErrFault;

        bool needSecureDigest = false;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            needSecureDigest = cur->pendingSecureExec;
        }
        victorios::sys::Sha256Digest actualDigest { };
        if (needSecureDigest)
            victorios::sys::Sha256::compute(elfSpan.data(), elfSpan.size(), actualDigest);

        UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        newPml4 = userSpace.create(g_kernelPml4Phys);
        if (newPml4 == 0ULL)
            return kErrNoMem;

        uint16_t objectType = kObjectTypeExec;
        if (Elf64Parser::readObjectType(elfSpan, objectType) != ParseError::Ok) {
            (void)userSpace.destroyUserSpace(newPml4);
            return kErrNoExec;
        }
        victorios::types::Span<const uint8_t> interpSpan { };
        if (Elf64Parser::extractInterpSpan(elfSpan, interpSpan) != ParseError::Ok) {
            (void)userSpace.destroyUserSpace(newPml4);
            return kErrNoExec;
        }
        // Position-independent objects allocate from a randomized per-process mmap region.
        // Fixed-address ET_EXEC objects always load at bias zero.
        loadCursor = randomizeMmapBase();
        const uint64_t mainBias = objectType == kObjectTypeDyn ? loadCursor : 0ULL;

        ElfLoadInfo elfInfo { };
        if (!userSpace.loadElf64WithInfo(newPml4, elfSpan, elfInfo, mainBias,
                mainFromRamdisk ? &g_ramdiskElfRoCache : nullptr, g_zeroPagePhys)) {
            (void)userSpace.destroyUserSpace(newPml4);
            return kErrNoExec;
        }
        if (mainBias != 0ULL) {
            const uint64_t gapPages = (kernelRandomU64() & 0xFFULL) + 1ULL;
            loadCursor = mainBias + elfInfo.spanSize + (gapPages * kPageSize4K);
        }

        ElfLoadInfo interpInfo { };
        entryPoint = elfInfo.entryAddress;
        if (!interpSpan.empty()) {
            const size_t pathLen = interpSpan.size() - 1U;
            if (pathLen >= 256U) {
                (void)userSpace.destroyUserSpace(newPml4);
                return kErrNoEnt;
            }
            const auto* pathData = reinterpret_cast<const char*>(interpSpan.data());
            victorios::types::Span<const uint8_t> interpElf { };
            if (!resolveTarElfSpan(victorios::types::StringView(pathData, pathLen), interpElf)) {
                (void)userSpace.destroyUserSpace(newPml4);
                return kErrNoEnt;
            }
            uint16_t interpType = kObjectTypeExec;
            if (Elf64Parser::readObjectType(interpElf, interpType) != ParseError::Ok) {
                (void)userSpace.destroyUserSpace(newPml4);
                return kErrNoExec;
            }
            const uint64_t interpBias = interpType == kObjectTypeDyn ? loadCursor : 0ULL;
            if (!userSpace.loadElf64WithInfo(newPml4, interpElf, interpInfo, interpBias,
                    &g_ramdiskElfRoCache, g_zeroPagePhys)) {
                (void)userSpace.destroyUserSpace(newPml4);
                return kErrNoExec;
            }
            if (interpBias != 0ULL)
                loadCursor += interpInfo.spanSize;
            entryPoint = interpInfo.entryAddress;
        }

        constexpr size_t kExecStackPages = 8U;
        const uint64_t stackTop = randomizeUserStackTop();
        PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
        const uint64_t stackFlags = kFlagUser | kFlagWritable | kFlagNoExecute;
        uint64_t topStackFramePhys = 0ULL;
        for (size_t i = 0U; i < kExecStackPages; ++i) {
            const uint64_t pageVirt = stackTop - static_cast<uint64_t>(kExecStackPages - i) * kPageSize4K;
            const uint64_t framePhys = g_activePageBackend->allocateZeroedFrame();
            if (framePhys == 0ULL || !mapper.mapPage4K(newPml4, pageVirt, framePhys, stackFlags)) {
                (void)userSpace.destroyUserSpace(newPml4);
                return kErrNoMem;
            }
            if (i + 1U == kExecStackPages)
                topStackFramePhys = framePhys;
        }

        auto* topVirt = static_cast<uint8_t*>(g_activePageBackend->physToVirt(topStackFramePhys));
        if (topVirt == nullptr) {
            (void)userSpace.destroyUserSpace(newPml4);
            return kErrNoMem;
        }

        bool isSecureExec = false;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            if (cur->pendingSecureExec) {
                victorios::sys::Sha256Digest expected { };
                for (size_t i = 0U; i < victorios::sys::kSha256DigestBytes; ++i)
                    expected.bytes[i] = cur->expectedExecDigest[i];
                const bool matched = needSecureDigest && actualDigest.equals(expected);
                isSecureExec = matched;
                cur->execVerified = matched;
                cur->pendingSecureExec = false;
                for (size_t i = 0U; i < victorios::sys::kSha256DigestBytes; ++i)
                    cur->expectedExecDigest[i] = 0U;
            } else {
                cur->execVerified = false;
            }
        }

        AuxEntry auxv[7] = { };
        size_t auxvCount = 0U;
        auxv[auxvCount++] = { kAtPhdr, elfInfo.phdrVaddr };
        auxv[auxvCount++] = { kAtPhent, elfInfo.phentSize };
        auxv[auxvCount++] = { kAtPhnum, elfInfo.phnum };
        auxv[auxvCount++] = { kAtPagesz, kPageSize4K };
        auxv[auxvCount++] = { kAtEntry, elfInfo.entryAddress };
        auxv[auxvCount++] = { kAtSecure, isSecureExec ? 1ULL : 0ULL };
        if (!interpSpan.empty())
            auxv[auxvCount++] = { kAtBase, interpInfo.loadBias };
        uint8_t atRandom[16] { };
        (void)kernelRandomBytes(atRandom, sizeof(atRandom));
        const bool stackOk = UserStackBuilder::build(
            victorios::types::Span<uint8_t>(topVirt, kPageSize4K), stackTop,
            victorios::types::Span<const victorios::types::StringView>(argvViews, argc),
            victorios::types::Span<const victorios::types::StringView>(envpViews, envc),
            victorios::types::Span<const AuxEntry>(auxv, auxvCount), initialRsp,
            victorios::types::Span<const uint8_t>(atRandom, sizeof(atRandom)));
        victorios::mm::zeroizeBytes(atRandom, sizeof(atRandom));
        if (!stackOk) {
            (void)userSpace.destroyUserSpace(newPml4);
            return kErrNoMem;
        }

        if (cur->ipcFramePhys != 0ULL
            && !userSpace.mapSharedRegion(
                newPml4, kClientPosixBufAddr, cur->ipcFramePhys, sizeof(SharedIpcBuffer), true)) {
            (void)userSpace.destroyUserSpace(newPml4);
            return kErrNoMem;
        }
        if (!mapVdsoIntoUserSpace(userSpace, newPml4)) {
            (void)userSpace.destroyUserSpace(newPml4);
            return kErrNoMem;
        }
    }

    const uint64_t oldPml4 = cur->pml4Physical;
    bool killedSibling = false;
    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        const uint64_t leaderTid = cur->tgid != victorios::sched::kInvalidTid ? cur->tgid : cur->tid;
        const size_t count = g_scheduler.threadCount();
        for (size_t i = 0U; i < count; ++i) {
            auto* t = g_scheduler.threadAt(i);
            if (t == nullptr || t == cur || !t->isUser
                || t->state == victorios::sched::ThreadState::Unused)
                continue;
            const uint64_t tLeader = t->tgid != victorios::sched::kInvalidTid ? t->tgid : t->tid;
            if (tLeader == leaderTid || (oldPml4 != 0ULL && t->pml4Physical == oldPml4)) {
                t->exitCode = 0LL;
                t->state = victorios::sched::ThreadState::Exited;
                t->futexKey = 0ULL;
                t->waitingIrq = false;
                t->waitingSigWait = false;
                t->sleepDeadlineTick = 0ULL;
                t->pml4Physical = 0ULL;
                (void)g_objectTable.unlinkThreadFromAllEndpoints(t);
                killedSibling = true;
            }
        }
        for (size_t j = 0U; j < kMaxSpawnedUserThreads; ++j) {
            if (g_spawnedSlotUsed[j] && &g_spawnedThreads[j] != cur
                && g_spawnedThreads[j].state == victorios::sched::ThreadState::Exited
                && __atomic_load_n(&g_spawnedThreads[j].onCpu, __ATOMIC_ACQUIRE) == 0U) {
                const uint64_t sLeader = g_spawnedThreads[j].tgid != victorios::sched::kInvalidTid
                    ? g_spawnedThreads[j].tgid
                    : g_spawnedThreads[j].tid;
                if (sLeader == leaderTid) {
                    (void)g_objectTable.unlinkThreadFromAllEndpoints(&g_spawnedThreads[j]);
                    (void)g_scheduler.removeExitedThread(g_spawnedThreads[j].tid);
                    g_spawnedSlotUsed[j] = false;
                }
            }
        }
        cur->pml4Physical = newPml4;
        cur->tgid = cur->tid;
        cur->isSpawnedWorker = false;
        cur->userEntry = entryPoint;
        cur->userStackTop = initialRsp;
        cur->fsBase = 0ULL;
        cur->nextMmapAddr = loadCursor;
        cur->hasFxState = false;
        cur->altStackBase = 0ULL;
        cur->altStackSize = 0ULL;
        cur->altStackFlags = victorios::sys::kAltStackDisable;
        if (cur->signalTableIdx < kMaxSignalTables) {
            g_signalTables[cur->signalTableIdx].resetForExec();
            g_processNextMmapAddr[cur->signalTableIdx] = loadCursor;
        }
        if (oldPml4 != 0ULL && oldPml4 != g_kernelPml4Phys)
            enqueueDestroyPml4Unlocked(oldPml4);
    }

    {
        const uint32_t cpuId = currentCpuId();
        victorios::sched::ThreadControlBlock* owner
            = __atomic_load_n(&g_cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE);
        clearCr0Ts();
        if (owner != nullptr && owner != cur && owner->isUser) {
            asm volatile("fxsave64 %0" : "=m"(owner->fxState));
            owner->hasFxState = true;
            owner->fpuOwnerCpu = -1;
        }
        victorios::mm::zeroizeFxState(cur->fxState);
        asm volatile("fxrstor64 %0" : : "m"(cur->fxState));
        cur->fpuOwnerCpu = static_cast<int8_t>(cpuId);
        __atomic_store_n(&g_cpuFpuOwner[cpuId], cur, __ATOMIC_RELEASE);
    }
    if (killedSibling)
        kickAllAps();
    writeFsBaseIfNeeded(0ULL);
    switchAddressSpaceIfNeeded(newPml4, cur->pcid);
    if (oldPml4 != 0ULL && oldPml4 != g_kernelPml4Phys)
        broadcastTlbShootdownRange(oldPml4, 0ULL, 0ULL);
    reclaimPendingAddressSpaces();

    frame->userRip = entryPoint;
    frame->userRsp = initialRsp;
    frame->userRflags = 0x202ULL;
    frame->rbx = 0ULL;
    frame->rbp = 0ULL;
    frame->r12 = 0ULL;
    frame->r13 = 0ULL;
    frame->r14 = 0ULL;
    frame->r15 = 0ULL;
    frame->arg2 = 0ULL;
    return 0LL;
}

/// @brief Handle `ForkProcess`: clone caller address space, `FPU` state, and CNode into a child thread.
/// @param cur Active caller ThreadControlBlock initiating fork.
/// @param frame Saved parent `SyscallFrame` replicated for child return value zero.
/// @return Positive child thread identifier in parent, or negative errno on error.
inline int64_t handleForkProcess(victorios::sched::ThreadControlBlock* cur,
    victorios::abi::SyscallFrame* frame) noexcept
{
    using namespace victorios::abi;
    using namespace victorios::ipc;
    using namespace victorios::mm;
    using namespace victorios::kernel;

    if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr || g_posixEpIdGlobal == 0ULL)
        return kErrBadCap;

    reclaimPendingAddressSpaces();

    uint32_t slot = 0U;
    size_t forkIdx = kMaxForkThreads;
    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        for (uint32_t s = 1U; s < static_cast<uint32_t>(kMaxClientPoolSlots); ++s) {
            if (!g_clientSlotInUse[s] && g_clientPoolFrames[s] != 0ULL) {
                slot = s;
                g_clientSlotInUse[s] = true;
                break;
            }
        }
        if (slot == 0U)
            return kErrAgain;
        for (size_t i = 0U; i < kMaxForkThreads; ++i) {
            if (!g_forkSlotUsed[i]) {
                g_forkSlotUsed[i] = true;
                forkIdx = i;
                break;
            }
        }
        if (forkIdx == kMaxForkThreads) {
            g_clientSlotInUse[slot] = false;
            return kErrAgain;
        }
    }

    auto releaseReservedForkSlot = [forkIdx, slot]() noexcept {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        g_forkSlotUsed[forkIdx] = false;
        g_clientSlotInUse[slot] = false;
    };

    g_activePageBackend->zeroizeIpcBuffer(g_clientPoolFrames[slot]);

    // Write the kernel-allocated slot index before cloning so both parent and
    // child receive the assigned slot in their own address space.
    if (frame->arg0 != 0ULL && !copyToUserObj(frame->arg0, slot)) {
        releaseReservedForkSlot();
        return kErrFault;
    }

    UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
    uint64_t childPml4 = 0ULL;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        childPml4 = userSpace.cloneUserSpaceCow(
            cur->pml4Physical, g_kernelPml4Phys, kClientPosixBufAddr);
        if (childPml4 != 0ULL) {
            if (__atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE) > 1U)
                broadcastTlbShootdownRange(cur->pml4Physical, 0ULL, 0ULL);
            else
                loadCr3AndTrack(cur->pml4Physical, cur->pcid, true);
        }
    }
    if (childPml4 == 0ULL) {
        releaseReservedForkSlot();
        return kErrNoMem;
    }
    __atomic_fetch_add(&g_cowForkCount, 1ULL, __ATOMIC_RELAXED);
    if (!userSpace.mapSharedRegion(
            childPml4, kClientPosixBufAddr, g_clientPoolFrames[slot], sizeof(SharedIpcBuffer), true)
        || !mapVdsoIntoUserSpace(userSpace, childPml4)) {
        (void)userSpace.destroyUserSpace(childPml4);
        releaseReservedForkSlot();
        return kErrNoMem;
    }

    CNode& childCNode = g_forkCNodes[forkIdx];
    childCNode = CNode { };
    const Capability epCap {
        .kind = CapabilityKind::Endpoint,
        .rights = CapabilityRights { kRightWrite },
        .objectId = g_posixEpIdGlobal,
        .badge = 0x100ULL + static_cast<uint64_t>(slot),
    };
    const Capability memCap {
        .kind = CapabilityKind::MemoryFrame,
        .rights = CapabilityRights { kRightRead | kRightWrite },
        .objectId = g_clientPoolFrameIds[slot],
        .badge = 0ULL,
    };
    if (!childCNode.insert(1U, epCap) || !childCNode.insert(2U, memCap)) {
        (void)userSpace.destroyUserSpace(childPml4);
        releaseReservedForkSlot();
        return kErrNoMem;
    }

    const uint64_t stackTop = g_forkKernelStacks[forkIdx].top();
    const uint64_t childFrameAddr = (stackTop - sizeof(SyscallFrame)) & ~0xFULL;
    *reinterpret_cast<SyscallFrame*>(static_cast<uintptr_t>(childFrameAddr)) = *frame;

    auto& child = g_forkThreads[forkIdx];
    child = victorios::sched::ThreadControlBlock { };
    child.tid = __atomic_fetch_add(&g_nextUserTid, 1ULL, __ATOMIC_RELAXED);
    child.tgid = child.tid;
    child.isUser = true;
    child.pml4Physical = childPml4;
    child.rootCNode = &childCNode;
    child.parentTid = cur->tid;
    child.ipcFramePhys = g_clientPoolFrames[slot];
    child.clientSlot = slot;
    child.fsBase = cur->fsBase;
    child.nextMmapAddr = cur->nextMmapAddr;
    child.sigMask = cur->sigMask;
    child.schedPolicy = cur->schedPolicy;
    child.schedPriority = cur->schedPriority;
    // File-backed VMA metadata must survive fork so SIGBUS past end of file
    // keeps working in the child.
    for (size_t i = 0U; i < 64U; ++i)
        child.vmas[i] = cur->vmas[i];
    child.altStackBase = cur->altStackBase;
    child.altStackSize = cur->altStackSize;
    child.altStackFlags = cur->altStackFlags;
    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        child.signalTableIdx = allocateSignalTableUnlocked();
        if (cur->signalTableIdx < kMaxSignalTables && child.signalTableIdx < kMaxSignalTables) {
            g_signalTables[child.signalTableIdx] = g_signalTables[cur->signalTableIdx];
            for (size_t w = 0U; w < victorios::sys::kItimerCount; ++w)
                g_signalTables[child.signalTableIdx].setItimer(w, 0ULL, 0ULL, 0ULL, 0ULL);
            // POSIX: a forked child starts with an empty pending signal set.
            g_signalTables[child.signalTableIdx].clearPending();
            g_processNextMmapAddr[child.signalTableIdx] = g_processNextMmapAddr[cur->signalTableIdx];
            g_processRlimitAs[child.signalTableIdx] = g_processRlimitAs[cur->signalTableIdx];
            g_processRlimitAsMax[child.signalTableIdx] = g_processRlimitAsMax[cur->signalTableIdx];
            g_processRlimitMemlock[child.signalTableIdx]
                = g_processRlimitMemlock[cur->signalTableIdx];
            g_processRlimitMemlockMax[child.signalTableIdx]
                = g_processRlimitMemlockMax[cur->signalTableIdx];
            g_processMappedBytes[child.signalTableIdx] = g_processMappedBytes[cur->signalTableIdx];
            g_processMlockFuture[child.signalTableIdx] = g_processMlockFuture[cur->signalTableIdx];
            child.nextMmapAddr = g_processNextMmapAddr[child.signalTableIdx];
        }
    }
    child.forkFrameAddr = childFrameAddr;
    child.kernelStackTop = stackTop;
    child.pcid = static_cast<uint16_t>(7U + (child.clientSlot % 128U));
    {
        const uint32_t cpuId = currentCpuId();
        if (__atomic_load_n(&g_cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE) == cur) {
            clearCr0Ts();
            asm volatile("fxsave64 %0" : "=m"(cur->fxState));
            cur->hasFxState = true;
        } else if (!cur->hasFxState) {
            victorios::mm::zeroizeFxState(cur->fxState);
            cur->hasFxState = true;
        }
    }
    __builtin_memcpy(child.fxState, cur->fxState, sizeof(child.fxState));
    child.hasFxState = true;

    child.savedRsp = victorios::sched::prepareKernelThreadStack(
        childFrameAddr,
        reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
        reinterpret_cast<uint64_t>(&forkChildEntry),
        reinterpret_cast<uint64_t>(&child));
    const bool apSched = (__atomic_load_n(&g_apSchedulingEnabled, __ATOMIC_ACQUIRE) != 0U);
    const uint32_t online = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
    if (apSched && online > 1U) {
        if (g_scheduler.cpuQueueCount(0U) == 0U && currentCpuId() == 0U)
            child.affinityCpu = 0U;
        else
            child.affinityCpu = 1U + (__atomic_fetch_add(&g_nextUserCpuRr, 1U, __ATOMIC_RELAXED) % (online - 1U));
    } else {
        child.affinityCpu = 0U;
    }
    bool added = false;
    if (child.savedRsp != 0ULL) {
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        added = g_scheduler.addThread(&child);
    }
    if (!added) {
        (void)userSpace.destroyUserSpace(childPml4);
        releaseReservedForkSlot();
        return kErrNoMem;
    }
    kickIdleCpuForThread(&child);

    return static_cast<int64_t>(child.tid);
}

/// @brief Dedicated `CNode` storage for one Milestone 6 (`M6`) server, client, and supervisor boot pass.
inline victorios::ipc::CNode g_m6CNodes[7] { };

/// @brief Guarded 32 kB kernel stacks for one `M6` server, client, and supervisor boot pass.
inline GuardedStack<32768> g_m6KernelStacks[7] { };

/// @brief Run one ELF64 program from `ramdisk.tar` with isolated `drv`, `blk`, `vfs`, `net`, and `posix` servers.
/// @param pageBackend Active page frame backend.
/// @param userSpace Address space helper wrapping pageBackend.
/// @param drvMod BootModule for `drv.elf`.
/// @param blkMod BootModule for `blk.elf`.
/// @param vfsMod BootModule for `vfs.elf`.
/// @param netMod BootModule for `net.elf`.
/// @param posixMod BootModule for `posix.elf`.
/// @param initMod BootModule for `init.elf` active Milestone-6 supervisor.
/// @param ramdiskFrameId Registered ObjectTable ID for `ramdisk.tar`.
/// @param elfSpan Raw ELF64 payload located inside `ramdisk.tar`.
/// @param argv Ordered argument strings passed on the initial System V stack.
/// @param envp Ordered environment strings passed on the initial System V stack.
/// @return True when client and servers all exit cleanly with status zero.
inline bool runM6Program(KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* drvMod, const victorios::boot::BootModule* blkMod,
    const victorios::boot::BootModule* vfsMod, const victorios::boot::BootModule* netMod,
    const victorios::boot::BootModule* posixMod, const victorios::boot::BootModule* initMod,
    uint64_t ramdiskFrameId, victorios::types::Span<const uint8_t> elfSpan,
    victorios::types::Span<const victorios::types::StringView> argv,
    victorios::types::Span<const victorios::types::StringView> envp) noexcept
{
    using namespace victorios::elf;
    using namespace victorios::ipc;
    using namespace victorios::mm;

    uint64_t drvEpId = 0ULL;
    uint64_t blkEpId = 0ULL;
    uint64_t vfsEpId = 0ULL;
    uint64_t netEpId = 0ULL;
    uint64_t posixEpId = 0ULL;
    uint64_t initEpId = 0ULL;
    uint64_t posixVfsFrameId = 0ULL;
    uint64_t vfsDrvFrameId = 0ULL;
    uint64_t posixNetFrameId = 0ULL;
    uint64_t vfsBlkFrameId = 0ULL;
    const uint64_t posixVfsPhys = pageBackend.allocateZeroedIpcBuffer();
    const uint64_t vfsDrvPhys = pageBackend.allocateZeroedIpcBuffer();
    const uint64_t posixNetPhys = pageBackend.allocateZeroedIpcBuffer();
    const uint64_t vfsBlkPhys = pageBackend.allocateZeroedIpcBuffer();
    uint64_t extraVfsPhys[kMaxServerWorkers - 1U] { };
    uint64_t extraNetPhys[kMaxServerWorkers - 1U] { };
    uint64_t extraVfsFrameIds[kMaxServerWorkers - 1U] { };
    uint64_t extraNetFrameIds[kMaxServerWorkers - 1U] { };
    if (blkMod == nullptr || initMod == nullptr || posixVfsPhys == 0ULL || vfsDrvPhys == 0ULL
        || posixNetPhys == 0ULL || vfsBlkPhys == 0ULL
        || g_objectTable.createEndpoint(drvEpId) == nullptr
        || g_objectTable.createEndpoint(blkEpId) == nullptr
        || g_objectTable.createEndpoint(vfsEpId) == nullptr
        || g_objectTable.createEndpoint(netEpId) == nullptr
        || g_objectTable.createEndpoint(posixEpId) == nullptr
        || g_objectTable.createEndpoint(initEpId) == nullptr
        || !g_objectTable.registerFrame(posixVfsPhys, sizeof(SharedIpcBuffer), posixVfsFrameId)
        || !g_objectTable.registerFrame(vfsDrvPhys, sizeof(SharedIpcBuffer), vfsDrvFrameId)
        || !g_objectTable.registerFrame(posixNetPhys, sizeof(SharedIpcBuffer), posixNetFrameId)
        || !g_objectTable.registerFrame(vfsBlkPhys, sizeof(SharedIpcBuffer), vfsBlkFrameId))
        return false;
    for (size_t w = 0U; w < kMaxServerWorkers - 1U; ++w) {
        extraVfsPhys[w] = pageBackend.allocateZeroedIpcBuffer();
        extraNetPhys[w] = pageBackend.allocateZeroedIpcBuffer();
        if (extraVfsPhys[w] == 0ULL || extraNetPhys[w] == 0ULL
            || !g_objectTable.registerFrame(
                extraVfsPhys[w], sizeof(SharedIpcBuffer), extraVfsFrameIds[w])
            || !g_objectTable.registerFrame(
                extraNetPhys[w], sizeof(SharedIpcBuffer), extraNetFrameIds[w]))
            return false;
    }

    g_posixEpIdGlobal = posixEpId;
    for (size_t i = 0U; i < kMaxForkThreads; ++i)
        g_forkSlotUsed[i] = false;
    for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i)
        g_spawnedSlotUsed[i] = false;
    for (size_t i = 0U; i < kMaxSignalTables; ++i)
        g_signalTableUsed[i] = false;
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i)
        g_pendingDestroyPml4s[i] = 0ULL;
    g_sharedRegions.reset(pageBackend);

    auto makeCap = [](CapabilityKind kind, uint32_t rights, uint64_t id, uint64_t badge) {
        return Capability {
            .kind = kind,
            .rights = CapabilityRights { rights },
            .objectId = id,
            .badge = badge,
        };
    };

    for (size_t i = 0U; i < 7U; ++i)
        g_m6CNodes[i] = CNode { };

    const uint32_t kRw = kRightRead | kRightWrite;
    bool capsOk = g_m6CNodes[0].insert(1U, makeCap(CapabilityKind::Endpoint, kRightAll, drvEpId, 0ULL))
        && g_m6CNodes[0].insert(2U, makeCap(CapabilityKind::MemoryFrame, kRw, vfsDrvFrameId, 0ULL))
        && g_m6CNodes[0].insert(3U, makeCap(CapabilityKind::MemoryFrame, kRightRead, ramdiskFrameId, 0ULL))
        && g_m6CNodes[0].insert(4U,
            makeCap(CapabilityKind::IoPort, kRw,
                victorios::ipc::encodeIoPortRange(victorios::hal::kCmosIndexPort, 2U), 0ULL))
        && g_m6CNodes[1].insert(1U, makeCap(CapabilityKind::Endpoint, kRightAll, blkEpId, 0ULL))
        && g_m6CNodes[1].insert(2U, makeCap(CapabilityKind::MemoryFrame, kRw, vfsBlkFrameId, 0ULL))
        && g_m6CNodes[2].insert(1U, makeCap(CapabilityKind::Endpoint, kRightAll, vfsEpId, 0ULL))
        && g_m6CNodes[2].insert(2U, makeCap(CapabilityKind::Endpoint, kRightWrite, drvEpId, 0x02ULL))
        && g_m6CNodes[2].insert(3U, makeCap(CapabilityKind::MemoryFrame, kRw, posixVfsFrameId, 0ULL))
        && g_m6CNodes[2].insert(4U, makeCap(CapabilityKind::MemoryFrame, kRw, vfsDrvFrameId, 0ULL))
        && g_m6CNodes[2].insert(5U, makeCap(CapabilityKind::Endpoint, kRightWrite, blkEpId, 0x05ULL))
        && g_m6CNodes[2].insert(6U, makeCap(CapabilityKind::MemoryFrame, kRw, vfsBlkFrameId, 0ULL))
        && g_m6CNodes[3].insert(1U, makeCap(CapabilityKind::Endpoint, kRightAll, netEpId, 0ULL))
        && g_m6CNodes[3].insert(2U, makeCap(CapabilityKind::MemoryFrame, kRw, posixNetFrameId, 0ULL))
        && g_m6CNodes[4].insert(1U, makeCap(CapabilityKind::Endpoint, kRightAll, posixEpId, 0ULL))
        && g_m6CNodes[4].insert(2U, makeCap(CapabilityKind::Endpoint, kRightWrite, vfsEpId, 0x03ULL))
        && g_m6CNodes[4].insert(3U, makeCap(CapabilityKind::MemoryFrame, kRw, g_clientPoolFrameIds[0], 0ULL))
        && g_m6CNodes[4].insert(4U, makeCap(CapabilityKind::MemoryFrame, kRw, posixVfsFrameId, 0ULL))
        && g_m6CNodes[4].insert(5U, makeCap(CapabilityKind::Endpoint, kRightWrite, netEpId, 0x04ULL))
        && g_m6CNodes[4].insert(6U, makeCap(CapabilityKind::MemoryFrame, kRw, posixNetFrameId, 0ULL))
        && g_m6CNodes[4].insert(7U, makeCap(CapabilityKind::Endpoint, kRightWrite, initEpId, 0x7FULL))
        && g_m6CNodes[5].insert(1U, makeCap(CapabilityKind::Endpoint, kRightWrite, posixEpId, 0x100ULL))
        && g_m6CNodes[5].insert(2U, makeCap(CapabilityKind::MemoryFrame, kRw, g_clientPoolFrameIds[0], 0ULL))
        && g_m6CNodes[6].insert(1U, makeCap(CapabilityKind::Endpoint, kRightAll, initEpId, 0ULL));

    if (capsOk && g_blkMmioFrameId != 0ULL && g_blkDmaFrameId != 0ULL) {
        capsOk = g_m6CNodes[1].insert(3U, makeCap(CapabilityKind::MemoryFrame, kRw, g_blkMmioFrameId, 0ULL))
            && g_m6CNodes[1].insert(4U, makeCap(CapabilityKind::MemoryFrame, kRw, g_blkDmaFrameId, 0ULL));
    }

    if (capsOk && g_nicMmioFrameId != 0ULL && g_nicDmaFrameId != 0ULL) {
        capsOk = g_m6CNodes[3].insert(3U, makeCap(CapabilityKind::MemoryFrame, kRw, g_nicMmioFrameId, 0ULL))
            && g_m6CNodes[3].insert(4U, makeCap(CapabilityKind::MemoryFrame, kRw, g_nicDmaFrameId, 0ULL));
        if (capsOk && g_ioApicReady && g_nicIrqGsi < victorios::arch::kMaxIoApicIrqs) {
            g_irqPendingCount[g_nicIrqGsi] = 0ULL;
            (void)g_ioApic.maskPin(static_cast<uint8_t>(g_nicIrqGsi - g_ioApic.gsiBase()));
            capsOk = g_m6CNodes[3].insert(
                5U, makeCap(CapabilityKind::Irq, kRw, encodeIrqGsi(g_nicIrqGsi), 0ULL));
        }
    }

    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        g_clientSlotInUse[0] = true;
        for (size_t s = 1U; s < kMaxClientPoolSlots; ++s)
            g_clientSlotInUse[s] = false;
    }
    for (size_t s = 0U; capsOk && s < kMaxClientPoolSlots; ++s) {
        capsOk = g_m6CNodes[4].insert(static_cast<uint32_t>(10U + s),
            makeCap(CapabilityKind::MemoryFrame, kRw, g_clientPoolFrameIds[s], 0ULL));
    }
    for (size_t w = 0U; capsOk && w < kMaxServerWorkers - 1U; ++w) {
        const uint32_t idx = static_cast<uint32_t>(w);
        const uint64_t wBadge = static_cast<uint64_t>(w + 1U);
        capsOk = g_m6CNodes[4].insert(192U + idx,
                     makeCap(CapabilityKind::Endpoint, kRightWrite, vfsEpId, kVfsWorkerBadgeBase + wBadge))
            && g_m6CNodes[4].insert(195U + idx,
                makeCap(CapabilityKind::MemoryFrame, kRw, extraVfsFrameIds[w], 0ULL))
            && g_m6CNodes[4].insert(198U + idx,
                makeCap(CapabilityKind::Endpoint, kRightWrite, netEpId, kNetWorkerBadgeBase + wBadge))
            && g_m6CNodes[4].insert(201U + idx,
                makeCap(CapabilityKind::MemoryFrame, kRw, extraNetFrameIds[w], 0ULL))
            && g_m6CNodes[2].insert(7U + idx,
                makeCap(CapabilityKind::MemoryFrame, kRw, extraVfsFrameIds[w], 0ULL))
            && g_m6CNodes[3].insert(6U + idx,
                makeCap(CapabilityKind::MemoryFrame, kRw, extraNetFrameIds[w], 0ULL));
    }
    if (!capsOk
        || !initUserModuleThread(g_m6Threads[0], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            drvMod, &g_m6CNodes[0], g_m6KernelStacks[0].data(), g_m6KernelStacks[0].usableSize())
        || !initUserModuleThread(g_m6Threads[1], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            blkMod, &g_m6CNodes[1], g_m6KernelStacks[1].data(), g_m6KernelStacks[1].usableSize())
        || !initUserModuleThread(g_m6Threads[2], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            vfsMod, &g_m6CNodes[2], g_m6KernelStacks[2].data(), g_m6KernelStacks[2].usableSize())
        || !initUserModuleThread(g_m6Threads[3], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            netMod, &g_m6CNodes[3], g_m6KernelStacks[3].data(), g_m6KernelStacks[3].usableSize())
        || !initUserModuleThread(g_m6Threads[4], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            posixMod, &g_m6CNodes[4], g_m6KernelStacks[4].data(), g_m6KernelStacks[4].usableSize())
        || !initUserModuleThread(g_m6Threads[6], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            initMod, &g_m6CNodes[6], g_m6KernelStacks[6].data(), g_m6KernelStacks[6].usableSize()))
        return false;

    const uint64_t cliPml4 = userSpace.create(g_kernelPml4Phys);
    uint64_t cliBias = 0ULL;
    ElfLoadInfo cliInfo { };
    if (cliPml4 == 0ULL
        || !computeInitialImageLoadBias(elfSpan, cliBias)
        || !userSpace.loadElf64WithInfo(
            cliPml4, elfSpan, cliInfo, cliBias, nullptr, g_zeroPagePhys))
        return false;

    constexpr size_t kCliStackPages = 8U;
    const uint64_t cliStackTop = randomizeUserStackTop();
    PageTableMapper<KernelPageBackend> mapper(pageBackend);
    const uint64_t stackFlags = kFlagUser | kFlagWritable | kFlagNoExecute;
    uint64_t topPhys = 0ULL;
    for (size_t i = 0U; i < kCliStackPages; ++i) {
        const uint64_t pv = cliStackTop - static_cast<uint64_t>(kCliStackPages - i) * kPageSize4K;
        const uint64_t fp = pageBackend.allocateZeroedFrame();
        if (fp == 0ULL || !mapper.mapPage4K(cliPml4, pv, fp, stackFlags))
            return false;
        if (i + 1U == kCliStackPages)
            topPhys = fp;
    }
    auto* topVirt = static_cast<uint8_t*>(pageBackend.physToVirt(topPhys));
    const AuxEntry auxv[] = {
        { kAtPhdr, cliInfo.phdrVaddr },
        { kAtPhent, cliInfo.phentSize },
        { kAtPhnum, cliInfo.phnum },
        { kAtPagesz, kPageSize4K },
        { kAtEntry, cliInfo.entryAddress },
    };
    uint8_t atRandom[16] { };
    (void)kernelRandomBytes(atRandom, sizeof(atRandom));
    uint64_t initialRsp = 0ULL;
    const bool cliStackOk = topVirt != nullptr
        && UserStackBuilder::build(victorios::types::Span<uint8_t>(topVirt, kPageSize4K),
            cliStackTop, argv, envp, auxv, initialRsp,
            victorios::types::Span<const uint8_t>(atRandom, sizeof(atRandom)));
    victorios::mm::zeroizeBytes(atRandom, sizeof(atRandom));
    if (!cliStackOk
        || !userSpace.mapSharedRegion(
            cliPml4, kClientPosixBufAddr, g_clientPoolFrames[0], sizeof(SharedIpcBuffer), true)
        || !mapVdsoIntoUserSpace(userSpace, cliPml4))
        return false;

    auto& cli = g_m6Threads[5];
    cli = victorios::sched::ThreadControlBlock { };
    cli.tid = g_nextUserTid++;
    cli.tgid = cli.tid;
    cli.isUser = true;
    cli.pml4Physical = cliPml4;
    cli.userEntry = cliInfo.entryAddress;
    cli.userStackTop = initialRsp;
    cli.rootCNode = &g_m6CNodes[5];
    cli.ipcFramePhys = g_clientPoolFrames[0];
    cli.clientSlot = 0U;
    cli.pcid = 7U;
    cli.signalTableIdx = allocateSignalTable();
    if (cli.signalTableIdx < kMaxSignalTables) {
        const uint64_t minNext = cliBias != 0ULL
            ? (cliBias + cliInfo.spanSize + 16ULL * kPageSize4K)
            : 0ULL;
        if (minNext > g_processNextMmapAddr[cli.signalTableIdx])
            g_processNextMmapAddr[cli.signalTableIdx] = minNext;
        cli.nextMmapAddr = g_processNextMmapAddr[cli.signalTableIdx];
    }
    const victorios::boot::BootModule* serverMods[5] = {
        drvMod, blkMod, vfsMod, netMod, posixMod
    };
    victorios::sys::InitSupervisor m6Supervisor;
    invalidatePcidCache(0ULL);
    for (size_t i = 0U; i < 5U; ++i) {
        g_m6Threads[i].isProtectedServer = true;
        g_m6Threads[i].pinToBsp = (i != 2U && i != 4U);
        g_m6Threads[i].pcid = static_cast<uint16_t>(1U + i);
        g_m6Threads[i].signalTableIdx = allocateSignalTable();
        if (g_m6Threads[i].signalTableIdx < kMaxSignalTables
            && g_m6Threads[i].nextMmapAddr > g_processNextMmapAddr[g_m6Threads[i].signalTableIdx]) {
            g_processNextMmapAddr[g_m6Threads[i].signalTableIdx] = g_m6Threads[i].nextMmapAddr;
        }
        g_m6Threads[i].schedPolicy = victorios::sched::kSchedRr;
        g_m6Threads[i].schedPriority = victorios::sched::kSchedPriorityMax;
        (void)m6Supervisor.registerService(static_cast<uint32_t>(i + 1U),
            static_cast<uint32_t>(i + 1U), 3U);
        (void)m6Supervisor.markStarted(static_cast<uint32_t>(i + 1U), g_m6Threads[i].tid);
    }
    g_m6Threads[6].isProtectedServer = true;
    g_m6Threads[6].pinToBsp = true;
    g_m6Threads[6].pcid = 6U;
    g_m6Threads[6].signalTableIdx = allocateSignalTable();
    if (g_m6Threads[6].signalTableIdx < kMaxSignalTables
        && g_m6Threads[6].nextMmapAddr > g_processNextMmapAddr[g_m6Threads[6].signalTableIdx]) {
        g_processNextMmapAddr[g_m6Threads[6].signalTableIdx] = g_m6Threads[6].nextMmapAddr;
    }
    g_m6Threads[6].schedPolicy = victorios::sched::kSchedRr;
    g_m6Threads[6].schedPriority = victorios::sched::kSchedPriorityMax;
    cli.kernelStackTop = g_m6KernelStacks[5].top();
    cli.savedRsp = victorios::sched::prepareKernelThreadStack(cli.kernelStackTop,
        reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
        reinterpret_cast<uint64_t>(&userThreadEntry), reinterpret_cast<uint64_t>(&cli));
    if (cli.savedRsp == 0ULL || !g_scheduler.initialize(&g_bootstrapThread))
        return false;
    const uint32_t onlineCpus = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
    g_scheduler.setCpuCount(onlineCpus);
    for (uint32_t cpu = 1U; cpu < onlineCpus && cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        g_apIdleThreads[cpu] = victorios::sched::ThreadControlBlock { };
        g_apIdleThreads[cpu].tid = 0x10000ULL + static_cast<uint64_t>(cpu);
        g_apIdleThreads[cpu].pml4Physical = g_kernelPml4Phys;
        g_apIdleThreads[cpu].kernelStackTop = g_apKernelStacks[cpu].top();
        g_apIdleThreads[cpu].isCpuIdle = true;
        __atomic_store_n(&g_apCpuIdle[cpu], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        (void)g_scheduler.setCpuIdleThread(cpu, &g_apIdleThreads[cpu]);
    }
    for (size_t i = 0U; i < 7U; ++i) {
        if (!g_scheduler.addThread(&g_m6Threads[i]))
            return false;
    }

    victorios::sched::ThreadControlBlock* first = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        first = g_scheduler.scheduleNextForCpu(0U);
    }
    if (first == nullptr || first == &g_bootstrapThread)
        return false;
    __atomic_store_n(&g_apUserSwitches, 0ULL, __ATOMIC_RELEASE);
    __atomic_store_n(&g_apSchedulingEnabled, 1U, __ATOMIC_RELEASE);
    kickAllAps();
    g_preemptEnabled = true;
    switchToThread(&g_bootstrapThread, first);
    g_preemptEnabled = false;

    for (;;) {
        reclaimPendingAddressSpaces();
        const uint64_t nowTick = __atomic_load_n(&g_timerTicks, __ATOMIC_RELAXED);
        for (size_t i = 0U; i < 5U; ++i) {
            const uint32_t svcId = static_cast<uint32_t>(i + 1U);
            if (g_m6Threads[i].state == victorios::sched::ThreadState::Exited
                && g_m6Threads[i].exitCode != 0LL) {
                if (m6Supervisor.stateOf(svcId) == victorios::sys::ServiceState::Running) {
                    bool shouldRestart = false;
                    uint64_t nextTick = 0ULL;
                    (void)m6Supervisor.recordExit(svcId, g_m6Threads[i].exitCode, nowTick,
                        shouldRestart, nextTick);
                }
                if (m6Supervisor.canRestartNow(svcId, nowTick)) {
                    const uint64_t oldPml4 = g_m6Threads[i].pml4Physical;
                    if (oldPml4 != 0ULL)
                        enqueueDestroyPml4(oldPml4);
                    {
                        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
                        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                        (void)g_objectTable.unlinkThreadFromAllEndpoints(&g_m6Threads[i]);
                        (void)g_scheduler.removeExitedThread(g_m6Threads[i].tid);
                    }
                    if (initUserModuleThread(g_m6Threads[i], g_nextUserTid++, userSpace,
                            g_kernelPml4Phys, serverMods[i], &g_m6CNodes[i],
                            g_m6KernelStacks[i].data(), g_m6KernelStacks[i].usableSize())) {
                        g_m6Threads[i].isProtectedServer = true;
                        g_m6Threads[i].pinToBsp = (i != 2U && i != 4U);
                        g_m6Threads[i].signalTableIdx = allocateSignalTable();
                        g_m6Threads[i].schedPolicy = victorios::sched::kSchedRr;
                        g_m6Threads[i].schedPriority = victorios::sched::kSchedPriorityMax;
                        (void)m6Supervisor.markStarted(svcId, g_m6Threads[i].tid);
                        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                        (void)g_scheduler.addThread(&g_m6Threads[i]);
                    }
                }
            }
        }
        bool anyCoreActive = false;
        for (size_t i = 0U; i < 6U; ++i) {
            if (g_m6Threads[i].state != victorios::sched::ThreadState::Exited) {
                anyCoreActive = true;
                break;
            }
            if (i < 5U && m6Supervisor.stateOf(static_cast<uint32_t>(i + 1U)) == victorios::sys::ServiceState::Restarting) {
                anyCoreActive = true;
                break;
            }
        }
        if (!anyCoreActive) {
            if (g_m6Threads[6].state != victorios::sched::ThreadState::Exited) {
                victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                g_m6Threads[6].state = victorios::sched::ThreadState::Exited;
                g_m6Threads[6].exitCode = 0LL;
                (void)g_objectTable.unlinkThreadFromAllEndpoints(&g_m6Threads[6]);
            }
            break;
        }
        asm volatile("cli" : : : "memory");
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            next = g_scheduler.scheduleNextForCpu(0U);
            __atomic_store_n(&g_apCpuIdle[0],
                static_cast<uint8_t>((next == nullptr || next == &g_bootstrapThread) ? 1U : 0U),
                __ATOMIC_RELEASE);
        }
        if (next != nullptr && next != &g_bootstrapThread) {
            g_preemptEnabled = true;
            switchToThread(&g_bootstrapThread, next);
            g_preemptEnabled = false;
        } else {
            asm volatile("sti; hlt; cli" : : : "memory");
        }
    }
    __atomic_store_n(&g_apCpuIdle[0], static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&g_apSchedulingEnabled, 0U, __ATOMIC_RELEASE);
    kickAllAps();
    if (onlineCpus > 1U) {
        constexpr uint64_t kMaxApDrainSpins = 5000000ULL;
        for (uint64_t spin = 0ULL; spin < kMaxApDrainSpins; ++spin) {
            bool allIdle = true;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                for (uint32_t cpu = 1U; cpu < onlineCpus && cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
                    if (g_scheduler.currentThreadForCpu(cpu) != &g_apIdleThreads[cpu]) {
                        allIdle = false;
                        break;
                    }
                }
            }
            if (allIdle)
                break;
            asm volatile("pause");
        }
        if (__atomic_load_n(&g_apUserSwitches, __ATOMIC_ACQUIRE) > 0ULL)
            g_console.writeString("[VICTORIOS] SMP AP user sched: OK\n");
    }
    reclaimPendingAddressSpaces();

    for (size_t i = 0U; i < 7U; ++i) {
        if (g_m6Threads[i].state != victorios::sched::ThreadState::Exited || g_m6Threads[i].exitCode != 0LL)
            return false;
    }
    return true;
}

} // namespace victorios::kernel

/// @brief Clean up and reschedule when a kernel thread returns from its entry function.
/// @param exitCode Return status from the exiting kernel thread.
extern "C" [[noreturn]] void kernelThreadReturn(int64_t exitCode)
{
    using namespace victorios::kernel;

    asm volatile("cli" : : : "memory");
    victorios::sched::ThreadControlBlock* prev = nullptr;
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
        prev = g_scheduler.currentThreadForCpu(currentCpuId());
        g_scheduler.exitThread(prev, exitCode);
        next = g_scheduler.scheduleNextForCpu(currentCpuId());
    }
    switchToThread(prev, next);
    haltForever();
}

/// @brief Handle `VmCreateSharedCap` out-of-line to keep `syscallDispatch` stack usage bounded.
/// @param cur Current Ring-3 thread issuing the syscall.
/// @param frame Saved `SyscallFrame` holding `virtBase`, `pageCount`, and `dstCapSlot`.
/// @return Zero on success, or a negative errno code.
[[gnu::noinline]] inline int64_t handleVmCreateSharedCap(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    using namespace victorios::abi;
    using namespace victorios::ipc;
    using namespace victorios::kernel;
    if (cur == nullptr || !cur->isUser || cur->rootCNode == nullptr || g_activePageBackend == nullptr)
        return kErrBadCap;
    const uint64_t virtBase = frame->arg0;
    const uint64_t pageCount = frame->arg1;
    const uint32_t dstCapSlot = static_cast<uint32_t>(frame->arg2);
    if (pageCount == 0ULL || pageCount > victorios::mm::kMaxSharedRegionPages
        || (virtBase & (victorios::mm::kPageSize4K - 1ULL)) != 0ULL
        || virtBase < victorios::mm::kUserMmapBase
        || virtBase >= victorios::mm::kUserMmapLimit
        || pageCount * victorios::mm::kPageSize4K > (victorios::mm::kUserMmapLimit - virtBase)) {
        return kErrInvalidArg;
    }
    if (dstCapSlot >= kCNodeSlots || cur->rootCNode->lookup(dstCapSlot) != nullptr)
        return kErrInvalidArg;
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    auto irqRestore = victorios::types::makeScopeExit(
        [savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    const uint32_t cpuIdx = currentCpuId();
    uint64_t* frames = g_sharedCapScratchFrames[cpuIdx < victorios::smp::kMaxSmpCpus ? cpuIdx : 0U];
    size_t retained = 0U;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
    for (size_t i = 0U; i < static_cast<size_t>(pageCount); ++i) {
        uint64_t phys = 0ULL;
        uint64_t flags = 0ULL;
        const uint64_t pageVirt = virtBase + static_cast<uint64_t>(i) * victorios::mm::kPageSize4K;
        if (!mapper.translate(cur->pml4Physical, pageVirt, phys, flags)
            || (flags & victorios::mm::kFlagPresent) == 0ULL
            || (flags & victorios::mm::kFlagUser) == 0ULL
            || (flags & victorios::mm::kFlagCow) != 0ULL) {
            for (size_t r = 0U; r < retained; ++r)
                (void)g_activePageBackend->freeFrame(frames[r]);
            return kErrFault;
        }
        if (!g_activePageBackend->retainFrame(phys)) {
            for (size_t r = 0U; r < retained; ++r)
                (void)g_activePageBackend->freeFrame(frames[r]);
            return kErrNoMem;
        }
        frames[retained++] = phys;
    }
    uint64_t objectId = 0ULL;
    bool created = false;
    {
        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
        created = g_sharedRegions.createFromPages(frames, static_cast<size_t>(pageCount), objectId);
    }
    if (!created) {
        for (size_t r = 0U; r < retained; ++r)
            (void)g_activePageBackend->freeFrame(frames[r]);
        return kErrNoMem;
    }
    const Capability cap {
        .kind = CapabilityKind::MemoryFrame,
        .rights = CapabilityRights { kRightAll },
        .objectId = objectId,
        .badge = 0ULL,
    };
    if (!cur->rootCNode->insert(dstCapSlot, cap)) {
        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
        (void)g_sharedRegions.destroy(objectId, *g_activePageBackend);
        return kErrInvalidArg;
    }
    return 0LL;
}

/// @brief Handle `VmMapShared` out-of-line to bound stack size and preserve lock ordering.
/// @param cur Current Ring-3 thread issuing the syscall.
/// @param frame Saved `SyscallFrame` holding mapping base, cap slot, length, and flags.
/// @return Mapped virtual base address on success, or a negative errno code.
[[gnu::noinline]] inline int64_t handleVmMapShared(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    using namespace victorios::abi;
    using namespace victorios::ipc;
    using namespace victorios::kernel;
    if (cur == nullptr || !cur->isUser || cur->rootCNode == nullptr || g_activePageBackend == nullptr)
        return kErrBadCap;
    const uint64_t mapLen = frame->arg2;
    const uint64_t protBits = frame->arg3 & 0x7ULL;
    const uint64_t pageOffset = frame->arg3 >> 32U;
    if (mapLen == 0ULL
        || mapLen > (victorios::mm::kUserMmapLimit - victorios::mm::kUserMmapBase)
        || (frame->arg3 & 0xFFFFFFF8ULL) != 0ULL
        || ((protBits & 2ULL) != 0ULL && (protBits & 4ULL) != 0ULL))
        return kErrInvalidArg;
    const Capability* cap = cur->rootCNode->lookup(static_cast<uint32_t>(frame->arg1));
    if (cap == nullptr || cap->kind != CapabilityKind::MemoryFrame)
        return kErrBadCap;
    uint32_t neededRights = kRightRead;
    if ((protBits & 2ULL) != 0ULL)
        neededRights |= kRightWrite;
    if (!cap->hasRights(neededRights))
        return kErrPermission;

    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    auto irqRestore = victorios::types::makeScopeExit(
        [savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    const uint32_t cpuIdx = currentCpuId();
    uint64_t* copiedPages = g_sharedCapScratchFrames[cpuIdx < victorios::smp::kMaxSmpCpus ? cpuIdx : 0U];
    size_t availPages = 0U;
    size_t retained = 0U;
    {
        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
        const auto* region = g_sharedRegions.find(cap->objectId);
        if (region == nullptr)
            return kErrBadCap;
        if (pageOffset > region->pageCount)
            return kErrInvalidArg;
        availPages = region->pageCount - static_cast<size_t>(pageOffset);
        for (size_t i = 0U; i < availPages; ++i) {
            const uint64_t phys = region->pages[static_cast<size_t>(pageOffset) + i];
            if (!g_activePageBackend->retainFrame(phys)) {
                for (size_t r = 0U; r < retained; ++r)
                    (void)g_activePageBackend->freeFrame(copiedPages[r]);
                return kErrNoMem;
            }
            copiedPages[retained++] = phys;
        }
    }
    auto releaseTempRefs = [&]() noexcept {
        for (size_t r = 0U; r < retained; ++r)
            (void)g_activePageBackend->freeFrame(copiedPages[r]);
    };

    const uint64_t alignedBytes = (mapLen + victorios::mm::kPageSize4K - 1ULL)
        & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t pageCount = alignedBytes / victorios::mm::kPageSize4K;
    if (pageCount == 0ULL) {
        releaseTempRefs();
        return kErrInvalidArg;
    }
    uint64_t virtBase = frame->arg0;
    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        // Enforce RLIMIT_AS on the full mapping length, even for pages left
        // unmapped past the end of the backing object.
        if (cur->signalTableIdx < kMaxSignalTables) {
            const uint64_t rlimitAs = g_processRlimitAs[cur->signalTableIdx];
            if (rlimitAs != ~0ULL /* kRlimInfinity */
                && g_processMappedBytes[cur->signalTableIdx] + alignedBytes > rlimitAs) {
                releaseTempRefs();
                return kErrNoMem;
            }
            // With MCL_FUTURE active, new mappings must fit RLIMIT_MEMLOCK.
            const uint64_t rlimitMemlock = g_processRlimitMemlock[cur->signalTableIdx];
            if (g_processMlockFuture[cur->signalTableIdx]
                && rlimitMemlock != ~0ULL /* kRlimInfinity */
                && g_processMappedBytes[cur->signalTableIdx] + alignedBytes > rlimitMemlock) {
                releaseTempRefs();
                return kErrAgain;
            }
        }
        if (virtBase == 0ULL) {
            if (cur->signalTableIdx < kMaxSignalTables) {
                if (g_processNextMmapAddr[cur->signalTableIdx] == 0ULL)
                    g_processNextMmapAddr[cur->signalTableIdx] = victorios::mm::kUserMmapBase;
                virtBase = g_processNextMmapAddr[cur->signalTableIdx];
                g_processNextMmapAddr[cur->signalTableIdx] += alignedBytes;
                cur->nextMmapAddr = g_processNextMmapAddr[cur->signalTableIdx];
            } else {
                virtBase = cur->nextMmapAddr;
                cur->nextMmapAddr += alignedBytes;
            }
        }
    }
    // PROT_NONE leaves the pages unmapped so accesses fault with SIGSEGV.
    if (protBits == 0ULL) {
        releaseTempRefs();
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        broadcastTlbShootdownRange(cur->pml4Physical, virtBase, pageCount);
        return static_cast<int64_t>(virtBase);
    }
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
    bool mapped = false;
    {
        victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
        mapped = userSpace.mapSharedPhysArray(cur->pml4Physical, virtBase, copiedPages, static_cast<uint64_t>(availPages), pageCount, (protBits & 2ULL) != 0ULL, (protBits & 4ULL) != 0ULL, [&](uint64_t pageVirt) noexcept { broadcastTlbShootdownRange(cur->pml4Physical, pageVirt, 1ULL); }, cap->hasRights(kRightWrite));
    }
    releaseTempRefs();
    if (!mapped)
        return kErrNoMem;
    {
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        if (cur->signalTableIdx < kMaxSignalTables)
            g_processMappedBytes[cur->signalTableIdx] += alignedBytes;
    }
    for (uint64_t off = 0ULL; off < alignedBytes; off += victorios::mm::kPageSize4K)
        asm volatile("invlpg (%0)" : : "r"(virtBase + off) : "memory");
    return static_cast<int64_t>(virtBase);
}

/// @brief Dispatch fast Ring-3 system calls arriving from Syscall.S.
/// @param frame Saved register and user-return frame built by syscallEntry.
/// @return Signed 64-bit system call result returned to Ring 3 in RAX.
extern "C" int64_t syscallDispatch(victorios::abi::SyscallFrame* frame)
{
    using namespace victorios::abi;
    using namespace victorios::ipc;
    using namespace victorios::kernel;

    if (frame == nullptr || !isCanonicalUserAddress(frame->userRip))
        return kErrFault;

    asm volatile("sti" : : : "memory");
    auto* cur = g_scheduler.currentThreadForCpu(currentCpuId());
    int64_t ret = kErrNoSys;
    bool checkSignals = true;

    switch (static_cast<SyscallNumber>(frame->syscallNumber)) {
    case SyscallNumber::WriteDebug: {
        if (!isValidUserBuffer(frame->arg0, frame->arg1)) {
            ret = kErrFault;
            break;
        }
        char chunk[256] { };
        uint64_t written = 0ULL;
        bool copyOk = true;
        while (written < frame->arg1) {
            const size_t n = (frame->arg1 - written) < sizeof(chunk)
                ? static_cast<size_t>(frame->arg1 - written)
                : sizeof(chunk);
            if (!copyFromUser(chunk, frame->arg0 + written, n)) {
                copyOk = false;
                break;
            }
            {
                victorios::smp::ScopedLockGuard conGuard(g_consoleLock);
                g_console.writeString(victorios::types::StringView(chunk, n));
            }
            written += static_cast<uint64_t>(n);
        }
        ret = copyOk ? static_cast<int64_t>(frame->arg1) : kErrFault;
        break;
    }
    case SyscallNumber::Yield: {
        switchAfterIpcBlock(cur, true);
        ret = 0LL;
        break;
    }
    case SyscallNumber::GetTid: {
        ret = cur != nullptr ? static_cast<int64_t>(cur->tid) : kErrInvalidArg;
        break;
    }
    case SyscallNumber::IpcSend: {
        if (!isValidUserBuffer(frame->arg1, sizeof(IpcMessage))) {
            ret = kErrFault;
            break;
        }
        int64_t capErr = kErrBadCap;
        const Capability* cap = resolveEndpointCap(cur, frame->arg0, kRightWrite, capErr);
        if (cap == nullptr) {
            ret = capErr;
            break;
        }
        IpcMessage msgCopy { };
        if (!copyFromUserObj(msgCopy, frame->arg1)) {
            ret = kErrFault;
            break;
        }
        IpcResult res = IpcResult::InvalidArg;
        victorios::sched::ThreadControlBlock* nextThread = nullptr;
        const size_t epIdx = g_objectTable.findEndpointIndex(cap->objectId);
        if (epIdx >= victorios::ipc::kMaxEndpoints) {
            ret = kErrBadCap;
            break;
        }
        const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
        {
            victorios::smp::ScopedLockGuard epGuard(g_endpointLocks[epIdx]);
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            Endpoint* ep = g_objectTable.endpointAt(epIdx);
            if (ep == nullptr) {
                ret = kErrBadCap;
                X86IrqPolicy::restore(savedIrq);
                break;
            }
            res = ep->send(
                cur, msgCopy, cap->badge, cap->hasRights(kRightGrant), g_scheduler, currentCpuId());
            if (res == IpcResult::Blocked)
                nextThread = g_scheduler.scheduleNextForCpu(currentCpuId(), false);
        }
        if (res == IpcResult::Delivered) {
            kickIdleCpuForThread(nullptr);
            if (currentCpuId() != 0U && __atomic_load_n(&g_apCpuIdle[0], __ATOMIC_ACQUIRE) != 0U)
                g_lapic.sendFixedIpi(g_cpuLapicIds[0], victorios::arch::kVectorIpiReschedule);
        }
        if (nextThread != nullptr && nextThread != cur)
            switchToThread(cur, nextThread);
        X86IrqPolicy::restore(savedIrq);
        ret = mapIpcError(res);
        break;
    }
    case SyscallNumber::IpcReceive: {
        if (!isValidUserBuffer(frame->arg1, sizeof(IpcMessage))) {
            ret = kErrFault;
            break;
        }
        int64_t capErr = kErrBadCap;
        const Capability* cap = resolveEndpointCap(cur, frame->arg0, kRightRead, capErr);
        if (cap == nullptr) {
            ret = capErr;
            break;
        }

        IpcMessage kernelMsg { };
        IpcResult res = IpcResult::InvalidArg;
        victorios::sched::ThreadControlBlock* nextThread = nullptr;
        const size_t epIdx = g_objectTable.findEndpointIndex(cap->objectId);
        if (epIdx >= victorios::ipc::kMaxEndpoints) {
            ret = kErrBadCap;
            break;
        }
        const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
        {
            victorios::smp::ScopedLockGuard epGuard(g_endpointLocks[epIdx]);
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            Endpoint* ep = g_objectTable.endpointAt(epIdx);
            if (ep == nullptr) {
                ret = kErrBadCap;
                X86IrqPolicy::restore(savedIrq);
                break;
            }
            res = ep->receive(cur, kernelMsg, g_scheduler);
            if (res == IpcResult::Blocked)
                nextThread = g_scheduler.scheduleNextForCpu(currentCpuId(), false);
        }
        if (res == IpcResult::Blocked) {
            if (nextThread != nullptr && nextThread != cur)
                switchToThread(cur, nextThread);
        } else if (res != IpcResult::Delivered) {
            X86IrqPolicy::restore(savedIrq);
            ret = mapIpcError(res);
            break;
        }
        X86IrqPolicy::restore(savedIrq);

        if (!copyToUserObj(frame->arg1, kernelMsg)) {
            ret = kErrFault;
            break;
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::IpcCall: {
        if (!isValidUserBuffer(frame->arg1, sizeof(IpcMessage))
            || !isValidUserBuffer(frame->arg2, sizeof(IpcMessage))) {
            ret = kErrFault;
            break;
        }
        int64_t capErr = kErrBadCap;
        const Capability* cap = resolveEndpointCap(cur, frame->arg0, kRightWrite, capErr);
        if (cap == nullptr) {
            ret = capErr;
            break;
        }

        IpcMessage reqCopy { };
        if (!copyFromUserObj(reqCopy, frame->arg1)) {
            ret = kErrFault;
            break;
        }
        IpcMessage kernelReply { };
        IpcResult res = IpcResult::InvalidArg;
        victorios::sched::ThreadControlBlock* wokenReceiver = nullptr;
        victorios::sched::ThreadControlBlock* nextThread = nullptr;
        const size_t epIdx = g_objectTable.findEndpointIndex(cap->objectId);
        if (epIdx >= victorios::ipc::kMaxEndpoints) {
            ret = kErrBadCap;
            break;
        }
        bool handedOff = false;
        const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
        const uint32_t cpuId = currentCpuId();
        {
            victorios::smp::ScopedLockGuard epGuard(g_endpointLocks[epIdx]);
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            Endpoint* ep = g_objectTable.endpointAt(epIdx);
            if (ep == nullptr) {
                ret = kErrBadCap;
                X86IrqPolicy::restore(savedIrq);
                break;
            }
            res = ep->call(cur, reqCopy, kernelReply, cap->badge, cap->hasRights(kRightGrant),
                g_scheduler, &wokenReceiver, true, cpuId);
            if (res == IpcResult::Blocked) {
                if (wokenReceiver != nullptr
                    && g_scheduler.directHandoff(cpuId, cur, wokenReceiver)) {
                    nextThread = wokenReceiver;
                    handedOff = true;
                } else {
                    if (wokenReceiver != nullptr)
                        (void)g_scheduler.wakeThreadDirect(wokenReceiver);
                    nextThread = g_scheduler.scheduleNextForCpu(cpuId, false, wokenReceiver);
                }
            }
        }
        if (res != IpcResult::Blocked) {
            X86IrqPolicy::restore(savedIrq);
            ret = mapIpcError(res);
            break;
        }
        if (!handedOff && wokenReceiver != nullptr && wokenReceiver != nextThread)
            kickIdleCpuForThread(wokenReceiver);

        if (nextThread != nullptr && nextThread != cur)
            switchToThread(cur, nextThread);
        X86IrqPolicy::restore(savedIrq);
        if (!copyToUserObj(frame->arg2, kernelReply)) {
            ret = kErrFault;
            break;
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::IpcCallFast: {
        int64_t capErr = kErrBadCap;
        const Capability* cap = resolveEndpointCap(cur, frame->arg0, kRightWrite, capErr);
        if (cap == nullptr) {
            ret = capErr;
            break;
        }
        IpcMessage reqCopy { };
        reqCopy.label = frame->arg1;
        reqCopy.regs[0] = frame->arg2;
        reqCopy.regs[1] = frame->arg3;
        reqCopy.regs[2] = frame->arg4;
        reqCopy.regs[3] = frame->arg5;
        reqCopy.transferCapSlot = kInvalidCapSlot;
        reqCopy.recvCapSlot = kInvalidCapSlot;

        IpcMessage kernelReply { };
        IpcResult res = IpcResult::InvalidArg;
        victorios::sched::ThreadControlBlock* wokenReceiver = nullptr;
        victorios::sched::ThreadControlBlock* nextThread = nullptr;
        const size_t epIdx = g_objectTable.findEndpointIndex(cap->objectId);
        if (epIdx >= victorios::ipc::kMaxEndpoints) {
            ret = kErrBadCap;
            break;
        }
        bool handedOff = false;
        const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
        const uint32_t cpuId = currentCpuId();
        {
            victorios::smp::ScopedLockGuard epGuard(g_endpointLocks[epIdx]);
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            Endpoint* ep = g_objectTable.endpointAt(epIdx);
            if (ep == nullptr) {
                ret = kErrBadCap;
                X86IrqPolicy::restore(savedIrq);
                break;
            }
            res = ep->call(cur, reqCopy, kernelReply, cap->badge, false,
                g_scheduler, &wokenReceiver, true, cpuId);
            if (res == IpcResult::Blocked) {
                if (wokenReceiver != nullptr
                    && g_scheduler.directHandoff(cpuId, cur, wokenReceiver)) {
                    nextThread = wokenReceiver;
                    handedOff = true;
                } else {
                    if (wokenReceiver != nullptr)
                        (void)g_scheduler.wakeThreadDirect(wokenReceiver);
                    nextThread = g_scheduler.scheduleNextForCpu(cpuId, false, wokenReceiver);
                }
            }
        }
        if (res != IpcResult::Blocked) {
            X86IrqPolicy::restore(savedIrq);
            ret = mapIpcError(res);
            break;
        }
        if (!handedOff && wokenReceiver != nullptr && wokenReceiver != nextThread)
            kickIdleCpuForThread(wokenReceiver);
        if (nextThread != nullptr && nextThread != cur)
            switchToThread(cur, nextThread);
        X86IrqPolicy::restore(savedIrq);
        frame->arg1 = kernelReply.label;
        frame->arg2 = kernelReply.regs[0];
        frame->arg3 = kernelReply.regs[1];
        frame->arg4 = kernelReply.regs[2];
        frame->arg5 = kernelReply.regs[3];
        ret = 0LL;
        break;
    }
    case SyscallNumber::IpcReply: {
        if (!isValidUserBuffer(frame->arg0, sizeof(IpcMessage))) {
            ret = kErrFault;
            break;
        }
        if (cur == nullptr) {
            ret = kErrInvalidArg;
            break;
        }
        IpcMessage replyCopy { };
        if (!copyFromUserObj(replyCopy, frame->arg0)) {
            ret = kErrFault;
            break;
        }
        victorios::sched::ThreadControlBlock* wokenCaller = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            ret = mapIpcError(Endpoint::reply(cur, replyCopy, g_scheduler, &wokenCaller));
        }
        if (wokenCaller != nullptr)
            kickIdleCpuForThread(wokenCaller);
        break;
    }
    case SyscallNumber::IpcReplyRecv: {
        if (!isValidUserBuffer(frame->arg1, sizeof(IpcMessage))
            || !isValidUserBuffer(frame->arg2, sizeof(IpcMessage))) {
            ret = kErrFault;
            break;
        }
        if (cur == nullptr) {
            ret = kErrInvalidArg;
            break;
        }
        int64_t capErr = kErrBadCap;
        const Capability* cap = resolveEndpointCap(cur, frame->arg0, kRightRead, capErr);
        if (cap == nullptr) {
            ret = capErr;
            break;
        }
        IpcMessage replyCopy { };
        if (!copyFromUserObj(replyCopy, frame->arg1)) {
            ret = kErrFault;
            break;
        }
        IpcMessage kernelMsg { };
        IpcResult res = IpcResult::InvalidArg;
        victorios::sched::ThreadControlBlock* wokenCaller = nullptr;
        victorios::sched::ThreadControlBlock* nextThread = nullptr;
        const size_t epIdx = g_objectTable.findEndpointIndex(cap->objectId);
        if (epIdx >= victorios::ipc::kMaxEndpoints) {
            ret = kErrBadCap;
            break;
        }
        bool handedOff = false;
        const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
        const uint32_t cpuId = currentCpuId();
        {
            victorios::smp::ScopedLockGuard epGuard(g_endpointLocks[epIdx]);
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            Endpoint* ep = g_objectTable.endpointAt(epIdx);
            if (ep == nullptr) {
                ret = kErrBadCap;
                X86IrqPolicy::restore(savedIrq);
                break;
            }
            const IpcResult replyRes = Endpoint::reply(cur, replyCopy, g_scheduler, &wokenCaller, true);
            if (replyRes != IpcResult::Delivered) {
                ret = mapIpcError(replyRes);
                X86IrqPolicy::restore(savedIrq);
                break;
            }
            res = ep->receive(cur, kernelMsg, g_scheduler);
            if (res == IpcResult::Blocked) {
                if (wokenCaller != nullptr
                    && g_scheduler.directHandoff(cpuId, cur, wokenCaller)) {
                    nextThread = wokenCaller;
                    handedOff = true;
                } else {
                    if (wokenCaller != nullptr)
                        (void)g_scheduler.wakeThreadDirect(wokenCaller);
                    nextThread = g_scheduler.scheduleNextForCpu(cpuId, false, wokenCaller);
                }
            } else if (wokenCaller != nullptr) {
                (void)g_scheduler.wakeThreadDirect(wokenCaller);
            }
        }
        if (res == IpcResult::Blocked) {
            if (!handedOff && wokenCaller != nullptr && wokenCaller != nextThread)
                kickIdleCpuForThread(wokenCaller);
            if (nextThread != nullptr && nextThread != cur)
                switchToThread(cur, nextThread);
        } else if (res != IpcResult::Delivered) {
            if (wokenCaller != nullptr)
                kickIdleCpuForThread(wokenCaller);
            X86IrqPolicy::restore(savedIrq);
            ret = mapIpcError(res);
            break;
        } else if (wokenCaller != nullptr) {
            kickIdleCpuForThread(wokenCaller);
        }
        X86IrqPolicy::restore(savedIrq);
        if (!copyToUserObj(frame->arg2, kernelMsg)) {
            ret = kErrFault;
            break;
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::IpcReplyRecvFast: {
        if (cur == nullptr) {
            ret = kErrInvalidArg;
            break;
        }
        int64_t capErr = kErrBadCap;
        const Capability* cap = resolveEndpointCap(cur, frame->arg0, kRightRead, capErr);
        if (cap == nullptr) {
            ret = capErr;
            break;
        }
        IpcMessage replyCopy { };
        replyCopy.label = frame->arg1;
        replyCopy.regs[0] = frame->arg2;
        replyCopy.regs[1] = frame->arg3;
        replyCopy.regs[2] = frame->arg4;
        replyCopy.regs[3] = frame->arg5;
        replyCopy.transferCapSlot = kInvalidCapSlot;
        replyCopy.recvCapSlot = kInvalidCapSlot;

        IpcMessage kernelMsg { };
        IpcResult res = IpcResult::InvalidArg;
        victorios::sched::ThreadControlBlock* wokenCaller = nullptr;
        victorios::sched::ThreadControlBlock* nextThread = nullptr;
        const size_t epIdx = g_objectTable.findEndpointIndex(cap->objectId);
        if (epIdx >= victorios::ipc::kMaxEndpoints) {
            ret = kErrBadCap;
            break;
        }
        bool handedOff = false;
        const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
        const uint32_t cpuId = currentCpuId();
        {
            victorios::smp::ScopedLockGuard epGuard(g_endpointLocks[epIdx]);
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            Endpoint* ep = g_objectTable.endpointAt(epIdx);
            if (ep == nullptr) {
                ret = kErrBadCap;
                X86IrqPolicy::restore(savedIrq);
                break;
            }
            const IpcResult replyRes = Endpoint::reply(cur, replyCopy, g_scheduler, &wokenCaller, true);
            if (replyRes != IpcResult::Delivered) {
                ret = mapIpcError(replyRes);
                X86IrqPolicy::restore(savedIrq);
                break;
            }
            res = ep->receive(cur, kernelMsg, g_scheduler);
            if (res == IpcResult::Blocked) {
                if (wokenCaller != nullptr
                    && g_scheduler.directHandoff(cpuId, cur, wokenCaller)) {
                    nextThread = wokenCaller;
                    handedOff = true;
                } else {
                    if (wokenCaller != nullptr)
                        (void)g_scheduler.wakeThreadDirect(wokenCaller);
                    nextThread = g_scheduler.scheduleNextForCpu(cpuId, false, wokenCaller);
                }
            } else if (wokenCaller != nullptr) {
                (void)g_scheduler.wakeThreadDirect(wokenCaller);
            }
        }
        if (res == IpcResult::Blocked) {
            if (!handedOff && wokenCaller != nullptr && wokenCaller != nextThread)
                kickIdleCpuForThread(wokenCaller);
            if (nextThread != nullptr && nextThread != cur)
                switchToThread(cur, nextThread);
        } else if (res != IpcResult::Delivered) {
            if (wokenCaller != nullptr)
                kickIdleCpuForThread(wokenCaller);
            X86IrqPolicy::restore(savedIrq);
            ret = mapIpcError(res);
            break;
        } else if (wokenCaller != nullptr) {
            kickIdleCpuForThread(wokenCaller);
        }
        X86IrqPolicy::restore(savedIrq);
        frame->arg0 = (kernelMsg.badge << 32U) | (kernelMsg.label & 0xFFFFFFFFULL);
        frame->arg1 = (kernelMsg.senderTgid << 32U) | (kernelMsg.senderTid & 0xFFFFFFFFULL);
        frame->arg2 = kernelMsg.regs[0];
        frame->arg3 = kernelMsg.regs[1];
        frame->arg4 = kernelMsg.regs[2];
        frame->arg5 = kernelMsg.regs[3];
        ret = 0LL;
        break;
    }
    case SyscallNumber::CapMint: {
        if (cur == nullptr || cur->rootCNode == nullptr) {
            ret = kErrBadCap;
            break;
        }
        ret = cur->rootCNode->mint(static_cast<uint32_t>(frame->arg1), *cur->rootCNode,
                  static_cast<uint32_t>(frame->arg0), static_cast<uint32_t>(frame->arg2),
                  frame->arg3)
            ? 0LL
            : kErrInvalidArg;
        break;
    }
    case SyscallNumber::MapFrame: {
        if (cur == nullptr || cur->rootCNode == nullptr || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        const Capability* cap = cur->rootCNode->lookup(static_cast<uint32_t>(frame->arg0));
        if (cap == nullptr || cap->kind != CapabilityKind::MemoryFrame) {
            ret = kErrBadCap;
            break;
        }
        const bool writable = (frame->arg2 != 0ULL);
        const uint32_t needed = writable ? (kRightRead | kRightWrite) : kRightRead;
        if (!cap->hasRights(needed)) {
            ret = kErrPermission;
            break;
        }

        SharedFrame sharedCopy { };
        bool foundFrame = false;
        {
            victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
            const SharedFrame* shared = g_objectTable.findFrame(cap->objectId);
            if (shared != nullptr) {
                sharedCopy = *shared;
                foundFrame = true;
            }
        }
        if (!foundFrame) {
            ret = kErrBadCap;
            break;
        }

        if (frame->arg1 == victorios::mm::kUserVdsoPageAddr) {
            ret = kErrPermission;
            break;
        }
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        if (!userSpace.mapSharedRegion(cur->pml4Physical, frame->arg1, sharedCopy.physicalAddress,
                sharedCopy.sizeBytes, writable, sharedCopy.cacheDisable)) {
            ret = kErrInvalidArg;
            break;
        }
        const uint64_t endOff = (sharedCopy.sizeBytes + victorios::mm::kPageSize4K - 1ULL)
            & ~(victorios::mm::kPageSize4K - 1ULL);
        for (uint64_t off = 0ULL; off < endOff; off += victorios::mm::kPageSize4K)
            asm volatile("invlpg (%0)" : : "r"(frame->arg1 + off) : "memory");
        ret = 0LL;
        break;
    }
    case SyscallNumber::UnmapFrame: {
        if (cur == nullptr || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        if (frame->arg0 == victorios::mm::kUserVdsoPageAddr) {
            ret = kErrPermission;
            break;
        }
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        if (!userSpace.unmapSharedFrame(cur->pml4Physical, frame->arg0)) {
            ret = kErrInvalidArg;
            break;
        }
        broadcastTlbShootdownRange(cur->pml4Physical, frame->arg0, 1ULL);
        ret = 0LL;
        break;
    }
    case SyscallNumber::ProcSpawn: {
        if (cur == nullptr || !cur->isUser || !isCanonicalUserAddress(frame->arg0)
            || !isCanonicalUserAddress(frame->arg1)
            || !victorios::sys::isValidUserFsBase(
                frame->arg2, victorios::mm::kUserCanonicalLimit)) {
            ret = kErrFault;
            break;
        }
        reclaimPendingAddressSpaces();
        size_t idx = kMaxSpawnedUserThreads;
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
                if (!g_spawnedSlotUsed[i]) {
                    g_spawnedSlotUsed[i] = true;
                    idx = i;
                    break;
                }
            }
        }
        if (idx == kMaxSpawnedUserThreads) {
            ret = kErrNoMem;
            break;
        }

        auto& child = g_spawnedThreads[idx];
        child = victorios::sched::ThreadControlBlock { };
        child.tid = __atomic_fetch_add(&g_nextUserTid, 1ULL, __ATOMIC_RELAXED);
        child.tgid = cur->tgid != victorios::sched::kInvalidTid ? cur->tgid : cur->tid;
        child.isUser = true;
        child.isSpawnedWorker = true;
        child.pml4Physical = cur->pml4Physical;
        child.rootCNode = cur->rootCNode;
        child.ipcFramePhys = cur->ipcFramePhys;
        child.clientSlot = cur->clientSlot;
        child.fsBase = frame->arg2;
        child.sigMask = cur->sigMask;
        child.signalTableIdx = cur->signalTableIdx;
        // New threads share the process file-backed VMA metadata.
        for (size_t i = 0U; i < 64U; ++i)
            child.vmas[i] = cur->vmas[i];
        // New threads inherit the creating thread's scheduling policy.
        child.schedPolicy = cur->schedPolicy;
        child.schedPriority = cur->schedPriority;
        child.altStackFlags = victorios::sys::kAltStackDisable;
        child.userEntry = frame->arg0;
        child.userStackTop = frame->arg1;
        child.kernelStackTop = g_spawnedKernelStacks[idx].top();
        child.savedRsp = victorios::sched::prepareKernelThreadStack(
            child.kernelStackTop,
            reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
            reinterpret_cast<uint64_t>(&userThreadEntry),
            reinterpret_cast<uint64_t>(&child));
        const bool apSched = (__atomic_load_n(&g_apSchedulingEnabled, __ATOMIC_ACQUIRE) != 0U);
        const uint32_t online = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
        if (cur->isProtectedServer && !cur->pinToBsp) {
            child.isProtectedServer = true;
            child.pinToBsp = false;
            child.pcid = cur->pcid;
            child.affinityCpu = online > 0U ? (static_cast<uint32_t>(frame->arg3) % online) : 0U;
        } else if (apSched && online > 1U) {
            if (g_scheduler.cpuQueueCount(0U) == 0U && currentCpuId() == 0U)
                child.affinityCpu = 0U;
            else
                child.affinityCpu = 1U + (__atomic_fetch_add(&g_nextUserCpuRr, 1U, __ATOMIC_RELAXED) % (online - 1U));
        } else {
            child.affinityCpu = 0U;
        }
        bool added = false;
        if (child.savedRsp != 0ULL) {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            added = g_scheduler.addThread(&child);
        }
        if (!added) {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            g_spawnedSlotUsed[idx] = false;
            ret = kErrNoMem;
            break;
        }
        kickIdleCpuForThread(&child);
        ret = static_cast<int64_t>(child.tid);
        break;
    }
    case SyscallNumber::VmMap: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        if (!victorios::sys::isValidVmMapRequest(frame->arg1, frame->arg2,
                kMaxExecImageBytes * 16ULL)) {
            ret = kErrInvalidArg;
            break;
        }
        const bool writable = (frame->arg2 & 2ULL) != 0ULL;
        const bool executable = (frame->arg2 & 4ULL) != 0ULL;

        const uint64_t alignedBytes = (frame->arg1 + victorios::mm::kPageSize4K - 1ULL)
            & ~(victorios::mm::kPageSize4K - 1ULL);
        uint64_t virtBase = frame->arg0;
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            // Enforce RLIMIT_AS on the address-space growth this mapping adds.
            if (cur->signalTableIdx < kMaxSignalTables) {
                const uint64_t rlimitAs = g_processRlimitAs[cur->signalTableIdx];
                if (rlimitAs != ~0ULL /* kRlimInfinity */
                    && g_processMappedBytes[cur->signalTableIdx] + alignedBytes > rlimitAs) {
                    ret = kErrNoMem;
                    break;
                }
                // With MCL_FUTURE active, new mappings must fit RLIMIT_MEMLOCK.
                const uint64_t rlimitMemlock = g_processRlimitMemlock[cur->signalTableIdx];
                if (g_processMlockFuture[cur->signalTableIdx]
                    && rlimitMemlock != ~0ULL /* kRlimInfinity */
                    && g_processMappedBytes[cur->signalTableIdx] + alignedBytes > rlimitMemlock) {
                    ret = kErrAgain;
                    break;
                }
            }
            if (virtBase == 0ULL) {
                if (cur->signalTableIdx < kMaxSignalTables) {
                    if (g_processNextMmapAddr[cur->signalTableIdx] == 0ULL)
                        g_processNextMmapAddr[cur->signalTableIdx] = victorios::mm::kUserMmapBase;
                    virtBase = g_processNextMmapAddr[cur->signalTableIdx];
                    g_processNextMmapAddr[cur->signalTableIdx] += alignedBytes;
                    cur->nextMmapAddr = g_processNextMmapAddr[cur->signalTableIdx];
                } else {
                    virtBase = cur->nextMmapAddr;
                    cur->nextMmapAddr += alignedBytes;
                }
            }
        }
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        bool mapOk = false;
        {
            victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
            mapOk = userSpace.mapAnonymousRegion(cur->pml4Physical, virtBase, alignedBytes,
                writable, executable, [&](uint64_t pageVirt) noexcept {
                    broadcastTlbShootdownRange(cur->pml4Physical, pageVirt, 1ULL);
                });
        }
        if (!mapOk) {
            ret = kErrNoMem;
            break;
        }
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            if (cur->signalTableIdx < kMaxSignalTables)
                g_processMappedBytes[cur->signalTableIdx] += alignedBytes;
        }
        for (uint64_t off = 0ULL; off < alignedBytes; off += victorios::mm::kPageSize4K)
            asm volatile("invlpg (%0)" : : "r"(virtBase + off) : "memory");
        ret = static_cast<int64_t>(virtBase);
        break;
    }
    case SyscallNumber::VmUnmap: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        if (frame->arg1 == 0ULL
            || frame->arg1 > (victorios::mm::kUserMmapLimit - victorios::mm::kUserMmapBase)) {
            ret = kErrInvalidArg;
            break;
        }
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        uint64_t unmappedPages = 0ULL;
        bool ok = false;
        {
            victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
            ok = userSpace.unmapAnonymousRegionRange(
                cur->pml4Physical, frame->arg0, frame->arg1,
                [&](uint64_t vaStart, uint64_t pages) noexcept {
                    broadcastTlbShootdownRange(cur->pml4Physical, vaStart, pages);
                },
                &unmappedPages);
        }
        const uint64_t unmappedBytes = unmappedPages * victorios::mm::kPageSize4K;
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            if (cur->signalTableIdx < kMaxSignalTables) {
                if (g_processMappedBytes[cur->signalTableIdx] >= unmappedBytes)
                    g_processMappedBytes[cur->signalTableIdx] -= unmappedBytes;
                else
                    g_processMappedBytes[cur->signalTableIdx] = 0ULL;
            }
        }
        ret = ok ? 0LL : kErrInvalidArg;
        break;
    }
    case SyscallNumber::VmProtect: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        const uint64_t prot = frame->arg2;
        if (!victorios::sys::isValidVmProtectRequest(frame->arg1, prot,
                victorios::mm::kUserMmapLimit - victorios::mm::kUserMmapBase)) {
            ret = kErrInvalidArg;
            break;
        }
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        bool permDenied = false;
        bool ok = false;
        {
            victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
            ok = userSpace.protectRegionRange(
                cur->pml4Physical, frame->arg0, frame->arg1, static_cast<uint32_t>(prot),
                [&](uint64_t vaStart, uint64_t pages) noexcept {
                    broadcastTlbShootdownRange(cur->pml4Physical, vaStart, pages);
                },
                &permDenied);
        }
        if (!ok) {
            ret = permDenied ? kErrPermission : kErrNoMem;
            break;
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::VmMapShared: {
        ret = handleVmMapShared(cur, frame);
        break;
    }
    case SyscallNumber::VmCreateSharedCap: {
        ret = handleVmCreateSharedCap(cur, frame);
        break;
    }
    case SyscallNumber::CapRevoke: {
        if (cur == nullptr || cur->rootCNode == nullptr) {
            ret = kErrBadCap;
            break;
        }
        const uint32_t slot = static_cast<uint32_t>(frame->arg0);
        const Capability* cap = cur->rootCNode->lookup(slot);
        if (cap == nullptr) {
            ret = kErrBadCap;
            break;
        }
        const Capability oldCap = *cap;
        (void)cur->rootCNode->revoke(slot);
        if (oldCap.kind == CapabilityKind::MemoryFrame && oldCap.hasRights(kRightGrant)
            && oldCap.badge == 0ULL && g_activePageBackend != nullptr) {
            victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
            (void)g_sharedRegions.destroy(oldCap.objectId, *g_activePageBackend);
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::VmSetFileVma: {
        if (cur == nullptr || !cur->isUser) {
            ret = kErrBadCap;
            break;
        }
        if (frame->arg0 == 0ULL || frame->arg1 == 0ULL) {
            ret = kErrInvalidArg;
            break;
        }
        for (auto& vma : cur->vmas) {
            if (vma.virtStart == 0ULL && vma.length == 0ULL) {
                vma.virtStart = frame->arg0;
                vma.length = frame->arg1;
                vma.fileSize = frame->arg2;
                vma.fileBacked = true;
                ret = 0LL;
                break;
            }
        }
        if (ret != 0LL)
            ret = kErrNoMem;
        break;
    }
    case SyscallNumber::SetRlimitAs: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        uint32_t targetIdx = cur->signalTableIdx;
        const bool posixOverride = isPosixServerThread(cur) && frame->arg2 != 0ULL;
        if (frame->arg2 != 0ULL) {
            if (!isPosixServerThread(cur)) {
                ret = kErrPerm;
                break;
            }
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            const auto* target = g_scheduler.findThread(frame->arg2);
            if (target == nullptr || !target->isUser
                || target->signalTableIdx >= kMaxSignalTables) {
                ret = kErrSrch;
                break;
            }
            targetIdx = target->signalTableIdx;
        }
        const uint64_t requestedMax = (frame->arg2 == 0ULL && frame->arg1 == 0ULL && frame->arg0 != 0ULL)
            ? g_processRlimitAsMax[targetIdx]
            : frame->arg1;
        if (!victorios::sys::canApplyKernelRlimit(
                frame->arg0, requestedMax, g_processRlimitAsMax[targetIdx], posixOverride)) {
            ret = frame->arg0 > requestedMax ? kErrInvalidArg : kErrPerm;
            break;
        }
        g_processRlimitAs[targetIdx] = frame->arg0;
        g_processRlimitAsMax[targetIdx] = requestedMax;
        ret = 0LL;
        break;
    }
    case SyscallNumber::SetRlimitMemlock: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        uint32_t targetIdx = cur->signalTableIdx;
        const bool posixOverride = isPosixServerThread(cur) && frame->arg2 != 0ULL;
        if (frame->arg2 != 0ULL) {
            if (!isPosixServerThread(cur)) {
                ret = kErrPerm;
                break;
            }
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            const auto* target = g_scheduler.findThread(frame->arg2);
            if (target == nullptr || !target->isUser
                || target->signalTableIdx >= kMaxSignalTables) {
                ret = kErrSrch;
                break;
            }
            targetIdx = target->signalTableIdx;
        }
        const uint64_t requestedMax = (frame->arg2 == 0ULL && frame->arg1 == 0ULL && frame->arg0 != 0ULL)
            ? g_processRlimitMemlockMax[targetIdx]
            : frame->arg1;
        if (!victorios::sys::canApplyKernelRlimit(
                frame->arg0, requestedMax, g_processRlimitMemlockMax[targetIdx], posixOverride)) {
            ret = frame->arg0 > requestedMax ? kErrInvalidArg : kErrPerm;
            break;
        }
        g_processRlimitMemlock[targetIdx] = frame->arg0;
        g_processRlimitMemlockMax[targetIdx] = requestedMax;
        ret = 0LL;
        break;
    }
    case SyscallNumber::SetMlockFuture: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
        g_processMlockFuture[cur->signalTableIdx] = frame->arg0 != 0ULL;
        ret = 0LL;
        break;
    }
    case SyscallNumber::MemInfo: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrInvalidArg;
            break;
        }
        if (frame->arg0 != 0ULL
            && !ensureUserPagesWritable(cur->pml4Physical, frame->arg0, 2U * sizeof(uint64_t))) {
            ret = kErrFault;
            break;
        }
        if (frame->arg0 != 0ULL) {
            const uint64_t out[2] {
                static_cast<uint64_t>(g_activePageBackend->allocator->totalFrames()) * victorios::mm::kPageSize4K,
                static_cast<uint64_t>(g_activePageBackend->allocator->freeFrames()) * victorios::mm::kPageSize4K,
            };
            if (!copyToUser(frame->arg0, out, sizeof(out))) {
                ret = kErrFault;
                break;
            }
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::QueryVirtPhys: {
        ret = kErrPermission;
        break;
    }
    case SyscallNumber::SetFsBase: {
        if (cur == nullptr || !cur->isUser || frame->arg0 >= victorios::mm::kUserCanonicalLimit) {
            ret = kErrInvalidArg;
            break;
        }
        cur->fsBase = frame->arg0;
        writeFsBaseIfNeeded(cur->fsBase);
        ret = 0LL;
        break;
    }
    case SyscallNumber::ForkProcess: {
        ret = handleForkProcess(cur, frame);
        break;
    }
    case SyscallNumber::ExecImage: {
        ret = handleExecImage(cur, frame);
        checkSignals = false;
        break;
    }
    case SyscallNumber::WaitTid: {
        if (cur == nullptr || !cur->isUser) {
            ret = kErrInvalidArg;
            break;
        }
        if (frame->arg1 != 0ULL && !isValidUserBuffer(frame->arg1, sizeof(int64_t))) {
            ret = kErrFault;
            break;
        }
        reclaimPendingAddressSpaces();
        const bool nonBlocking = (frame->arg2 & 1ULL) != 0ULL;
        for (;;) {
            bool hasRunning = false;
            bool reaped = false;
            uint64_t reapedTid = 0ULL;
            int64_t status = 0LL;
            bool blockedOnChild = false;
            bool retryOnCpu = false;
            {
                victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                auto* child = g_scheduler.findChildStatus(cur->tid, frame->arg0, hasRunning);
                if (child != nullptr
                    && __atomic_load_n(&child->onCpu, __ATOMIC_ACQUIRE) != 0U) {
                    hasRunning = true;
                    retryOnCpu = true;
                    child = nullptr;
                }
                if (child != nullptr) {
                    child->reaped = true;
                    reapedTid = child->tid;
                    status = child->exitCode;
                    discardFpuOwnerIfMatching(child);
                    (void)g_objectTable.unlinkThreadFromAllEndpoints(child);
                    if (g_scheduler.removeExitedThread(reapedTid))
                        releaseForkSlotByTidUnlocked(reapedTid);
                    reaped = true;
                } else if (hasRunning && !nonBlocking && !retryOnCpu) {
                    const uint64_t pend = __atomic_load_n(&cur->sigPending, __ATOMIC_RELAXED)
                        | (cur->signalTableIdx < kMaxSignalTables
                                ? g_signalTables[cur->signalTableIdx].processPendingMaskAtomic()
                                : 0ULL);
                    if ((pend & ~cur->sigMask) == 0ULL) {
                        cur->waitingForChild = true;
                        cur->waitTargetTid = frame->arg0;
                        cur->wakeInterrupted = false;
                        (void)g_scheduler.blockThread(cur);
                        blockedOnChild = true;
                    }
                }
            }
            if (reaped) {
                reclaimPendingAddressSpaces();
                if (frame->arg1 != 0ULL && !copyToUserObj(frame->arg1, status)) {
                    ret = kErrFault;
                    break;
                }
                ret = static_cast<int64_t>(reapedTid);
                break;
            }
            if (!hasRunning) {
                ret = kErrChild;
                break;
            }
            if (nonBlocking) {
                ret = 0LL;
                break;
            }
            if (blockedOnChild) {
                switchAfterIpcBlock(cur);
                continue;
            }
            if (retryOnCpu) {
                switchAfterIpcBlock(cur, true);
                continue;
            }
            ret = kErrIntr;
            break;
        }
        break;
    }
    case SyscallNumber::GetTicks: {
        if (frame->arg0 != 0ULL) {
            if (cur == nullptr || !cur->isUser
                || !ensureUserPagesWritable(cur->pml4Physical, frame->arg0, 2U * sizeof(uint64_t))) {
                ret = kErrFault;
                break;
            }
            uint64_t outTicks[2] { };
            if (frame->arg1 != 0ULL) {
                // Mode 1: process-wide CPU tick sums across the thread group.
                uint64_t userSum = 0ULL;
                uint64_t totalSum = 0ULL;
                sumCpuTicksForSignalTable(cur->signalTableIdx, userSum, totalSum);
                outTicks[0] = userSum;
                outTicks[1] = totalSum - userSum;
            } else {
                outTicks[0] = cur->userTicks;
                outTicks[1] = cur->sysTicks;
            }
            if (!copyToUser(frame->arg0, outTicks, sizeof(outTicks))) {
                ret = kErrFault;
                break;
            }
        }
        ret = static_cast<int64_t>(g_timerTicks);
        break;
    }
    case SyscallNumber::ReadConsole: {
        if (frame->arg0 == 0ULL && frame->arg1 == 0ULL && frame->arg2 != 0ULL) {
            if (!isDrvServerThread(cur) && !isPosixServerThread(cur)) {
                ret = kErrPerm;
                break;
            }
            if (frame->arg2 == 2ULL) {
                g_consoleRawMode = true;
                ret = 0LL;
                break;
            }
            if (frame->arg2 == 3ULL) {
                g_consoleRawMode = false;
                g_consoleRawCount = 0U;
                g_consoleRawPos = 0U;
                ret = 0LL;
                break;
            }
            if (frame->arg2 == 1ULL) {
                if (!g_interactiveConsole) {
                    ret = 0LL;
                    break;
                }
                if (g_consoleRawMode) {
                    char ch = '\0';
                    if (g_consoleRawPos >= g_consoleRawCount) {
                        g_consoleRawCount = 0U;
                        g_consoleRawPos = 0U;
                    }
                    while (g_consoleRawCount < sizeof(g_consoleRawBuf) && g_console.tryReadChar(ch))
                        g_consoleRawBuf[g_consoleRawCount++] = ch;
                    ret = (g_consoleRawPos < g_consoleRawCount) ? 1LL : 0LL;
                    break;
                }
                bool hitEof = false;
                pollCanonicalConsoleInput(hitEof);
                ret = (g_consoleLineReady || hitEof) ? 1LL : 0LL;
                break;
            }
            ret = kErrInvalidArg;
            break;
        }
        if (!isDrvServerThread(cur)) {
            ret = kErrPerm;
            break;
        }
        if (!isValidUserBuffer(frame->arg0, frame->arg1)) {
            ret = kErrFault;
            break;
        }
        char kchunk[256] { };
        if (!g_interactiveConsole) {
            size_t readCount = 0U;
            char ch = '\0';
            while (readCount < frame->arg1 && readCount < sizeof(kchunk) && g_console.tryReadChar(ch))
                kchunk[readCount++] = ch;
            if (readCount > 0U && !copyToUser(frame->arg0, kchunk, readCount)) {
                ret = kErrFault;
                break;
            }
            ret = static_cast<int64_t>(readCount);
            break;
        }
        if (frame->arg1 == 0ULL) {
            ret = 0LL;
            break;
        }
        if (g_consoleRawMode) {
            size_t readCount = 0U;
            while (readCount < frame->arg1 && readCount < sizeof(kchunk)
                && g_consoleRawPos < g_consoleRawCount)
                kchunk[readCount++] = g_consoleRawBuf[g_consoleRawPos++];
            if (g_consoleRawPos >= g_consoleRawCount) {
                g_consoleRawCount = 0U;
                g_consoleRawPos = 0U;
            }
            char ch = '\0';
            while (readCount < frame->arg1 && readCount < sizeof(kchunk) && g_console.tryReadChar(ch))
                kchunk[readCount++] = ch;
            if (readCount > 0U && !copyToUser(frame->arg0, kchunk, readCount)) {
                ret = kErrFault;
                break;
            }
            ret = readCount > 0U ? static_cast<int64_t>(readCount) : victorios::abi::kErrAgain;
            break;
        }
        bool hitEof = false;
        pollCanonicalConsoleInput(hitEof);
        if (hitEof) {
            ret = 0LL;
            break;
        }
        if (!g_consoleLineReady) {
            ret = victorios::abi::kErrAgain;
            break;
        }
        size_t readCount = 0U;
        while (readCount < frame->arg1 && readCount < sizeof(kchunk)
            && g_consoleLinePos < g_consoleLineLen)
            kchunk[readCount++] = g_consoleLineBuf[g_consoleLinePos++];
        if (g_consoleLinePos >= g_consoleLineLen) {
            g_consoleLineLen = 0U;
            g_consoleLinePos = 0U;
            g_consoleLineReady = false;
        }
        if (readCount > 0U && !copyToUser(frame->arg0, kchunk, readCount)) {
            ret = kErrFault;
            break;
        }
        ret = static_cast<int64_t>(readCount);
        break;
    }
    case SyscallNumber::KillTid: {
        if (cur == nullptr || !cur->isUser) {
            ret = kErrInvalidArg;
            break;
        }
        // Bit 33 of arg2 marks a process-directed signal: the caller's own
        // signal table is the target even when arg0 is a server-allocated
        // process identifier that matches no thread identifier.
        const bool procDirected = (frame->arg2 & (1ULL << 33U)) != 0ULL;
        victorios::sched::ThreadControlBlock* target = nullptr;
        uint64_t targetTid = 0ULL;
        uint64_t targetParentTid = 0ULL;
        uint32_t targetSigIdx = static_cast<uint32_t>(kMaxSignalTables);
        bool targetExited = false;
        bool targetIsSpawned = false;
        bool targetIsSystemServer = false;
        int64_t targetExitCode = 0LL;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            target = procDirected || frame->arg0 == 0ULL ? cur : g_scheduler.findThread(frame->arg0);
            if (target != nullptr && target->isUser) {
                targetTid = target->tid;
                targetParentTid = target->parentTid;
                targetSigIdx = target->signalTableIdx;
                targetExited = (target->state == victorios::sched::ThreadState::Exited);
                targetIsSpawned = target->isSpawnedWorker;
                targetIsSystemServer = target->isProtectedServer;
                targetExitCode = target->exitCode;
            } else {
                target = nullptr;
            }
        }
        if (target == nullptr) {
            ret = kErrSrch;
            break;
        }
        const bool isPosixCaller = isPosixServerThread(cur);
        if (!procDirected && frame->arg1 == 0ULL && frame->arg2 == 3ULL) {
            if (!isPosixCaller || targetIsSystemServer || targetIsSpawned || targetParentTid == 0ULL) {
                ret = kErrPerm;
            } else {
                ret = static_cast<int64_t>(targetParentTid);
            }
            break;
        }
        if (!isPosixCaller && !procDirected && frame->arg1 == 0ULL && frame->arg2 == 2ULL) {
            ret = kErrPerm;
            break;
        }
        if (target != cur
            && !victorios::sys::canCallerTargetTid(isPosixCaller, cur->tgid, target->tgid,
                target->isUser, targetIsSystemServer)) {
            ret = kErrPerm;
            break;
        }
        if (!procDirected && frame->arg1 == 0ULL && frame->arg2 == 2ULL) {
            ret = targetExited ? (targetExitCode + 1LL) : 0LL;
            break;
        }
        if (targetExited) {
            ret = kErrSrch;
            break;
        }
        const int32_t sig = static_cast<int32_t>(frame->arg1);
        if (sig == 0) {
            ret = 0LL;
            break;
        }
        if (sig < 1 || sig > victorios::sys::kMaxSignalNumber) {
            ret = kErrInvalidArg;
            break;
        }
        if (sig == victorios::sys::kSigNumKill) {
            terminateThreadGroup(target, 128LL + static_cast<int64_t>(sig));
            if (target == cur) {
                asm volatile("cli" : : : "memory");
                victorios::sched::ThreadControlBlock* next = nullptr;
                {
                    victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                    next = g_scheduler.scheduleNextForCpu(currentCpuId());
                }
                switchToThread(cur, next);
                haltForever();
            }
            ret = 0LL;
            break;
        }
        if (targetSigIdx < kMaxSignalTables) {
            const uint64_t bit = victorios::sys::signalBit(sig);
            const bool isTgkill = (frame->arg2 & (1ULL << 32U)) != 0ULL;
            if (isTgkill) {
                victorios::sys::PendingSigInfo info { };
                info.sig = sig;
                info.code = -6;
                info.pid = static_cast<int32_t>(static_cast<uint32_t>(frame->arg2 & 0xFFFFFFFFULL));
                info.targetTid = targetTid;
                {
                    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                    (void)g_signalTables[targetSigIdx].enqueueThreadSignal(info);
                }
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                target->sigPending |= bit;
                if (target->state == victorios::sched::ThreadState::Blocked) {
                    if (target->waitingSigWait && (target->sigWaitSet & bit) != 0ULL) {
                        target->sleepDeadlineTick = 0ULL;
                        (void)g_scheduler.wakeThread(target->tid);
                    } else if ((target->sigMask & bit) == 0ULL
                        && (target->inSigSuspend || target->futexKey != 0ULL || target->waitingIrq)) {
                        target->wakeInterrupted = true;
                        target->futexKey = 0ULL;
                        target->waitingIrq = false;
                        target->sleepDeadlineTick = 0ULL;
                        (void)g_scheduler.wakeThread(target->tid);
                    }
                }
            } else if (!procDirected && targetIsSpawned && targetTid == frame->arg0) {
                victorios::sys::PendingSigInfo info { };
                info.sig = sig;
                info.code = 0;
                info.pid = static_cast<int32_t>(cur->tgid);
                info.targetTid = targetTid;
                {
                    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                    (void)g_signalTables[targetSigIdx].enqueueThreadSignal(info);
                }
                {
                    victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                    target->sigPending |= bit;
                }
                wakeThreadsForSignal(targetSigIdx, sig);
            } else {
                victorios::sys::PendingSigInfo info { };
                info.sig = sig;
                info.code = 0;
                info.pid = static_cast<int32_t>(cur->tgid);
                {
                    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                    (void)g_signalTables[targetSigIdx].enqueueSignal(info);
                }
                wakeThreadsForSignal(targetSigIdx, sig);
            }
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::QueryFrameSize: {
        if (cur == nullptr || cur->rootCNode == nullptr) {
            ret = kErrBadCap;
            break;
        }
        const Capability* cap = cur->rootCNode->lookup(static_cast<uint32_t>(frame->arg0));
        if (cap == nullptr || cap->kind != CapabilityKind::MemoryFrame) {
            ret = kErrBadCap;
            break;
        }
        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
        const SharedFrame* shared = g_objectTable.findFrame(cap->objectId);
        ret = shared != nullptr ? static_cast<int64_t>(shared->sizeBytes) : kErrBadCap;
        break;
    }
    case SyscallNumber::QueryFramePhys: {
        if (cur == nullptr || cur->rootCNode == nullptr) {
            ret = kErrBadCap;
            break;
        }
        const Capability* cap = cur->rootCNode->lookup(static_cast<uint32_t>(frame->arg0));
        if (cap == nullptr || cap->kind != CapabilityKind::MemoryFrame) {
            ret = kErrBadCap;
            break;
        }
        if (!cap->hasRights(kRightRead | kRightWrite)) {
            ret = kErrPermission;
            break;
        }
        victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
        const SharedFrame* shared = g_objectTable.findFrame(cap->objectId);
        ret = shared != nullptr ? static_cast<int64_t>(shared->physicalAddress) : kErrBadCap;
        break;
    }
    case SyscallNumber::PortIo: {
        if (cur == nullptr || cur->rootCNode == nullptr) {
            ret = kErrBadCap;
            break;
        }
        const Capability* cap = cur->rootCNode->lookup(static_cast<uint32_t>(frame->arg0));
        if (cap == nullptr || cap->kind != CapabilityKind::IoPort) {
            ret = kErrBadCap;
            break;
        }
        if (frame->arg1 > 0xFFFFULL || (frame->arg2 != 0ULL && frame->arg2 != 1ULL)) {
            ret = kErrInvalidArg;
            break;
        }
        const uint16_t port = static_cast<uint16_t>(frame->arg1);
        if (!victorios::ipc::ioPortRangeContains(cap->objectId, port)) {
            ret = kErrPermission;
            break;
        }
        if (frame->arg2 == 0ULL) {
            if (!cap->hasRights(kRightRead)) {
                ret = kErrPermission;
                break;
            }
            ret = static_cast<int64_t>(victorios::hal::X86PortIo::readByte(port));
        } else {
            if (!cap->hasRights(kRightWrite)) {
                ret = kErrPermission;
                break;
            }
            victorios::hal::X86PortIo::writeByte(port, static_cast<uint8_t>(frame->arg3 & 0xFFULL));
            ret = 0LL;
        }
        break;
    }
    case SyscallNumber::WallClock: {
        if (frame->arg0 == 0ULL) {
            int64_t sec = 0LL;
            int64_t nsec = 0LL;
            readKernelRealtime(sec, nsec);
            if (frame->arg1 != 0ULL) {
                if (cur == nullptr || !cur->isUser
                    || !ensureUserPagesWritable(cur->pml4Physical, frame->arg1, sizeof(int64_t))) {
                    ret = kErrFault;
                    break;
                }
                if (!copyToUserObj(frame->arg1, sec)) {
                    ret = kErrFault;
                    break;
                }
            }
            if (frame->arg2 != 0ULL) {
                if (cur == nullptr || !cur->isUser
                    || !ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(int64_t))) {
                    ret = kErrFault;
                    break;
                }
                if (!copyToUserObj(frame->arg2, nsec)) {
                    ret = kErrFault;
                    break;
                }
            }
            ret = 0LL;
        } else if (frame->arg0 == 1ULL) {
            if (!isPosixServerThread(cur)) {
                ret = kErrPerm;
                break;
            }
            const int64_t targetSec = static_cast<int64_t>(frame->arg1);
            if (targetSec < 0LL || frame->arg2 >= 1000000000ULL) {
                ret = kErrInvalidArg;
                break;
            }
            setKernelRealtime(targetSec, static_cast<int64_t>(frame->arg2));
            // Wake threads blocked on an absolute CLOCK_REALTIME deadline so
            // they re-evaluate the remaining time against the new clock.
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                const size_t tcount = g_scheduler.threadCount();
                for (size_t i = 0U; i < tcount; ++i) {
                    auto* t = g_scheduler.threadAt(i);
                    if (t != nullptr && t->isUser && t->absRealDeadlineNs != 0ULL
                        && t->state == victorios::sched::ThreadState::Blocked) {
                        t->wakeReeval = true;
                        t->futexKey = 0ULL;
                        t->sleepDeadlineTick = 0ULL;
                        (void)g_scheduler.wakeThread(t->tid);
                    }
                }
            }
            ret = 0LL;
        } else {
            ret = kErrInvalidArg;
        }
        break;
    }
    case SyscallNumber::FutexWait: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrInvalidArg;
            break;
        }
        if ((frame->arg0 & 3ULL) != 0ULL
            || !checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(uint32_t), false)) {
            ret = kErrFault;
            break;
        }
        victorios::mm::PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
        uint64_t phys = 0ULL;
        uint64_t flags = 0ULL;
        if (!mapper.translate(cur->pml4Physical, frame->arg0, phys, flags)) {
            ret = kErrFault;
            break;
        }
        // Bit 0 of arg3 selects an absolute CLOCK_REALTIME deadline in arg2
        // (nanoseconds). The kernel converts it to a monotonic tick deadline
        // and re-evaluates it whenever ClockSettime changes the clock.
        const bool absReal = (frame->arg3 & 1ULL) != 0ULL;
        uint64_t absRealNs = 0ULL;
        uint64_t relTicks = frame->arg2;
        if (absReal) {
            int64_t rtSec = 0LL;
            int64_t rtNsec = 0LL;
            readKernelRealtime(rtSec, rtNsec);
            const uint64_t rtNowNs = static_cast<uint64_t>(rtSec) * 1000000000ULL
                + static_cast<uint64_t>(rtNsec);
            absRealNs = frame->arg2;
            const uint64_t remNs = absRealNs > rtNowNs ? (absRealNs - rtNowNs) : 0ULL;
            relTicks = remNs == 0ULL
                ? 1ULL
                : ((remNs + victorios::abi::kNsPerTick - 1ULL) / victorios::abi::kNsPerTick);
        }
        const uint64_t deadline = (relTicks == UINT64_MAX) ? 0ULL : (g_timerTicks + relTicks);
        for (;;) {
            // Hold L3 (g_ipcLock) and L4 (g_schedLock) across check-and-block
            // so concurrent wakers and timer ticks cannot lose a wakeup.
            bool faulted = false;
            bool mismatch = false;
            bool timedOutImmediate = false;
            {
                victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                uint32_t currentVal = 0U;
                if (!loadUserU32(frame->arg0, currentVal)) {
                    faulted = true;
                } else if (currentVal != static_cast<uint32_t>(frame->arg1)) {
                    mismatch = true;
                } else if (frame->arg2 == 0ULL) {
                    timedOutImmediate = true;
                } else {
                    if (absReal)
                        cur->absRealDeadlineNs = absRealNs;
                    cur->futexKey = phys;
                    cur->futexEnqueueSeq = ++g_futexSeqCounter;
                    cur->sleepDeadlineTick = (relTicks == UINT64_MAX) ? 0ULL : (g_timerTicks + relTicks);
                    cur->wakeTimedOut = false;
                    cur->wakeInterrupted = false;
                    cur->wakeReeval = false;
                    (void)g_scheduler.blockThread(cur);
                }
            }
            if (faulted) {
                ret = kErrFault;
                break;
            }
            if (mismatch) {
                cur->sleepDeadlineTick = 0ULL;
                cur->absRealDeadlineNs = 0ULL;
                ret = kErrAgain;
                break;
            }
            if (timedOutImmediate) {
                ret = kErrTimedOut;
                break;
            }
            switchAfterIpcBlock(cur);
            cur->futexKey = 0ULL;
            if (cur->wakeTimedOut) {
                cur->wakeTimedOut = false;
                cur->sleepDeadlineTick = 0ULL;
                cur->absRealDeadlineNs = 0ULL;
                ret = kErrTimedOut;
                break;
            }
            if (cur->wakeReeval && absReal) {
                // ClockSettime changed CLOCK_REALTIME: recompute the remaining
                // time of the absolute deadline against the new clock.
                int64_t rtSec = 0LL;
                int64_t rtNsec = 0LL;
                readKernelRealtime(rtSec, rtNsec);
                const uint64_t rtNowNs = static_cast<uint64_t>(rtSec) * 1000000000ULL
                    + static_cast<uint64_t>(rtNsec);
                const uint64_t remNs = absRealNs > rtNowNs ? (absRealNs - rtNowNs) : 0ULL;
                relTicks = remNs == 0ULL
                    ? 1ULL
                    : ((remNs + victorios::abi::kNsPerTick - 1ULL) / victorios::abi::kNsPerTick);
                continue;
            }
            if (cur->wakeInterrupted) {
                cur->wakeInterrupted = false;
                if (hasInterruptingPending(cur)) {
                    cur->sleepDeadlineTick = 0ULL;
                    cur->absRealDeadlineNs = 0ULL;
                    ret = kErrIntr;
                    break;
                }
                // A pending signal with no handler (for example `SIGCONT`)
                // must not interrupt the wait: resume with the time left.
                if (deadline == 0ULL || g_timerTicks < deadline) {
                    if (deadline != 0ULL)
                        relTicks = deadline - g_timerTicks;
                    continue;
                }
                cur->sleepDeadlineTick = 0ULL;
                cur->absRealDeadlineNs = 0ULL;
                ret = kErrTimedOut;
                break;
            }
            cur->sleepDeadlineTick = 0ULL;
            cur->absRealDeadlineNs = 0ULL;
            ret = 0LL;
            break;
        }
        break;
    }
    case SyscallNumber::FutexWake: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrInvalidArg;
            break;
        }
        if ((frame->arg0 & 3ULL) != 0ULL
            || !checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(uint32_t), false)) {
            ret = kErrFault;
            break;
        }
        victorios::mm::PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
        uint64_t phys = 0ULL;
        uint64_t flags = 0ULL;
        if (!mapper.translate(cur->pml4Physical, frame->arg0, phys, flags)) {
            ret = kErrFault;
            break;
        }
        uint64_t woken = 0ULL;
        bool shouldPreempt = false;
        const uint64_t limit = frame->arg1;
        {
            victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            const size_t count = g_scheduler.threadCount();
            const size_t maxWakes = (limit < static_cast<uint64_t>(count))
                ? static_cast<size_t>(limit)
                : count;
            for (size_t step = 0U; step < maxWakes; ++step) {
                victorios::sched::ThreadControlBlock* best = nullptr;
                int32_t bestPrio = -1;
                for (size_t i = 0U; i < count; ++i) {
                    auto* t = g_scheduler.threadAt(i);
                    if (t != nullptr && t->state == victorios::sched::ThreadState::Blocked
                        && t->futexKey == phys) {
                        const int32_t p = t->schedPriority;
                        if (best == nullptr || p > bestPrio
                            || (p == bestPrio && t->futexEnqueueSeq < best->futexEnqueueSeq)) {
                            best = t;
                            bestPrio = p;
                        }
                    }
                }
                if (best == nullptr)
                    break;
                best->futexKey = 0ULL;
                best->sleepDeadlineTick = 0ULL;
                (void)g_scheduler.wakeThread(best->tid);
                if (best->schedPriority > cur->schedPriority)
                    shouldPreempt = true;
                ++woken;
            }
        }
        if (woken > 0ULL)
            kickIdleCpuForThread(nullptr);
        if (shouldPreempt)
            switchAfterIpcBlock(cur);
        ret = static_cast<int64_t>(woken);
        break;
    }
    case SyscallNumber::SigAction: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        const int32_t sig = static_cast<int32_t>(frame->arg0);
        if (sig == 0 && frame->arg2 != 0ULL) {
            uint32_t targetSigIdx = static_cast<uint32_t>(kMaxSignalTables);
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                auto* target = (frame->arg1 == 0ULL) ? cur : g_scheduler.findThread(frame->arg1);
                if (target != nullptr && target->isUser && target->signalTableIdx < kMaxSignalTables)
                    targetSigIdx = target->signalTableIdx;
            }
            if (targetSigIdx >= kMaxSignalTables) {
                ret = kErrSrch;
                break;
            }
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(uint64_t))) {
                ret = kErrFault;
                break;
            }
            uint64_t ignored = 0ULL;
            {
                victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                ignored = g_signalTables[targetSigIdx].ignoredMask();
            }
            if (!copyToUserObj(frame->arg2, ignored)) {
                ret = kErrFault;
                break;
            }
            ret = 0LL;
            break;
        }
        if (sig < 1 || sig > victorios::sys::kMaxSignalNumber) {
            ret = kErrInvalidArg;
            break;
        }
        if (frame->arg2 != 0ULL) {
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(victorios::sys::KernelSigAction))) {
                ret = kErrFault;
                break;
            }
            victorios::sys::KernelSigAction oldAct { };
            {
                victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                oldAct = g_signalTables[cur->signalTableIdx].getAction(sig);
            }
            if (!copyToUserObj(frame->arg2, oldAct)) {
                ret = kErrFault;
                break;
            }
        }
        if (frame->arg1 != 0ULL) {
            victorios::sys::KernelSigAction newAct { };
            if (!checkUserMapped(cur->pml4Physical, frame->arg1, sizeof(victorios::sys::KernelSigAction), false)
                || !copyFromUserObj(newAct, frame->arg1)) {
                ret = kErrFault;
                break;
            }
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            if (!g_signalTables[cur->signalTableIdx].setAction(sig, newAct)) {
                ret = kErrInvalidArg;
                break;
            }
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::SigProcMask: {
        if (cur == nullptr || !cur->isUser) {
            ret = kErrInvalidArg;
            break;
        }
        if (frame->arg2 != 0ULL) {
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(uint64_t))) {
                ret = kErrFault;
                break;
            }
            if (!copyToUserObj(frame->arg2, cur->sigMask)) {
                ret = kErrFault;
                break;
            }
        }
        if (frame->arg1 != 0ULL) {
            uint64_t operand = 0ULL;
            if (!checkUserMapped(cur->pml4Physical, frame->arg1, sizeof(uint64_t), false)
                || !copyFromUserObj(operand, frame->arg1)) {
                ret = kErrFault;
                break;
            }
            bool ok = false;
            const uint64_t nextMask = victorios::sys::ProcessSignalTable::applyMask(
                static_cast<int32_t>(frame->arg0), operand, cur->sigMask, ok);
            if (!ok) {
                ret = kErrInvalidArg;
                break;
            }
            cur->sigMask = nextMask;
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::SigReturn: {
        if (cur == nullptr || !cur->isUser || frame->arg0 < sizeof(uint64_t)) {
            ret = kErrFault;
            break;
        }
        const uint64_t ufAddr = frame->arg0 - sizeof(uint64_t);
        victorios::sys::UserSignalFrame uf { };
        if (!checkUserMapped(cur->pml4Physical, ufAddr, sizeof(victorios::sys::UserSignalFrame), false)
            || !copyFromUserObj(uf, ufAddr)) {
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(victorios::sys::kSigNumSegv));
            asm volatile("cli" : : : "memory");
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                next = g_scheduler.scheduleNextForCpu(currentCpuId());
            }
            switchToThread(cur, next);
            haltForever();
        }
        if (!isCanonicalUserAddress(uf.rip) || uf.rsp >= victorios::mm::kUserCanonicalLimit) {
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(victorios::sys::kSigNumSegv));
            asm volatile("cli" : : : "memory");
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                next = g_scheduler.scheduleNextForCpu(currentCpuId());
            }
            switchToThread(cur, next);
            haltForever();
        }
        cur->sigMask = uf.savedSigMask
            & ~(victorios::sys::signalBit(victorios::sys::kSigNumKill)
                | victorios::sys::signalBit(victorios::sys::kSigNumStop));
        cur->inSigSuspend = false;
        if (cur->altStackDepth > 0U) {
            --cur->altStackDepth;
            if (cur->altStackDepth == 0U)
                cur->altStackFlags &= ~victorios::sys::kAltStackOnStack;
        }

        // Cascade: POSIX queued (real-time) signals must all be delivered.
        // If another signal is deliverable now, run its handler next instead of
        // returning to the interrupted context.
        victorios::arch::InterruptFrame iretFrame { };
        iretFrame.r15 = uf.r15;
        iretFrame.r14 = uf.r14;
        iretFrame.r13 = uf.r13;
        iretFrame.r12 = uf.r12;
        iretFrame.r11 = uf.r11;
        iretFrame.r10 = uf.r10;
        iretFrame.r9 = uf.r9;
        iretFrame.r8 = uf.r8;
        iretFrame.rbp = uf.rbp;
        iretFrame.rdi = uf.rdi;
        iretFrame.rsi = uf.rsi;
        iretFrame.rdx = uf.rdx;
        iretFrame.rcx = uf.rcx;
        iretFrame.rbx = uf.rbx;
        iretFrame.rax = uf.rax;
        iretFrame.rip = uf.rip;
        iretFrame.cs = 0x23ULL;
        iretFrame.rflags = (uf.rflags & victorios::abi::kUserRflagsMask)
            | victorios::abi::kUserRflagsForced;
        iretFrame.rsp = uf.rsp;
        iretFrame.ss = 0x1BULL;
        deliverPendingSignalFromInterrupt(cur, &iretFrame);
        sigReturnIretq(reinterpret_cast<uint64_t>(&iretFrame));
    }
    case SyscallNumber::SigAltStack: {
        struct UserStackT {
            uint64_t sp;
            int32_t flags;
            uint32_t pad;
            uint64_t size;
        };
        if (cur == nullptr || !cur->isUser) {
            ret = kErrInvalidArg;
            break;
        }
        if (frame->arg1 != 0ULL) {
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg1, sizeof(UserStackT))) {
                ret = kErrFault;
                break;
            }
            const UserStackT oss {
                .sp = cur->altStackBase,
                .flags = static_cast<int32_t>(cur->altStackFlags),
                .pad = 0U,
                .size = cur->altStackSize,
            };
            if (!copyToUserObj(frame->arg1, oss)) {
                ret = kErrFault;
                break;
            }
        }
        if (frame->arg0 != 0ULL) {
            UserStackT ss { };
            if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(UserStackT), false)
                || !copyFromUserObj(ss, frame->arg0)) {
                ret = kErrFault;
                break;
            }
            const uint32_t reqFlags = static_cast<uint32_t>(ss.flags);
            // Only SS_DISABLE is a valid set-time flag; SS_ONSTACK is query-only.
            if ((reqFlags & ~victorios::sys::kAltStackDisable) != 0U) {
                ret = kErrInvalidArg;
                break;
            }
            // POSIX: the alternate stack cannot be changed while a handler
            // runs on it (EPERM). ss_size is ignored when SS_DISABLE is set.
            if ((reqFlags & victorios::sys::kAltStackDisable) != 0U) {
                cur->altStackBase = 0ULL;
                cur->altStackSize = 0ULL;
                cur->altStackFlags = victorios::sys::kAltStackDisable;
            } else {
                if ((cur->altStackFlags & victorios::sys::kAltStackOnStack) != 0U) {
                    ret = kErrPerm;
                    break;
                }
                if (ss.size < 2048ULL) {
                    ret = kErrNoMem;
                    break;
                }
                if (!isCanonicalUserAddress(ss.sp)) {
                    ret = kErrFault;
                    break;
                }
                cur->altStackBase = ss.sp;
                cur->altStackSize = ss.size;
                cur->altStackFlags = 0U;
            }
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::SigSuspend: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        uint64_t newMask = 0ULL;
        if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(uint64_t), false)
            || !copyFromUserObj(newMask, frame->arg0)) {
            ret = kErrFault;
            break;
        }
        cur->sigSuspendSavedMask = cur->sigMask;
        cur->inSigSuspend = true;
        cur->sigMask = newMask
            & ~(victorios::sys::signalBit(victorios::sys::kSigNumKill)
                | victorios::sys::signalBit(victorios::sys::kSigNumStop));
        for (;;) {
            bool hasPending = false;
            {
                victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                const uint64_t pending = (cur->sigPending
                                             | g_signalTables[cur->signalTableIdx].processPendingMask())
                    & ~cur->sigMask;
                if (pending != 0ULL) {
                    hasPending = true;
                } else {
                    cur->wakeInterrupted = false;
                    (void)g_scheduler.blockThread(cur);
                }
            }
            if (hasPending) {
                ret = kErrIntr;
                break;
            }
            switchAfterIpcBlock(cur);
        }
        break;
    }
    case SyscallNumber::SigPending: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, sizeof(uint64_t))) {
            ret = kErrFault;
            break;
        }
        uint64_t pending = 0ULL;
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            pending = (cur->sigPending | g_signalTables[cur->signalTableIdx].processPendingMask())
                & cur->sigMask;
        }
        if (!copyToUserObj(frame->arg0, pending)) {
            ret = kErrFault;
            break;
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::SigTimedWait: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        uint64_t rawWaitSet = 0ULL;
        if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(uint64_t), false)
            || !copyFromUserObj(rawWaitSet, frame->arg0)) {
            ret = kErrFault;
            break;
        }
        const uint64_t waitSet = rawWaitSet
            & ~(victorios::sys::signalBit(victorios::sys::kSigNumKill)
                | victorios::sys::signalBit(victorios::sys::kSigNumStop));
        if (frame->arg1 != 0ULL && !ensureUserPagesWritable(cur->pml4Physical, frame->arg1, 128U)) {
            ret = kErrFault;
            break;
        }
        victorios::sys::PendingSigInfo info { };
        // Hold L1 (g_signalLock) and L4 (g_schedLock) across check-and-block
        // so an arriving signal cannot be lost.
        for (;;) {
            bool gotSig = false;
            bool immediateAgain = false;
            {
                victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                auto& tbl = g_signalTables[cur->signalTableIdx];
                if (tbl.popDeliverable(cur->sigPending, waitSet, info, cur->tid)) {
                    gotSig = true;
                } else if (frame->arg2 == 0ULL) {
                    immediateAgain = true;
                } else {
                    cur->waitingSigWait = true;
                    cur->sigWaitSet = waitSet;
                    cur->sleepDeadlineTick = (frame->arg2 == UINT64_MAX)
                        ? 0ULL
                        : (g_timerTicks + frame->arg2);
                    cur->wakeTimedOut = false;
                    (void)g_scheduler.blockThread(cur);
                }
            }
            if (gotSig) {
                if (frame->arg1 != 0ULL) {
                    uint8_t si[128] { };
                    auto* siInts = reinterpret_cast<int32_t*>(si);
                    siInts[0] = info.sig;
                    siInts[2] = info.code;
                    *reinterpret_cast<int32_t*>(si + 16U) = info.pid;
                    *reinterpret_cast<uint64_t*>(si + 24U) = info.valueOrAddr;
                    if (!copyToUser(frame->arg1, si, sizeof(si))) {
                        ret = kErrFault;
                        break;
                    }
                }
                ret = static_cast<int64_t>(info.sig);
                break;
            }
            if (immediateAgain) {
                ret = kErrAgain;
                break;
            }
            switchAfterIpcBlock(cur);
            cur->waitingSigWait = false;
            cur->sigWaitSet = 0ULL;
            cur->sleepDeadlineTick = 0ULL;
            if (cur->wakeTimedOut) {
                cur->wakeTimedOut = false;
                ret = kErrAgain;
                break;
            }
        }
        break;
    }
    case SyscallNumber::SigQueue: {
        if (cur == nullptr || !cur->isUser) {
            ret = kErrInvalidArg;
            break;
        }
        victorios::sched::ThreadControlBlock* target = nullptr;
        uint64_t targetTid = 0ULL;
        uint64_t targetTgid = 0ULL;
        uint32_t targetSigIdx = static_cast<uint32_t>(kMaxSignalTables);
        bool targetIsSystemServer = false;
        bool targetValid = false;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            target = (frame->arg0 == 0ULL) ? cur : g_scheduler.findThread(frame->arg0);
            if (target != nullptr && target->isUser
                && target->state != victorios::sched::ThreadState::Exited) {
                targetTid = target->tid;
                targetTgid = target->tgid;
                targetSigIdx = target->signalTableIdx;
                targetIsSystemServer = target->isProtectedServer;
                targetValid = true;
            }
        }
        if (!targetValid) {
            ret = kErrSrch;
            break;
        }
        if (target != cur
            && !victorios::sys::canCallerTargetTid(isPosixServerThread(cur), cur->tgid,
                targetTgid, true, targetIsSystemServer)) {
            ret = kErrPerm;
            break;
        }
        const int32_t sig = static_cast<int32_t>(frame->arg1);
        if (sig == 0) {
            ret = 0LL;
            break;
        }
        if (sig < 1 || sig > victorios::sys::kMaxSignalNumber) {
            ret = kErrInvalidArg;
            break;
        }
        if (targetSigIdx < kMaxSignalTables) {
            const uint32_t rawCode = static_cast<uint32_t>(frame->arg3 >> 32U);
            const uint32_t rawPid = static_cast<uint32_t>(frame->arg3 & 0xFFFFFFFFULL);
            victorios::sys::PendingSigInfo info { };
            info.sig = sig;
            info.code = rawCode != 0U ? static_cast<int32_t>(rawCode) : -1;
            info.pid = rawPid != 0U
                ? static_cast<int32_t>(rawPid)
                : static_cast<int32_t>(cur->tgid);
            info.valueOrAddr = frame->arg2;
            bool queued = false;
            if (frame->arg0 != 0ULL) {
                info.targetTid = targetTid;
                {
                    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                    queued = g_signalTables[targetSigIdx].enqueueThreadSignal(info);
                }
                if (queued) {
                    victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                    target->sigPending |= victorios::sys::signalBit(sig);
                }
            } else {
                victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                queued = g_signalTables[targetSigIdx].enqueueSignal(info);
            }
            if (queued)
                wakeThreadsForSignal(targetSigIdx, sig);
            ret = queued ? 0LL : kErrAgain;
        } else {
            ret = 0LL;
        }
        break;
    }
    case SyscallNumber::SetItimer: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        const size_t which = static_cast<size_t>((frame->arg0 >> 56U) & 0xFFULL);
        uint64_t cpuUser = 0ULL;
        uint64_t cpuTotal = 0ULL;
        sumCpuTicksForSignalTable(cur->signalTableIdx, cpuUser, cpuTotal);
        const uint64_t cpuBase = (which == victorios::sys::kItimerVirtual) ? cpuUser
            : (which == victorios::sys::kItimerProf)                       ? cpuTotal
                                                                           : 0ULL;
        if (frame->arg2 != 0ULL) {
            const size_t oldWhich = static_cast<size_t>(frame->arg3 & 0xFFULL);
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, 2U * sizeof(uint64_t))) {
                ret = kErrFault;
                break;
            }
            uint64_t out[2] { };
            uint64_t oldCpuUser = 0ULL;
            uint64_t oldCpuTotal = 0ULL;
            sumCpuTicksForSignalTable(cur->signalTableIdx, oldCpuUser, oldCpuTotal);
            const uint64_t oldBase = (oldWhich == victorios::sys::kItimerVirtual) ? oldCpuUser
                : (oldWhich == victorios::sys::kItimerProf)                       ? oldCpuTotal
                                                                                  : g_timerTicks;
            {
                victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                g_signalTables[cur->signalTableIdx].getItimer(
                    oldWhich, g_timerTicks, oldBase, out[0], out[1]);
            }
            if (!copyToUser(frame->arg2, out, sizeof(out))) {
                ret = kErrFault;
                break;
            }
        }
        const int32_t timerSig = static_cast<int32_t>((frame->arg0 >> 48U) & 0xFFULL);
        const uint64_t valTicks = frame->arg0 & 0x0000FFFFFFFFFFFFULL;
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            g_signalTables[cur->signalTableIdx].setItimer(
                which, g_timerTicks, cpuBase, valTicks, frame->arg1, timerSig);
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::GetItimer: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg0, 2U * sizeof(uint64_t))) {
            ret = kErrFault;
            break;
        }
        const size_t which = static_cast<size_t>(frame->arg1 & 0xFFULL);
        uint64_t cpuUser = 0ULL;
        uint64_t cpuTotal = 0ULL;
        sumCpuTicksForSignalTable(cur->signalTableIdx, cpuUser, cpuTotal);
        const uint64_t cpuBase = (which == victorios::sys::kItimerVirtual) ? cpuUser
            : (which == victorios::sys::kItimerProf)                       ? cpuTotal
                                                                           : g_timerTicks;
        uint64_t out[2] { };
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            g_signalTables[cur->signalTableIdx].getItimer(
                which, g_timerTicks, cpuBase, out[0], out[1]);
        }
        if (!copyToUser(frame->arg0, out, sizeof(out))) {
            ret = kErrFault;
            break;
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::SchedSetPolicy: {
        if (cur == nullptr || !cur->isUser) {
            ret = kErrInvalidArg;
            break;
        }
        const int32_t policy = static_cast<int32_t>(frame->arg1);
        const int32_t prio = static_cast<int32_t>(frame->arg2);
        if ((policy != victorios::sched::kSchedOther && policy != victorios::sched::kSchedFifo
                && policy != victorios::sched::kSchedRr
                && policy != victorios::sched::kSchedSporadic)
            || prio < 0 || prio > victorios::sched::kSchedPriorityMax) {
            ret = kErrInvalidArg;
            break;
        }
        const uint64_t tid = frame->arg0;
        const bool rtPolicy = (policy == victorios::sched::kSchedFifo || policy == victorios::sched::kSchedRr
            || policy == victorios::sched::kSchedSporadic);
        const bool isPosixServer = isPosixServerThread(cur);
        if (rtPolicy && !isPosixServer) {
            ret = kErrPerm;
            break;
        }
        bool shouldPreempt = false;
        bool foundLeader = true;
        bool permDenied = false;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            uint64_t targetTgid = cur->tgid;
            bool matchWholeGroup = (tid == 0ULL);
            if (tid != 0ULL) {
                auto* leader = g_scheduler.findThread(tid);
                if (leader == nullptr) {
                    foundLeader = false;
                } else if (leader != cur
                    && !victorios::sys::canCallerTargetTid(isPosixServer, cur->tgid, leader->tgid,
                        leader->isUser, leader->isProtectedServer)) {
                    permDenied = true;
                } else if (isPosixServer) {
                    targetTgid = leader->tgid;
                    matchWholeGroup = true;
                }
            }
            if (foundLeader && !permDenied) {
                const size_t n = g_scheduler.threadCount();
                for (size_t i = 0U; i < n; ++i) {
                    auto* t = g_scheduler.threadAt(i);
                    if (t == nullptr || t->isProtectedServer)
                        continue;
                    const bool match = matchWholeGroup ? (t->tgid == targetTgid)
                                                       : (t->tid == tid && t->tgid == targetTgid);
                    if (match) {
                        const int32_t newPrio = rtPolicy ? prio : 0;
                        if (t != cur && t->state == victorios::sched::ThreadState::Ready
                            && newPrio > cur->schedPriority) {
                            shouldPreempt = true;
                        } else if (t == cur && newPrio < cur->schedPriority) {
                            shouldPreempt = true;
                        }
                        t->schedPolicy = policy;
                        t->schedPriority = newPrio;
                    }
                }
            }
        }
        if (!foundLeader) {
            ret = kErrSrch;
            break;
        }
        if (permDenied) {
            ret = kErrPerm;
            break;
        }
        if (shouldPreempt)
            switchAfterIpcBlock(cur);
        ret = 0LL;
        break;
    }
    case SyscallNumber::SchedGetPolicy: {
        if (cur == nullptr || !cur->isUser) {
            ret = kErrInvalidArg;
            break;
        }
        const uint64_t tid = frame->arg0;
        int32_t outPolicy = 0;
        int32_t outPrio = 0;
        bool found = false;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            auto* target = (tid == 0ULL) ? cur : g_scheduler.findThread(tid);
            if (target != nullptr) {
                outPolicy = target->schedPolicy;
                outPrio = target->schedPriority;
                found = true;
            }
        }
        if (!found) {
            ret = kErrSrch;
            break;
        }
        if (frame->arg1 != 0ULL) {
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg1, sizeof(int64_t))) {
                ret = kErrFault;
                break;
            }
            if (!copyToUserObj(frame->arg1, outPolicy)) {
                ret = kErrFault;
                break;
            }
        }
        if (frame->arg2 != 0ULL) {
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(int64_t))) {
                ret = kErrFault;
                break;
            }
            if (!copyToUserObj(frame->arg2, outPrio)) {
                ret = kErrFault;
                break;
            }
        }
        ret = outPolicy;
        break;
    }
    case SyscallNumber::ThreadExit: {
        const int64_t code = static_cast<int64_t>(frame->arg0);
        asm volatile("cli" : : : "memory");
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
            victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            (void)g_objectTable.unlinkThreadFromAllEndpoints(cur);
            g_scheduler.exitThread(cur, code);
            (void)wakeWaitingParentUnlocked(cur->parentTid, cur->tid);
            __atomic_fetch_add(&g_reclaimEpoch, 1ULL, __ATOMIC_RELEASE);
            // Defer g_spawnedSlotUsed reclamation until finishContextSwitch() clears onCpu.
            bool pml4StillUsed = false;
            const size_t count = g_scheduler.threadCount();
            for (size_t i = 0U; i < count; ++i) {
                auto* t = g_scheduler.threadAt(i);
                if (t != nullptr && t != cur && t->state != victorios::sched::ThreadState::Unused
                    && t->state != victorios::sched::ThreadState::Exited
                    && t->pml4Physical == cur->pml4Physical) {
                    pml4StillUsed = true;
                    break;
                }
            }
            if (!pml4StillUsed)
                enqueueDestroyPml4Unlocked(cur->pml4Physical);
            next = g_scheduler.scheduleNextForCpu(currentCpuId());
        }
        kickIdleCpuForThread(nullptr);
        switchToThread(cur, next);
        haltForever();
    }
    case SyscallNumber::Exit: {
        const int64_t code = static_cast<int64_t>(frame->arg0);
        if (cur == &g_userThread) {
            g_userExitCode = code;
            g_userExited = true;
        }
        terminateThreadGroup(cur, code);
        asm volatile("cli" : : : "memory");
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            next = g_scheduler.scheduleNextForCpu(currentCpuId());
        }
        kickIdleCpuForThread(nullptr);
        switchToThread(cur, next);
        haltForever();
    }
    case SyscallNumber::IrqWait: {
        if (cur == nullptr || !cur->isUser || cur->rootCNode == nullptr) {
            ret = kErrBadCap;
            break;
        }
        const Capability* cap = cur->rootCNode->lookup(static_cast<uint32_t>(frame->arg0));
        if (cap == nullptr || cap->kind != CapabilityKind::Irq) {
            ret = kErrBadCap;
            break;
        }
        if (!cap->hasRights(kRightRead)) {
            ret = kErrPermission;
            break;
        }
        const uint32_t gsi = victorios::ipc::decodeIrqGsi(cap->objectId);
        if (gsi >= victorios::arch::kMaxIoApicIrqs) {
            ret = kErrInvalidArg;
            break;
        }
        const uint64_t timeoutTicks = frame->arg1;
        bool gotImmediate = false;
        bool nonBlockingEmpty = false;
        uint64_t immediateCount = 0ULL;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            victorios::smp::ScopedLockGuard ioGuard(g_ioApicLock);
            if (g_irqPendingCount[gsi] > 0ULL) {
                immediateCount = g_irqPendingCount[gsi];
                g_irqPendingCount[gsi] = 0ULL;
                gotImmediate = true;
            } else if ((frame->arg2 & 1ULL) != 0ULL) {
                nonBlockingEmpty = true;
            } else {
                cur->waitingIrq = true;
                cur->waitingIrqGsi = gsi;
                cur->wakeTimedOut = false;
                cur->wakeInterrupted = false;
                cur->sleepDeadlineTick = (timeoutTicks != 0ULL && timeoutTicks != UINT64_MAX)
                    ? (g_timerTicks + timeoutTicks)
                    : 0ULL;
                (void)g_scheduler.blockThread(cur);
            }
        }
        if (gotImmediate) {
            ret = static_cast<int64_t>(immediateCount);
            break;
        }
        if (nonBlockingEmpty) {
            ret = kErrAgain;
            break;
        }
        switchAfterIpcBlock(cur);
        cur->waitingIrq = false;
        cur->sleepDeadlineTick = 0ULL;
        uint64_t wokeCount = 0ULL;
        {
            victorios::smp::ScopedLockGuard ioGuard(g_ioApicLock);
            if (g_irqPendingCount[gsi] > 0ULL) {
                wokeCount = g_irqPendingCount[gsi];
                g_irqPendingCount[gsi] = 0ULL;
            }
        }
        if (wokeCount > 0ULL) {
            ret = static_cast<int64_t>(wokeCount);
            cur->wakeTimedOut = false;
            cur->wakeInterrupted = false;
        } else if (cur->wakeInterrupted) {
            cur->wakeInterrupted = false;
            ret = kErrIntr;
        } else {
            cur->wakeTimedOut = false;
            ret = kErrTimedOut;
        }
        break;
    }
    case SyscallNumber::IrqAck: {
        if (cur == nullptr || !cur->isUser || cur->rootCNode == nullptr || !g_ioApicReady) {
            ret = kErrBadCap;
            break;
        }
        const Capability* cap = cur->rootCNode->lookup(static_cast<uint32_t>(frame->arg0));
        if (cap == nullptr || cap->kind != CapabilityKind::Irq) {
            ret = kErrBadCap;
            break;
        }
        if (!cap->hasRights(kRightWrite)) {
            ret = kErrPermission;
            break;
        }
        const uint32_t gsi = victorios::ipc::decodeIrqGsi(cap->objectId);
        victorios::smp::ScopedLockGuard ioGuard(g_ioApicLock);
        if (gsi >= victorios::arch::kMaxIoApicIrqs || gsi < g_ioApic.gsiBase()) {
            ret = kErrInvalidArg;
            break;
        }
        const uint8_t pin = static_cast<uint8_t>(gsi - g_ioApic.gsiBase());
        ret = g_ioApic.unmaskPin(pin) ? 0LL : kErrInvalidArg;
        break;
    }
    case SyscallNumber::GetEntropy: {
        if (frame->arg1 > victorios::sys::kMaxGetEntropyBytes) {
            ret = kErrIo;
            break;
        }
        if (frame->arg1 == 0ULL) {
            ret = 0LL;
            break;
        }
        if (!isCanonicalUserAddress(frame->arg0)
            || frame->arg1 > victorios::mm::kUserCanonicalLimit - frame->arg0) {
            ret = kErrFault;
            break;
        }
        uint8_t kbuf[victorios::sys::kMaxGetEntropyBytes] { };
        const size_t n = static_cast<size_t>(frame->arg1);
        if (!kernelRandomBytes(kbuf, n)) {
            ret = kErrIo;
            break;
        }
        if (!copyToUser(frame->arg0, kbuf, n)) {
            victorios::mm::zeroizeBytes(kbuf, sizeof(kbuf));
            ret = kErrFault;
            break;
        }
        victorios::mm::zeroizeBytes(kbuf, sizeof(kbuf));
        ret = 0LL;
        break;
    }
    default:
        ret = kErrNoSys;
        break;
    }

    if (checkSignals)
        deliverPendingSignalFromSyscall(cur, frame, ret);
    return ret;
}

/// @brief Dispatch CPU exceptions and hardware interrupts from assembly stubs.
/// @param frame Saved register and CPU interrupt stack frame.
extern "C" void interruptDispatch(victorios::arch::InterruptFrame* frame)
{
    using namespace victorios::kernel;

    if (frame->vector == victorios::arch::kVectorBreakpoint && (frame->cs & 3ULL) == 0ULL) {
        g_breakpointCount = g_breakpointCount + 1ULL;
        return;
    }

    if (frame->vector == victorios::arch::kVectorTimer) {
        const uint32_t cpuId = currentCpuId();
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            if (auto* active = g_scheduler.currentThreadForCpu(cpuId); active != nullptr) {
                if ((frame->cs & 3ULL) == 3ULL)
                    active->userTicks = active->userTicks + 1ULL;
                else
                    active->sysTicks = active->sysTicks + 1ULL;
            }
        }
        // Acknowledge LAPIC before any thread switch so future timer ticks stay unblocked.
        g_lapic.sendEndOfInterrupt();
        if (cpuId == 0U) {
            const uint64_t ticks = __atomic_add_fetch(&g_timerTicks, 1ULL, __ATOMIC_RELAXED);
            publishVdsoClock(ticks);
            mixInterruptJitter();
            for (uint32_t s = 0U; s < static_cast<uint32_t>(kMaxSignalTables); ++s) {
                bool used = false;
                {
                    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                    used = g_signalTableUsed[s];
                }
                if (!used)
                    continue;
                uint64_t cpuUser = 0ULL;
                uint64_t cpuTotal = 0ULL;
                sumCpuTicksForSignalTable(s, cpuUser, cpuTotal);
                uint64_t firedItimers = 0ULL;
                int32_t itimerSigs[victorios::sys::kItimerCount] { };
                {
                    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                    if (g_signalTableUsed[s]) {
                        firedItimers = g_signalTables[s].tickItimerMask(ticks, cpuUser, cpuTotal);
                        for (size_t w = 0U; w < victorios::sys::kItimerCount; ++w)
                            itimerSigs[w] = g_signalTables[s].itimerSignal(w);
                    }
                }
                for (size_t w = 0U; w < victorios::sys::kItimerCount; ++w) {
                    if ((firedItimers & (1ULL << w)) != 0ULL)
                        wakeThreadsForSignal(s, itimerSigs[w]);
                }
            }
        }
        victorios::sched::ThreadControlBlock* prev = nullptr;
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            if (cpuId == 0U) {
                const uint64_t ticks = __atomic_load_n(&g_timerTicks, __ATOMIC_RELAXED);
                const size_t tcount = g_scheduler.threadCount();
                for (size_t i = 0U; i < tcount; ++i) {
                    auto* t = g_scheduler.threadAt(i);
                    if (t != nullptr && t->state == victorios::sched::ThreadState::Blocked
                        && t->sleepDeadlineTick != 0ULL && ticks >= t->sleepDeadlineTick) {
                        t->wakeTimedOut = true;
                        t->futexKey = 0ULL;
                        t->waitingIrq = false;
                        t->sleepDeadlineTick = 0ULL;
                        (void)g_scheduler.wakeThread(t->tid);
                    }
                }
            }
            const bool canPreempt = (cpuId == 0U)
                ? g_preemptEnabled
                : (__atomic_load_n(&g_apSchedulingEnabled, __ATOMIC_ACQUIRE) != 0U);
            if (canPreempt) {
                prev = g_scheduler.currentThreadForCpu(cpuId);
                if (prev != nullptr
                    && ((prev->isUser && (frame->cs & 3ULL) == 3ULL)
                        || (!prev->isUser && (cpuId == 0U || !prev->isCpuIdle))))
                    next = g_scheduler.scheduleNextForCpu(cpuId);
            }
        }
        if (prev != nullptr && next != nullptr) {
            switchToThread(prev, next);
            if (prev->isUser && (frame->cs & 3ULL) == 3ULL)
                deliverPendingSignalFromInterrupt(prev, frame);
        }
        return;
    }

    if (frame->vector == victorios::arch::kVectorSpurious)
        return;

    if (frame->vector == victorios::arch::kVectorIpiTlbShootdown) {
        constexpr uint64_t kFullFlushPageThreshold = 32ULL;
        uint64_t targetAddr = 0ULL;
        uint64_t pageCount = 0ULL;
        uint64_t targetCr3 = 0ULL;
        if (g_tlbShootdown.targetRange(targetAddr, pageCount, targetCr3)) {
            if (targetAddr == 0ULL || pageCount >= kFullFlushPageThreshold) {
                const uint32_t selfCpu = currentCpuId();
                for (size_t p = 1U; p < kTrackedPcidCount; ++p)
                    __atomic_store_n(&g_cpuPcidCr3[selfCpu][p], 0ULL, __ATOMIC_RELEASE);
                uint64_t cr3 = 0ULL;
                asm volatile("mov %%cr3, %0" : "=r"(cr3));
                cr3 &= ~(1ULL << 63U);
                asm volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
            } else {
                for (uint64_t i = 0ULL; i < pageCount; ++i)
                    asm volatile("invlpg (%0)" : : "r"(targetAddr + i * victorios::mm::kPageSize4K) : "memory");
            }
            (void)g_tlbShootdown.acknowledge(currentCpuId());
        }
        g_lapic.sendEndOfInterrupt();
        return;
    }

    if (frame->vector == 7ULL) {
        const uint32_t cpuId = currentCpuId();
        auto* cur = g_scheduler.currentThreadForCpu(cpuId);
        clearCr0Ts();
        victorios::sched::ThreadControlBlock* owner
            = __atomic_load_n(&g_cpuFpuOwner[cpuId], __ATOMIC_ACQUIRE);
        if (owner != nullptr && owner != cur && owner->isUser) {
            asm volatile("fxsave64 %0" : "=m"(owner->fxState));
            owner->hasFxState = true;
            owner->fpuOwnerCpu = -1;
        }
        if (cur != nullptr && cur->isUser) {
            if (cur->hasFxState) {
                asm volatile("fxrstor64 %0" : : "m"(cur->fxState));
            } else {
                victorios::mm::zeroizeFxState(cur->fxState);
                asm volatile("fxrstor64 %0" : : "m"(cur->fxState));
            }
            cur->fpuOwnerCpu = static_cast<int8_t>(cpuId);
            __atomic_store_n(&g_cpuFpuOwner[cpuId], cur, __ATOMIC_RELEASE);
        } else {
            __atomic_store_n(&g_cpuFpuOwner[cpuId], nullptr, __ATOMIC_RELEASE);
        }
        return;
    }

    if (frame->vector == victorios::arch::kVectorIpiReschedule) {
        const uint32_t cpuId = currentCpuId();
        __atomic_fetch_add(&g_cpuRescheduleIpiCount[cpuId], 1ULL, __ATOMIC_RELEASE);
        g_lapic.sendEndOfInterrupt();
        if ((frame->cs & 3ULL) == 3ULL) {
            victorios::sched::ThreadControlBlock* prev = nullptr;
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                prev = g_scheduler.currentThreadForCpu(cpuId);
                if (prev != nullptr && !prev->isCpuIdle
                    && prev->state == victorios::sched::ThreadState::Exited) {
                    next = g_scheduler.scheduleNextForCpu(cpuId);
                }
            }
            if (prev != nullptr && next != nullptr && next != prev)
                switchToThread(prev, next);
        }
        return;
    }

    if (frame->vector == victorios::arch::kVectorIpiHalt) {
        g_lapic.sendEndOfInterrupt();
        haltForever();
    }

    if (frame->vector >= victorios::arch::kVectorIrqBase
        && frame->vector < static_cast<uint64_t>(victorios::arch::kVectorIrqBase)
                + victorios::arch::kMaxIoApicIrqs) {
        const uint32_t gsi = static_cast<uint32_t>(frame->vector - victorios::arch::kVectorIrqBase);
        mixInterruptJitter();
        {
            victorios::smp::ScopedLockGuard ioGuard(g_ioApicLock);
            if (g_ioApicReady && gsi >= g_ioApic.gsiBase())
                (void)g_ioApic.maskPin(static_cast<uint8_t>(gsi - g_ioApic.gsiBase()));
            g_irqPendingCount[gsi] = g_irqPendingCount[gsi] + 1ULL;
            g_irqTotalCount[gsi] = g_irqTotalCount[gsi] + 1ULL;
        }
        g_lapic.sendEndOfInterrupt();
        {
            victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
            const size_t tcount = g_scheduler.threadCount();
            for (size_t i = 0U; i < tcount; ++i) {
                auto* t = g_scheduler.threadAt(i);
                if (t != nullptr && t->state == victorios::sched::ThreadState::Blocked
                    && t->waitingIrq && t->waitingIrqGsi == gsi) {
                    t->waitingIrq = false;
                    t->sleepDeadlineTick = 0ULL;
                    (void)g_scheduler.wakeThread(t->tid);
                }
            }
        }
        return;
    }

    if (frame->vector == victorios::arch::kVectorPageFault && g_activePageBackend != nullptr) {
        if ((frame->cs & 3ULL) == 0ULL) {
            const uint64_t copyBegin = reinterpret_cast<uint64_t>(&userCopyFaultBegin);
            const uint64_t copyEnd = reinterpret_cast<uint64_t>(&userCopyFaultEnd);
            if (frame->rip >= copyBegin && frame->rip < copyEnd) {
                frame->rip = reinterpret_cast<uint64_t>(&userCopyFaultLanding);
                frame->rflags &= ~(1ULL << 18U);
                return;
            }
            const uint64_t loadBegin = reinterpret_cast<uint64_t>(&userLoad32FaultBegin);
            const uint64_t loadEnd = reinterpret_cast<uint64_t>(&userLoad32FaultEnd);
            if (frame->rip >= loadBegin && frame->rip < loadEnd) {
                frame->rip = reinterpret_cast<uint64_t>(&userLoad32FaultLanding);
                frame->rflags &= ~(1ULL << 18U);
                return;
            }
        }
        uint64_t cr2 = 0ULL;
        asm volatile("mov %%cr2, %0" : "=r"(cr2));
        if ((frame->cs & 3ULL) == 3ULL || (frame->rflags & (1ULL << 9U)) != 0ULL)
            asm volatile("sti" : : : "memory");
        auto* cur = g_scheduler.currentThreadForCpu(currentCpuId());
        if ((frame->errorCode & 3ULL) == 3ULL && cr2 < victorios::mm::kUserCanonicalLimit
            && cur != nullptr && cur->pml4Physical != 0ULL) {
            victorios::mm::UserAddressSpace<KernelPageBackend> cowSpace(*g_activePageBackend);
            bool resolved = false;
            {
                victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
                if (cowSpace.resolveCowFault(cur->pml4Physical, cr2)) {
                    const uint64_t pageVirt = cr2 & ~(victorios::mm::kPageSize4K - 1ULL);
                    broadcastTlbShootdownRange(cur->pml4Physical, pageVirt, 1ULL);
                    resolved = true;
                }
            }
            if (resolved) {
                __atomic_fetch_add(&g_cowFaultCount, 1ULL, __ATOMIC_RELAXED);
                return;
            }
        }
        if ((frame->cs & 3ULL) == 3ULL) {
            const uint64_t stackMin = victorios::mm::kUserStackTop - kMaxUserStackBytes;
            if (cur != nullptr && cur->pml4Physical != 0ULL && (frame->errorCode & 1ULL) == 0ULL
                && cr2 >= stackMin && cr2 < victorios::mm::kUserStackTop) {
                const uint64_t pageVirt = cr2 & ~(victorios::mm::kPageSize4K - 1ULL);
                bool grown = false;
                {
                    victorios::smp::ScopedLockGuard vmGuard(vmLockForPml4(cur->pml4Physical));
                    const uint64_t phys = g_activePageBackend->allocateZeroedFrame();
                    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
                    if (phys != 0ULL
                        && mapper.mapPage4K(cur->pml4Physical, pageVirt, phys,
                            victorios::mm::kFlagUser | victorios::mm::kFlagWritable
                                | victorios::mm::kFlagNoExecute)) {
                        asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
                        grown = true;
                    }
                }
                if (grown)
                    return;
            }
            if (cur != nullptr && cur->isUser && cur->signalTableIdx < kMaxSignalTables) {
                victorios::sys::PendingSigInfo faultInfo { };
                // bus error signal when faulting in a file-backed Virtual Memory Area beyond the mapped file size.
                int sigNum = victorios::sys::kSigNumSegv;
                int sigCode = (frame->errorCode & 1ULL) != 0ULL ? 2 : 1;
                const uint64_t pageAlignedEof = (cur != nullptr)
                    ? [&]() -> uint64_t {
                    for (const auto& vma : cur->vmas) {
                        if (vma.fileBacked && cr2 >= vma.virtStart
                            && cr2 < vma.virtStart + vma.length) {
                            const uint64_t eofPage = (vma.fileSize
                                                         + victorios::mm::kPageSize4K - 1ULL)
                                & ~(victorios::mm::kPageSize4K - 1ULL);
                            if (cr2 >= vma.virtStart + eofPage) {
                                sigNum = victorios::sys::kSigNumBus;
                                sigCode = 2;
                            }
                            break;
                        }
                    }
                    return 0ULL;
                }()
                    : 0ULL;
                (void)pageAlignedEof;
                faultInfo.sig = sigNum;
                faultInfo.code = sigCode;
                faultInfo.valueOrAddr = cr2;
                {
                    victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                    (void)g_signalTables[cur->signalTableIdx].enqueueSignal(faultInfo);
                }
                deliverPendingSignalFromInterrupt(cur, frame);
                return;
            }
        }
    }

    if ((frame->cs & 3ULL) == 3ULL && frame->vector < 32ULL) {
        // Clear TF (#DB) and AC (#AC) so traps do not re-fire in a tight loop.
        frame->rflags &= ~((1ULL << 8U) | (1ULL << 18U));
        int32_t sig = victorios::sys::kSigNumSegv;
        int32_t code = 1;
        (void)victorios::sys::mapUserExceptionToSignal(frame->vector, sig, code);
        auto* cur = g_scheduler.currentThreadForCpu(currentCpuId());
        if (cur != nullptr && cur->isUser && cur->signalTableIdx < kMaxSignalTables) {
            victorios::sys::PendingSigInfo faultInfo { };
            faultInfo.sig = sig;
            faultInfo.code = code;
            faultInfo.valueOrAddr = frame->rip;
            {
                victorios::smp::ScopedLockGuard sigGuard(g_signalLock);
                (void)g_signalTables[cur->signalTableIdx].enqueueSignal(faultInfo);
            }
            deliverPendingSignalFromInterrupt(cur, frame);
            return;
        }
        if (cur != nullptr && cur->isUser) {
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                g_scheduler.exitThread(cur, 128LL + static_cast<int64_t>(sig));
                next = g_scheduler.scheduleNextForCpu(currentCpuId());
            }
            if (next != nullptr && next != cur) {
                switchToThread(cur, next);
                return;
            }
        }
    }

    g_console.writeString("[VICTORIOS] Unexpected interrupt vector=");
    g_console.writeHex(frame->vector);
    g_console.writeString(" err=");
    g_console.writeHex(frame->errorCode);
    g_console.writeString(" rip=");
    g_console.writeHex(frame->rip);
    g_console.writeString("\n[VICTORIOS] M3 self-test FAIL\n");
    shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
}

/// @brief C++ entry point executed by each Application Processor (`AP`) after `ApTrampoline.S`.
/// @param cpuId Logical CPU identifier assigned by the `BSP`.
extern "C" [[noreturn]] void apKernelEntry(uint64_t cpuId)
{
    using namespace victorios::kernel;

    const uint32_t idx = static_cast<uint32_t>(cpuId);
    g_cpuTss[idx].rsp0 = g_apKernelStacks[idx].top();
    g_cpuTss[idx].ist1 = g_cpuIst1Stacks[idx].top();
    g_cpuTss[idx].ist2 = g_cpuIst2Stacks[idx].top();
    g_cpuTss[idx].ist3 = g_cpuIst3Stacks[idx].top();
    g_cpuTss[idx].ist4 = g_cpuIst4Stacks[idx].top();
    g_cpuTss[idx].iomapBase = sizeof(victorios::arch::Tss64);
    g_cpuGdt[idx].initialize(reinterpret_cast<uint64_t>(&g_cpuTss[idx]));
    const auto apGdtr = g_cpuGdt[idx].descriptor();
    loadGdtAndTss(&apGdtr, victorios::arch::kSelectorTss);

    const auto idtr = g_idt.descriptor();
    loadIdt(&idtr);

    enableCpuSecurityFeatures();
    enableSse2();
    writeMsr(victorios::abi::kMsrEfer,
        readMsr(victorios::abi::kMsrEfer) | victorios::abi::kEferSceBit | victorios::abi::kEferNxeBit);
    writeMsr(victorios::abi::kMsrStar,
        victorios::abi::encodeStarMsr(victorios::arch::kSelectorKernelCode, victorios::arch::kSelectorKernelData));
    writeMsr(victorios::abi::kMsrLstar, reinterpret_cast<uint64_t>(&syscallEntry));
    writeMsr(victorios::abi::kMsrFmask, victorios::abi::kFmaskValue);
    g_perCpu[idx].cpuId = static_cast<uint64_t>(idx);
    __atomic_store_n(&g_cpuActiveCr3[idx], g_kernelPml4Phys, __ATOMIC_SEQ_CST);
    g_cpuActiveFsBaseValid[idx] = false;
    __atomic_store_n(&g_cpuFpuOwner[idx], nullptr, __ATOMIC_RELEASE);
    for (size_t p = 1U; p < kTrackedPcidCount; ++p)
        __atomic_store_n(&g_cpuPcidCr3[idx][p], 0ULL, __ATOMIC_RELEASE);
    writeMsr(victorios::abi::kMsrGsBase, reinterpret_cast<uint64_t>(&g_perCpu[idx]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);

    g_lapic.initialize(victorios::arch::kVectorSpurious);

    __atomic_store_n(&g_cpuOnline[idx], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    __atomic_fetch_add(&g_onlineCpuCount, 1U, __ATOMIC_ACQ_REL);

    asm volatile("sti");
    bool lockTestDone = false;
    bool apTimerStarted = false;
    for (;;) {
        if (!lockTestDone && __atomic_load_n(&g_smpLockTestActive, __ATOMIC_ACQUIRE) != 0U) {
            for (uint64_t iter = 0ULL; iter < kSmpLockTestIterations; ++iter) {
                victorios::smp::ScopedLockGuard guard(g_smpTestLock);
                g_smpTestSharedCounter = g_smpTestSharedCounter + 1ULL;
            }
            lockTestDone = true;
            __atomic_fetch_add(&g_smpLockTestFinishedCpus, 1U, __ATOMIC_ACQ_REL);
        }
        if (__atomic_load_n(&g_apSchedulingEnabled, __ATOMIC_ACQUIRE) != 0U) {
            if (!apTimerStarted) {
                g_lapic.startPeriodicTimer(victorios::arch::kVectorTimer, kInitialTimerCount);
                apTimerStarted = true;
            }
            asm volatile("cli" : : : "memory");
            victorios::sched::ThreadControlBlock* next = nullptr;
            {
                victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
                next = g_scheduler.scheduleNextForCpu(idx);
                if (next == nullptr || next == &g_apIdleThreads[idx])
                    __atomic_store_n(&g_apCpuIdle[idx], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
                else
                    __atomic_store_n(&g_apCpuIdle[idx], static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
            }
            if (next != nullptr && next != &g_apIdleThreads[idx]) {
                switchToThread(&g_apIdleThreads[idx], next);
            } else {
                asm volatile("sti; hlt" : : : "memory");
            }
            continue;
        }
        asm volatile("sti; hlt" : : : "memory");
    }
}

/// @brief Boot enabled Application Processors (`AP`) from `ACPI` `MADT` and optionally run `SMP` self-tests.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Kernel physical frame backend.
/// @param madtInfo Parsed `ACPI` `MADT` descriptor table.
/// @param runSelfTests When true, run the boot-time `TLB` shootdown and spinlock contention self-tests.
inline void bringUpSmpProcessors(
    victorios::mm::PageTableMapper<victorios::kernel::KernelPageBackend>& mapper,
    victorios::kernel::KernelPageBackend& pageBackend,
    const victorios::hal::MadtInfo& madtInfo,
    bool runSelfTests = true) noexcept
{
    using namespace victorios::kernel;
    const uint8_t bspLapicId = static_cast<uint8_t>(g_lapic.readId() & 0xFFU);
    for (uint32_t i = 0U; i < 256U; ++i)
        g_lapicToCpuId[i] = 0U;
    g_cpuLapicIds[0] = bspLapicId;
    g_lapicToCpuId[bspLapicId] = 0U;
    __atomic_store_n(&g_cpuOnline[0], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    __atomic_store_n(&g_onlineCpuCount, 1U, __ATOMIC_RELEASE);

    uint32_t enabledCount = 1U;
    uint8_t apLapicIds[victorios::smp::kMaxSmpCpus] { };
    uint32_t apTargetCount = 0U;
    for (size_t i = 0U; i < madtInfo.cpuCount && enabledCount < victorios::smp::kMaxSmpCpus; ++i) {
        const uint8_t apicId = madtInfo.cpuApicIds[i];
        if (apicId == bspLapicId)
            continue;
        apLapicIds[apTargetCount++] = apicId;
        ++enabledCount;
    }
    g_configuredCpuCount = enabledCount;

    if (apTargetCount > 0U) {
        const size_t trampBytes = static_cast<size_t>(apTrampolineEnd - apTrampolineStart);
        if (trampBytes > 0U && trampBytes <= 0x0E00U) {
            auto* trampDst = static_cast<uint8_t*>(pageBackend.physToVirt(kApTrampolinePhys));
            for (size_t b = 0U; b < trampBytes; ++b)
                trampDst[b] = apTrampolineStart[b];
            asm volatile("mfence" : : : "memory");
            // Map trampoline RX (read-only executable) without kFlagWritable.
            if (mapper.mapPage4K(g_kernelPml4Phys, kApTrampolinePhys, kApTrampolinePhys,
                    victorios::mm::kFlagPresent)) {
                asm volatile("invlpg (%0)" : : "r"(kApTrampolinePhys) : "memory");

                auto* mailbox = static_cast<volatile uint64_t*>(pageBackend.physToVirt(kApMailboxPhys));
                for (uint32_t idx = 0U; idx < apTargetCount; ++idx) {
                    const uint32_t cpuId = idx + 1U;
                    const uint8_t targetApicId = apLapicIds[idx];
                    g_cpuLapicIds[cpuId] = targetApicId;
                    g_lapicToCpuId[targetApicId] = static_cast<uint8_t>(cpuId);

                    mailbox[0] = g_kernelPml4Phys;
                    mailbox[1] = g_apKernelStacks[cpuId].top();
                    mailbox[2] = reinterpret_cast<uint64_t>(&apKernelEntry);
                    mailbox[3] = static_cast<uint64_t>(cpuId);
                    asm volatile("mfence" : : : "memory");

                    g_lapic.sendInitIpi(targetApicId);
                    spinDelay(200000ULL);
                    g_lapic.sendStartupIpi(targetApicId, static_cast<uint8_t>(kApTrampolinePhys >> 12U));

                    bool cameOnline = false;
                    for (uint64_t poll = 0ULL; poll < 1000000ULL; ++poll) {
                        if (__atomic_load_n(&g_cpuOnline[cpuId], __ATOMIC_ACQUIRE) != 0U) {
                            cameOnline = true;
                            break;
                        }
                        asm volatile("pause");
                    }
                    if (!cameOnline) {
                        g_lapic.sendStartupIpi(targetApicId, static_cast<uint8_t>(kApTrampolinePhys >> 12U));
                        for (uint64_t poll = 0ULL; poll < 2000000ULL; ++poll) {
                            if (__atomic_load_n(&g_cpuOnline[cpuId], __ATOMIC_ACQUIRE) != 0U) {
                                cameOnline = true;
                                break;
                            }
                            asm volatile("pause");
                        }
                    }
                }

                (void)mapper.unmapPage4K(g_kernelPml4Phys, kApTrampolinePhys);
                mapper.clearRootEntry(g_kernelPml4Phys, 0U);
                loadCr3AndTrack(g_kernelPml4Phys);
            }
            victorios::mm::zeroizePage4K(trampDst);
        }
    }

    const uint32_t online = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
    g_console.writeString("[VICTORIOS] SMP CPUs online: ");
    writeDecimalU32(online);
    g_console.writeChar('/');
    writeDecimalU32(g_configuredCpuCount);
    g_console.writeChar('\n');

    if (online > 1U && runSelfTests) {
        broadcastTlbShootdown(0ULL);
        g_console.writeString("[VICTORIOS] SMP TLB shootdown: OK\n");

        __atomic_store_n(&g_smpLockTestFinishedCpus, 0U, __ATOMIC_RELEASE);
        g_smpTestSharedCounter = 0ULL;
        __atomic_store_n(&g_smpLockTestActive, 1U, __ATOMIC_RELEASE);
        for (uint32_t cpu = 1U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
            if (__atomic_load_n(&g_cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U)
                g_lapic.sendFixedIpi(g_cpuLapicIds[cpu], victorios::arch::kVectorIpiReschedule);
        }
        for (uint64_t iter = 0ULL; iter < kSmpLockTestIterations; ++iter) {
            victorios::smp::ScopedLockGuard guard(g_smpTestLock);
            g_smpTestSharedCounter = g_smpTestSharedCounter + 1ULL;
        }
        const uint32_t expectedAps = online - 1U;
        for (uint64_t spin = 0ULL; spin < 10000000ULL; ++spin) {
            if (__atomic_load_n(&g_smpLockTestFinishedCpus, __ATOMIC_ACQUIRE) >= expectedAps)
                break;
            asm volatile("pause");
        }
        __atomic_store_n(&g_smpLockTestActive, 0U, __ATOMIC_RELEASE);

        bool ipiOk = true;
        for (uint32_t cpu = 1U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
            if (__atomic_load_n(&g_cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U
                && __atomic_load_n(&g_cpuRescheduleIpiCount[cpu], __ATOMIC_ACQUIRE) == 0ULL) {
                ipiOk = false;
            }
        }
        const uint64_t expectedCount = static_cast<uint64_t>(online) * kSmpLockTestIterations;
        if (ipiOk && g_smpTestSharedCounter == expectedCount) {
            g_console.writeString("[VICTORIOS] SMP IPI + SpinLock: OK\n");
        } else {
            g_console.writeString("[VICTORIOS] SMP IPI + SpinLock: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
    }
}

/// @brief Locate a 4 kB-aligned slice inside a `MemoryKind::Usable` region disjoint from boot structures.
/// @param bootInfo Validated boot descriptor table.
/// @param requiredBytes Required contiguous byte length.
/// @param excludeBase Optional physical base to avoid (or zero).
/// @param excludeLen Optional physical byte length to avoid (or zero).
/// @return Physical start address on success, or zero when unavailable.
inline uint64_t findUsableMetadataRegion(const victorios::boot::BootInfo* bootInfo,
    uint64_t requiredBytes, uint64_t excludeBase, uint64_t excludeLen) noexcept
{
    if (bootInfo == nullptr || requiredBytes == 0ULL)
        return 0ULL;
    const uint64_t alignedBytes = (requiredBytes + victorios::mm::kPageSize4K - 1ULL)
        & ~(victorios::mm::kPageSize4K - 1ULL);
    constexpr uint64_t kMaxMapped = 64ULL * 1024ULL * 1024ULL * 1024ULL;
    const uint64_t exclEnd = excludeBase + excludeLen;
    for (uint32_t i = 0U; i < bootInfo->regionCount; ++i) {
        const auto& r = bootInfo->regions[i];
        if (r.kind != victorios::boot::MemoryKind::Usable || r.lengthBytes < alignedBytes)
            continue;
        uint64_t cand = r.baseAddress < victorios::mm::kLowReservedLimit
            ? victorios::mm::kLowReservedLimit
            : r.baseAddress;
        cand = (cand + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
        const uint64_t rEnd = r.baseAddress + r.lengthBytes;
        while (cand < kMaxMapped && cand <= rEnd && rEnd - cand >= alignedBytes) {
            const uint64_t candEnd = cand + alignedBytes;
            bool overlaps = false;
            if (bootInfo->kernelSizeBytes != 0ULL && cand < bootInfo->kernelPhysicalBase + bootInfo->kernelSizeBytes
                && candEnd > bootInfo->kernelPhysicalBase) {
                cand = (bootInfo->kernelPhysicalBase + bootInfo->kernelSizeBytes + victorios::mm::kPageSize4K - 1ULL)
                    & ~(victorios::mm::kPageSize4K - 1ULL);
                overlaps = true;
            }
            if (!overlaps && excludeLen != 0ULL && cand < exclEnd && candEnd > excludeBase) {
                cand = (exclEnd + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
                overlaps = true;
            }
            if (!overlaps) {
                for (uint32_t m = 0U; m < bootInfo->moduleCount; ++m) {
                    const auto& mod = bootInfo->modules[m];
                    if (mod.sizeBytes != 0ULL && cand < mod.physicalBase + mod.sizeBytes
                        && candEnd > mod.physicalBase) {
                        cand = (mod.physicalBase + mod.sizeBytes + victorios::mm::kPageSize4K - 1ULL)
                            & ~(victorios::mm::kPageSize4K - 1ULL);
                        overlaps = true;
                        break;
                    }
                }
            }
            if (!overlaps)
                return cand;
        }
    }
    return 0ULL;
}

/// @brief Unmap the 4 kB guard page directly below every static kernel and `IST` stack.
/// @param mapper Active kernel page table mapper.
inline void unmapKernelStackGuards(
    victorios::mm::PageTableMapper<victorios::kernel::KernelPageBackend>& mapper) noexcept
{
    using namespace victorios::kernel;
    (void)mapper.unmapPage4K(g_kernelPml4Phys, reinterpret_cast<uint64_t>(kernel_stack_guard));
    (void)mapper.unmapPage4K(g_kernelPml4Phys, g_bootstrapRsp0Stack.guardAddr());
    (void)mapper.unmapPage4K(g_kernelPml4Phys, g_workerAStack.guardAddr());
    (void)mapper.unmapPage4K(g_kernelPml4Phys, g_workerBStack.guardAddr());
    (void)mapper.unmapPage4K(g_kernelPml4Phys, g_userKernelStack.guardAddr());
    (void)mapper.unmapPage4K(g_kernelPml4Phys, g_initKernelStack.guardAddr());
    (void)mapper.unmapPage4K(g_kernelPml4Phys, g_clientKernelStack.guardAddr());
    for (size_t i = 0U; i < 6U; ++i)
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_m5KernelStacks[i].guardAddr());
    for (size_t i = 0U; i < 7U; ++i)
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_m6KernelStacks[i].guardAddr());
    for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i)
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_spawnedKernelStacks[i].guardAddr());
    for (size_t i = 0U; i < kMaxForkThreads; ++i)
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_forkKernelStacks[i].guardAddr());
    for (size_t i = 0U; i < victorios::smp::kMaxSmpCpus; ++i) {
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_cpuIst1Stacks[i].guardAddr());
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_cpuIst2Stacks[i].guardAddr());
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_cpuIst3Stacks[i].guardAddr());
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_cpuIst4Stacks[i].guardAddr());
        (void)mapper.unmapPage4K(g_kernelPml4Phys, g_apKernelStacks[i].guardAddr());
    }
    loadCr3AndTrack(g_kernelPml4Phys);
}

/// @brief Global kernel stack-protector canary seeded from `ChaCha20` entropy during boot.
extern "C" uint64_t __stack_chk_guard = 0x595E9FBD94FDA766ULL;

/// @brief Halt the system cleanly when kernel stack-protector canary verification fails.
extern "C" [[noreturn]] void __stack_chk_fail(void)
{
    victorios::kernel::g_console.writeString("[VICTORIOS] PANIC: kernel stack smashing detected\n");
    victorios::kernel::shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
}

/// @brief Run C++23 microkernel initialisation in the higher-half address space.
/// @param bootInfo Validated BootInfo structure from the UEFI bootloader.
extern "C" __attribute__((no_stack_protector)) void kernelMain(const victorios::boot::BootInfo* bootInfo)
{
    using namespace victorios::kernel;

    g_console.initialize();
    g_console.writeString("[VICTORIOS] Microkernel booted\n");

    if (bootInfo == nullptr || !bootInfo->isValid()) {
        g_console.writeString("BootInfo: invalid\n");
        g_console.writeString("[VICTORIOS] M3 self-test FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

    g_console.writeString("BootInfo: valid\n");
    g_console.writeString("KernelVirtBase: ");
    g_console.writeHex(bootInfo->kernelVirtualBase);
    g_console.writeString("\nHhdmOffset: ");
    g_console.writeHex(bootInfo->hhdmOffset);
    g_console.writeString("\nPml4Phys: ");
    g_console.writeHex(bootInfo->pml4PhysicalBase);
    g_console.writeString("\n");

    uint64_t highestUsable = 0ULL;
    for (uint32_t i = 0U; i < bootInfo->regionCount; ++i) {
        const auto& r = bootInfo->regions[i];
        if (r.kind == victorios::boot::MemoryKind::Usable && r.lengthBytes != 0ULL) {
            const uint64_t end = r.baseAddress + r.lengthBytes;
            if (end > highestUsable)
                highestUsable = end;
        }
    }
    const size_t discoveredFrames = static_cast<size_t>(highestUsable / victorios::mm::kFrameSize);
    const size_t neededBitmapBytes = (discoveredFrames + 7U) / 8U;
    victorios::types::Span<uint8_t> bitmapSpan(g_pmmBitmap, sizeof(g_pmmBitmap));
    uint64_t bitmapPhys = 0ULL;
    if (neededBitmapBytes > sizeof(g_pmmBitmap)) {
        bitmapPhys = findUsableMetadataRegion(bootInfo, neededBitmapBytes, 0ULL, 0ULL);
        if (bitmapPhys != 0ULL) {
            bitmapSpan = victorios::types::Span<uint8_t>(
                reinterpret_cast<uint8_t*>(bootInfo->hhdmOffset + bitmapPhys),
                neededBitmapBytes);
        }
    }

    victorios::mm::PhysicalAllocator pmm;
    if (!pmm.initialize(*bootInfo, bitmapSpan, bitmapPhys)) {
        g_console.writeString("[VICTORIOS] PMM: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

    // Size CoW reference counts to full discovered physical RAM (no 512 MiB ceiling).
    const size_t refCountSlots = pmm.totalFrames();
    victorios::types::Span<uint16_t> refCountSpan(
        g_pmmRefCounts, sizeof(g_pmmRefCounts) / sizeof(g_pmmRefCounts[0]));
    uint64_t refCountsPhys = 0ULL;
    if (refCountSlots > refCountSpan.size()) {
        const uint64_t refBytes = static_cast<uint64_t>(refCountSlots) * sizeof(uint16_t);
        refCountsPhys = findUsableMetadataRegion(bootInfo, refBytes, bitmapPhys,
            bitmapPhys != 0ULL ? neededBitmapBytes : 0ULL);
        if (refCountsPhys != 0ULL) {
            refCountSpan = victorios::types::Span<uint16_t>(
                reinterpret_cast<uint16_t*>(bootInfo->hhdmOffset + refCountsPhys),
                refCountSlots);
        }
    }
    if (!pmm.attachRefCounts(refCountSpan, refCountsPhys)) {
        g_console.writeString("[VICTORIOS] PMM: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

    enableCpuSecurityFeatures();
    seedKernelEntropy(bootInfo);
    {
        uint64_t guard = 0ULL;
        (void)kernelRandomBytes(reinterpret_cast<uint8_t*>(&guard), sizeof(guard));
        guard &= ~0xFFULL;
        if (guard != 0ULL)
            __stack_chk_guard = guard;
    }

    KernelPageBackend pageBackend {
        .allocator = victorios::types::NotNull<victorios::mm::PhysicalAllocator*>(pmm),
        .hhdmOffset = bootInfo->hhdmOffset,
    };
    g_kernelHhdmOffset = bootInfo->hhdmOffset;
    g_activePageBackend = &pageBackend;
    g_zeroPagePhys = pageBackend.allocateZeroedFrame();
    g_vdsoPagePhys = pageBackend.allocateZeroedFrame();
    publishVdsoClock(g_timerTicks);
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);

    g_kernelPml4Phys = bootInfo->pml4PhysicalBase;
    mapper.clearRootEntry(g_kernelPml4Phys, 0U);
    unmapKernelStackGuards(mapper);

    const size_t freeBeforeTest = pmm.freeFrames();
    {
        victorios::types::OwnedResource<uint64_t, KernelPmmFrameDeleter, 0ULL> testFrame(
            pmm.allocateFrame(), KernelPmmFrameDeleter { &pmm });
        if (!testFrame) {
            g_console.writeString("[VICTORIOS] PMM: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
    }
    if (pmm.freeFrames() != freeBeforeTest) {
        g_console.writeString("[VICTORIOS] PMM: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }
    g_console.writeString("[VICTORIOS] PMM: OK\n");

    KernelHeapProvider heapProvider {
        .mapper = victorios::types::NotNull<victorios::mm::PageTableMapper<KernelPageBackend>*>(mapper),
        .backend = victorios::types::NotNull<KernelPageBackend*>(pageBackend),
        .pml4Phys = g_kernelPml4Phys,
    };
    victorios::mm::KernelHeap<KernelHeapProvider> heap(heapProvider);
    if (!heap.initialize(victorios::mm::kKernelHeapBase, kMaxHeapPages)) {
        g_console.writeString("[VICTORIOS] Heap: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

    {
        auto heapWord = heap.createUnique<uint64_t>(0xCAFEBABE12345678ULL);
        if (!heapWord || *heapWord != 0xCAFEBABE12345678ULL) {
            g_console.writeString("[VICTORIOS] Heap: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
    }
    if (heap.usedBytes() != 0U) {
        g_console.writeString("[VICTORIOS] Heap: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }
    g_console.writeString("[VICTORIOS] Heap: OK\n");

    g_bootstrapThread.tid = 1ULL;
    g_bootstrapThread.kernelStackTop = g_bootstrapRsp0Stack.top();
    g_bootstrapThread.pml4Physical = g_kernelPml4Phys;

    g_tss.rsp0 = g_bootstrapThread.kernelStackTop;
    g_tss.ist1 = g_cpuIst1Stacks[0].top();
    g_tss.ist2 = g_cpuIst2Stacks[0].top();
    g_tss.ist3 = g_cpuIst3Stacks[0].top();
    g_tss.ist4 = g_cpuIst4Stacks[0].top();
    g_tss.iomapBase = sizeof(victorios::arch::Tss64);
    g_gdt.initialize(reinterpret_cast<uint64_t>(&g_tss));
    const auto gdtr = g_gdt.descriptor();
    loadGdtAndTss(&gdtr, victorios::arch::kSelectorTss);
    g_perCpu[0].cpuId = 0ULL;
    __atomic_store_n(&g_cpuActiveCr3[0], g_kernelPml4Phys, __ATOMIC_SEQ_CST);
    g_cpuActiveFsBaseValid[0] = false;
    __atomic_store_n(&g_cpuFpuOwner[0], nullptr, __ATOMIC_RELEASE);
    for (size_t p = 1U; p < kTrackedPcidCount; ++p)
        __atomic_store_n(&g_cpuPcidCr3[0][p], 0ULL, __ATOMIC_RELEASE);
    writeMsr(victorios::abi::kMsrGsBase, reinterpret_cast<uint64_t>(&g_perCpu[0]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);

    for (size_t i = 0U; i < victorios::arch::kIdtEntryCount; ++i) {
        uint8_t ist = 0U;
        if (i == victorios::arch::kVectorDoubleFault)
            ist = 1U;
        else if (i == victorios::arch::kVectorNmi)
            ist = 2U;
        else if (i == victorios::arch::kVectorMachineCheck)
            ist = 3U;
        else if (i == victorios::arch::kVectorDebug)
            ist = 4U;
        const uint8_t attr = (i == victorios::arch::kVectorBreakpoint)
            ? victorios::arch::kIdtAttrUserInterruptGate
            : victorios::arch::kIdtAttrInterruptGate;
        g_idt.setGate(static_cast<uint8_t>(i), isrStubTable[i],
            victorios::arch::kSelectorKernelCode, attr, ist);
    }
    const auto idtr = g_idt.descriptor();
    loadIdt(&idtr);

    asm volatile("int3");
    if (g_breakpointCount != 1ULL) {
        g_console.writeString("[VICTORIOS] IDT int3: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }
    g_console.writeString("[VICTORIOS] IDT int3: OK\n");

    victorios::hal::maskLegacyPic<victorios::hal::X86PortIo>();
    uint64_t apicMsr = readMsr(victorios::hal::kApicBaseMsr);
    if ((apicMsr & victorios::hal::kApicBaseEnableBit) == 0ULL) {
        apicMsr |= victorios::hal::kApicBaseEnableBit;
        writeMsr(victorios::hal::kApicBaseMsr, apicMsr);
    }
    const uint64_t lapicPhys = apicMsr & victorios::mm::kPageAddressMask;
    if (!mapper.mapPage4K(g_kernelPml4Phys, victorios::mm::kMmioRemapBase, lapicPhys,
            victorios::mm::kFlagWritable | victorios::mm::kFlagCacheDisable
                | victorios::mm::kFlagWriteThrough | victorios::mm::kFlagNoExecute)) {
        g_console.writeString("[VICTORIOS] LAPIC timer: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }
    asm volatile("invlpg (%0)" : : "r"(victorios::mm::kMmioRemapBase) : "memory");

    g_lapic = victorios::hal::LocalApic<victorios::hal::VolatileMmio>(
        static_cast<uintptr_t>(victorios::mm::kMmioRemapBase));
    g_lapic.initialize(victorios::arch::kVectorSpurious);
    g_lapic.startPeriodicTimer(victorios::arch::kVectorTimer, kInitialTimerCount);

    asm volatile("sti");
    while (g_timerTicks < kRequiredTimerTicks) {
        asm volatile("hlt");
    }
    asm volatile("cli");
    g_console.writeString("[VICTORIOS] LAPIC timer: OK\n");

    // Parse ACPI MADT and initialize the hardware IOAPIC controller.
    victorios::hal::MadtInfo madtInfo { };
    const bool madtParsed
        = victorios::hal::AcpiMadtParser<KernelPhysReader>::parse(bootInfo->acpiRsdpPhysical, madtInfo);
    const uint64_t ioApicPhys = (madtParsed && madtInfo.ioApicCount > 0U)
        ? madtInfo.ioApics[0].mmioAddress
        : victorios::hal::kIoApicDefaultPhys;
    const uint32_t ioApicGsiBase = (madtParsed && madtInfo.ioApicCount > 0U)
        ? madtInfo.ioApics[0].gsiBase
        : 0U;
    const uint64_t ioApicVirt = victorios::mm::kMmioRemapBase + victorios::mm::kPageSize4K;
    if (mapper.mapPage4K(g_kernelPml4Phys, ioApicVirt, ioApicPhys,
            victorios::mm::kFlagWritable | victorios::mm::kFlagCacheDisable
                | victorios::mm::kFlagWriteThrough | victorios::mm::kFlagNoExecute)) {
        asm volatile("invlpg (%0)" : : "r"(ioApicVirt) : "memory");
        if (g_ioApic.initialize(static_cast<uintptr_t>(ioApicVirt), ioApicGsiBase)
            && g_ioApic.entryCount() >= 16U) {
            g_ioApicReady = true;
            g_console.writeString("[VICTORIOS] IOAPIC: OK\n");
        }
    }

    const auto* ramdiskMod = bootInfo->findModule("ramdisk.tar");
    victorios::types::Span<const uint8_t> tarSpan { };
    if (ramdiskMod != nullptr) {
        tarSpan = victorios::types::Span<const uint8_t>(
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(ramdiskMod->virtualAddress)),
            static_cast<size_t>(ramdiskMod->sizeBytes));
    }
    victorios::fs::TarEntryView skipSelfTestsEntry { };
    const bool skipBootSelfTests = !tarSpan.empty()
        && victorios::fs::TarArchive::findEntry(tarSpan, "etc/skip_selftests", skipSelfTestsEntry);
    if (skipBootSelfTests)
        g_console.writeString("[VICTORIOS] Fast boot: skipping boot self-tests\n");

    bringUpSmpProcessors(mapper, pageBackend, madtInfo, !skipBootSelfTests);
    g_scheduler.setCpuCount(g_onlineCpuCount);

    // M3.2 Preemptive kernel thread verification.
    if (!skipBootSelfTests) {
        if (!g_scheduler.initialize(&g_bootstrapThread)) {
            g_console.writeString("[VICTORIOS] Preempt: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        g_workerAThread.tid = 2ULL;
        g_workerAThread.kernelStackTop = g_workerAStack.top();
        g_workerAThread.pml4Physical = g_kernelPml4Phys;
        g_workerAThread.savedRsp = victorios::sched::prepareKernelThreadStack(
            g_workerAThread.kernelStackTop,
            reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
            reinterpret_cast<uint64_t>(&workerThreadEntry),
            0ULL);

        g_workerBThread.tid = 3ULL;
        g_workerBThread.kernelStackTop = g_workerBStack.top();
        g_workerBThread.pml4Physical = g_kernelPml4Phys;
        g_workerBThread.savedRsp = victorios::sched::prepareKernelThreadStack(
            g_workerBThread.kernelStackTop,
            reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
            reinterpret_cast<uint64_t>(&workerThreadEntry),
            1ULL);

        if (!g_scheduler.addThread(&g_workerAThread) || !g_scheduler.addThread(&g_workerBThread)) {
            g_console.writeString("[VICTORIOS] Preempt: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        g_preemptEnabled = true;
        asm volatile("sti");
        while (g_workerACount < kRequiredWorkerIterations
            || g_workerBCount < kRequiredWorkerIterations
            || g_workerAThread.state != victorios::sched::ThreadState::Exited
            || g_workerBThread.state != victorios::sched::ThreadState::Exited) {
            asm volatile("hlt");
        }
        asm volatile("cli");
        g_preemptEnabled = false;
        g_console.writeString("[VICTORIOS] Preempt: OK\n");
    }

    // M3.3 & M3.4 Fast syscall MSR setup, SSE2, and optional Ring-3 smoke test.
    enableSse2();
    writeMsr(victorios::abi::kMsrEfer,
        readMsr(victorios::abi::kMsrEfer) | victorios::abi::kEferSceBit | victorios::abi::kEferNxeBit);
    writeMsr(victorios::abi::kMsrStar,
        victorios::abi::encodeStarMsr(victorios::arch::kSelectorKernelCode, victorios::arch::kSelectorKernelData));
    writeMsr(victorios::abi::kMsrLstar, reinterpret_cast<uint64_t>(&syscallEntry));
    writeMsr(victorios::abi::kMsrFmask, victorios::abi::kFmaskValue);

    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(pageBackend);
    if (!skipBootSelfTests) {
        const uint64_t userPml4 = userSpace.create(g_kernelPml4Phys);
        const size_t smokeBytes = static_cast<size_t>(userSmokeEnd - userSmokeStart);
        const victorios::types::Span<const uint8_t> smokeSpan(userSmokeStart, smokeBytes);
        if (userPml4 == 0ULL
            || !userSpace.mapUserCode(userPml4, victorios::mm::kUserCodeBase, smokeSpan)
            || !userSpace.mapUserStack(userPml4, victorios::mm::kUserStackTop, 2U)) {
            g_console.writeString("[VICTORIOS] Ring-3 exit: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        g_userThread.tid = 4ULL;
        g_userThread.isUser = true;
        g_userThread.pml4Physical = userPml4;
        g_userThread.userEntry = victorios::mm::kUserCodeBase;
        g_userThread.userStackTop = victorios::mm::kUserStackTop;
        g_userThread.kernelStackTop = g_userKernelStack.top();
        g_userThread.savedRsp = victorios::sched::prepareKernelThreadStack(
            g_userThread.kernelStackTop,
            reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
            reinterpret_cast<uint64_t>(&userThreadEntry),
            reinterpret_cast<uint64_t>(&g_userThread));

        if (!g_scheduler.initialize(&g_bootstrapThread) || !g_scheduler.addThread(&g_userThread)) {
            g_console.writeString("[VICTORIOS] Ring-3 exit: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        auto* next = g_scheduler.scheduleNext();
        if (next != &g_userThread) {
            g_console.writeString("[VICTORIOS] Ring-3 exit: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        switchToThread(&g_bootstrapThread, &g_userThread);

        if (!g_userExited || g_userExitCode != 0LL) {
            g_console.writeString("[VICTORIOS] Ring-3 exit: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
        g_console.writeString("[VICTORIOS] Ring-3 exit: OK\n");
        g_console.writeString("[VICTORIOS] M3 self-test PASS\n");
    }

    // Milestone 4: load init.elf + client.elf and optionally verify isolated capability IPC.
    const auto* initMod = bootInfo->findModule("init.elf");
    const auto* clientMod = bootInfo->findModule("client.elf");
    if (initMod == nullptr || (!skipBootSelfTests && clientMod == nullptr)) {
        g_console.writeString("[VICTORIOS] M4 modules: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

    if (!skipBootSelfTests) {
        const uint64_t initPml4 = userSpace.create(g_kernelPml4Phys);
        const uint64_t clientPml4 = userSpace.create(g_kernelPml4Phys);
        uint64_t initEntry = 0ULL;
        uint64_t clientEntry = 0ULL;
        const victorios::types::Span<const uint8_t> initSpan(
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(initMod->virtualAddress)),
            static_cast<size_t>(initMod->sizeBytes));
        const victorios::types::Span<const uint8_t> clientSpan(
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(clientMod->virtualAddress)),
            static_cast<size_t>(clientMod->sizeBytes));

        uint64_t initBias = 0ULL;
        uint64_t clientBias = 0ULL;
        victorios::mm::ElfLoadInfo initInfo { };
        victorios::mm::ElfLoadInfo clientInfo { };
        if (initPml4 == 0ULL || clientPml4 == 0ULL
            || !victorios::kernel::computeInitialImageLoadBias(initSpan, initBias)
            || !victorios::kernel::computeInitialImageLoadBias(clientSpan, clientBias)
            || !userSpace.loadElf64WithInfo(initPml4, initSpan, initInfo, initBias)
            || !userSpace.mapUserStack(initPml4, victorios::mm::kUserStackTop, 2U)
            || !userSpace.loadElf64WithInfo(clientPml4, clientSpan, clientInfo, clientBias)
            || !userSpace.mapUserStack(clientPml4, victorios::mm::kUserStackTop, 2U)) {
            g_console.writeString("[VICTORIOS] M4 ELF64: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
        initEntry = initInfo.entryAddress;
        clientEntry = clientInfo.entryAddress;

        uint64_t m4EpId = 0ULL;
        if (g_objectTable.createEndpoint(m4EpId) == nullptr) {
            g_console.writeString("[VICTORIOS] M4 ep: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        const victorios::ipc::Capability rootEpCap {
            .kind = victorios::ipc::CapabilityKind::Endpoint,
            .rights = victorios::ipc::CapabilityRights { victorios::ipc::kRightAll },
            .objectId = m4EpId,
            .badge = 0ULL,
        };
        if (!g_initCNode.insert(1U, rootEpCap)
            || !g_clientCNode.mint(1U, g_initCNode, 1U, victorios::ipc::kRightWrite, 0x10ULL)
            || !g_clientCNode.mint(2U, g_initCNode, 1U, victorios::ipc::kRightRead, 0x20ULL)) {
            g_console.writeString("[VICTORIOS] M4 caps: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        g_initThread.tid = 5ULL;
        g_initThread.isUser = true;
        g_initThread.isProtectedServer = true;
        g_initThread.pinToBsp = true;
        g_initThread.schedPolicy = victorios::sched::kSchedRr;
        g_initThread.schedPriority = victorios::sched::kSchedPriorityMax;
        g_initThread.pml4Physical = initPml4;
        g_initThread.userEntry = initEntry;
        g_initThread.userStackTop = victorios::mm::kUserStackTop - 8ULL;
        g_initThread.rootCNode = &g_initCNode;
        g_initThread.kernelStackTop = g_initKernelStack.top();
        g_initThread.savedRsp = victorios::sched::prepareKernelThreadStack(
            g_initThread.kernelStackTop,
            reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
            reinterpret_cast<uint64_t>(&userThreadEntry),
            reinterpret_cast<uint64_t>(&g_initThread));

        g_clientThread.tid = 6ULL;
        g_clientThread.isUser = true;
        g_clientThread.pml4Physical = clientPml4;
        g_clientThread.userEntry = clientEntry;
        g_clientThread.userStackTop = victorios::mm::kUserStackTop - 8ULL;
        g_clientThread.rootCNode = &g_clientCNode;
        g_clientThread.kernelStackTop = g_clientKernelStack.top();
        g_clientThread.savedRsp = victorios::sched::prepareKernelThreadStack(
            g_clientThread.kernelStackTop,
            reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
            reinterpret_cast<uint64_t>(&userThreadEntry),
            reinterpret_cast<uint64_t>(&g_clientThread));

        if (!g_scheduler.initialize(&g_bootstrapThread)
            || !g_scheduler.addThread(&g_initThread)
            || !g_scheduler.addThread(&g_clientThread)) {
            g_console.writeString("[VICTORIOS] M4 sched: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        auto* m4First = g_scheduler.scheduleNext();
        if (m4First == nullptr || m4First == &g_bootstrapThread) {
            g_console.writeString("[VICTORIOS] M4 sched: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
        switchToThread(&g_bootstrapThread, m4First);

        if (g_initThread.state != victorios::sched::ThreadState::Exited || g_initThread.exitCode != 0LL
            || g_clientThread.state != victorios::sched::ThreadState::Exited
            || g_clientThread.exitCode != 0LL) {
            g_console.writeString("[VICTORIOS] M4 self-test FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        g_console.writeString("[VICTORIOS] M4 self-test PASS\n");
    }

    // Seed kernel CLOCK_REALTIME from hardware CMOS Real-Time Clock (RTC).
    int64_t rtcEpoch = 0LL;
    if (victorios::hal::CmosRtc<victorios::hal::X86PortIo>::readEpochSeconds(rtcEpoch)) {
        setKernelRealtime(rtcEpoch, 0LL);
        g_console.writeString("[VICTORIOS] CMOS RTC: OK\n");
    }

    // Discover ACPI DMAR and prepare Intel VT-d DMA remapping tables before PCI bring-up.
    victorios::hal::DmarInfo dmarInfo { };
    victorios::hal::VtdDomainTable<KernelPageBackend> vtdTables(pageBackend);
    bool vtdReady = false;
    if (victorios::hal::AcpiDmarParser<KernelPhysReader>::parse(bootInfo->acpiRsdpPhysical, dmarInfo)
        && dmarInfo.unitCount > 0U) {
        const uint64_t iommuVirt = victorios::mm::kMmioRemapBase + (2ULL * victorios::mm::kPageSize4K);
        if (mapper.mapPage4K(g_kernelPml4Phys, iommuVirt, dmarInfo.units[0].registerBase,
                victorios::mm::kFlagWritable | victorios::mm::kFlagCacheDisable
                    | victorios::mm::kFlagWriteThrough | victorios::mm::kFlagNoExecute)) {
            asm volatile("invlpg (%0)" : : "r"(iommuVirt) : "memory");
            if (g_iommu.probe(static_cast<uintptr_t>(iommuVirt))
                && vtdTables.initialize(g_iommu.addressWidthCode())) {
                vtdReady = true;
            }
        }
    }

    // Probe PCI for Intel e1000 NIC and register MMIO + contiguous DMA capabilities.
    victorios::hal::PciDeviceLocation nicLoc { };
    if (victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::findDevice(
            victorios::hal::kE1000VendorId, victorios::hal::kE1000DeviceId, nicLoc)
        && nicLoc.bar0 != 0ULL) {
        victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::enableBusMasterAndMemory(
            nicLoc.bus, nicLoc.device, nicLoc.function);
        const uint64_t dmaPhys = pageBackend.allocator->allocateContiguousFrames(victorios::hal::kE1000DmaPages);
        if (dmaPhys != 0ULL) {
            const uint64_t dmaBytes = static_cast<uint64_t>(victorios::hal::kE1000DmaPages)
                * victorios::mm::kPageSize4K;
            memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
            if (g_objectTable.registerFrame(
                    nicLoc.bar0, victorios::hal::kE1000MmioSize, g_nicMmioFrameId, true)
                && g_objectTable.registerFrame(dmaPhys, dmaBytes, g_nicDmaFrameId, false)) {
                if (vtdReady) {
                    uint64_t nicSlpt = 0ULL;
                    if (!vtdTables.createDomain(1U, nicSlpt)
                        || !vtdTables.mapDmaRange(nicSlpt, dmaPhys, dmaPhys,
                            victorios::hal::kE1000DmaPages, true)
                        || !vtdTables.attachDevice(nicLoc.bus, nicLoc.device, nicLoc.function,
                            1U, nicSlpt)) {
                        vtdReady = false;
                    }
                }
                if (g_ioApicReady) {
                    const uint32_t pciPin
                        = nicLoc.irqPin > 0U ? static_cast<uint32_t>(nicLoc.irqPin - 1U) : 0U;
                    const uint32_t candGsi
                        = (nicLoc.irqLine > 0U && nicLoc.irqLine < victorios::arch::kMaxIoApicIrqs)
                        ? static_cast<uint32_t>(nicLoc.irqLine)
                        : (16U + ((static_cast<uint32_t>(nicLoc.device) + pciPin) & 3U));
                    if (candGsi >= g_ioApic.gsiBase()
                        && candGsi < g_ioApic.gsiBase() + g_ioApic.entryCount()
                        && candGsi < victorios::arch::kMaxIoApicIrqs) {
                        const uint8_t ioPin = static_cast<uint8_t>(candGsi - g_ioApic.gsiBase());
                        const uint8_t vec = static_cast<uint8_t>(victorios::arch::kVectorIrqBase + candGsi);
                        if (g_ioApic.routeIrq(ioPin, vec, static_cast<uint8_t>(g_lapic.readId()),
                                false, true, true)) {
                            g_nicIrqGsi = candGsi;
                        }
                    }
                }
                g_console.writeString("[VICTORIOS] PCI e1000: OK\n");
            } else {
                g_nicMmioFrameId = 0ULL;
                g_nicDmaFrameId = 0ULL;
            }
        }
    }

    // Probe PCI for AHCI SATA controller and register BAR5 MMIO + contiguous DMA capabilities.
    victorios::hal::PciDeviceLocation ahciLoc { };
    if (victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::findDeviceByClass(
            victorios::hal::kPciClassStorage, victorios::hal::kPciSubclassSata,
            victorios::hal::kPciProgIfAhci, ahciLoc)
        && ahciLoc.bar5 != 0ULL) {
        victorios::hal::PciConfigSpace<victorios::hal::X86PortIo>::enableBusMasterAndMemory(
            ahciLoc.bus, ahciLoc.device, ahciLoc.function);
        const uint64_t dmaPhys = pageBackend.allocator->allocateContiguousFrames(victorios::hal::kAhciDmaPages);
        if (dmaPhys != 0ULL) {
            const uint64_t dmaBytes = static_cast<uint64_t>(victorios::hal::kAhciDmaPages)
                * victorios::mm::kPageSize4K;
            memset(pageBackend.physToVirt(dmaPhys), 0, dmaBytes);
            if (g_objectTable.registerFrame(
                    ahciLoc.bar5, victorios::hal::kAhciMmioSize, g_blkMmioFrameId, true)
                && g_objectTable.registerFrame(dmaPhys, dmaBytes, g_blkDmaFrameId, false)) {
                if (vtdReady) {
                    uint64_t blkSlpt = 0ULL;
                    if (!vtdTables.createDomain(2U, blkSlpt)
                        || !vtdTables.mapDmaRange(blkSlpt, dmaPhys, dmaPhys,
                            victorios::hal::kAhciDmaPages, true)
                        || !vtdTables.attachDevice(ahciLoc.bus, ahciLoc.device, ahciLoc.function,
                            2U, blkSlpt)) {
                        vtdReady = false;
                    }
                }
                g_console.writeString("[VICTORIOS] PCI AHCI: OK\n");
            } else {
                g_blkMmioFrameId = 0ULL;
                g_blkDmaFrameId = 0ULL;
            }
        }
    }

    if (vtdReady) {
        g_iommuRootPhys = vtdTables.rootTablePhys();
        if (g_iommu.setRootTable(g_iommuRootPhys)
            && g_iommu.invalidateGlobal()
            && g_iommu.enableTranslation()
            && !g_iommu.hasPendingFault()) {
            g_iommuReady = true;
            g_console.writeString("[VICTORIOS] IOMMU VT-d: OK\n");
        }
    }

    // Milestone 5: launch drv.elf, blk.elf, vfs.elf, net.elf, posix.elf, and m5client.elf with shared MemoryFrames.
    const auto* drvMod = bootInfo->findModule("drv.elf");
    const auto* blkMod = bootInfo->findModule("blk.elf");
    const auto* vfsMod = bootInfo->findModule("vfs.elf");
    const auto* netMod = bootInfo->findModule("net.elf");
    const auto* posixMod = bootInfo->findModule("posix.elf");
    const auto* m5ClientMod = bootInfo->findModule("m5client.elf");

    uint64_t ramdiskFrameId = 0ULL;
    if (blkMod == nullptr || ramdiskMod == nullptr
        || !g_objectTable.registerFrame(
            ramdiskMod->physicalBase, ramdiskMod->sizeBytes, ramdiskFrameId)) {
        g_console.writeString("[VICTORIOS] M5 objects: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

    if (!skipBootSelfTests) {
        uint64_t drvEpId = 0ULL;
        uint64_t blkEpId = 0ULL;
        uint64_t vfsEpId = 0ULL;
        uint64_t netEpId = 0ULL;
        uint64_t posixEpId = 0ULL;
        uint64_t clientPosixFrameId = 0ULL;
        uint64_t posixVfsFrameId = 0ULL;
        uint64_t vfsDrvFrameId = 0ULL;
        uint64_t posixNetFrameId = 0ULL;
        uint64_t vfsBlkFrameId = 0ULL;

        const uint64_t clientPosixPhys = pageBackend.allocateZeroedIpcBuffer();
        const uint64_t posixVfsPhys = pageBackend.allocateZeroedIpcBuffer();
        const uint64_t vfsDrvPhys = pageBackend.allocateZeroedIpcBuffer();
        const uint64_t posixNetPhys = pageBackend.allocateZeroedIpcBuffer();
        const uint64_t vfsBlkPhys = pageBackend.allocateZeroedIpcBuffer();

        if (clientPosixPhys == 0ULL
            || posixVfsPhys == 0ULL || vfsDrvPhys == 0ULL || posixNetPhys == 0ULL
            || vfsBlkPhys == 0ULL
            || g_objectTable.createEndpoint(drvEpId) == nullptr
            || g_objectTable.createEndpoint(blkEpId) == nullptr
            || g_objectTable.createEndpoint(vfsEpId) == nullptr
            || g_objectTable.createEndpoint(netEpId) == nullptr
            || g_objectTable.createEndpoint(posixEpId) == nullptr
            || !g_objectTable.registerFrame(clientPosixPhys, sizeof(victorios::ipc::SharedIpcBuffer), clientPosixFrameId)
            || !g_objectTable.registerFrame(posixVfsPhys, sizeof(victorios::ipc::SharedIpcBuffer), posixVfsFrameId)
            || !g_objectTable.registerFrame(vfsDrvPhys, sizeof(victorios::ipc::SharedIpcBuffer), vfsDrvFrameId)
            || !g_objectTable.registerFrame(posixNetPhys, sizeof(victorios::ipc::SharedIpcBuffer), posixNetFrameId)
            || !g_objectTable.registerFrame(vfsBlkPhys, sizeof(victorios::ipc::SharedIpcBuffer), vfsBlkFrameId)) {
            g_console.writeString("[VICTORIOS] M5 objects: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        auto makeCap = [](victorios::ipc::CapabilityKind kind, uint32_t rights, uint64_t id, uint64_t badge) {
            return victorios::ipc::Capability {
                .kind = kind,
                .rights = victorios::ipc::CapabilityRights { rights },
                .objectId = id,
                .badge = badge,
            };
        };

        const uint32_t kRw = victorios::ipc::kRightRead | victorios::ipc::kRightWrite;
        bool capsOk
            // drv.elf: slot 1 drvEp(All), slot 2 vfsDrvFrame(RW), slot 3 ramdisk(R), slot 4 CMOS RTC IoPort(RW).
            = g_m5CNodes[0].insert(1U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, drvEpId, 0ULL))
            && g_m5CNodes[0].insert(2U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, vfsDrvFrameId, 0ULL))
            && g_m5CNodes[0].insert(3U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, victorios::ipc::kRightRead, ramdiskFrameId, 0ULL))
            && g_m5CNodes[0].insert(4U,
                makeCap(victorios::ipc::CapabilityKind::IoPort, kRw,
                    victorios::ipc::encodeIoPortRange(victorios::hal::kCmosIndexPort, 2U), 0ULL))
            // blk.elf: slot 1 blkEp(All), slot 2 vfsBlkFrame(RW), optional slot 3 MMIO(RW), slot 4 DMA(RW).
            && g_m5CNodes[1].insert(1U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, blkEpId, 0ULL))
            && g_m5CNodes[1].insert(2U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, vfsBlkFrameId, 0ULL))
            // vfs.elf: slot 1 vfsEp(All), slot 2 drvEp(W), slot 3 posixVfsFrame(RW), slot 4 vfsDrvFrame(RW),
            // slot 5 blkEp(W), slot 6 vfsBlkFrame(RW).
            && g_m5CNodes[2].insert(1U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, vfsEpId, 0ULL))
            && g_m5CNodes[2].insert(2U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, drvEpId, 0x02ULL))
            && g_m5CNodes[2].insert(3U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, posixVfsFrameId, 0ULL))
            && g_m5CNodes[2].insert(4U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, vfsDrvFrameId, 0ULL))
            && g_m5CNodes[2].insert(5U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, blkEpId, 0x05ULL))
            && g_m5CNodes[2].insert(6U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, vfsBlkFrameId, 0ULL))
            // net.elf: slot 1 netEp(All), slot 2 posixNetFrame(RW), optional slot 3 MMIO(RW), slot 4 DMA(RW).
            && g_m5CNodes[3].insert(1U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, netEpId, 0ULL))
            && g_m5CNodes[3].insert(2U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, posixNetFrameId, 0ULL))
            // posix.elf: slot 1 posixEp(All), slot 2 vfsEp(W), slot 3 clientPosixFrame(RW), slot 4 posixVfsFrame(RW),
            // slot 5 netEp(W), slot 6 posixNetFrame(RW).
            && g_m5CNodes[4].insert(1U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightAll, posixEpId, 0ULL))
            && g_m5CNodes[4].insert(2U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, vfsEpId, 0x03ULL))
            && g_m5CNodes[4].insert(3U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, clientPosixFrameId, 0ULL))
            && g_m5CNodes[4].insert(4U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, posixVfsFrameId, 0ULL))
            && g_m5CNodes[4].insert(5U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, netEpId, 0x04ULL))
            && g_m5CNodes[4].insert(6U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, posixNetFrameId, 0ULL))
            // m5client.elf: slot 1 posixEp(W), slot 2 clientPosixFrame(RW).
            && g_m5CNodes[5].insert(1U, makeCap(victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, posixEpId, 0x10ULL))
            && g_m5CNodes[5].insert(2U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, clientPosixFrameId, 0ULL));

        if (capsOk && g_blkMmioFrameId != 0ULL && g_blkDmaFrameId != 0ULL) {
            capsOk = g_m5CNodes[1].insert(3U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, g_blkMmioFrameId, 0ULL))
                && g_m5CNodes[1].insert(4U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, g_blkDmaFrameId, 0ULL));
        }

        if (capsOk && g_nicMmioFrameId != 0ULL && g_nicDmaFrameId != 0ULL) {
            capsOk = g_m5CNodes[3].insert(3U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, g_nicMmioFrameId, 0ULL))
                && g_m5CNodes[3].insert(4U, makeCap(victorios::ipc::CapabilityKind::MemoryFrame, kRw, g_nicDmaFrameId, 0ULL));
            if (capsOk && g_ioApicReady && g_nicIrqGsi < victorios::arch::kMaxIoApicIrqs) {
                capsOk = g_m5CNodes[3].insert(5U,
                    makeCap(victorios::ipc::CapabilityKind::Irq, kRw,
                        victorios::ipc::encodeIrqGsi(g_nicIrqGsi), 0ULL));
            }
        }

        if (!capsOk
            || !initUserModuleThread(g_m5Threads[0], 10ULL, userSpace, g_kernelPml4Phys, drvMod,
                &g_m5CNodes[0], g_m5KernelStacks[0].data(), g_m5KernelStacks[0].usableSize())
            || !initUserModuleThread(g_m5Threads[1], 11ULL, userSpace, g_kernelPml4Phys, blkMod,
                &g_m5CNodes[1], g_m5KernelStacks[1].data(), g_m5KernelStacks[1].usableSize())
            || !initUserModuleThread(g_m5Threads[2], 12ULL, userSpace, g_kernelPml4Phys, vfsMod,
                &g_m5CNodes[2], g_m5KernelStacks[2].data(), g_m5KernelStacks[2].usableSize())
            || !initUserModuleThread(g_m5Threads[3], 13ULL, userSpace, g_kernelPml4Phys, netMod,
                &g_m5CNodes[3], g_m5KernelStacks[3].data(), g_m5KernelStacks[3].usableSize())
            || !initUserModuleThread(g_m5Threads[4], 14ULL, userSpace, g_kernelPml4Phys, posixMod,
                &g_m5CNodes[4], g_m5KernelStacks[4].data(), g_m5KernelStacks[4].usableSize())
            || !initUserModuleThread(g_m5Threads[5], 15ULL, userSpace, g_kernelPml4Phys, m5ClientMod,
                &g_m5CNodes[5], g_m5KernelStacks[5].data(), g_m5KernelStacks[5].usableSize())) {
            g_console.writeString("[VICTORIOS] M5 load: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
        g_m5Threads[5].ipcFramePhys = clientPosixPhys;
        for (size_t s = 0U; s < 5U; ++s) {
            g_m5Threads[s].isProtectedServer = true;
            g_m5Threads[s].pinToBsp = true;
            g_m5Threads[s].schedPolicy = victorios::sched::kSchedRr;
            g_m5Threads[s].schedPriority = victorios::sched::kSchedPriorityMax;
        }
        for (size_t i = 0U; i < 6U; ++i) {
            g_m5Threads[i].signalTableIdx = allocateSignalTable();
            if (g_m5Threads[i].signalTableIdx < kMaxSignalTables
                && g_m5Threads[i].nextMmapAddr > g_processNextMmapAddr[g_m5Threads[i].signalTableIdx]) {
                g_processNextMmapAddr[g_m5Threads[i].signalTableIdx] = g_m5Threads[i].nextMmapAddr;
            }
        }

        if (!g_scheduler.initialize(&g_bootstrapThread)
            || !g_scheduler.addThread(&g_m5Threads[0])
            || !g_scheduler.addThread(&g_m5Threads[1])
            || !g_scheduler.addThread(&g_m5Threads[2])
            || !g_scheduler.addThread(&g_m5Threads[3])
            || !g_scheduler.addThread(&g_m5Threads[4])
            || !g_scheduler.addThread(&g_m5Threads[5])) {
            g_console.writeString("[VICTORIOS] M5 sched: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }

        auto* m5First = g_scheduler.scheduleNext();
        if (m5First == nullptr || m5First == &g_bootstrapThread) {
            g_console.writeString("[VICTORIOS] M5 sched: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
        switchToThread(&g_bootstrapThread, m5First);

        for (size_t i = 0U; i < 6U; ++i) {
            if (g_m5Threads[i].state != victorios::sched::ThreadState::Exited || g_m5Threads[i].exitCode != 0LL) {
                g_console.writeString("[VICTORIOS] M5 self-test FAIL\n");
                shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
            }
        }

        g_console.writeString("[VICTORIOS] M5 self-test PASS\n");
    }

    // Milestone 6: run optional native libc smoke test and sovereign /bin/sh from ramdisk.tar.
    for (size_t s = 0U; s < victorios::kernel::kMaxClientPoolSlots; ++s) {
        g_clientPoolFrames[s] = pageBackend.allocateZeroedIpcBuffer();
        if (g_clientPoolFrames[s] == 0ULL
            || !g_objectTable.registerFrame(
                g_clientPoolFrames[s], sizeof(victorios::ipc::SharedIpcBuffer), g_clientPoolFrameIds[s])) {
            g_console.writeString("[VICTORIOS] M6 pool: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
    }

    g_ramdiskTarSpan = tarSpan;
    if (!skipBootSelfTests) {
        victorios::fs::TarEntryView libcEntry { };
        if (victorios::fs::TarArchive::findEntry(tarSpan, "bin/hello_libc.elf", libcEntry)) {
            const victorios::types::StringView helloArgv[] = { "/bin/hello_libc.elf" };
            const victorios::types::StringView helloEnvp[] = { "PATH=/bin", "HOME=/" };
            if (!victorios::kernel::runM6Program(pageBackend, userSpace, drvMod, blkMod, vfsMod, netMod,
                    posixMod, initMod, ramdiskFrameId, libcEntry.data, helloArgv, helloEnvp)) {
                g_console.writeString("[VICTORIOS] libc smoke: FAIL\n");
                shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
            }
            if (g_cowForkCount > 0ULL && g_cowFaultCount > 0ULL)
                g_console.writeString("[VICTORIOS] CoW fork: OK\n");
        }
    }

    victorios::fs::TarEntryView interactiveEntry { };
    g_interactiveConsole = victorios::fs::TarArchive::findEntry(tarSpan, "etc/interactive", interactiveEntry);
    g_consoleLineLen = 0U;
    g_consoleLinePos = 0U;
    g_consoleLineReady = false;
    g_consoleRawMode = false;
    g_consoleRawCount = 0U;
    g_consoleRawPos = 0U;

    victorios::fs::TarEntryView xcuEntry { };
    if (victorios::fs::TarArchive::findEntry(tarSpan, "bin/xcu", xcuEntry)) {
        const victorios::types::StringView xcuArgv[] = { "/bin/sh", "/etc/init.sh" };
        const victorios::types::StringView xcuEnvp[] = { "PATH=/bin", "HOME=/", "TERM=vt100" };
        if (!victorios::kernel::runM6Program(pageBackend, userSpace, drvMod, blkMod, vfsMod, netMod,
                posixMod, initMod, ramdiskFrameId, xcuEntry.data, xcuArgv, xcuEnvp)) {
            g_console.writeString("[VICTORIOS] M6 self-test FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
        g_console.writeString("[VICTORIOS] M6 self-test PASS\n");
    }

    shutdownWithExitCode(victorios::hal::kQemuExitSuccessCode);
}
