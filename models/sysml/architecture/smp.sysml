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
        doc /* Per-CPU state isolated via GS base and SWAPGS. */
        attribute cpuId : Integer;
        attribute lapicId : Integer;
        attribute isBsp : Boolean;
        attribute kernelRspOffset : Integer = 0;
        attribute userRspScratchOffset : Integer = 8;
        attribute istDoubleFault : Integer = 1;
        attribute istNmi : Integer = 2;
        attribute istMachineCheck : Integer = 3;
        attribute istDebug : Integer = 4;
        attribute hasKernelStackGuardPage : Boolean = true;
        attribute hasEagerFxsaveArea : Boolean = true;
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
         * When locking two per-CPU run queues, acquire in ascending cpuId order.
         * Interrupt handlers acquire only IrqSpinLock locks in strict ascending
         * order (L1_ProcessTable < L4_Scheduler < L7_HardwareIo).
         * Dedicated g_execLock serializes ExecImage buffer hashing and ELF loading before address-space switches.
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
        doc /* Synchronous IPI TLB shootdown before freeing or changing shared page mappings. */
        action acquireAddressSpaceLock;
        action updatePageTables;
        action publishShootdownState;
        action sendTlbShootdownIpi;
        action waitTargetAcksWithReentrancy;
        action releaseAndReclaimFrames;

        first acquireAddressSpaceLock then updatePageTables;
        first updatePageTables then publishShootdownState;
        first publishShootdownState then sendTlbShootdownIpi;
        first sendTlbShootdownIpi then waitTargetAcksWithReentrancy;
        first waitTargetAcksWithReentrancy then releaseAndReclaimFrames;
    }
}
