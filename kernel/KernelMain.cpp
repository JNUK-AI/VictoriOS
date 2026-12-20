#include "victorios/abi/Syscall.hpp"
#include "victorios/arch/x86_64/Descriptors.hpp"
#include "victorios/boot/BootInfo.hpp"
#include "victorios/elf/UserStack.hpp"
#include "victorios/fs/TarArchive.hpp"
#include "victorios/hal/AcpiMadt.hpp"
#include "victorios/hal/AhciBlock.hpp"
#include "victorios/hal/CmosRtc.hpp"
#include "victorios/hal/E1000Nic.hpp"
#include "victorios/hal/IoApic.hpp"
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
#include "victorios/mm/UserSpace.hpp"
#include "victorios/mm/Zeroize.hpp"
#include "victorios/sched/Scheduler.hpp"
#include "victorios/sched/Thread.hpp"
#include "victorios/smp/SpinLock.hpp"
#include "victorios/smp/TlbShootdown.hpp"
#include "victorios/sys/Entropy.hpp"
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
extern "C" [[noreturn]] void enterUserspace(uint64_t userRip, uint64_t userRsp);

/// @brief Fast x86_64 syscall entry stub exported by Syscall.S.
extern "C" void syscallEntry();

/// @brief Restore saved child `SyscallFrame` and return 0 to Ring 3 via `sysretq`.
/// @param forkFrameAddr Kernel stack address holding the child `SyscallFrame`.
extern "C" [[noreturn]] void forkReturnSysret(uint64_t forkFrameAddr);

/// @brief Restore all Ring-3 registers via `iretq` when returning from a signal handler.
/// @param interruptFramePtr Kernel stack address holding the prepared `InterruptFrame`.
extern "C" [[noreturn]] void sigReturnIretq(uint64_t interruptFramePtr);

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

/// @brief Maximum 4 KiB pages reserved for the kernel heap window.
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

/// @brief Global interrupt-safe lock protecting `PhysicalAllocator` mutations.
inline victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L6_PhysicalAllocator, X86IrqPolicy>
    g_pmmLock;

/// @brief Page-frame backend for PageTableMapper backed by PhysicalAllocator and Higher-Half Direct Map (HHDM).
struct KernelPageBackend {
    /// @brief Active PhysicalAllocator instance.
    /// @brief Target physical memory allocator instance (guaranteed non-null).
    victorios::types::NotNull<victorios::mm::PhysicalAllocator*> allocator;
    /// @brief Virtual base offset of the Higher-Half Direct Map.
    uint64_t hhdmOffset { 0ULL };

    /// @brief Allocate and zero one 4 KiB physical frame.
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

    /// @brief Return one 4 KiB physical frame to the PhysicalAllocator.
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
    /// @param phys 4 KiB-aligned physical frame address.
    /// @return True when reference counting increments cleanly.
    bool retainFrame(uint64_t phys) noexcept
    {
        victorios::smp::ScopedLockGuard guard(g_pmmLock);
        return allocator->retainFrame(phys);
    }

    /// @brief Query the active reference count of a physical 4 KiB frame.
    /// @param phys 4 KiB-aligned physical frame address.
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
    /// @brief Convert a lower-4 GiB physical address to a read-only `HHDM` pointer.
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
    /// @param phys 4 KiB-aligned physical frame address.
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
    /// @param virtualAddress 4 KiB-aligned heap virtual page address.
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

/// @brief Static 64 KiB physical frame bitmap covering up to 2 GiB of physical memory.
alignas(16) inline uint8_t g_pmmBitmap[65536] { };

/// @brief Static 16-bit per-frame reference counts for up to 512 MiB of shared `CoW` memory.
alignas(16) inline uint16_t g_pmmRefCounts[131072] { };

/// @brief Dedicated 16 KiB Interrupt Stack Table (IST1) stack for double-fault isolation.
alignas(16) inline uint8_t g_doubleFaultStack[16384] { };

/// @brief Dedicated 16 KiB Ring-0 kernel stack for bootstrap thread exception entry.
alignas(16) inline uint8_t g_bootstrapRsp0Stack[16384] { };

/// @brief Dedicated 16 KiB kernel stack for preemptive worker thread A.
alignas(16) inline uint8_t g_workerAStack[16384] { };

/// @brief Dedicated 16 KiB kernel stack for preemptive worker thread B.
alignas(16) inline uint8_t g_workerBStack[16384] { };

/// @brief Dedicated 16 KiB Ring-0 kernel stack for the Ring-3 smoke test thread.
alignas(16) inline uint8_t g_userKernelStack[16384] { };

/// @brief Dedicated 16 KiB Ring-0 kernel stack for the Ring-3 init server thread.
alignas(16) inline uint8_t g_initKernelStack[16384] { };

/// @brief Dedicated 16 KiB Ring-0 kernel stack for the Ring-3 client thread.
alignas(16) inline uint8_t g_clientKernelStack[16384] { };

/// @brief Dedicated 16 KiB Ring-0 kernel stacks for the six Milestone 5 (M5) Ring-3 threads.
alignas(16) inline uint8_t g_m5KernelStacks[6][16384] { };

/// @brief Maximum pooled Ring-3 shared client buffer slots for forked POSIX processes.
inline constexpr size_t kMaxClientPoolSlots = 128U;

/// @brief Maximum concurrently allocated Ring-3 forked child threads.
inline constexpr size_t kMaxForkThreads = 128U;

/// @brief Maximum page count accepted by `VmMapShared` frame arrays (1 MiB).
inline constexpr uint64_t kMaxSharedMapPages = 256ULL;

/// @brief Maximum dynamic Ring-3 child threads creatable via SyscallNumber::ProcSpawn.
inline constexpr size_t kMaxSpawnedUserThreads = 192U;

/// @brief Maximum per-process signal tables tracked by the microkernel.
inline constexpr size_t kMaxSignalTables = 144U;

/// @brief Maximum queued user address spaces awaiting deferred frame reclamation.
inline constexpr size_t kMaxPendingDestroyPml4s = 32U;

/// @brief Maximum demand-paged Ring-3 stack growth window below kUserStackTop (2 MiB).
inline constexpr uint64_t kMaxUserStackBytes = 2ULL * 1024ULL * 1024ULL;

/// @brief Dedicated 16 KiB Ring-0 kernel stacks for dynamic ProcSpawn threads.
alignas(16) inline uint8_t g_spawnedKernelStacks[kMaxSpawnedUserThreads][16384] { };

/// @brief Allocation flags tracking active slots inside g_spawnedThreads.
inline bool g_spawnedSlotUsed[kMaxSpawnedUserThreads] { };

/// @brief Pool of per-process POSIX signal action and timer tables.
inline victorios::sys::ProcessSignalTable g_signalTables[kMaxSignalTables] { };

/// @brief Per-process monotonic `VmMap` allocation cursors indexed by `signalTableIdx`.
inline uint64_t g_processNextMmapAddr[kMaxSignalTables] { };

/// @brief Per-process `RLIMIT_AS` value in bytes (`kRlimInfinity` when unlimited).
inline uint64_t g_processRlimitAs[kMaxSignalTables] { };

/// @brief Per-process bytes currently mapped through `VmMap`/`VmMapShared`.
inline uint64_t g_processMappedBytes[kMaxSignalTables] { };

/// @brief Per-process `RLIMIT_MEMLOCK` value in bytes (`kRlimInfinity` when unlimited).
inline uint64_t g_processRlimitMemlock[kMaxSignalTables] { };

/// @brief Per-process `MCL_FUTURE` flag: new mappings must fit `RLIMIT_MEMLOCK` or fail with `EAGAIN`.
inline bool g_processMlockFuture[kMaxSignalTables] { };

/// @brief Allocation flags tracking active entries in g_signalTables.
inline bool g_signalTableUsed[kMaxSignalTables] { };

/// @brief Read-only view of the preloaded `ramdisk.tar` boot module for fast kernel `execve`.
inline victorios::types::Span<const uint8_t> g_ramdiskTarSpan { };

/// @brief Deferred user PML4 physical addresses queued for reclamation after CR3 switch.
inline uint64_t g_pendingDestroyPml4s[kMaxPendingDestroyPml4s] { };

/// @brief Dedicated 16 KiB Ring-0 kernel stacks for forked Ring-3 child threads.
alignas(16) inline uint8_t g_forkKernelStacks[kMaxForkThreads][16384] { };

/// @brief Root capability tables assigned to forked Ring-3 child threads.
inline victorios::ipc::CNode g_forkCNodes[kMaxForkThreads] { };

/// @brief Pool of Thread Control Blocks for Ring-3 threads created via ForkProcess.
inline victorios::sched::ThreadControlBlock g_forkThreads[kMaxForkThreads] { };

/// @brief Allocation flags tracking active slots inside g_forkThreads.
inline bool g_forkSlotUsed[kMaxForkThreads] { };

/// @brief Physical addresses of shared client-to-POSIX 4 KiB Inter-Process Communication (`IPC`) buffers.
inline uint64_t g_clientPoolFrames[kMaxClientPoolSlots] { };

/// @brief Registered ObjectTable frame identifiers matching g_clientPoolFrames.
inline uint64_t g_clientPoolFrameIds[kMaxClientPoolSlots] { };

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

/// @brief Per-CPU Task State Segments (`TSS`) loaded during boot and `AP` bring-up.
alignas(16) inline victorios::arch::Tss64 g_cpuTss[victorios::smp::kMaxSmpCpus] { };

/// @brief Per-CPU Global Descriptor Tables (`GDT`) loaded during boot and `AP` bring-up.
alignas(16) inline victorios::arch::GdtTable g_cpuGdt[victorios::smp::kMaxSmpCpus] { };

/// @brief Kernel 256-entry Interrupt Descriptor Table (IDT) loaded during boot.
alignas(16) inline victorios::arch::IdtTable g_idt { };

/// @brief Per-CPU `GS` scratch structures referenced by Swap GS Base (`SWAPGS`).
alignas(16) inline victorios::abi::PerCpuData g_perCpu[victorios::smp::kMaxSmpCpus] { };

/// @brief Dedicated per-CPU Interrupt Stack Table 1 stacks for double-fault (`#DF`) isolation.
alignas(16) inline uint8_t g_cpuIst1Stacks[victorios::smp::kMaxSmpCpus][4096] { };

/// @brief Dedicated per-CPU Interrupt Stack Table 2 stacks for Non-Maskable Interrupt (`#NMI`).
alignas(16) inline uint8_t g_cpuIst2Stacks[victorios::smp::kMaxSmpCpus][4096] { };

/// @brief Dedicated per-CPU Interrupt Stack Table 3 stacks for Machine Check (`#MC`) isolation.
alignas(16) inline uint8_t g_cpuIst3Stacks[victorios::smp::kMaxSmpCpus][4096] { };

/// @brief Dedicated 16 KiB Ring-0 kernel stacks for Application Processor (`AP`) idle loops.
alignas(16) inline uint8_t g_apKernelStacks[victorios::smp::kMaxSmpCpus][16384] { };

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

/// @brief Global kernel entropy pool backing `SyscallNumber::GetEntropy`.
inline victorios::sys::EntropyPool g_entropyPool { };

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

/// @brief True once `g_ioApic` has mapped and initialized hardware redirection pins.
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

/// @brief Update the kernel `CLOCK_REALTIME` offset relative to current monotonic ticks.
/// @param targetSec Non-negative Coordinated Universal Time (`UTC`) seconds.
/// @param targetNsec Nanoseconds within the second (`0..999999999`).
inline void setKernelRealtime(int64_t targetSec, int64_t targetNsec) noexcept
{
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

/// @brief Load CR3 when the target PML4 differs from the currently active page table root.
/// @param targetPml4 Physical base address of the target PML4 table.
inline void switchAddressSpaceIfNeeded(uint64_t targetPml4) noexcept
{
    if (targetPml4 == 0ULL)
        return;
    uint64_t activeCr3 = 0ULL;
    asm volatile("mov %%cr3, %0" : "=r"(activeCr3));
    if (activeCr3 != targetPml4)
        asm volatile("mov %0, %%cr3" : : "r"(targetPml4) : "memory");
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

/// @brief Query the logical CPU identifier for the executing core via `LAPIC` ID.
/// @return Logical CPU index in `[0, kMaxSmpCpus)`.
inline uint32_t currentCpuId() noexcept
{
    if (__atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE) <= 1U)
        return 0U;
    const uint8_t lapicId = static_cast<uint8_t>(g_lapic.readId() & 0xFFU);
    const uint8_t cpuId = g_lapicToCpuId[lapicId];
    return cpuId < victorios::smp::kMaxSmpCpus ? static_cast<uint32_t>(cpuId) : 0U;
}

/// @brief Enable `CR0.WP`, `EFER.NXE`, and `CR4.SMEP` when supported by the CPU.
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
    if (maxLeaf >= 7U) {
        uint32_t eax7 = 7U;
        uint32_t ebx7 = 0U;
        uint32_t ecx7 = 0U;
        uint32_t edx7 = 0U;
        asm volatile("cpuid" : "+a"(eax7), "=b"(ebx7), "+c"(ecx7), "=d"(edx7));
        if ((ebx7 & (1U << 7U)) != 0U) {
            uint64_t cr4 = 0ULL;
            asm volatile("mov %%cr4, %0" : "=r"(cr4));
            cr4 |= (1ULL << 20U); // CR4.SMEP
            asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
        }
    }
}

/// @brief Invalidate one page (or full `CR3` when zero) locally and across online `AP` cores.
/// @param virtualAddress Canonical virtual page address, or zero for a full `TLB` flush.
inline void broadcastTlbShootdown(uint64_t virtualAddress) noexcept
{
    if (virtualAddress == 0ULL) {
        uint64_t cr3 = 0ULL;
        asm volatile("mov %%cr3, %0" : "=r"(cr3));
        asm volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
    } else {
        asm volatile("invlpg (%0)" : : "r"(virtualAddress) : "memory");
    }

    const uint32_t online = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
    if (online <= 1U)
        return;

    const uint32_t selfCpu = currentCpuId();
    uint32_t onlineMask = 0U;
    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if (__atomic_load_n(&g_cpuOnline[cpu], __ATOMIC_ACQUIRE) != 0U)
            onlineMask |= (1U << cpu);
    }
    const uint32_t targetMask = onlineMask & ~(1U << selfCpu);
    if (targetMask == 0U)
        return;

    const uint64_t alignedVa = virtualAddress & ~(victorios::mm::kPageSize4K - 1ULL);
    if (!g_tlbShootdown.begin(selfCpu, onlineMask, g_kernelPml4Phys, alignedVa, 1ULL))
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
    g_tlbShootdown.finish();
}

/// @brief Wait approximately `iterations` pause cycles for `AP` startup delays.
/// @param iterations Bounded pause loop count.
inline void spinDelay(uint64_t iterations) noexcept
{
    for (uint64_t i = 0ULL; i < iterations; ++i)
        asm volatile("pause");
}

/// @brief Enable `x87`, `SSE2`, and optional `XSAVE`/`AVX` instructions in `CR0` and `CR4` for Ring-3 user code.
inline void enableSse2() noexcept
{
    uint64_t cr0 = 0ULL;
    asm volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~(1ULL << 2U);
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
    const bool hasAvx = (ecx & (1U << 28U)) != 0U;
    if (hasXsave)
        cr4 |= (1ULL << 18U);
    asm volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");

    if (hasXsave) {
        uint32_t xcrLow = 0U;
        uint32_t xcrHigh = 0U;
        asm volatile("xgetbv" : "=a"(xcrLow), "=d"(xcrHigh) : "c"(0U));
        xcrLow |= 0x3U;
        if (hasAvx)
            xcrLow |= 0x4U;
        asm volatile("xsetbv" : : "a"(xcrLow), "d"(xcrHigh), "c"(0U) : "memory");
    }

    uint32_t mxcsr = 0x1F80U;
    asm volatile("fninit; ldmxcsr %0" : : "m"(mxcsr));
}

/// @brief Switch TSS rsp0, per-CPU stack, CR3, GS/FS base, `FPU` state, and CPU context.
/// @param prev Outgoing thread receiving the saved stack pointer.
/// @param next Incoming thread selected by the scheduler.
inline void switchToThread(victorios::sched::ThreadControlBlock* prev,
    victorios::sched::ThreadControlBlock* next) noexcept
{
    if (prev == nullptr || next == nullptr || next == prev)
        return;
    if (prev->isUser) {
        asm volatile("fxsave %0" : "=m"(prev->fxState));
        prev->hasFxState = true;
    }
    if (next->kernelStackTop != 0ULL) {
        const uint32_t cpuId = currentCpuId();
        g_cpuTss[cpuId].rsp0 = next->kernelStackTop;
        g_perCpu[cpuId].kernelRsp = next->kernelStackTop;
    }
    switchAddressSpaceIfNeeded(next->pml4Physical);
    if (next->isUser) {
        const uint32_t cpuId = currentCpuId();
        writeMsr(victorios::abi::kMsrGsBase, 0ULL);
        writeMsr(victorios::abi::kMsrKernelGsBase, reinterpret_cast<uint64_t>(&g_perCpu[cpuId]));
        writeMsr(victorios::abi::kMsrFsBase, next->fsBase);
        if (next->hasFxState) {
            asm volatile("fxrstor %0" : : "m"(next->fxState));
        } else {
            victorios::mm::zeroizeFxState(next->fxState);
            asm volatile("fxrstor %0" : : "m"(next->fxState));
        }
    }
    switchContext(&prev->savedRsp, next->savedRsp);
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
    writeMsr(victorios::abi::kMsrGsBase, reinterpret_cast<uint64_t>(&g_perCpu[currentCpuId()]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);
    writeMsr(victorios::abi::kMsrFsBase, thread->fsBase);
    if (thread->hasFxState) {
        asm volatile("fxrstor %0" : : "m"(thread->fxState));
    } else {
        uint32_t mxcsr = 0x1F80U;
        asm volatile("fninit; ldmxcsr %0" : : "m"(mxcsr));
    }
    forkReturnSysret(thread->forkFrameAddr);
}

/// @brief Preemptive worker thread routine counting kRequiredWorkerIterations yields.
/// @param workerId Worker identifier (0 for thread A, 1 for thread B).
/// @return Zero exit status on completion.
inline int64_t workerThreadEntry(uint64_t workerId) noexcept
{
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
    writeMsr(victorios::abi::kMsrGsBase, 0ULL);
    writeMsr(victorios::abi::kMsrKernelGsBase, reinterpret_cast<uint64_t>(&g_perCpu[currentCpuId()]));
    enterUserspace(thread->userEntry, thread->userStackTop);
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
    auto* next = g_scheduler.scheduleNext(voluntaryYield);
    if (next != nullptr && next != cur) {
        switchToThread(cur, next);
        writeMsr(victorios::abi::kMsrGsBase, reinterpret_cast<uint64_t>(&g_perCpu));
        writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);
    }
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

/// @brief Prepare a ThreadControlBlock for an ELF64 module loaded into a fresh Ring-3 space.
/// @param thread Target ThreadControlBlock to initialize.
/// @param tid Unique non-zero thread identifier.
/// @param userSpace Address space helper wrapping KernelPageBackend.
/// @param kernelPml4 Physical base of the higher-half kernel PML4 table.
/// @param mod BootModule describing the ELF64 binary in physical/HHDM memory.
/// @param cnode Root capability node owned by this thread.
/// @param kernelStack Pointer to 16 KiB Ring-0 stack storage.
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
    uint64_t entryAddr = 0ULL;
    const victorios::types::Span<const uint8_t> elfSpan(
        reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(mod->virtualAddress)),
        static_cast<size_t>(mod->sizeBytes));
    if (userPml4 == 0ULL
        || !userSpace.loadElf64(userPml4, elfSpan, entryAddr)
        || !userSpace.mapUserStack(userPml4, victorios::mm::kUserStackTop, 8U))
        return false;

    thread = victorios::sched::ThreadControlBlock { };
    thread.tid = tid;
    thread.tgid = tid;
    thread.isUser = true;
    thread.pml4Physical = userPml4;
    thread.userEntry = entryAddr;
    thread.userStackTop = victorios::mm::kUserStackTop - 8ULL;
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

/// @brief Release any dynamic g_forkSlotUsed entry matching tid once reaped by a parent.
/// @param tid Exited child thread identifier.
inline void releaseForkSlotByTid(uint64_t tid) noexcept
{
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        if (g_forkSlotUsed[i] && g_forkThreads[i].tid == tid) {
            g_forkSlotUsed[i] = false;
            return;
        }
    }
}

/// @brief Allocate an unused per-process signal table slot in `g_signalTables`.
/// @return Slot index in `[0, kMaxSignalTables)`, or `0` as fallback when exhausted.
inline uint32_t allocateSignalTable() noexcept
{
    for (uint32_t i = 0U; i < static_cast<uint32_t>(kMaxSignalTables); ++i) {
        if (!g_signalTableUsed[i]) {
            g_signalTableUsed[i] = true;
            g_signalTables[i].resetAll();
            g_processNextMmapAddr[i] = victorios::mm::kUserMmapBase;
            // Match the default RLIMIT_AS reported by the posix server.
            g_processRlimitAs[i] = victorios::abi::kDefaultRlimitAs;
            g_processMappedBytes[i] = 0ULL;
            g_processRlimitMemlock[i] = ~0ULL /* kRlimInfinity */;
            g_processMlockFuture[i] = false;
            return i;
        }
    }
    return 0U;
}

/// @brief Queue a user root PML4 physical address for deferred frame reclamation.
/// @param pml4 Physical address of the exited user PML4 table.
inline void enqueueDestroyPml4(uint64_t pml4) noexcept
{
    if (pml4 == 0ULL || pml4 == g_kernelPml4Phys)
        return;
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        if (g_pendingDestroyPml4s[i] == pml4)
            return;
    }
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        if (g_pendingDestroyPml4s[i] == 0ULL) {
            g_pendingDestroyPml4s[i] = pml4;
            return;
        }
    }
}

/// @brief Reclaim finished worker slots, unused signal tables, and queued user address spaces.
inline void reclaimPendingAddressSpaces() noexcept
{
    auto* cur = g_scheduler.currentThread();
    for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
        if (g_spawnedSlotUsed[i] && &g_spawnedThreads[i] != cur
            && g_spawnedThreads[i].state == victorios::sched::ThreadState::Exited) {
            (void)g_scheduler.removeExitedThread(g_spawnedThreads[i].tid);
            g_spawnedSlotUsed[i] = false;
        }
    }
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        if (g_forkSlotUsed[i] && &g_forkThreads[i] != cur
            && g_forkThreads[i].state == victorios::sched::ThreadState::Exited) {
            auto* parent = g_scheduler.findThread(g_forkThreads[i].parentTid);
            if (parent == nullptr || parent->state == victorios::sched::ThreadState::Exited) {
                (void)g_scheduler.removeExitedThread(g_forkThreads[i].tid);
                g_forkSlotUsed[i] = false;
            }
        }
    }

    if (g_activePageBackend == nullptr)
        return;

    uint64_t activeCr3 = 0ULL;
    asm volatile("mov %%cr3, %0" : "=r"(activeCr3));
    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);

    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i) {
        const uint64_t pml4 = g_pendingDestroyPml4s[i];
        if (pml4 == 0ULL || pml4 == activeCr3)
            continue;
        bool inUse = false;
        const size_t count = g_scheduler.threadCount();
        for (size_t t = 0U; t < count; ++t) {
            auto* thr = g_scheduler.threadAt(t);
            if (thr != nullptr && thr->state != victorios::sched::ThreadState::Unused
                && thr->state != victorios::sched::ThreadState::Exited && thr->pml4Physical == pml4) {
                inUse = true;
                break;
            }
        }
        if (inUse)
            continue;
        for (size_t t = 0U; t < count; ++t) {
            auto* thr = g_scheduler.threadAt(t);
            if (thr != nullptr && thr->pml4Physical == pml4)
                thr->pml4Physical = 0ULL;
        }
        (void)userSpace.destroyUserSpace(pml4);
        g_pendingDestroyPml4s[i] = 0ULL;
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
                    asm volatile("invlpg (%0)" : : "r"(v) : "memory");
                    g_cowFaultCount = g_cowFaultCount + 1ULL;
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
    auto* parent = g_scheduler.findThread(cur->parentTid);
    if (parent == nullptr || !parent->isUser || parent->state == victorios::sched::ThreadState::Exited
        || parent->signalTableIdx >= kMaxSignalTables)
        return;
    auto& parentTbl = g_signalTables[parent->signalTableIdx];
    if ((cldCode == 5 || cldCode == 6)
        && (parentTbl.getAction(victorios::sys::kSigNumChld).flags & victorios::sys::kSigFlagNoCldStop) != 0U)
        return;
    victorios::sys::PendingSigInfo chld { };
    chld.sig = victorios::sys::kSigNumChld;
    chld.code = cldCode;
    chld.pid = static_cast<int32_t>(cur->tgid != 0ULL ? cur->tgid : cur->tid);
    (void)parentTbl.enqueueSignal(chld);
    wakeThreadsForSignal(parent->signalTableIdx, victorios::sys::kSigNumChld);
}

/// @brief Wake blocked threads in a signal table when an unblocked or awaited signal arrives.
/// @param signalTableIdx Target process signal table index.
/// @param sig Delivered POSIX signal number in `[1, 64]`.
inline void wakeThreadsForSignal(uint32_t signalTableIdx, int32_t sig) noexcept
{
    const uint64_t bit = victorios::sys::signalBit(sig);
    if (bit == 0ULL)
        return;
    // SIGCONT resumes every thread of the process stopped by a stop signal
    // and discards any pending stop signals for that process.
    if (sig == victorios::sys::kSigNumCont) {
        const uint64_t stopBits = victorios::sys::signalBit(victorios::sys::kSigNumStop)
            | victorios::sys::signalBit(victorios::sys::kSigNumTstp)
            | victorios::sys::signalBit(victorios::sys::kSigNumTtin)
            | victorios::sys::signalBit(victorios::sys::kSigNumTtou);
        victorios::sched::ThreadControlBlock* resumedLeader = nullptr;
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
        if (resumedLeader != nullptr)
            notifyParentSigchld(resumedLeader, 6);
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
            return;
        }
        if ((t->sigMask & bit) == 0ULL || sig == victorios::sys::kSigNumKill) {
            if (t->inSigSuspend || t->futexKey != 0ULL || t->waitingIrq) {
                t->wakeInterrupted = true;
                t->futexKey = 0ULL;
                t->waitingIrq = false;
                t->sleepDeadlineTick = 0ULL;
                (void)g_scheduler.wakeThread(t->tid);
            }
        }
    }
}

/// @brief Stop all threads sharing `cur->tgid`, signal parent `SIGCHLD`, and enqueue address space reclamation.
/// @param cur Active thread triggering process termination.
/// @param exitCode Signed exit status recorded on every thread in the group.
inline void terminateThreadGroup(victorios::sched::ThreadControlBlock* cur, int64_t exitCode) noexcept
{
    if (cur == nullptr)
        return;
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
        }
    }
    if (cur->parentTid != victorios::sched::kInvalidTid) {
        auto* parent = g_scheduler.findThread(cur->parentTid);
        if (parent != nullptr && parent->isUser && parent->state != victorios::sched::ThreadState::Exited
            && parent->signalTableIdx < kMaxSignalTables) {
            victorios::sys::PendingSigInfo chld { };
            chld.sig = victorios::sys::kSigNumChld;
            chld.code = 1;
            chld.pid = static_cast<int32_t>(leaderTid);
            (void)g_signalTables[parent->signalTableIdx].enqueueSignal(chld);
            wakeThreadsForSignal(parent->signalTableIdx, victorios::sys::kSigNumChld);
        }
    }
    enqueueDestroyPml4(pml4);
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

    auto* uf = reinterpret_cast<UserSignalFrame*>(static_cast<uintptr_t>(frameAddr));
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

    cur->inSigSuspend = false;
    cur->sigMask = (cur->sigMask | act.mask)
        & ~(signalBit(kSigNumKill) | signalBit(kSigNumStop));
    if ((act.flags & kSigFlagNoDefer) == 0U)
        cur->sigMask |= signalBit(info.sig);
    if ((act.flags & kSigFlagResetHand) != 0U && cur->signalTableIdx < kMaxSignalTables) {
        KernelSigAction resetAct { };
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

    ProcessSignalTable& tbl = g_signalTables[cur->signalTableIdx];
    const uint64_t allowed = ~cur->sigMask;
    PendingSigInfo info { };
    while (tbl.popDeliverable(cur->sigPending, allowed, info, cur->tid)) {
        const KernelSigAction act = tbl.getAction(info.sig);
        if (act.handler == kSigActionIgnore)
            continue;
        if (act.handler == kSigActionDefault) {
            if (ProcessSignalTable::defaultStops(info.sig)) {
                // Stop the thread until a SIGCONT clears the flag.
                cur->stoppedBySignal = true;
                notifyParentSigchld(cur, 5);
                (void)g_scheduler.blockCurrent();
                switchAfterIpcBlock(cur);
                return;
            }
            if (info.sig == kSigNumCont) {
                const size_t n = g_scheduler.threadCount();
                for (size_t i = 0U; i < n; ++i) {
                    auto* t = g_scheduler.threadAt(i);
                    if (t != nullptr && t->signalTableIdx == cur->signalTableIdx && t->stoppedBySignal) {
                        t->stoppedBySignal = false;
                        if (t->state == victorios::sched::ThreadState::Blocked)
                            (void)g_scheduler.wakeThread(t->tid);
                    }
                }
                continue;
            }
            if (!ProcessSignalTable::defaultTerminates(info.sig))
                continue;
            asm volatile("cli");
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(info.sig));
            auto* next = g_scheduler.scheduleNext();
            if (next == &g_bootstrapThread) {
                writeMsr(victorios::abi::kMsrGsBase, 0ULL);
                writeMsr(victorios::abi::kMsrKernelGsBase, reinterpret_cast<uint64_t>(&g_perCpu));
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
            asm volatile("cli");
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(kSigNumSegv));
            auto* next = g_scheduler.scheduleNext();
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

    ProcessSignalTable& tbl = g_signalTables[cur->signalTableIdx];
    PendingSigInfo info { };
    while (tbl.popDeliverable(cur->sigPending, ~cur->sigMask, info, cur->tid)) {
        const KernelSigAction act = tbl.getAction(info.sig);
        if (act.handler == kSigActionIgnore)
            continue;
        if (act.handler == kSigActionDefault) {
            if (ProcessSignalTable::defaultStops(info.sig)) {
                // Stop the thread until a SIGCONT clears the flag.
                cur->stoppedBySignal = true;
                notifyParentSigchld(cur, 5);
                (void)g_scheduler.blockCurrent();
                auto* next = g_scheduler.scheduleNext();
                switchToThread(cur, next);
                return;
            }
            if (info.sig == kSigNumCont) {
                const size_t n = g_scheduler.threadCount();
                for (size_t i = 0U; i < n; ++i) {
                    auto* t = g_scheduler.threadAt(i);
                    if (t != nullptr && t->signalTableIdx == cur->signalTableIdx && t->stoppedBySignal) {
                        t->stoppedBySignal = false;
                        if (t->state == victorios::sched::ThreadState::Blocked)
                            (void)g_scheduler.wakeThread(t->tid);
                    }
                }
                continue;
            }
            if (!ProcessSignalTable::defaultTerminates(info.sig))
                continue;
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(info.sig));
            auto* next = g_scheduler.scheduleNext();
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
            auto* next = g_scheduler.scheduleNext();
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
        if (!victorios::abi::isCanonicalUserAddress(ptrAddr))
            return false;
        const uint64_t strAddr = *reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(ptrAddr));
        if (strAddr == 0ULL)
            return true;
        if (!victorios::abi::isCanonicalUserAddress(strAddr))
            return false;

        size_t len = 0U;
        while (len + 1U < kMaxExecStrLen) {
            if (!victorios::abi::isCanonicalUserAddress(strAddr + len))
                return false;
            const char ch = *reinterpret_cast<const char*>(static_cast<uintptr_t>(strAddr + len));
            if (ch == '\0')
                break;
            storage[i][len] = ch;
            ++len;
        }
        storage[i][len] = '\0';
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

    victorios::types::Span<const uint8_t> elfSpan { };
    if (frame->arg1 == 0ULL) {
        if (!isCanonicalUserAddress(frame->arg0))
            return kErrFault;
        char pathBuf[256] { };
        size_t pathLen = 0U;
        while (pathLen + 1U < sizeof(pathBuf)) {
            if (!isCanonicalUserAddress(frame->arg0 + pathLen))
                return kErrFault;
            const char ch = *reinterpret_cast<const char*>(static_cast<uintptr_t>(frame->arg0 + pathLen));
            if (ch == '\0')
                break;
            pathBuf[pathLen++] = ch;
        }
        pathBuf[pathLen] = '\0';
        if (!resolveTarElfSpan(victorios::types::StringView(pathBuf, pathLen), elfSpan))
            return kErrNoEnt;
    } else {
        if (!isValidUserRange(frame->arg0, frame->arg1, kMaxExecImageBytes))
            return kErrFault;
        elfSpan = victorios::types::Span<const uint8_t>(
            reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(frame->arg0)),
            static_cast<size_t>(frame->arg1));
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

    UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
    const uint64_t newPml4 = userSpace.create(g_kernelPml4Phys);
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
    // Position-independent objects allocate from the fresh per-process mmap cursor region.
    // Fixed-address ET_EXEC objects always load at bias zero.
    uint64_t loadCursor = kUserMmapBase;
    const uint64_t mainBias = objectType == kObjectTypeDyn ? loadCursor : 0ULL;

    ElfLoadInfo elfInfo { };
    if (!userSpace.loadElf64WithInfo(newPml4, elfSpan, elfInfo, mainBias)) {
        (void)userSpace.destroyUserSpace(newPml4);
        return kErrNoExec;
    }
    if (mainBias != 0ULL)
        loadCursor = mainBias + elfInfo.spanSize;

    ElfLoadInfo interpInfo { };
    uint64_t entryPoint = elfInfo.entryAddress;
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
        if (!userSpace.loadElf64WithInfo(newPml4, interpElf, interpInfo, interpBias)) {
            (void)userSpace.destroyUserSpace(newPml4);
            return kErrNoExec;
        }
        if (interpBias != 0ULL)
            loadCursor += interpInfo.spanSize;
        entryPoint = interpInfo.entryAddress;
    }

    constexpr size_t kExecStackPages = 8U;
    PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
    const uint64_t stackFlags = kFlagUser | kFlagWritable | kFlagNoExecute;
    uint64_t topStackFramePhys = 0ULL;
    for (size_t i = 0U; i < kExecStackPages; ++i) {
        const uint64_t pageVirt = kUserStackTop - static_cast<uint64_t>(kExecStackPages - i) * kPageSize4K;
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

    AuxEntry auxv[6] = { };
    size_t auxvCount = 0U;
    auxv[auxvCount++] = { kAtPhdr, elfInfo.phdrVaddr };
    auxv[auxvCount++] = { kAtPhent, elfInfo.phentSize };
    auxv[auxvCount++] = { kAtPhnum, elfInfo.phnum };
    auxv[auxvCount++] = { kAtPagesz, kPageSize4K };
    auxv[auxvCount++] = { kAtEntry, elfInfo.entryAddress };
    if (!interpSpan.empty())
        auxv[auxvCount++] = { kAtBase, interpInfo.loadBias };
    uint64_t initialRsp = 0ULL;
    if (!UserStackBuilder::build(victorios::types::Span<uint8_t>(topVirt, kPageSize4K), kUserStackTop,
            victorios::types::Span<const victorios::types::StringView>(argvViews, argc),
            victorios::types::Span<const victorios::types::StringView>(envpViews, envc),
            victorios::types::Span<const AuxEntry>(auxv, auxvCount), initialRsp)) {
        (void)userSpace.destroyUserSpace(newPml4);
        return kErrNoMem;
    }

    if (cur->ipcFramePhys != 0ULL
        && !userSpace.mapSharedRegion(newPml4, kClientPosixBufAddr, cur->ipcFramePhys, kPageSize4K, true)) {
        (void)userSpace.destroyUserSpace(newPml4);
        return kErrNoMem;
    }

    const uint64_t oldPml4 = cur->pml4Physical;
    cur->pml4Physical = newPml4;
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

    writeMsr(kMsrFsBase, 0ULL);
    switchAddressSpaceIfNeeded(newPml4);
    if (oldPml4 != 0ULL && oldPml4 != g_kernelPml4Phys)
        (void)userSpace.destroyUserSpace(oldPml4);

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

    const uint32_t slot = static_cast<uint32_t>(frame->arg0);
    if (slot == 0U || slot >= kMaxClientPoolSlots || g_clientPoolFrames[slot] == 0ULL)
        return kErrInvalidArg;

    size_t forkIdx = kMaxForkThreads;
    for (size_t i = 0U; i < kMaxForkThreads; ++i) {
        if (!g_forkSlotUsed[i]) {
            forkIdx = i;
            break;
        }
    }
    if (forkIdx == kMaxForkThreads)
        return kErrAgain;

    UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
    const uint64_t childPml4 = userSpace.cloneUserSpaceCow(
        cur->pml4Physical, g_kernelPml4Phys, kClientPosixBufAddr);
    if (childPml4 == 0ULL)
        return kErrNoMem;
    asm volatile("mov %0, %%cr3" : : "r"(cur->pml4Physical) : "memory");
    g_cowForkCount = g_cowForkCount + 1ULL;
    if (!userSpace.mapSharedRegion(
            childPml4, kClientPosixBufAddr, g_clientPoolFrames[slot], kPageSize4K, true)) {
        (void)userSpace.destroyUserSpace(childPml4);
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
    if (!childCNode.insert(1U, epCap) || !childCNode.insert(2U, memCap))
        return kErrNoMem;

    const uint64_t stackTop = reinterpret_cast<uint64_t>(
        g_forkKernelStacks[forkIdx] + sizeof(g_forkKernelStacks[forkIdx]));
    const uint64_t childFrameAddr = (stackTop - sizeof(SyscallFrame)) & ~0xFULL;
    *reinterpret_cast<SyscallFrame*>(static_cast<uintptr_t>(childFrameAddr)) = *frame;

    auto& child = g_forkThreads[forkIdx];
    child = victorios::sched::ThreadControlBlock { };
    child.tid = g_nextUserTid++;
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
    child.signalTableIdx = allocateSignalTable();
    if (cur->signalTableIdx < kMaxSignalTables && child.signalTableIdx < kMaxSignalTables) {
        g_signalTables[child.signalTableIdx] = g_signalTables[cur->signalTableIdx];
        for (size_t w = 0U; w < victorios::sys::kItimerCount; ++w)
            g_signalTables[child.signalTableIdx].setItimer(w, 0ULL, 0ULL, 0ULL, 0ULL);
        // POSIX: a forked child starts with an empty pending signal set.
        g_signalTables[child.signalTableIdx].clearPending();
        g_processNextMmapAddr[child.signalTableIdx] = g_processNextMmapAddr[cur->signalTableIdx];
        child.nextMmapAddr = g_processNextMmapAddr[child.signalTableIdx];
    }
    child.forkFrameAddr = childFrameAddr;
    child.kernelStackTop = stackTop;
    asm volatile("fxsave %0" : "=m"(cur->fxState));
    cur->hasFxState = true;
    for (size_t i = 0U; i < sizeof(child.fxState); ++i)
        child.fxState[i] = cur->fxState[i];
    child.hasFxState = true;

    child.savedRsp = victorios::sched::prepareKernelThreadStack(
        childFrameAddr,
        reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
        reinterpret_cast<uint64_t>(&forkChildEntry),
        reinterpret_cast<uint64_t>(&child));
    if (child.savedRsp == 0ULL || !g_scheduler.addThread(&child))
        return kErrNoMem;

    g_forkSlotUsed[forkIdx] = true;
    return static_cast<int64_t>(child.tid);
}

/// @brief Dedicated `CNode` storage for one Milestone 6 (`M6`) server and client boot pass.
inline victorios::ipc::CNode g_m6CNodes[6] { };

/// @brief Dedicated Thread Control Blocks for one `M6` server and client boot pass.
inline victorios::sched::ThreadControlBlock g_m6Threads[6] { };

/// @brief Dedicated 16 KiB kernel stacks for one `M6` server and client boot pass.
alignas(16) inline uint8_t g_m6KernelStacks[6][16384] { };

/// @brief Run one ELF64 program from `ramdisk.tar` with isolated `drv`, `blk`, `vfs`, `net`, and `posix` servers.
/// @param pageBackend Active page frame backend.
/// @param userSpace Address space helper wrapping pageBackend.
/// @param drvMod BootModule for `drv.elf`.
/// @param blkMod BootModule for `blk.elf`.
/// @param vfsMod BootModule for `vfs.elf`.
/// @param netMod BootModule for `net.elf`.
/// @param posixMod BootModule for `posix.elf`.
/// @param ramdiskFrameId Registered ObjectTable ID for `ramdisk.tar`.
/// @param elfSpan Raw ELF64 payload located inside `ramdisk.tar`.
/// @param argv Ordered argument strings passed on the initial System V stack.
/// @param envp Ordered environment strings passed on the initial System V stack.
/// @return True when client and servers all exit cleanly with status zero.
inline bool runM6Program(KernelPageBackend& pageBackend,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* drvMod, const victorios::boot::BootModule* blkMod,
    const victorios::boot::BootModule* vfsMod, const victorios::boot::BootModule* netMod,
    const victorios::boot::BootModule* posixMod, uint64_t ramdiskFrameId,
    victorios::types::Span<const uint8_t> elfSpan, victorios::types::Span<const victorios::types::StringView> argv,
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
    uint64_t posixVfsFrameId = 0ULL;
    uint64_t vfsDrvFrameId = 0ULL;
    uint64_t posixNetFrameId = 0ULL;
    uint64_t vfsBlkFrameId = 0ULL;
    const uint64_t posixVfsPhys = pageBackend.allocateZeroedFrame();
    const uint64_t vfsDrvPhys = pageBackend.allocateZeroedFrame();
    const uint64_t posixNetPhys = pageBackend.allocateZeroedFrame();
    const uint64_t vfsBlkPhys = pageBackend.allocateZeroedFrame();
    if (blkMod == nullptr || posixVfsPhys == 0ULL || vfsDrvPhys == 0ULL || posixNetPhys == 0ULL
        || vfsBlkPhys == 0ULL || g_objectTable.createEndpoint(drvEpId) == nullptr
        || g_objectTable.createEndpoint(blkEpId) == nullptr
        || g_objectTable.createEndpoint(vfsEpId) == nullptr
        || g_objectTable.createEndpoint(netEpId) == nullptr
        || g_objectTable.createEndpoint(posixEpId) == nullptr
        || !g_objectTable.registerFrame(posixVfsPhys, kPageSize4K, posixVfsFrameId)
        || !g_objectTable.registerFrame(vfsDrvPhys, kPageSize4K, vfsDrvFrameId)
        || !g_objectTable.registerFrame(posixNetPhys, kPageSize4K, posixNetFrameId)
        || !g_objectTable.registerFrame(vfsBlkPhys, kPageSize4K, vfsBlkFrameId))
        return false;

    g_posixEpIdGlobal = posixEpId;
    for (size_t i = 0U; i < kMaxForkThreads; ++i)
        g_forkSlotUsed[i] = false;
    for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i)
        g_spawnedSlotUsed[i] = false;
    for (size_t i = 0U; i < kMaxSignalTables; ++i)
        g_signalTableUsed[i] = false;
    for (size_t i = 0U; i < kMaxPendingDestroyPml4s; ++i)
        g_pendingDestroyPml4s[i] = 0ULL;

    auto makeCap = [](CapabilityKind kind, uint32_t rights, uint64_t id, uint64_t badge) {
        return Capability {
            .kind = kind,
            .rights = CapabilityRights { rights },
            .objectId = id,
            .badge = badge,
        };
    };

    for (size_t i = 0U; i < 6U; ++i)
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
        && g_m6CNodes[5].insert(1U, makeCap(CapabilityKind::Endpoint, kRightWrite, posixEpId, 0x100ULL))
        && g_m6CNodes[5].insert(2U, makeCap(CapabilityKind::MemoryFrame, kRw, g_clientPoolFrameIds[0], 0ULL));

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

    for (size_t s = 0U; capsOk && s < kMaxClientPoolSlots; ++s) {
        capsOk = g_m6CNodes[4].insert(static_cast<uint32_t>(10U + s),
            makeCap(CapabilityKind::MemoryFrame, kRw, g_clientPoolFrameIds[s], 0ULL));
    }
    if (!capsOk
        || !initUserModuleThread(g_m6Threads[0], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            drvMod, &g_m6CNodes[0], g_m6KernelStacks[0], sizeof(g_m6KernelStacks[0]))
        || !initUserModuleThread(g_m6Threads[1], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            blkMod, &g_m6CNodes[1], g_m6KernelStacks[1], sizeof(g_m6KernelStacks[1]))
        || !initUserModuleThread(g_m6Threads[2], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            vfsMod, &g_m6CNodes[2], g_m6KernelStacks[2], sizeof(g_m6KernelStacks[2]))
        || !initUserModuleThread(g_m6Threads[3], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            netMod, &g_m6CNodes[3], g_m6KernelStacks[3], sizeof(g_m6KernelStacks[3]))
        || !initUserModuleThread(g_m6Threads[4], g_nextUserTid++, userSpace, g_kernelPml4Phys,
            posixMod, &g_m6CNodes[4], g_m6KernelStacks[4], sizeof(g_m6KernelStacks[4])))
        return false;

    const uint64_t cliPml4 = userSpace.create(g_kernelPml4Phys);
    ElfLoadInfo cliInfo { };
    if (cliPml4 == 0ULL || !userSpace.loadElf64WithInfo(cliPml4, elfSpan, cliInfo))
        return false;

    constexpr size_t kCliStackPages = 8U;
    PageTableMapper<KernelPageBackend> mapper(pageBackend);
    const uint64_t stackFlags = kFlagUser | kFlagWritable | kFlagNoExecute;
    uint64_t topPhys = 0ULL;
    for (size_t i = 0U; i < kCliStackPages; ++i) {
        const uint64_t pv = kUserStackTop - static_cast<uint64_t>(kCliStackPages - i) * kPageSize4K;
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
    uint64_t initialRsp = 0ULL;
    if (topVirt == nullptr
        || !UserStackBuilder::build(victorios::types::Span<uint8_t>(topVirt, kPageSize4K),
            kUserStackTop, argv, envp, auxv, initialRsp)
        || !userSpace.mapSharedRegion(cliPml4, kClientPosixBufAddr, g_clientPoolFrames[0], kPageSize4K, true))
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
    cli.signalTableIdx = allocateSignalTable();
    for (size_t i = 0U; i < 5U; ++i) {
        g_m6Threads[i].signalTableIdx = allocateSignalTable();
        g_m6Threads[i].schedPolicy = victorios::sched::kSchedRr;
        g_m6Threads[i].schedPriority = victorios::sched::kSchedPriorityMax;
    }
    cli.kernelStackTop = reinterpret_cast<uint64_t>(g_m6KernelStacks[5] + sizeof(g_m6KernelStacks[5]));
    cli.savedRsp = victorios::sched::prepareKernelThreadStack(cli.kernelStackTop,
        reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
        reinterpret_cast<uint64_t>(&userThreadEntry), reinterpret_cast<uint64_t>(&cli));
    if (cli.savedRsp == 0ULL || !g_scheduler.initialize(&g_bootstrapThread))
        return false;
    for (size_t i = 0U; i < 6U; ++i) {
        if (!g_scheduler.addThread(&g_m6Threads[i]))
            return false;
    }

    auto* first = g_scheduler.scheduleNext();
    if (first == nullptr || first == &g_bootstrapThread)
        return false;
    g_preemptEnabled = true;
    switchToThread(&g_bootstrapThread, first);
    g_preemptEnabled = false;

    for (;;) {
        reclaimPendingAddressSpaces();
        bool anyActive = false;
        for (size_t i = 0U; i < 6U; ++i) {
            if (g_m6Threads[i].state != victorios::sched::ThreadState::Exited) {
                anyActive = true;
                break;
            }
        }
        if (!anyActive)
            break;
        asm volatile("sti; hlt; cli");
        auto* next = g_scheduler.scheduleNext();
        if (next != nullptr && next != &g_bootstrapThread) {
            g_preemptEnabled = true;
            switchToThread(&g_bootstrapThread, next);
            g_preemptEnabled = false;
        }
    }
    reclaimPendingAddressSpaces();

    for (size_t i = 0U; i < 6U; ++i) {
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

    asm volatile("cli");
    auto* prev = g_scheduler.currentThread();
    g_scheduler.exitCurrent(exitCode);
    auto* next = g_scheduler.scheduleNext();
    switchToThread(prev, next);
    haltForever();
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

    auto* cur = g_scheduler.currentThread();
    int64_t ret = kErrNoSys;
    bool checkSignals = true;

    switch (static_cast<SyscallNumber>(frame->syscallNumber)) {
    case SyscallNumber::WriteDebug: {
        if (!isValidUserBuffer(frame->arg0, frame->arg1)) {
            ret = kErrFault;
            break;
        }
        const victorios::types::StringView msg(
            reinterpret_cast<const char*>(static_cast<uintptr_t>(frame->arg0)),
            static_cast<size_t>(frame->arg1));
        g_console.writeString(msg);
        ret = static_cast<int64_t>(frame->arg1);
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
        Endpoint* ep = g_objectTable.findEndpoint(cap->objectId);
        if (ep == nullptr) {
            ret = kErrBadCap;
            break;
        }

        const IpcMessage msgCopy = *reinterpret_cast<const IpcMessage*>(static_cast<uintptr_t>(frame->arg1));
        const IpcResult res = ep->send(
            cur, msgCopy, cap->badge, cap->hasRights(kRightGrant), g_scheduler);
        if (res == IpcResult::Blocked)
            switchAfterIpcBlock(cur);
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
        Endpoint* ep = g_objectTable.findEndpoint(cap->objectId);
        if (ep == nullptr) {
            ret = kErrBadCap;
            break;
        }

        IpcMessage kernelMsg { };
        const IpcResult res = ep->receive(cur, kernelMsg, g_scheduler);
        if (res == IpcResult::Blocked) {
            switchAfterIpcBlock(cur);
        } else if (res != IpcResult::Delivered) {
            ret = mapIpcError(res);
            break;
        }

        *reinterpret_cast<IpcMessage*>(static_cast<uintptr_t>(frame->arg1)) = kernelMsg;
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
        Endpoint* ep = g_objectTable.findEndpoint(cap->objectId);
        if (ep == nullptr) {
            ret = kErrBadCap;
            break;
        }

        const IpcMessage reqCopy = *reinterpret_cast<const IpcMessage*>(static_cast<uintptr_t>(frame->arg1));
        IpcMessage kernelReply { };
        const IpcResult res = ep->call(
            cur, reqCopy, kernelReply, cap->badge, cap->hasRights(kRightGrant), g_scheduler);
        if (res != IpcResult::Blocked) {
            ret = mapIpcError(res);
            break;
        }

        switchAfterIpcBlock(cur);
        *reinterpret_cast<IpcMessage*>(static_cast<uintptr_t>(frame->arg2)) = kernelReply;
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
        const IpcMessage replyCopy = *reinterpret_cast<const IpcMessage*>(static_cast<uintptr_t>(frame->arg0));
        ret = mapIpcError(Endpoint::reply(cur, replyCopy, g_scheduler));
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

        const SharedFrame* shared = g_objectTable.findFrame(cap->objectId);
        if (shared == nullptr) {
            ret = kErrBadCap;
            break;
        }

        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        if (!userSpace.mapSharedRegion(cur->pml4Physical, frame->arg1, shared->physicalAddress,
                shared->sizeBytes, writable, shared->cacheDisable)) {
            ret = kErrInvalidArg;
            break;
        }
        const uint64_t endOff = (shared->sizeBytes + victorios::mm::kPageSize4K - 1ULL)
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
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        if (!userSpace.unmapSharedFrame(cur->pml4Physical, frame->arg0)) {
            ret = kErrInvalidArg;
            break;
        }
        broadcastTlbShootdown(frame->arg0);
        ret = 0LL;
        break;
    }
    case SyscallNumber::ProcSpawn: {
        if (cur == nullptr || !cur->isUser || !isCanonicalUserAddress(frame->arg0)
            || !isCanonicalUserAddress(frame->arg1)) {
            ret = kErrFault;
            break;
        }
        reclaimPendingAddressSpaces();
        size_t idx = kMaxSpawnedUserThreads;
        for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
            if (!g_spawnedSlotUsed[i]) {
                idx = i;
                break;
            }
        }
        if (idx == kMaxSpawnedUserThreads) {
            ret = kErrNoMem;
            break;
        }

        auto& child = g_spawnedThreads[idx];
        child = victorios::sched::ThreadControlBlock { };
        child.tid = g_nextUserTid++;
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
        child.kernelStackTop = reinterpret_cast<uint64_t>(
            g_spawnedKernelStacks[idx] + sizeof(g_spawnedKernelStacks[idx]));
        child.savedRsp = victorios::sched::prepareKernelThreadStack(
            child.kernelStackTop,
            reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
            reinterpret_cast<uint64_t>(&userThreadEntry),
            reinterpret_cast<uint64_t>(&child));
        if (child.savedRsp == 0ULL || !g_scheduler.addThread(&child)) {
            ret = kErrNoMem;
            break;
        }
        g_spawnedSlotUsed[idx] = true;
        ret = static_cast<int64_t>(child.tid);
        break;
    }
    case SyscallNumber::VmMap: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        if (frame->arg1 == 0ULL || frame->arg1 > kMaxExecImageBytes * 16ULL) {
            ret = kErrInvalidArg;
            break;
        }
        const bool writable = (frame->arg2 & 2ULL) != 0ULL;
        const bool executable = (frame->arg2 & 4ULL) != 0ULL;
        if (writable && executable) {
            ret = kErrInvalidArg;
            break;
        }

        const uint64_t alignedBytes = (frame->arg1 + victorios::mm::kPageSize4K - 1ULL)
            & ~(victorios::mm::kPageSize4K - 1ULL);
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
        uint64_t virtBase = frame->arg0;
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
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        if (!userSpace.mapAnonymousRegion(cur->pml4Physical, virtBase, alignedBytes, writable, executable)) {
            ret = kErrNoMem;
            break;
        }
        if (cur->signalTableIdx < kMaxSignalTables)
            g_processMappedBytes[cur->signalTableIdx] += alignedBytes;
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
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        if (!userSpace.unmapAnonymousRegion(cur->pml4Physical, frame->arg0, frame->arg1)) {
            ret = kErrInvalidArg;
            break;
        }
        const uint64_t alignedBytes = (frame->arg1 + victorios::mm::kPageSize4K - 1ULL)
            & ~(victorios::mm::kPageSize4K - 1ULL);
        if (cur->signalTableIdx < kMaxSignalTables
            && g_processMappedBytes[cur->signalTableIdx] >= alignedBytes)
            g_processMappedBytes[cur->signalTableIdx] -= alignedBytes;
        for (uint64_t off = 0ULL; off < alignedBytes; off += victorios::mm::kPageSize4K)
            broadcastTlbShootdown(frame->arg0 + off);
        ret = 0LL;
        break;
    }
    case SyscallNumber::VmProtect: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        if (frame->arg1 == 0ULL) {
            ret = kErrInvalidArg;
            break;
        }
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        if (!userSpace.protectRegion(cur->pml4Physical, frame->arg0, frame->arg1,
                static_cast<uint32_t>(frame->arg2))) {
            ret = kErrNoMem;
            break;
        }
        const uint64_t alignedBytes = (frame->arg1 + victorios::mm::kPageSize4K - 1ULL)
            & ~(victorios::mm::kPageSize4K - 1ULL);
        for (uint64_t off = 0ULL; off < alignedBytes; off += victorios::mm::kPageSize4K)
            asm volatile("invlpg (%0)" : : "r"(frame->arg0 + off) : "memory");
        ret = 0LL;
        break;
    }
    case SyscallNumber::VmMapShared: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        if (frame->arg2 == 0ULL) {
            ret = kErrInvalidArg;
            break;
        }
        const uint64_t alignedBytes = (frame->arg2 + victorios::mm::kPageSize4K - 1ULL)
            & ~(victorios::mm::kPageSize4K - 1ULL);
        const uint64_t pageCount = alignedBytes / victorios::mm::kPageSize4K;
        if (pageCount == 0ULL) {
            ret = kErrInvalidArg;
            break;
        }
        // Enforce RLIMIT_AS on the full mapping length, even for pages left
        // unmapped past the end of the backing object.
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
        // The frame array holds at most kMaxSharedMapPages entries; pages
        // past the array stay unmapped so accesses fault with SIGBUS.
        const uint64_t arrayPages = pageCount < kMaxSharedMapPages ? pageCount : kMaxSharedMapPages;
        uint64_t virtBase = frame->arg0;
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
        victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(*g_activePageBackend);
        // arg3 carries the caller's protection bits (1=read, 2=write); PROT_NONE
        // leaves the pages unmapped so accesses fault with SIGSEGV.
        const uint64_t protBits = frame->arg3;
        if (protBits == 0ULL) {
            for (uint64_t off = 0ULL; off < alignedBytes; off += victorios::mm::kPageSize4K)
                asm volatile("invlpg (%0)" : : "r"(virtBase + off) : "memory");
            ret = static_cast<int64_t>(virtBase);
            break;
        }
        // arg1 points to a caller-owned array of backing physical frames, one
        // per page, because multi-page allocations are not physically contiguous.
        if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg1,
                static_cast<size_t>(arrayPages) * sizeof(uint64_t))) {
            ret = kErrFault;
            break;
        }
        const auto* physPages = reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(frame->arg1));
        if (!userSpace.mapSharedPhysArray(cur->pml4Physical, virtBase, physPages, arrayPages,
                pageCount, (protBits & 2ULL) != 0ULL)) {
            ret = kErrNoMem;
            break;
        }
        if (cur->signalTableIdx < kMaxSignalTables)
            g_processMappedBytes[cur->signalTableIdx] += alignedBytes;
        for (uint64_t off = 0ULL; off < alignedBytes; off += victorios::mm::kPageSize4K)
            asm volatile("invlpg (%0)" : : "r"(virtBase + off) : "memory");
        ret = static_cast<int64_t>(virtBase);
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
        g_processRlimitAs[cur->signalTableIdx] = frame->arg0;
        ret = 0LL;
        break;
    }
    case SyscallNumber::SetRlimitMemlock: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        g_processRlimitMemlock[cur->signalTableIdx] = frame->arg0;
        ret = 0LL;
        break;
    }
    case SyscallNumber::SetMlockFuture: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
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
            auto* out = reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(frame->arg0));
            out[0] = static_cast<uint64_t>(g_activePageBackend->allocator->totalFrames()) * victorios::mm::kPageSize4K;
            out[1] = static_cast<uint64_t>(g_activePageBackend->allocator->freeFrames()) * victorios::mm::kPageSize4K;
        }
        ret = 0LL;
        break;
    }
    case SyscallNumber::QueryVirtPhys: {
        if (cur == nullptr || !cur->isUser || g_activePageBackend == nullptr) {
            ret = kErrBadCap;
            break;
        }
        victorios::mm::PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
        uint64_t phys = 0ULL;
        uint64_t flags = 0ULL;
        if (!mapper.translate(cur->pml4Physical, frame->arg0, phys, flags)) {
            ret = kErrFault;
            break;
        }
        ret = static_cast<int64_t>(phys);
        break;
    }
    case SyscallNumber::SetFsBase: {
        if (cur == nullptr || !cur->isUser || frame->arg0 >= victorios::mm::kUserCanonicalLimit) {
            ret = kErrInvalidArg;
            break;
        }
        cur->fsBase = frame->arg0;
        writeMsr(kMsrFsBase, cur->fsBase);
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
            auto* child = g_scheduler.findChildStatus(cur->tid, frame->arg0, hasRunning);
            if (child != nullptr) {
                child->reaped = true;
                const uint64_t reapedTid = child->tid;
                const int64_t status = child->exitCode;
                releaseForkSlotByTid(reapedTid);
                (void)g_scheduler.removeExitedThread(reapedTid);
                reclaimPendingAddressSpaces();
                if (frame->arg1 != 0ULL)
                    *reinterpret_cast<int64_t*>(static_cast<uintptr_t>(frame->arg1)) = status;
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
            auto* next = g_scheduler.scheduleNext();
            if (next != nullptr && next != cur) {
                switchToThread(cur, next);
                writeMsr(victorios::abi::kMsrGsBase, reinterpret_cast<uint64_t>(&g_perCpu));
                writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);
            } else {
                asm volatile("sti; hlt; cli");
            }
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
            auto* outTicks = reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(frame->arg0));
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
        }
        ret = static_cast<int64_t>(g_timerTicks);
        break;
    }
    case SyscallNumber::ReadConsole: {
        if (frame->arg0 == 0ULL && frame->arg1 == 0ULL && frame->arg2 != 0ULL) {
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
        if (!isValidUserBuffer(frame->arg0, frame->arg1)) {
            ret = kErrFault;
            break;
        }
        auto* dst = reinterpret_cast<char*>(static_cast<uintptr_t>(frame->arg0));
        if (!g_interactiveConsole) {
            size_t readCount = 0U;
            char ch = '\0';
            while (readCount < frame->arg1 && g_console.tryReadChar(ch))
                dst[readCount++] = ch;
            ret = static_cast<int64_t>(readCount);
            break;
        }
        if (frame->arg1 == 0ULL) {
            ret = 0LL;
            break;
        }
        if (g_consoleRawMode) {
            size_t readCount = 0U;
            while (readCount < frame->arg1 && g_consoleRawPos < g_consoleRawCount)
                dst[readCount++] = g_consoleRawBuf[g_consoleRawPos++];
            if (g_consoleRawPos >= g_consoleRawCount) {
                g_consoleRawCount = 0U;
                g_consoleRawPos = 0U;
            }
            char ch = '\0';
            while (readCount < frame->arg1 && g_console.tryReadChar(ch))
                dst[readCount++] = ch;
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
        while (readCount < frame->arg1 && g_consoleLinePos < g_consoleLineLen)
            dst[readCount++] = g_consoleLineBuf[g_consoleLinePos++];
        if (g_consoleLinePos >= g_consoleLineLen) {
            g_consoleLineLen = 0U;
            g_consoleLinePos = 0U;
            g_consoleLineReady = false;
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
        auto* target = procDirected || frame->arg0 == 0ULL ? cur : g_scheduler.findThread(frame->arg0);
        if (target == nullptr || !target->isUser) {
            ret = kErrSrch;
            break;
        }
        if (!procDirected && frame->arg1 == 0ULL && frame->arg2 == 2ULL) {
            ret = (target->state == victorios::sched::ThreadState::Exited)
                ? (target->exitCode + 1LL)
                : 0LL;
            break;
        }
        if (target->state == victorios::sched::ThreadState::Exited) {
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
                asm volatile("cli");
                auto* next = g_scheduler.scheduleNext();
                switchToThread(cur, next);
                haltForever();
            }
            ret = 0LL;
            break;
        }
        if (target->signalTableIdx < kMaxSignalTables) {
            const uint64_t bit = victorios::sys::signalBit(sig);
            const bool isTgkill = (frame->arg2 & (1ULL << 32U)) != 0ULL;
            if (isTgkill) {
                victorios::sys::PendingSigInfo info { };
                info.sig = sig;
                info.code = -6;
                info.pid = static_cast<int32_t>(static_cast<uint32_t>(frame->arg2 & 0xFFFFFFFFULL));
                info.targetTid = target->tid;
                (void)g_signalTables[target->signalTableIdx].enqueueThreadSignal(info);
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
            } else if (!procDirected && target->isSpawnedWorker && target->tid == frame->arg0) {
                victorios::sys::PendingSigInfo info { };
                info.sig = sig;
                info.code = 0;
                info.pid = static_cast<int32_t>(cur->tgid);
                info.targetTid = target->tid;
                (void)g_signalTables[target->signalTableIdx].enqueueThreadSignal(info);
                target->sigPending |= bit;
                wakeThreadsForSignal(target->signalTableIdx, sig);
            } else {
                victorios::sys::PendingSigInfo info { };
                info.sig = sig;
                info.code = 0;
                info.pid = static_cast<int32_t>(cur->tgid);
                (void)g_signalTables[target->signalTableIdx].enqueueSignal(info);
                wakeThreadsForSignal(target->signalTableIdx, sig);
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
                *reinterpret_cast<int64_t*>(static_cast<uintptr_t>(frame->arg1)) = sec;
            }
            if (frame->arg2 != 0ULL) {
                if (cur == nullptr || !cur->isUser
                    || !ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(int64_t))) {
                    ret = kErrFault;
                    break;
                }
                *reinterpret_cast<int64_t*>(static_cast<uintptr_t>(frame->arg2)) = nsec;
            }
            ret = 0LL;
        } else if (frame->arg0 == 1ULL) {
            const int64_t targetSec = static_cast<int64_t>(frame->arg1);
            if (targetSec < 0LL || frame->arg2 >= 1000000000ULL) {
                ret = kErrInvalidArg;
                break;
            }
            setKernelRealtime(targetSec, static_cast<int64_t>(frame->arg2));
            // Wake threads blocked on an absolute CLOCK_REALTIME deadline so
            // they re-evaluate the remaining time against the new clock.
            {
                asm volatile("cli");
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
                asm volatile("sti");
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
        // Critical section: with interrupts enabled a timer preemption between
        // the value check and blockCurrent() could let a waker run before
        // futexKey is visible, losing the wakeup. Disable interrupts across
        // check-and-block.
        asm volatile("cli");
        const uint32_t currentVal = *reinterpret_cast<const volatile uint32_t*>(
            static_cast<uintptr_t>(frame->arg0));
        if (currentVal != static_cast<uint32_t>(frame->arg1)) {
            asm volatile("sti");
            ret = kErrAgain;
            break;
        }
        if (frame->arg2 == 0ULL) {
            asm volatile("sti");
            ret = kErrTimedOut;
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
            relTicks = remNs == 0ULL ? 1ULL : ((remNs + victorios::abi::kNsPerTick - 1ULL) / victorios::abi::kNsPerTick);
            cur->absRealDeadlineNs = absRealNs;
        }
        const uint64_t deadline = (relTicks == UINT64_MAX) ? 0ULL : (g_timerTicks + relTicks);
        for (;;) {
            cur->futexKey = phys;
            cur->futexEnqueueSeq = ++g_futexSeqCounter;
            cur->sleepDeadlineTick = (relTicks == UINT64_MAX) ? 0ULL : (g_timerTicks + relTicks);
            cur->wakeTimedOut = false;
            cur->wakeInterrupted = false;
            cur->wakeReeval = false;
            (void)g_scheduler.blockCurrent();
            switchAfterIpcBlock(cur);
            asm volatile("sti");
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
                relTicks = remNs == 0ULL ? 1ULL
                                         : ((remNs + victorios::abi::kNsPerTick - 1ULL) / victorios::abi::kNsPerTick);
                asm volatile("cli");
                if (*reinterpret_cast<const volatile uint32_t*>(static_cast<uintptr_t>(frame->arg0))
                    != static_cast<uint32_t>(frame->arg1)) {
                    asm volatile("sti");
                    cur->sleepDeadlineTick = 0ULL;
                    cur->absRealDeadlineNs = 0ULL;
                    ret = kErrAgain;
                    break;
                }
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
                    asm volatile("cli");
                    if (*reinterpret_cast<const volatile uint32_t*>(static_cast<uintptr_t>(frame->arg0))
                        != static_cast<uint32_t>(frame->arg1)) {
                        asm volatile("sti");
                        cur->sleepDeadlineTick = 0ULL;
                        cur->absRealDeadlineNs = 0ULL;
                        ret = kErrAgain;
                        break;
                    }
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
            auto* target = (frame->arg1 == 0ULL) ? cur : g_scheduler.findThread(frame->arg1);
            if (target == nullptr || !target->isUser || target->signalTableIdx >= kMaxSignalTables) {
                ret = kErrSrch;
                break;
            }
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(uint64_t))) {
                ret = kErrFault;
                break;
            }
            *reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(frame->arg2))
                = g_signalTables[target->signalTableIdx].ignoredMask();
            ret = 0LL;
            break;
        }
        if (sig < 1 || sig > victorios::sys::kMaxSignalNumber) {
            ret = kErrInvalidArg;
            break;
        }
        auto& tbl = g_signalTables[cur->signalTableIdx];
        if (frame->arg2 != 0ULL) {
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(victorios::sys::KernelSigAction))) {
                ret = kErrFault;
                break;
            }
            *reinterpret_cast<victorios::sys::KernelSigAction*>(static_cast<uintptr_t>(frame->arg2))
                = tbl.getAction(sig);
        }
        if (frame->arg1 != 0ULL) {
            if (!checkUserMapped(cur->pml4Physical, frame->arg1, sizeof(victorios::sys::KernelSigAction), false)) {
                ret = kErrFault;
                break;
            }
            const auto newAct = *reinterpret_cast<const victorios::sys::KernelSigAction*>(
                static_cast<uintptr_t>(frame->arg1));
            if (!tbl.setAction(sig, newAct)) {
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
            *reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(frame->arg2)) = cur->sigMask;
        }
        if (frame->arg1 != 0ULL) {
            if (!checkUserMapped(cur->pml4Physical, frame->arg1, sizeof(uint64_t), false)) {
                ret = kErrFault;
                break;
            }
            const uint64_t operand = *reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(frame->arg1));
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
        if (!checkUserMapped(cur->pml4Physical, ufAddr, sizeof(victorios::sys::UserSignalFrame), false)) {
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(victorios::sys::kSigNumSegv));
            auto* next = g_scheduler.scheduleNext();
            switchToThread(cur, next);
            haltForever();
        }
        const auto uf = *reinterpret_cast<const victorios::sys::UserSignalFrame*>(
            static_cast<uintptr_t>(ufAddr));
        if (!isCanonicalUserAddress(uf.rip) || uf.rsp >= victorios::mm::kUserCanonicalLimit) {
            terminateThreadGroup(cur, 128LL + static_cast<int64_t>(victorios::sys::kSigNumSegv));
            auto* next = g_scheduler.scheduleNext();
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
        iretFrame.rflags = (uf.rflags & 0x0000000000254DD5ULL) | 0x202ULL;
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
            auto* oss = reinterpret_cast<UserStackT*>(static_cast<uintptr_t>(frame->arg1));
            oss->sp = cur->altStackBase;
            oss->flags = static_cast<int32_t>(cur->altStackFlags);
            oss->pad = 0U;
            oss->size = cur->altStackSize;
        }
        if (frame->arg0 != 0ULL) {
            if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(UserStackT), false)) {
                ret = kErrFault;
                break;
            }
            const auto ss = *reinterpret_cast<const UserStackT*>(static_cast<uintptr_t>(frame->arg0));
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
        if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(uint64_t), false)) {
            ret = kErrFault;
            break;
        }
        const uint64_t newMask = *reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(frame->arg0));
        cur->sigSuspendSavedMask = cur->sigMask;
        cur->inSigSuspend = true;
        cur->sigMask = newMask
            & ~(victorios::sys::signalBit(victorios::sys::kSigNumKill)
                | victorios::sys::signalBit(victorios::sys::kSigNumStop));
        auto& tbl = g_signalTables[cur->signalTableIdx];
        for (;;) {
            const uint64_t pending = (cur->sigPending | tbl.processPendingMask()) & ~cur->sigMask;
            if (pending != 0ULL) {
                ret = kErrIntr;
                break;
            }
            cur->wakeInterrupted = false;
            (void)g_scheduler.blockCurrent();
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
        const uint64_t pending = (cur->sigPending | g_signalTables[cur->signalTableIdx].processPendingMask())
            & cur->sigMask;
        *reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(frame->arg0)) = pending;
        ret = 0LL;
        break;
    }
    case SyscallNumber::SigTimedWait: {
        if (cur == nullptr || !cur->isUser || cur->signalTableIdx >= kMaxSignalTables) {
            ret = kErrInvalidArg;
            break;
        }
        if (!checkUserMapped(cur->pml4Physical, frame->arg0, sizeof(uint64_t), false)) {
            ret = kErrFault;
            break;
        }
        const uint64_t waitSet = *reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(frame->arg0))
            & ~(victorios::sys::signalBit(victorios::sys::kSigNumKill)
                | victorios::sys::signalBit(victorios::sys::kSigNumStop));
        if (frame->arg1 != 0ULL && !ensureUserPagesWritable(cur->pml4Physical, frame->arg1, 128U)) {
            ret = kErrFault;
            break;
        }
        auto& tbl = g_signalTables[cur->signalTableIdx];
        victorios::sys::PendingSigInfo info { };
        // Critical section: keep interrupts off across the pending check and
        // blockCurrent() so a signal arriving in between cannot be lost.
        asm volatile("cli");
        for (;;) {
            if (tbl.popDeliverable(cur->sigPending, waitSet, info, cur->tid)) {
                asm volatile("sti");
                if (frame->arg1 != 0ULL) {
                    auto* si = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(frame->arg1));
                    memset(si, 0, 128U);
                    auto* siInts = reinterpret_cast<int32_t*>(si);
                    siInts[0] = info.sig;
                    siInts[2] = info.code;
                    *reinterpret_cast<int32_t*>(si + 16U) = info.pid;
                    *reinterpret_cast<uint64_t*>(si + 24U) = info.valueOrAddr;
                }
                ret = static_cast<int64_t>(info.sig);
                break;
            }
            if (frame->arg2 == 0ULL) {
                asm volatile("sti");
                ret = kErrAgain;
                break;
            }
            cur->waitingSigWait = true;
            cur->sigWaitSet = waitSet;
            cur->sleepDeadlineTick = (frame->arg2 == UINT64_MAX) ? 0ULL : (g_timerTicks + frame->arg2);
            cur->wakeTimedOut = false;
            (void)g_scheduler.blockCurrent();
            switchAfterIpcBlock(cur);
            asm volatile("sti");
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
        auto* target = (frame->arg0 == 0ULL) ? cur : g_scheduler.findThread(frame->arg0);
        if (target == nullptr || !target->isUser || target->state == victorios::sched::ThreadState::Exited) {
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
        if (target->signalTableIdx < kMaxSignalTables) {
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
                info.targetTid = target->tid;
                queued = g_signalTables[target->signalTableIdx].enqueueThreadSignal(info);
                if (queued)
                    target->sigPending |= victorios::sys::signalBit(sig);
            } else {
                queued = g_signalTables[target->signalTableIdx].enqueueSignal(info);
            }
            if (queued)
                wakeThreadsForSignal(target->signalTableIdx, sig);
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
        auto& tbl = g_signalTables[cur->signalTableIdx];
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
            auto* out = reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(frame->arg2));
            uint64_t oldCpuUser = 0ULL;
            uint64_t oldCpuTotal = 0ULL;
            sumCpuTicksForSignalTable(cur->signalTableIdx, oldCpuUser, oldCpuTotal);
            const uint64_t oldBase = (oldWhich == victorios::sys::kItimerVirtual) ? oldCpuUser
                : (oldWhich == victorios::sys::kItimerProf)                       ? oldCpuTotal
                                                                                  : g_timerTicks;
            tbl.getItimer(oldWhich, g_timerTicks, oldBase, out[0], out[1]);
        }
        const int32_t timerSig = static_cast<int32_t>((frame->arg0 >> 48U) & 0xFFULL);
        const uint64_t valTicks = frame->arg0 & 0x0000FFFFFFFFFFFFULL;
        tbl.setItimer(which, g_timerTicks, cpuBase, valTicks, frame->arg1, timerSig);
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
        auto* out = reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(frame->arg0));
        g_signalTables[cur->signalTableIdx].getItimer(which, g_timerTicks, cpuBase, out[0], out[1]);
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
        if (policy < 0 || policy > 4 || prio < 0 || prio > victorios::sched::kSchedPriorityMax) {
            ret = kErrInvalidArg;
            break;
        }
        const uint64_t tid = frame->arg0;
        const bool rtPolicy = (policy == victorios::sched::kSchedFifo || policy == victorios::sched::kSchedRr
            || policy == victorios::sched::kSchedSporadic);
        (void)rtPolicy;
        const bool isPosixServer = (cur == &g_m6Threads[4] || cur == &g_m5Threads[4]);
        uint64_t targetTgid = cur->tgid;
        bool matchWholeGroup = (tid == 0ULL);
        if (isPosixServer && tid != 0ULL) {
            auto* leader = g_scheduler.findThread(tid);
            if (leader == nullptr) {
                ret = kErrSrch;
                break;
            }
            targetTgid = leader->tgid;
            matchWholeGroup = true;
        }
        bool shouldPreempt = false;
        const size_t n = g_scheduler.threadCount();
        for (size_t i = 0U; i < n; ++i) {
            auto* t = g_scheduler.threadAt(i);
            if (t == nullptr)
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
        auto* target = (tid == 0ULL) ? cur : g_scheduler.findThread(tid);
        if (target == nullptr) {
            ret = kErrSrch;
            break;
        }
        if (frame->arg1 != 0ULL) {
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg1, sizeof(int64_t))) {
                ret = kErrFault;
                break;
            }
            *reinterpret_cast<int64_t*>(static_cast<uintptr_t>(frame->arg1)) = target->schedPolicy;
        }
        if (frame->arg2 != 0ULL) {
            if (!ensureUserPagesWritable(cur->pml4Physical, frame->arg2, sizeof(int64_t))) {
                ret = kErrFault;
                break;
            }
            *reinterpret_cast<int64_t*>(static_cast<uintptr_t>(frame->arg2)) = target->schedPriority;
        }
        ret = target->schedPolicy;
        break;
    }
    case SyscallNumber::ThreadExit: {
        asm volatile("cli");
        const int64_t code = static_cast<int64_t>(frame->arg0);
        g_scheduler.exitCurrent(code);
        // Free this thread's spawn slot and scheduler entry immediately so a
        // burst of short-lived worker threads cannot exhaust the tables.
        for (size_t i = 0U; i < kMaxSpawnedUserThreads; ++i) {
            if (g_spawnedSlotUsed[i] && &g_spawnedThreads[i] == cur
                && cur->state == victorios::sched::ThreadState::Exited) {
                (void)g_scheduler.removeExitedThread(cur->tid, true);
                g_spawnedSlotUsed[i] = false;
            }
        }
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
            enqueueDestroyPml4(cur->pml4Physical);
        auto* next = g_scheduler.scheduleNext();
        if (next == &g_bootstrapThread) {
            writeMsr(kMsrGsBase, 0ULL);
            writeMsr(kMsrKernelGsBase, reinterpret_cast<uint64_t>(&g_perCpu));
        }
        switchToThread(cur, next);
        haltForever();
    }
    case SyscallNumber::Exit: {
        asm volatile("cli");
        const int64_t code = static_cast<int64_t>(frame->arg0);
        if (cur == &g_userThread) {
            g_userExitCode = code;
            g_userExited = true;
        }
        terminateThreadGroup(cur, code);
        auto* next = g_scheduler.scheduleNext();
        if (next == &g_bootstrapThread) {
            writeMsr(kMsrGsBase, 0ULL);
            writeMsr(kMsrKernelGsBase, reinterpret_cast<uint64_t>(&g_perCpu));
        }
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
        asm volatile("cli");
        if (g_irqPendingCount[gsi] > 0ULL) {
            ret = static_cast<int64_t>(g_irqPendingCount[gsi]);
            g_irqPendingCount[gsi] = 0ULL;
            break;
        }
        if ((frame->arg2 & 1ULL) != 0ULL) {
            ret = kErrAgain;
            break;
        }
        const uint64_t timeoutTicks = frame->arg1;
        cur->waitingIrq = true;
        cur->waitingIrqGsi = gsi;
        cur->wakeTimedOut = false;
        cur->wakeInterrupted = false;
        cur->sleepDeadlineTick = (timeoutTicks != 0ULL && timeoutTicks != UINT64_MAX)
            ? (g_timerTicks + timeoutTicks)
            : 0ULL;
        (void)g_scheduler.blockCurrent();
        switchAfterIpcBlock(cur);
        cur->waitingIrq = false;
        cur->sleepDeadlineTick = 0ULL;
        if (g_irqPendingCount[gsi] > 0ULL) {
            ret = static_cast<int64_t>(g_irqPendingCount[gsi]);
            g_irqPendingCount[gsi] = 0ULL;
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
        uint32_t tscLow = 0U;
        uint32_t tscHigh = 0U;
        asm volatile("rdtsc" : "=a"(tscLow), "=d"(tscHigh));
        const uint64_t tsc = (static_cast<uint64_t>(tscHigh) << 32U) | tscLow;
        g_entropyPool.reseed(tsc ^ g_timerTicks);
        uint8_t kbuf[victorios::sys::kMaxGetEntropyBytes] { };
        const size_t n = static_cast<size_t>(frame->arg1);
        if (!g_entropyPool.fillBytes(kbuf, n)) {
            ret = kErrIo;
            break;
        }
        auto* dst = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(frame->arg0));
        for (size_t i = 0U; i < n; ++i)
            dst[i] = kbuf[i];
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

    if (frame->vector == victorios::arch::kVectorBreakpoint) {
        g_breakpointCount = g_breakpointCount + 1ULL;
        return;
    }

    if (frame->vector == victorios::arch::kVectorTimer) {
        g_timerTicks = g_timerTicks + 1ULL;
        if (auto* active = g_scheduler.currentThread(); active != nullptr) {
            if ((frame->cs & 3ULL) == 3ULL)
                active->userTicks = active->userTicks + 1ULL;
            else
                active->sysTicks = active->sysTicks + 1ULL;
        }
        // Acknowledge LAPIC before any thread switch so future timer ticks stay unblocked.
        g_lapic.sendEndOfInterrupt();
        for (uint32_t s = 0U; s < static_cast<uint32_t>(kMaxSignalTables); ++s) {
            if (g_signalTableUsed[s]) {
                uint64_t cpuUser = 0ULL;
                uint64_t cpuTotal = 0ULL;
                sumCpuTicksForSignalTable(static_cast<uint32_t>(s), cpuUser, cpuTotal);
                const uint64_t firedItimers = g_signalTables[s].tickItimerMask(g_timerTicks, cpuUser, cpuTotal);
                for (size_t w = 0U; w < victorios::sys::kItimerCount; ++w) {
                    if ((firedItimers & (1ULL << w)) != 0ULL)
                        wakeThreadsForSignal(s, g_signalTables[s].itimerSignal(w));
                }
            }
        }
        const size_t tcount = g_scheduler.threadCount();
        for (size_t i = 0U; i < tcount; ++i) {
            auto* t = g_scheduler.threadAt(i);
            if (t != nullptr && t->state == victorios::sched::ThreadState::Blocked
                && t->sleepDeadlineTick != 0ULL && g_timerTicks >= t->sleepDeadlineTick) {
                t->wakeTimedOut = true;
                t->futexKey = 0ULL;
                t->waitingIrq = false;
                t->sleepDeadlineTick = 0ULL;
                (void)g_scheduler.wakeThread(t->tid);
            }
        }
        if (g_preemptEnabled) {
            auto* prev = g_scheduler.currentThread();
            if (prev != nullptr && prev->isUser && (frame->cs & 3ULL) == 3ULL) {
                auto* next = g_scheduler.scheduleNext();
                switchToThread(prev, next);
                deliverPendingSignalFromInterrupt(prev, frame);
            } else if (prev != nullptr && !prev->isUser) {
                auto* next = g_scheduler.scheduleNext();
                switchToThread(prev, next);
            }
        }
        return;
    }

    if (frame->vector == victorios::arch::kVectorSpurious)
        return;

    if (frame->vector == victorios::arch::kVectorIpiTlbShootdown) {
        const uint64_t targetAddr = g_tlbShootdown.vaStart;
        if (targetAddr == 0ULL) {
            uint64_t cr3 = 0ULL;
            asm volatile("mov %%cr3, %0" : "=r"(cr3));
            asm volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
        } else {
            asm volatile("invlpg (%0)" : : "r"(targetAddr) : "memory");
        }
        g_tlbShootdown.acknowledge(currentCpuId());
        g_lapic.sendEndOfInterrupt();
        return;
    }

    if (frame->vector == victorios::arch::kVectorIpiReschedule) {
        const uint32_t cpuId = currentCpuId();
        __atomic_fetch_add(&g_cpuRescheduleIpiCount[cpuId], 1ULL, __ATOMIC_RELEASE);
        g_lapic.sendEndOfInterrupt();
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
        if (g_ioApicReady && gsi >= g_ioApic.gsiBase())
            (void)g_ioApic.maskPin(static_cast<uint8_t>(gsi - g_ioApic.gsiBase()));
        g_irqPendingCount[gsi] = g_irqPendingCount[gsi] + 1ULL;
        g_irqTotalCount[gsi] = g_irqTotalCount[gsi] + 1ULL;
        g_lapic.sendEndOfInterrupt();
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
        return;
    }

    if (frame->vector == victorios::arch::kVectorPageFault && g_activePageBackend != nullptr) {
        uint64_t cr2 = 0ULL;
        asm volatile("mov %%cr2, %0" : "=r"(cr2));
        auto* cur = g_scheduler.currentThread();
        if ((frame->errorCode & 3ULL) == 3ULL && cr2 < victorios::mm::kUserCanonicalLimit
            && cur != nullptr && cur->pml4Physical != 0ULL) {
            victorios::mm::UserAddressSpace<KernelPageBackend> cowSpace(*g_activePageBackend);
            if (cowSpace.resolveCowFault(cur->pml4Physical, cr2)) {
                const uint64_t pageVirt = cr2 & ~(victorios::mm::kPageSize4K - 1ULL);
                broadcastTlbShootdown(pageVirt);
                g_cowFaultCount = g_cowFaultCount + 1ULL;
                return;
            }
        }
        if ((frame->cs & 3ULL) == 3ULL) {
            const uint64_t stackMin = victorios::mm::kUserStackTop - kMaxUserStackBytes;
            if (cur != nullptr && cur->pml4Physical != 0ULL && (frame->errorCode & 1ULL) == 0ULL
                && cr2 >= stackMin && cr2 < victorios::mm::kUserStackTop) {
                const uint64_t pageVirt = cr2 & ~(victorios::mm::kPageSize4K - 1ULL);
                const uint64_t phys = g_activePageBackend->allocateZeroedFrame();
                victorios::mm::PageTableMapper<KernelPageBackend> mapper(*g_activePageBackend);
                if (phys != 0ULL
                    && mapper.mapPage4K(cur->pml4Physical, pageVirt, phys,
                        victorios::mm::kFlagUser | victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute)) {
                    asm volatile("invlpg (%0)" : : "r"(pageVirt) : "memory");
                    return;
                }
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
                (void)g_signalTables[cur->signalTableIdx].enqueueSignal(faultInfo);
                deliverPendingSignalFromInterrupt(cur, frame);
                return;
            }
        }
    }

    if ((frame->cs & 3ULL) == 3ULL
        && (frame->vector == 0ULL || frame->vector == 6ULL || frame->vector == 13ULL
            || frame->vector == 16ULL || frame->vector == 19ULL)) {
        auto* cur = g_scheduler.currentThread();
        if (cur != nullptr && cur->isUser && cur->signalTableIdx < kMaxSignalTables) {
            victorios::sys::PendingSigInfo faultInfo { };
            // Vectors 0 (#DE) and 16 (#MF x87) and 19 (#XM SSE) are SIGFPE.
            // Vector 6 (#UD) is SIGILL. Vector 13 (#GP) is SIGSEGV.
            faultInfo.sig = (frame->vector == 6ULL)
                ? victorios::sys::kSigNumIll
                : (frame->vector == 13ULL)
                ? victorios::sys::kSigNumSegv
                : victorios::sys::kSigNumFpe;
            faultInfo.code = 1;
            faultInfo.valueOrAddr = frame->rip;
            (void)g_signalTables[cur->signalTableIdx].enqueueSignal(faultInfo);
            deliverPendingSignalFromInterrupt(cur, frame);
            return;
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
    g_cpuTss[idx].rsp0 = reinterpret_cast<uint64_t>(g_apKernelStacks[idx] + sizeof(g_apKernelStacks[idx]));
    g_cpuTss[idx].ist1 = reinterpret_cast<uint64_t>(g_cpuIst1Stacks[idx] + sizeof(g_cpuIst1Stacks[idx]));
    g_cpuTss[idx].ist2 = reinterpret_cast<uint64_t>(g_cpuIst2Stacks[idx] + sizeof(g_cpuIst2Stacks[idx]));
    g_cpuTss[idx].ist3 = reinterpret_cast<uint64_t>(g_cpuIst3Stacks[idx] + sizeof(g_cpuIst3Stacks[idx]));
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
    writeMsr(victorios::abi::kMsrGsBase, reinterpret_cast<uint64_t>(&g_perCpu[idx]));
    writeMsr(victorios::abi::kMsrKernelGsBase, 0ULL);

    g_lapic.initialize(victorios::arch::kVectorSpurious);

    __atomic_store_n(&g_cpuOnline[idx], static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    __atomic_fetch_add(&g_onlineCpuCount, 1U, __ATOMIC_ACQ_REL);

    asm volatile("sti");
    bool lockTestDone = false;
    for (;;) {
        if (!lockTestDone && __atomic_load_n(&g_smpLockTestActive, __ATOMIC_ACQUIRE) != 0U) {
            for (uint64_t iter = 0ULL; iter < kSmpLockTestIterations; ++iter) {
                victorios::smp::ScopedLockGuard guard(g_smpTestLock);
                g_smpTestSharedCounter = g_smpTestSharedCounter + 1ULL;
            }
            lockTestDone = true;
            __atomic_fetch_add(&g_smpLockTestFinishedCpus, 1U, __ATOMIC_ACQ_REL);
        }
        asm volatile("hlt");
    }
}

/// @brief Boot enabled Application Processors (`AP`) from `ACPI` `MADT` and run `SMP` self-tests.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Kernel physical frame backend.
/// @param madtInfo Parsed `ACPI` `MADT` descriptor table.
inline void bringUpSmpProcessors(
    victorios::mm::PageTableMapper<victorios::kernel::KernelPageBackend>& mapper,
    victorios::kernel::KernelPageBackend& pageBackend,
    const victorios::hal::MadtInfo& madtInfo) noexcept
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
        if (trampBytes > 0U && trampBytes <= 0x0E00U
            && mapper.mapPage4K(g_kernelPml4Phys, kApTrampolinePhys, kApTrampolinePhys,
                victorios::mm::kFlagWritable)) {
            asm volatile("invlpg (%0)" : : "r"(kApTrampolinePhys) : "memory");
            auto* trampDst = static_cast<uint8_t*>(pageBackend.physToVirt(kApTrampolinePhys));
            for (size_t b = 0U; b < trampBytes; ++b)
                trampDst[b] = apTrampolineStart[b];

            auto* mailbox = static_cast<volatile uint64_t*>(pageBackend.physToVirt(kApMailboxPhys));
            for (uint32_t idx = 0U; idx < apTargetCount; ++idx) {
                const uint32_t cpuId = idx + 1U;
                const uint8_t targetApicId = apLapicIds[idx];
                g_cpuLapicIds[cpuId] = targetApicId;
                g_lapicToCpuId[targetApicId] = static_cast<uint8_t>(cpuId);

                mailbox[0] = g_kernelPml4Phys;
                mailbox[1] = reinterpret_cast<uint64_t>(
                    g_apKernelStacks[cpuId] + sizeof(g_apKernelStacks[cpuId]));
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
            asm volatile("mov %0, %%cr3" : : "r"(g_kernelPml4Phys) : "memory");
        }
    }

    const uint32_t online = __atomic_load_n(&g_onlineCpuCount, __ATOMIC_ACQUIRE);
    g_console.writeString("[VICTORIOS] SMP CPUs online: ");
    writeDecimalU32(online);
    g_console.writeChar('/');
    writeDecimalU32(g_configuredCpuCount);
    g_console.writeChar('\n');

    if (online > 1U) {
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

/// @brief Run C++23 microkernel initialization in the higher-half address space.
/// @param bootInfo Validated BootInfo structure from the UEFI bootloader.
extern "C" void kernelMain(const victorios::boot::BootInfo* bootInfo)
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

    victorios::mm::PhysicalAllocator pmm;
    if (!pmm.initialize(*bootInfo, g_pmmBitmap, 0ULL) || !pmm.attachRefCounts(g_pmmRefCounts, 0ULL)) {
        g_console.writeString("[VICTORIOS] PMM: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

    enableCpuSecurityFeatures();

    KernelPageBackend pageBackend {
        .allocator = victorios::types::NotNull<victorios::mm::PhysicalAllocator*>(pmm),
        .hhdmOffset = bootInfo->hhdmOffset,
    };
    g_kernelHhdmOffset = bootInfo->hhdmOffset;
    g_activePageBackend = &pageBackend;
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(pageBackend);

    g_kernelPml4Phys = bootInfo->pml4PhysicalBase;
    mapper.clearRootEntry(g_kernelPml4Phys, 0U);
    asm volatile("mov %0, %%cr3" : : "r"(g_kernelPml4Phys) : "memory");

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
    g_bootstrapThread.kernelStackTop = reinterpret_cast<uint64_t>(g_bootstrapRsp0Stack + sizeof(g_bootstrapRsp0Stack));
    g_bootstrapThread.pml4Physical = g_kernelPml4Phys;

    g_tss.rsp0 = g_bootstrapThread.kernelStackTop;
    g_tss.ist1 = reinterpret_cast<uint64_t>(g_cpuIst1Stacks[0] + sizeof(g_cpuIst1Stacks[0]));
    g_tss.ist2 = reinterpret_cast<uint64_t>(g_cpuIst2Stacks[0] + sizeof(g_cpuIst2Stacks[0]));
    g_tss.ist3 = reinterpret_cast<uint64_t>(g_cpuIst3Stacks[0] + sizeof(g_cpuIst3Stacks[0]));
    g_tss.iomapBase = sizeof(victorios::arch::Tss64);
    g_gdt.initialize(reinterpret_cast<uint64_t>(&g_tss));
    const auto gdtr = g_gdt.descriptor();
    loadGdtAndTss(&gdtr, victorios::arch::kSelectorTss);

    for (size_t i = 0U; i < victorios::arch::kIdtEntryCount; ++i) {
        uint8_t ist = 0U;
        if (i == victorios::arch::kVectorDoubleFault)
            ist = 1U;
        else if (i == victorios::arch::kVectorNmi)
            ist = 2U;
        else if (i == victorios::arch::kVectorMachineCheck)
            ist = 3U;
        g_idt.setGate(static_cast<uint8_t>(i), isrStubTable[i],
            victorios::arch::kSelectorKernelCode, victorios::arch::kIdtAttrInterruptGate, ist);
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

    bringUpSmpProcessors(mapper, pageBackend, madtInfo);

    // M3.2 Preemptive kernel thread verification.
    if (!g_scheduler.initialize(&g_bootstrapThread)) {
        g_console.writeString("[VICTORIOS] Preempt: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

    g_workerAThread.tid = 2ULL;
    g_workerAThread.kernelStackTop = reinterpret_cast<uint64_t>(g_workerAStack + sizeof(g_workerAStack));
    g_workerAThread.pml4Physical = g_kernelPml4Phys;
    g_workerAThread.savedRsp = victorios::sched::prepareKernelThreadStack(
        g_workerAThread.kernelStackTop,
        reinterpret_cast<uint64_t>(&kernelThreadTrampoline),
        reinterpret_cast<uint64_t>(&workerThreadEntry),
        0ULL);

    g_workerBThread.tid = 3ULL;
    g_workerBThread.kernelStackTop = reinterpret_cast<uint64_t>(g_workerBStack + sizeof(g_workerBStack));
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

    // M3.3 & M3.4 Fast syscall MSR setup, SSE2, and Ring-3 smoke test.
    enableSse2();
    writeMsr(victorios::abi::kMsrEfer,
        readMsr(victorios::abi::kMsrEfer) | victorios::abi::kEferSceBit | victorios::abi::kEferNxeBit);
    writeMsr(victorios::abi::kMsrStar,
        victorios::abi::encodeStarMsr(victorios::arch::kSelectorKernelCode, victorios::arch::kSelectorKernelData));
    writeMsr(victorios::abi::kMsrLstar, reinterpret_cast<uint64_t>(&syscallEntry));
    writeMsr(victorios::abi::kMsrFmask, victorios::abi::kFmaskValue);

    victorios::mm::UserAddressSpace<KernelPageBackend> userSpace(pageBackend);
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
    g_userThread.kernelStackTop = reinterpret_cast<uint64_t>(g_userKernelStack + sizeof(g_userKernelStack));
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

    // Milestone 4: load init.elf + client.elf and verify isolated capability IPC.
    const auto* initMod = bootInfo->findModule("init.elf");
    const auto* clientMod = bootInfo->findModule("client.elf");
    if (initMod == nullptr || clientMod == nullptr) {
        g_console.writeString("[VICTORIOS] M4 modules: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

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

    if (initPml4 == 0ULL || clientPml4 == 0ULL
        || !userSpace.loadElf64(initPml4, initSpan, initEntry)
        || !userSpace.mapUserStack(initPml4, victorios::mm::kUserStackTop, 2U)
        || !userSpace.loadElf64(clientPml4, clientSpan, clientEntry)
        || !userSpace.mapUserStack(clientPml4, victorios::mm::kUserStackTop, 2U)) {
        g_console.writeString("[VICTORIOS] M4 ELF64: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }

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
    g_initThread.schedPolicy = victorios::sched::kSchedRr;
    g_initThread.schedPriority = victorios::sched::kSchedPriorityMax;
    g_initThread.pml4Physical = initPml4;
    g_initThread.userEntry = initEntry;
    g_initThread.userStackTop = victorios::mm::kUserStackTop - 8ULL;
    g_initThread.rootCNode = &g_initCNode;
    g_initThread.kernelStackTop = reinterpret_cast<uint64_t>(g_initKernelStack + sizeof(g_initKernelStack));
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
    g_clientThread.kernelStackTop = reinterpret_cast<uint64_t>(g_clientKernelStack + sizeof(g_clientKernelStack));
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

    // Seed kernel CLOCK_REALTIME from hardware CMOS Real-Time Clock (RTC).
    int64_t rtcEpoch = 0LL;
    if (victorios::hal::CmosRtc<victorios::hal::X86PortIo>::readEpochSeconds(rtcEpoch)) {
        setKernelRealtime(rtcEpoch, 0LL);
        g_console.writeString("[VICTORIOS] CMOS RTC: OK\n");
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
                g_console.writeString("[VICTORIOS] PCI AHCI: OK\n");
            } else {
                g_blkMmioFrameId = 0ULL;
                g_blkDmaFrameId = 0ULL;
            }
        }
    }

    // Milestone 5: launch drv.elf, blk.elf, vfs.elf, net.elf, posix.elf, and m5client.elf with shared MemoryFrames.
    const auto* drvMod = bootInfo->findModule("drv.elf");
    const auto* blkMod = bootInfo->findModule("blk.elf");
    const auto* vfsMod = bootInfo->findModule("vfs.elf");
    const auto* netMod = bootInfo->findModule("net.elf");
    const auto* posixMod = bootInfo->findModule("posix.elf");
    const auto* m5ClientMod = bootInfo->findModule("m5client.elf");
    const auto* ramdiskMod = bootInfo->findModule("ramdisk.tar");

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
    uint64_t ramdiskFrameId = 0ULL;

    const uint64_t clientPosixPhys = pageBackend.allocateZeroedFrame();
    const uint64_t posixVfsPhys = pageBackend.allocateZeroedFrame();
    const uint64_t vfsDrvPhys = pageBackend.allocateZeroedFrame();
    const uint64_t posixNetPhys = pageBackend.allocateZeroedFrame();
    const uint64_t vfsBlkPhys = pageBackend.allocateZeroedFrame();

    if (blkMod == nullptr || ramdiskMod == nullptr || clientPosixPhys == 0ULL
        || posixVfsPhys == 0ULL || vfsDrvPhys == 0ULL || posixNetPhys == 0ULL
        || vfsBlkPhys == 0ULL
        || g_objectTable.createEndpoint(drvEpId) == nullptr
        || g_objectTable.createEndpoint(blkEpId) == nullptr
        || g_objectTable.createEndpoint(vfsEpId) == nullptr
        || g_objectTable.createEndpoint(netEpId) == nullptr
        || g_objectTable.createEndpoint(posixEpId) == nullptr
        || !g_objectTable.registerFrame(clientPosixPhys, victorios::mm::kPageSize4K, clientPosixFrameId)
        || !g_objectTable.registerFrame(posixVfsPhys, victorios::mm::kPageSize4K, posixVfsFrameId)
        || !g_objectTable.registerFrame(vfsDrvPhys, victorios::mm::kPageSize4K, vfsDrvFrameId)
        || !g_objectTable.registerFrame(posixNetPhys, victorios::mm::kPageSize4K, posixNetFrameId)
        || !g_objectTable.registerFrame(vfsBlkPhys, victorios::mm::kPageSize4K, vfsBlkFrameId)
        || !g_objectTable.registerFrame(
            ramdiskMod->physicalBase, ramdiskMod->sizeBytes, ramdiskFrameId)) {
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
            &g_m5CNodes[0], g_m5KernelStacks[0], sizeof(g_m5KernelStacks[0]))
        || !initUserModuleThread(g_m5Threads[1], 11ULL, userSpace, g_kernelPml4Phys, blkMod,
            &g_m5CNodes[1], g_m5KernelStacks[1], sizeof(g_m5KernelStacks[1]))
        || !initUserModuleThread(g_m5Threads[2], 12ULL, userSpace, g_kernelPml4Phys, vfsMod,
            &g_m5CNodes[2], g_m5KernelStacks[2], sizeof(g_m5KernelStacks[2]))
        || !initUserModuleThread(g_m5Threads[3], 13ULL, userSpace, g_kernelPml4Phys, netMod,
            &g_m5CNodes[3], g_m5KernelStacks[3], sizeof(g_m5KernelStacks[3]))
        || !initUserModuleThread(g_m5Threads[4], 14ULL, userSpace, g_kernelPml4Phys, posixMod,
            &g_m5CNodes[4], g_m5KernelStacks[4], sizeof(g_m5KernelStacks[4]))
        || !initUserModuleThread(g_m5Threads[5], 15ULL, userSpace, g_kernelPml4Phys, m5ClientMod,
            &g_m5CNodes[5], g_m5KernelStacks[5], sizeof(g_m5KernelStacks[5]))) {
        g_console.writeString("[VICTORIOS] M5 load: FAIL\n");
        shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
    }
    g_m5Threads[5].ipcFramePhys = clientPosixPhys;
    for (size_t s = 0U; s < 5U; ++s) {
        g_m5Threads[s].schedPolicy = victorios::sched::kSchedRr;
        g_m5Threads[s].schedPriority = victorios::sched::kSchedPriorityMax;
    }
    for (size_t i = 0U; i < 6U; ++i)
        g_m5Threads[i].signalTableIdx = allocateSignalTable();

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

    // Milestone 6: run native libc smoke test and sovereign /bin/sh from ramdisk.tar.
    for (size_t s = 0U; s < victorios::kernel::kMaxClientPoolSlots; ++s) {
        g_clientPoolFrames[s] = pageBackend.allocateZeroedFrame();
        if (g_clientPoolFrames[s] == 0ULL
            || !g_objectTable.registerFrame(
                g_clientPoolFrames[s], victorios::mm::kPageSize4K, g_clientPoolFrameIds[s])) {
            g_console.writeString("[VICTORIOS] M6 pool: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
    }

    const victorios::types::Span<const uint8_t> tarSpan(
        reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(ramdiskMod->virtualAddress)),
        static_cast<size_t>(ramdiskMod->sizeBytes));
    g_ramdiskTarSpan = tarSpan;
    victorios::fs::TarEntryView libcEntry { };
    if (victorios::fs::TarArchive::findEntry(tarSpan, "bin/hello_libc.elf", libcEntry)) {
        const victorios::types::StringView helloArgv[] = { "/bin/hello_libc.elf" };
        const victorios::types::StringView helloEnvp[] = { "PATH=/bin", "HOME=/" };
        if (!victorios::kernel::runM6Program(pageBackend, userSpace, drvMod, blkMod, vfsMod, netMod,
                posixMod, ramdiskFrameId, libcEntry.data, helloArgv, helloEnvp)) {
            g_console.writeString("[VICTORIOS] libc smoke: FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
        if (g_cowForkCount > 0ULL && g_cowFaultCount > 0ULL)
            g_console.writeString("[VICTORIOS] CoW fork: OK\n");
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
                posixMod, ramdiskFrameId, xcuEntry.data, xcuArgv, xcuEnvp)) {
            g_console.writeString("[VICTORIOS] M6 self-test FAIL\n");
            shutdownWithExitCode(victorios::hal::kQemuExitFailureCode);
        }
        g_console.writeString("[VICTORIOS] M6 self-test PASS\n");
    }

    shutdownWithExitCode(victorios::hal::kQemuExitSuccessCode);
}
