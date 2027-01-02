#pragma once

#include "KernelBackends.hpp"

/// @brief Core microkernel state container, lock-stripe selector, and CPU helpers.
namespace victorios::kernel {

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
    /// @brief Atomic flag enabling per-voter `BlkOp::WriteSectors` staging inside `TMR` rounds.
    uint8_t votedVfsStagingWrites { 0U };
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
    /// @brief Global interrupt-safe lock protecting console output across cores.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> consoleLock {};
    /// @brief Global interrupt-safe lock protecting the forward-secure audit chain (`L7`).
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L7_HardwareIo, X86IrqPolicy> auditLock {};
    /// @brief Interrupt-safe spinlock used for the boot-time `SMP` contention self-test.
    victorios::smp::IrqSpinLock<victorios::smp::LockLevel::L4_Scheduler, X86IrqPolicy> smpTestLock {};

    /// @brief Global `HHDM` virtual base offset for physical `ACPI` table reads.
    uint64_t kernelHhdmOffset { 0ULL };
    /// @brief Active kernel root Page Map Level 4 (PML4) physical address.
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
    /// @brief Physical base address of the Intel VT-d interrupt remapping table.
    uint64_t iommuIrTablePhys { 0ULL };
    /// @brief True when all probed Intel VT-d units advertise `ECAP.C`.
    bool iommuAllCoherent { false };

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
    /// @brief True when `CPUID` advertises `RDRAND` instruction support.
    bool hasRdrand { false };
    /// @brief Non-zero when `CPUID` reports `RDSEED` instruction support.
    bool hasRdseed { false };
    /// @brief True when `CPUID` advertises both `MCE` and `MCA` support.
    bool hasMca { false };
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
    /// @brief Root capability table owned by optional `ironduke.elf`.
    victorios::ipc::CNode ironDukeCNode {};
    /// @brief Thread Control Block for optional `ironduke.elf`.
    victorios::sched::ThreadControlBlock ironDukeThread {};
    /// @brief True when optional `ironduke.elf` is active in the current `M6` pass.
    bool ironDukeActive { false };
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
