package VictoriosSmpArchitecture {
    doc /* SMP topology, per-CPU state, lock hierarchy, AP boot, and TLB shootdown models. */
    private import ScalarValues::*;

    enum def LockKind {
        doc /* Kernel spinlock interrupt-masking discipline. */
        IrqSpinLock;
        SpinLock;
    }

    enum def LockLevel {
        doc /* Strict ascending global kernel lock hierarchy levels. */
        L1_ProcessTable;
        L2_AddressSpace;
        L2b_TlbShootdown;
        L3_EndpointAndFutex;
        L4_Scheduler;
        L5_KernelHeap;
        L6_PhysicalAllocator;
        L7_HardwareIo;
    }

    enum def IpiVector {
        doc /* Inter-processor interrupt vector assignments. */
        RescheduleIpi;
        TlbShootdownIpi;
        HaltIpi;
    }

    part def PerCpuState {
        doc /* Per-CPU state isolated via GS base and SWAPGS, tracking g_cpuFpuOwner, g_cpuPcidCr3, and g_cpuActiveFsBase. */
        attribute cpuId : Integer;
        attribute lapicId : Integer;
        attribute isBsp : Boolean;
        attribute kernelRspOffset : Integer = 0;
        attribute userRspScratchOffset : Integer = 8;
        attribute cpuIdOffset : Integer = 16;
        attribute tracksActiveCr3 : Boolean = true;
        attribute istDoubleFault : Integer = 1;
        attribute istNmi : Integer = 2;
        attribute istMachineCheck : Integer = 3;
        attribute istDebug : Integer = 4;
        attribute hasKernelStackGuardPage : Boolean = true;
        attribute hasLazyFxsaveArea : Boolean = true;
    }

    part def SmpTopology {
        doc /* Hardware limits matching include/victorios/hal/AcpiMadt.hpp. */
        attribute maxCpus : Integer = 16;
        attribute maxIoApics : Integer = 4;
        attribute maxIsos : Integer = 16;
        part bsp : PerCpuState;
        part aps : PerCpuState[0..15];
    }

    part def KernelLockHierarchy {
        doc /*
         * Strict acyclic global lock order:
         * L1_ProcessTable < L2_AddressSpace < L3_EndpointAndFutex <
         * L4_Scheduler < L5_KernelHeap < L6_PhysicalAllocator < L7_HardwareIo.
         * Per-endpoint g_endpointLocks[kMaxEndpoints] sit at L3_EndpointAndFutex;
         * kernel paths never hold two L3 locks simultaneously.
         * Non-IRQ striped g_vmLocks[16] precede g_tlbShootdownLock at L2b_TlbShootdown with IF=1;
         * kernel paths never hold two stripes simultaneously.
         * Per-CNode seqlock m_writeSeq enables lock-free capability snapshots on IPC lookup.
         * L5_KernelHeap cnodeLock serialises CNode writers and capability-granting IPC.
         * Pre-disabled IrqSpinLock guards avoid redundant flag saves inside IF=0 sections.
         * Register-only syscalls (GetTid, GetTicks, IpcCallFast, IpcReplyRecvFast) run with IF=0.
         * Non-IRQ g_execLock serialises ExecImage loading at L1_ProcessTable with IF=1.
         * g_consoleLock serialises WriteDebug console output at L7_HardwareIo.
         * Scheduler tracks per-CPU idle and current threads, guarding handoff via onCpu.
         * Direct-switch IPC handoff skips run queues when the peer is eligible on the current CPU.
         * Deferred same-CPU server FPU ownership pins live FPU state via fpuOwnerCpu until flush.
         * Epoch-gated reclaimPendingAddressSpaces() skips lock acquisition when g_reclaimEpoch matches.
         * Adaptive CPU 0 co-scheduling keeps single pipelines local and offloads queued bursts to APs.
         * True blocking WaitTid sleeps under g_schedLock until child exit or deliverable signal.
         * PerCpuRunQueue work stealing skips pinned pinToBsp, active onCpu, and foreign-FPU threads.
         * System servers separate isProtectedServer (signal/kill immunity, server PCID, no lazy user FPU) from pinToBsp (BSP-only execution).
         * drv.elf and blk.elf run with pinToBsp = false for direct handoff from AP workers; init.elf keeps pinToBsp = true.
         * Non-blocking IrqWait uses per-CNode seqlock lookup and atomic irqPendingCount reads before taking schedLock or ioApicLock.
         * Endpoint receive queues select CPU-local waiting workers via popMatchingCpu() with FIFO fallback.
         * Multi-worker Ring-3 servers follow a strict three-level lock order:
         * S1_ProcTable (UserRwLock) < S2_PerProc (UserSpinMutex) < S3_LocalIpc (pipe/unix/file-lock/SysV).
         * Server threads never hold S1, S2, or S3 locks across blocking downstream IPC or WaitPid calls.
         * AP cores schedule non-server Ring-3 user threads with local LAPIC timers and IPI kicks.
         * Broadcast TLB shootdowns invalidate matching peer PCID cache entries via Dekker ordering.
         * Interrupt handlers acquire only IrqSpinLock locks in strict ascending
         * order (L1_ProcessTable < L4_Scheduler < L7_HardwareIo).
         */
        attribute processTableKind : LockKind = LockKind::IrqSpinLock;
        attribute addressSpaceKind : LockKind = LockKind::SpinLock;
        attribute endpointAndFutexKind : LockKind = LockKind::IrqSpinLock;
        attribute schedulerKind : LockKind = LockKind::IrqSpinLock;
        attribute kernelHeapKind : LockKind = LockKind::IrqSpinLock;
        attribute physicalAllocatorKind : LockKind = LockKind::IrqSpinLock;
        attribute hardwareIoKind : LockKind = LockKind::IrqSpinLock;
    }

    action def ApBootstrapSequence {
        doc /* Multi-core AP startup sequence executed by the BSP via LAPIC INIT/SIPI. */
        action parseAcpiMadt;
        action stageApTrampoline;
        action sendInitIpi;
        action sendStartupIpi;
        action apEnterLongMode;
        action apEnableSecurityAndGs;
        action apSignalOnline;

        first parseAcpiMadt then stageApTrampoline;
        first stageApTrampoline then sendInitIpi;
        first sendInitIpi then sendStartupIpi;
        first sendStartupIpi then apEnterLongMode;
        first apEnterLongMode then apEnableSecurityAndGs;
        first apEnableSecurityAndGs then apSignalOnline;
    }

    action def TlbShootdownProtocol {
        doc /* Synchronous batched range IPI TLB shootdown with active-CR3 peer filtering before freeing or changing shared page mappings. */
        action acquireAddressSpaceLock;
        action updatePageTables;
        action filterPeersByActiveCr3;
        action publishShootdownState;
        action sendTlbShootdownIpi;
        action waitTargetAcksWithReentrancy;
        action releaseAndReclaimFrames;

        first acquireAddressSpaceLock then updatePageTables;
        first updatePageTables then filterPeersByActiveCr3;
        first filterPeersByActiveCr3 then publishShootdownState;
        first publishShootdownState then sendTlbShootdownIpi;
        first sendTlbShootdownIpi then waitTargetAcksWithReentrancy;
        first waitTargetAcksWithReentrancy then releaseAndReclaimFrames;
    }
}
