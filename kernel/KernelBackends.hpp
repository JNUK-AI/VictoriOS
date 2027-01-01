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
#include "victorios/sys/ForwardSecureAudit.hpp"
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

/// @brief Core microkernel constants, assembly helpers, and page/heap backend adapters.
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
inline constexpr size_t kMaxPendingDestroyPml4s = 512U;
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

/// @brief Upper physical ceiling covered by the kernel `HHDM` direct-map window (`4 GB`).
inline constexpr uint64_t kHhdmMappedCeilingPhys = 0x100000000ULL;

/// @brief Read-only physical memory reader translating `ACPI` table addresses via `HHDM`. @satisfies
/// VICTORIOS-SMP-001-13
struct KernelPhysReader {
    /// @brief Validate `[phys, phys + byteLen)` inside the `HHDM` window and return a read-only pointer.
    /// @param phys Physical starting byte address.
    /// @param byteLen Non-zero span length in bytes.
    /// @return Read-only virtual pointer, or nullptr when zero, wrapping, or past `kHhdmMappedCeilingPhys`.
    static const void* readSpan(uint64_t phys, size_t byteLen) noexcept
    {
        const uint64_t hhdm = kernelHhdmOffset();
        if ((phys == 0ULL) || (byteLen == 0U) || (hhdm == 0ULL)) {
            return nullptr;
        }
        const uint64_t end = phys + static_cast<uint64_t>(byteLen);
        if ((end < phys) || (end > kHhdmMappedCeilingPhys)) {
            return nullptr;
        }
        return addrToConstPtr<void>(phys + hhdm);
    }

    /// @brief Convert a lower-4 GB physical address to a read-only `HHDM` pointer.
    /// @param phys Physical address to inspect.
    /// @return Read-only virtual pointer, or nullptr when zero or uninitialised.
    static const void* readPtr(uint64_t phys) noexcept
    {
        return readSpan(phys, 1U);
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

/// @brief Heap page provider backed by PageTableMapper and KernelPageBackend. @satisfies VICTORIOS-SMP-001-13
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

} // namespace victorios::kernel
