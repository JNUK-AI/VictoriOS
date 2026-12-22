package VictoriosTraceability {
    doc /* Verification traceability cases linking every requirement to proofs and tests. */
    private import VictoriosNormativeRef::*;
    private import VictoriosMicrokernelRequirements::*;
    private import VictoriosSmpRequirements::*;
    private import VictoriosServerRequirements::*;
    private import VictoriosPosix2024Requirements::*;
    private import VictoriosPosix2024XcuRequirements::*;
    private import VictoriosTcbAssumptions::*;

    verification def TraceSecMem001 {
        doc /* Traces requirement VICTORIOS-SEC-MEM-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-MEM-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/mm/PageTable.hpp, include/victorios/mm/Layout.hpp, kernel/MemoryOps.cpp";
            smtProof = "verification/smt/page_table_proof.py";
            bmcProof = "verification/bmc/page_table_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PageTableTest.cpp";
        }
        objective {
            verify requirement req : MemoryProtectionAndHardening;
        }
    }

    verification def TraceSecMem002 {
        doc /* Traces requirement VICTORIOS-SEC-MEM-002 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-MEM-002";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/abi/Syscall.hpp";
            smtProof = "verification/smt/syscall_bounds_proof.py";
            bmcProof = "verification/bmc/syscall_abi_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SyscallTest.cpp";
        }
        objective {
            verify requirement req : VerifiedUserCopyBoundary;
        }
    }

    verification def TraceSecMem003 {
        doc /* Traces requirement VICTORIOS-SEC-MEM-003 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-MEM-003";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/mm/Zeroize.hpp, include/victorios/types/Freestanding.hpp, include/victorios/types/Ownership.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/zeroization_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SmpPrimitivesTest.cpp";
        }
        objective {
            verify requirement req : MemoryAndStateZeroization;
        }
    }

    verification def TraceSecRes001 {
        doc /* Traces requirement VICTORIOS-SEC-RES-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-RES-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/mm/KernelHeap.hpp";
            smtProof = "verification/smt/kernel_heap_proof.py";
            bmcProof = "verification/bmc/kernel_heap_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/KernelHeapTest.cpp";
        }
        objective {
            verify requirement req : FailClosedAndBoundedKernel;
        }
    }

    verification def TraceSecDisp001 {
        doc /* Traces requirement VICTORIOS-SEC-DISP-001 to DispatchGuards, BMC proof, and host test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-DISP-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/DispatchGuards.hpp, include/victorios/sys/InitSupervision.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/dispatch_guards_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PosixCoreTest.cpp";
        }
        objective {
            verify requirement req : VerifiedDispatchGuards;
        }
    }

    verification def TraceSecIommu001 {
        doc /* Traces requirement VICTORIOS-SEC-IOMMU-001 to IommuVtd, SMT proof, BMC proof, and host test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-IOMMU-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/hal/IommuVtd.hpp";
            smtProof = "verification/smt/iommu_vtd_proof.py";
            bmcProof = "verification/bmc/iommu_vtd_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/IommuVtdTest.cpp";
        }
        objective {
            verify requirement req : IommuDmaConfinement;
        }
    }

    verification def TraceMm001 {
        doc /* Traces requirement VICTORIOS-MM-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MM-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/mm/PhysicalAllocator.hpp";
            smtProof = "verification/smt/phys_alloc_proof.py";
            bmcProof = "verification/bmc/phys_alloc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PhysicalAllocatorTest.cpp";
        }
        objective {
            verify requirement req : PhysicalAllocatorDisjointness;
        }
    }

    verification def TraceMm002 {
        doc /* Traces requirement VICTORIOS-MM-002 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MM-002";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/mm/UserSpace.hpp, include/victorios/mm/SharedRegion.hpp";
            smtProof = "verification/smt/userspace_proof.py";
            bmcProof = "verification/bmc/userspace_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/UserSpaceTest.cpp";
        }
        objective {
            verify requirement req : PageTableAndCowInvariants;
        }
    }

    verification def TraceIpc001 {
        doc /* Traces requirement VICTORIOS-IPC-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IPC-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/ipc/Endpoint.hpp, include/victorios/ipc/CNode.hpp, include/victorios/ipc/Capability.hpp, include/victorios/ipc/ObjectTable.hpp, include/victorios/ipc/ServiceProtocol.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/endpoint_bmc.cpp";
            tlaModel = "verification/tla/IpcRendezvous.tla";
            runtimeTest = "tests/host/EndpointTest.cpp";
        }
        objective {
            verify requirement req : SynchronousEndpointRendezvous;
        }
    }

    verification def TraceAbi001 {
        doc /* Traces requirement VICTORIOS-ABI-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-ABI-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/abi/Syscall.hpp, userspace/lib/MemoryOps.cpp, userspace/lib/SyscallStubs.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/syscall_abi_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SyscallTest.cpp";
        }
        objective {
            verify requirement req : SyscallEntryAndFrameAbi;
        }
    }

    verification def TraceElf001 {
        doc /* Traces requirement VICTORIOS-ELF-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-ELF-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 3";
            component = "include/victorios/elf/Elf64.hpp, include/victorios/elf/AuxVector.hpp, include/victorios/elf/DynamicSection.hpp, include/victorios/elf/LinkMap.hpp, include/victorios/elf/LoaderOps.hpp, include/victorios/elf/RelocateOps.hpp, include/victorios/elf/SymbolHash.hpp, include/victorios/elf/TlsOps.hpp, include/victorios/elf/UserStack.hpp, libc/src/loader/LoaderAdopt.cpp, libc/src/loader/LoaderCore.cpp, libc/src/loader/LoaderCore.hpp";
            smtProof = "verification/smt/elf_reloc_proof.py";
            bmcProof = "verification/bmc/elf64_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/Elf64Test.cpp";
        }
        objective {
            verify requirement req : Elf64AndTlsValidation;
        }
    }

    verification def TraceSmp001 {
        doc /* Traces requirement VICTORIOS-SMP-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SMP-001";
            subsystem = "SMP";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/hal/AcpiMadt.hpp, include/victorios/boot/BootInfo.hpp, include/victorios/hal/IoApic.hpp, include/victorios/hal/PortIo.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/acpi_madt_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/AcpiIoApicTest.cpp";
        }
        objective {
            verify requirement req : AcpiMadtCpuDiscovery;
        }
    }

    verification def TraceSmp002 {
        doc /* Traces requirement VICTORIOS-SMP-002 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SMP-002";
            subsystem = "SMP";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/hal/LocalApic.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/lapic_bmc.cpp";
            tlaModel = "verification/tla/SmpBoot.tla";
            runtimeTest = "tests/host/LocalApicTest.cpp";
        }
        objective {
            verify requirement req : ApInitSipiBootstrap;
        }
    }

    verification def TraceSmp003 {
        doc /* Traces requirement VICTORIOS-SMP-003 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SMP-003";
            subsystem = "SMP";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/arch/x86_64/Descriptors.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/descriptors_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/DescriptorsTest.cpp";
        }
        objective {
            verify requirement req : PerCpuStateAndIstStacks;
        }
    }

    verification def TraceSmp004 {
        doc /* Traces requirement VICTORIOS-SMP-004 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SMP-004";
            subsystem = "SMP";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/smp/SpinLock.hpp";
            smtProof = "verification/smt/lock_order_proof.py";
            bmcProof = "verification/bmc/spinlock_bmc.cpp";
            tlaModel = "verification/tla/SpinLockOrder.tla";
            runtimeTest = "tests/host/SmpPrimitivesTest.cpp";
        }
        objective {
            verify requirement req : TypedSpinLocksAndHierarchy;
        }
    }

    verification def TraceSmp005 {
        doc /* Traces requirement VICTORIOS-SMP-005 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SMP-005";
            subsystem = "SMP";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/smp/TlbShootdown.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/tlb_shootdown_bmc.cpp";
            tlaModel = "verification/tla/TlbShootdownTso.tla";
            runtimeTest = "tests/host/SmpPrimitivesTest.cpp";
        }
        objective {
            verify requirement req : SynchronousTlbShootdown;
        }
    }

    verification def TraceSmp006 {
        doc /* Traces requirement VICTORIOS-SMP-006 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SMP-006";
            subsystem = "SMP";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sched/Thread.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/fpu_state_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SchedulerTest.cpp";
        }
        objective {
            verify requirement req : EagerFxsaveContextSwitch;
        }
    }

    verification def TraceSmp007 {
        doc /* Traces requirement VICTORIOS-SMP-007 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SMP-007";
            subsystem = "SMP";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sched/Scheduler.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/scheduler_bmc.cpp";
            tlaModel = "verification/tla/FutexLiveness.tla";
            runtimeTest = "tests/host/SchedulerTest.cpp";
        }
        objective {
            verify requirement req : SmpSchedulerAndSysconf;
        }
    }

    verification def TraceSrvInit001 {
        doc /* Traces requirement VICTORIOS-SRV-INIT-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-INIT-001";
            subsystem = "Server";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/init/InitMain.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/init_supervision_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : InitServerSupervision;
        }
    }

    verification def TraceSrvVfs001 {
        doc /* Traces requirement VICTORIOS-SRV-VFS-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-VFS-001";
            subsystem = "Server";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/vfs/VfsMain.cpp, include/victorios/fs/Ext2Fs.hpp, include/victorios/fs/Pipe.hpp, include/victorios/fs/TarArchive.hpp, include/victorios/fs/VfsCore.hpp, include/victorios/sys/FileLockTable.hpp, include/victorios/sys/ProcFs.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/vfs_ipc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/VfsTest.cpp";
        }
        objective {
            verify requirement req : VfsPathnameAndDacSafety;
        }
    }

    verification def TraceSrvPosix001 {
        doc /* Traces requirement VICTORIOS-SRV-POSIX-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-POSIX-001";
            subsystem = "Server";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/posix/PosixMain.cpp, include/victorios/sys/Credentials.hpp, include/victorios/sys/LoopbackSocket.hpp, include/victorios/sys/PosixMqTable.hpp, include/victorios/sys/ProcessTable.hpp, include/victorios/sys/Pty.hpp, include/victorios/sys/SignalState.hpp, include/victorios/sys/SysvIpc.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/posix_ipc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PosixCoreTest.cpp";
        }
        objective {
            verify requirement req : PosixServerStateMachines;
        }
    }

    verification def TraceSrvNet001 {
        doc /* Traces requirement VICTORIOS-SRV-NET-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-NET-001";
            subsystem = "Server";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/net/NetMain.cpp, include/victorios/hal/E1000Nic.hpp, include/victorios/hal/Pci.hpp, include/victorios/net/NetProtocols.hpp, include/victorios/net/NetStack.hpp, libc/src/net/Resolver.cpp, libc/src/net/Socket.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/net_ipc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/NetStackTest.cpp";
        }
        objective {
            verify requirement req : NetServerProtocolSafety;
        }
    }

    verification def TraceSrvBlk001 {
        doc /* Traces requirement VICTORIOS-SRV-BLK-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-BLK-001";
            subsystem = "Server";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/blk/BlkMain.cpp, include/victorios/hal/AhciBlock.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/blk_ipc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/AhciBlockTest.cpp";
        }
        objective {
            verify requirement req : BlkServerAhciSafety;
        }
    }

    verification def TraceSrvDrv001 {
        doc /* Traces requirement VICTORIOS-SRV-DRV-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SRV-DRV-001";
            subsystem = "Server";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/drv/DriverMain.cpp, include/victorios/hal/CmosRtc.hpp, include/victorios/hal/SerialConsole.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/drv_ipc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SerialConsoleTest.cpp";
        }
        objective {
            verify requirement req : DrvServerHardwareIsolation;
        }
    }

    verification def TracePosix2024Ftm001 {
        doc /* Traces requirement POSIX-2024-FTM-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-FTM-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "libc/include/features.h";
            smtProof = "";
            bmcProof = "verification/bmc/posix2024_ftm_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_conformance.py";
        }
        objective {
            verify requirement req : FeatureTestMacros;
        }
    }

    verification def TracePosix2024Rem001 {
        doc /* Traces requirement POSIX-2024-REM-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-REM-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "libc/include";
            smtProof = "";
            bmcProof = "verification/bmc/posix2024_rem_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_conformance.py";
        }
        objective {
            verify requirement req : RemovedIssue7Interfaces;
        }
    }

    verification def TracePosix2024C17001 {
        doc /* Traces requirement POSIX-2024-C17-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-C17-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "libc/include, include/victorios/libc/Allocator.hpp, include/victorios/libc/FenvOps.hpp, include/victorios/libc/MathOps.hpp, include/victorios/libc/PrintfScanf.hpp, include/victorios/libc/Runtime.hpp, include/victorios/libc/StdioCore.hpp, libc/src/crt/Entry.cpp, libc/src/crt/Runtime.cpp, libc/src/ipc/IpcClient.cpp, libc/src/ipc/IpcClient.hpp, libc/src/math/Fenv.cpp, libc/src/math/Math.cpp, libc/src/stdio/Stdio.cpp, libc/src/stdlib/Malloc.cpp, libc/src/stdlib/Stdlib.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/posix2024_c17_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/LibcPhase1Test.cpp";
        }
        objective {
            verify requirement req : IsoC17Headers;
        }
    }

    verification def TracePosix2024C17002 {
        doc /* Traces requirement POSIX-2024-C17-002 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-C17-002";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "include/victorios/libc/StdlibOps.hpp, include/victorios/libc/Allocator.hpp, libc/src/stdlib/Malloc.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/stdlib_ops_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/LibcAllocatorStdlibTest.cpp";
        }
        objective {
            verify requirement req : IsoC17Functions;
        }
    }

    verification def TracePosix2024Str001 {
        doc /* Traces requirement POSIX-2024-STR-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-STR-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "include/victorios/libc/StringOps.hpp, include/victorios/libc/IconvOps.hpp, include/victorios/libc/LocaleOps.hpp, include/victorios/libc/PatternOps.hpp, include/victorios/libc/SearchOps.hpp, include/victorios/libc/SyslogOps.hpp, include/victorios/libc/TimeAndPath.hpp, include/victorios/libc/WordexpOps.hpp, include/victorios/libc/PrintfScanf.hpp, include/victorios/libc/StdioCore.hpp, libc/src/locale/Iconv.cpp, libc/src/locale/Locale.cpp, libc/src/posix/Search.cpp, libc/src/posix/Syslog.cpp, libc/src/posix/Wordexp.cpp, libc/src/stdio/Stdio.cpp, libc/src/string/String.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/string_ops_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/LibcStringTest.cpp";
        }
        objective {
            verify requirement req : BoundedStringAndMemoryApis;
        }
    }

    verification def TracePosix2024Fd001 {
        doc /* Traces requirement POSIX-2024-FD-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-FD-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "include/victorios/sys/FdTable.hpp, libc/src/posix/Fs.cpp, libc/src/posix/Mntent.cpp, libc/src/posix/Process.cpp, libc/src/posix/TtyPty.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/fdtable_clofork_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PosixCoreTest.cpp";
        }
        objective {
            verify requirement req : CloseOnForkFlags;
        }
    }

    verification def TracePosix2024Fd002 {
        doc /* Traces requirement POSIX-2024-FD-002 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-FD-002";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "userspace/posix/PosixMain.cpp, libc/src/posix/Spawn.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/atomic_fd_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_conformance.py";
        }
        objective {
            verify requirement req : AtomicFdCreationApis;
        }
    }

    verification def TracePosix2024Fs001 {
        doc /* Traces requirement POSIX-2024-FS-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-FS-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "include/victorios/libc/SpawnOps.hpp, include/victorios/libc/FtwOps.hpp, libc/src/posix/Ftw.cpp, libc/src/posix/Misc.cpp, libc/src/posix/Mq.cpp, libc/src/posix/TimeSysv.cpp, libc/src/posix/Utils.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/spawn_devctl_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SpawnOpsTest.cpp";
        }
        objective {
            verify requirement req : Issue8FsSpawnAndDevctlApis;
        }
    }

    verification def TracePosix2024Sync001 {
        doc /* Traces requirement POSIX-2024-SYNC-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-SYNC-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "include/victorios/libc/SyncOps.hpp, include/victorios/libc/Runtime.hpp, libc/src/thread/Aio.cpp, libc/src/thread/Pthread.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/sync_clockwait_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PosixMqTableTest.cpp";
        }
        objective {
            verify requirement req : ClockWaitSyncApis;
        }
    }

    verification def TracePosix2024Sec001 {
        doc /* Traces requirement POSIX-2024-SEC-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-SEC-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "kernel/KernelMain.cpp, include/victorios/sys/Entropy.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/getentropy_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_conformance.py";
        }
        objective {
            verify requirement req : GetentropyCsprng;
        }
    }

    verification def TracePosix2024Sig001 {
        doc /* Traces requirement POSIX-2024-SIG-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-SIG-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 4";
            component = "include/victorios/libc/SignalOps.hpp, libc/src/posix/Signal.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/signal_ops_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SignalTest.cpp";
        }
        objective {
            verify requirement req : SignalPollPtyAndLoaderApis;
        }
    }

    verification def TracePosix2024Sh001 {
        doc /* Traces requirement POSIX-2024-SH-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-SH-001";
            subsystem = "POSIX.1-2024";
            status = "verified";
            targetPhase = "Phase 5";
            component = "tools/verify_posix_compliance.py, include/victorios/libc/PatternOps.hpp, include/victorios/libc/WordexpOps.hpp, libc/include/wordexp.h, libc/src/posix/Wordexp.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/shell_wordexp_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : Issue8ShellCompliance;
        }
    }

    verification def AuditTcb001 {
        doc /* Traces requirement VICTORIOS-TCB-001 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TCB-001";
            subsystem = "TCB";
            status = "audited_tcb";
            targetPhase = "Phase 1";
            component = "verification/tcb_assumptions.md";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "";
        }
        objective {
            verify requirement req : KernelAssemblyTcb;
        }
    }

    verification def AuditTcb002 {
        doc /* Traces requirement VICTORIOS-TCB-002 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TCB-002";
            subsystem = "TCB";
            status = "audited_tcb";
            targetPhase = "Phase 1";
            component = "verification/tcb_assumptions.md";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "";
        }
        objective {
            verify requirement req : UserspaceAssemblyTcb;
        }
    }

    verification def AuditTcb003 {
        doc /* Traces requirement VICTORIOS-TCB-003 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TCB-003";
            subsystem = "TCB";
            status = "audited_tcb";
            targetPhase = "Phase 1";
            component = "verification/tcb_assumptions.md";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "";
        }
        objective {
            verify requirement req : UefiBootTcb;
        }
    }

    verification def AuditTcb004 {
        doc /* Traces requirement VICTORIOS-TCB-004 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "VICTORIOS-TCB-004";
            subsystem = "TCB";
            status = "audited_tcb";
            targetPhase = "Phase 1";
            component = "verification/tcb_assumptions.md";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "";
        }
        objective {
            verify requirement req : HardwareSemanticsTcb;
        }
    }

    verification def TracePosix2024XcuAwk {
        doc /* Traces requirement POSIX-2024-XCU-AWK to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-AWK";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp, ports/xcu/xcu_prog.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuAwkUtility;
        }
    }

    verification def TracePosix2024XcuBasename {
        doc /* Traces requirement POSIX-2024-XCU-BASENAME to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-BASENAME";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuBasenameUtility;
        }
    }

    verification def TracePosix2024XcuBc {
        doc /* Traces requirement POSIX-2024-XCU-BC to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-BC";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuBcUtility;
        }
    }

    verification def TracePosix2024XcuCat {
        doc /* Traces requirement POSIX-2024-XCU-CAT to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-CAT";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuCatUtility;
        }
    }

    verification def TracePosix2024XcuChgrp {
        doc /* Traces requirement POSIX-2024-XCU-CHGRP to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-CHGRP";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuChgrpUtility;
        }
    }

    verification def TracePosix2024XcuChmod {
        doc /* Traces requirement POSIX-2024-XCU-CHMOD to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-CHMOD";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuChmodUtility;
        }
    }

    verification def TracePosix2024XcuChown {
        doc /* Traces requirement POSIX-2024-XCU-CHOWN to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-CHOWN";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuChownUtility;
        }
    }

    verification def TracePosix2024XcuCksum {
        doc /* Traces requirement POSIX-2024-XCU-CKSUM to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-CKSUM";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_crc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuCksumUtility;
        }
    }

    verification def TracePosix2024XcuCmp {
        doc /* Traces requirement POSIX-2024-XCU-CMP to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-CMP";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuCmpUtility;
        }
    }

    verification def TracePosix2024XcuComm {
        doc /* Traces requirement POSIX-2024-XCU-COMM to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-COMM";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuCommUtility;
        }
    }

    verification def TracePosix2024XcuCp {
        doc /* Traces requirement POSIX-2024-XCU-CP to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-CP";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuCpUtility;
        }
    }

    verification def TracePosix2024XcuCut {
        doc /* Traces requirement POSIX-2024-XCU-CUT to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-CUT";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuCutUtility;
        }
    }

    verification def TracePosix2024XcuDate {
        doc /* Traces requirement POSIX-2024-XCU-DATE to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-DATE";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuDateUtility;
        }
    }

    verification def TracePosix2024XcuDd {
        doc /* Traces requirement POSIX-2024-XCU-DD to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-DD";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuDdUtility;
        }
    }

    verification def TracePosix2024XcuDf {
        doc /* Traces requirement POSIX-2024-XCU-DF to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-DF";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuDfUtility;
        }
    }

    verification def TracePosix2024XcuDiff {
        doc /* Traces requirement POSIX-2024-XCU-DIFF to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-DIFF";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSearchCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_search_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuDiffUtility;
        }
    }

    verification def TracePosix2024XcuDirname {
        doc /* Traces requirement POSIX-2024-XCU-DIRNAME to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-DIRNAME";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuDirnameUtility;
        }
    }

    verification def TracePosix2024XcuDu {
        doc /* Traces requirement POSIX-2024-XCU-DU to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-DU";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuDuUtility;
        }
    }

    verification def TracePosix2024XcuEcho {
        doc /* Traces requirement POSIX-2024-XCU-ECHO to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-ECHO";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuEchoUtility;
        }
    }

    verification def TracePosix2024XcuEd {
        doc /* Traces requirement POSIX-2024-XCU-ED to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-ED";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSearchCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_search_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuEdUtility;
        }
    }

    verification def TracePosix2024XcuEnv {
        doc /* Traces requirement POSIX-2024-XCU-ENV to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-ENV";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuEnvUtility;
        }
    }

    verification def TracePosix2024XcuExpand {
        doc /* Traces requirement POSIX-2024-XCU-EXPAND to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-EXPAND";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuExpandUtility;
        }
    }

    verification def TracePosix2024XcuExpr {
        doc /* Traces requirement POSIX-2024-XCU-EXPR to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-EXPR";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuExprUtility;
        }
    }

    verification def TracePosix2024XcuFalse {
        doc /* Traces requirement POSIX-2024-XCU-FALSE to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-FALSE";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuFalseUtility;
        }
    }

    verification def TracePosix2024XcuFile {
        doc /* Traces requirement POSIX-2024-XCU-FILE to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-FILE";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuFileUtility;
        }
    }

    verification def TracePosix2024XcuFind {
        doc /* Traces requirement POSIX-2024-XCU-FIND to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-FIND";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuFindUtility;
        }
    }

    verification def TracePosix2024XcuFold {
        doc /* Traces requirement POSIX-2024-XCU-FOLD to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-FOLD";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuFoldUtility;
        }
    }

    verification def TracePosix2024XcuGencat {
        doc /* Traces requirement POSIX-2024-XCU-GENCAT to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-GENCAT";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuParsers.hpp, ports/xcu/gencat.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_gencat_pathchk_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuGencatUtility;
        }
    }

    verification def TracePosix2024XcuGetconf {
        doc /* Traces requirement POSIX-2024-XCU-GETCONF to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-GETCONF";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSystemUtils.hpp, ports/xcu/getconf.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_config_locale_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuGetconfUtility;
        }
    }

    verification def TracePosix2024XcuGettext {
        doc /* Traces requirement POSIX-2024-XCU-GETTEXT to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-GETTEXT";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSystemUtils.hpp, ports/xcu/gettext.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_config_locale_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuGettextUtility;
        }
    }

    verification def TracePosix2024XcuGrep {
        doc /* Traces requirement POSIX-2024-XCU-GREP to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-GREP";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSearchCore.hpp, ports/xcu/xcu_search.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_search_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuGrepUtility;
        }
    }

    verification def TracePosix2024XcuHead {
        doc /* Traces requirement POSIX-2024-XCU-HEAD to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-HEAD";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuHeadUtility;
        }
    }

    verification def TracePosix2024XcuIconv {
        doc /* Traces requirement POSIX-2024-XCU-ICONV to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-ICONV";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSystemUtils.hpp, ports/xcu/iconv.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_config_locale_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuIconvUtility;
        }
    }

    verification def TracePosix2024XcuId {
        doc /* Traces requirement POSIX-2024-XCU-ID to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-ID";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuIdUtility;
        }
    }

    verification def TracePosix2024XcuJoin {
        doc /* Traces requirement POSIX-2024-XCU-JOIN to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-JOIN";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuParsers.hpp, ports/xcu/join.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_join_pr_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuJoinUtility;
        }
    }

    verification def TracePosix2024XcuKill {
        doc /* Traces requirement POSIX-2024-XCU-KILL to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-KILL";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuKillUtility;
        }
    }

    verification def TracePosix2024XcuLink {
        doc /* Traces requirement POSIX-2024-XCU-LINK to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-LINK";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuLinkUtility;
        }
    }

    verification def TracePosix2024XcuLn {
        doc /* Traces requirement POSIX-2024-XCU-LN to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-LN";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuLnUtility;
        }
    }

    verification def TracePosix2024XcuLocale {
        doc /* Traces requirement POSIX-2024-XCU-LOCALE to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-LOCALE";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSystemUtils.hpp, ports/xcu/locale.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_config_locale_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuLocaleUtility;
        }
    }

    verification def TracePosix2024XcuLocaledef {
        doc /* Traces requirement POSIX-2024-XCU-LOCALEDEF to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-LOCALEDEF";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSystemUtils.hpp, ports/xcu/localedef.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_config_locale_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuLocaledefUtility;
        }
    }

    verification def TracePosix2024XcuLogger {
        doc /* Traces requirement POSIX-2024-XCU-LOGGER to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-LOGGER";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSystemUtils.hpp, ports/xcu/logger.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_logger_lp_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuLoggerUtility;
        }
    }

    verification def TracePosix2024XcuLogname {
        doc /* Traces requirement POSIX-2024-XCU-LOGNAME to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-LOGNAME";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuLognameUtility;
        }
    }

    verification def TracePosix2024XcuLp {
        doc /* Traces requirement POSIX-2024-XCU-LP to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-LP";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSystemUtils.hpp, ports/xcu/lp.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_logger_lp_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuLpUtility;
        }
    }

    verification def TracePosix2024XcuLs {
        doc /* Traces requirement POSIX-2024-XCU-LS to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-LS";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp, ports/xcu/xcu_fs.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuLsUtility;
        }
    }

    verification def TracePosix2024XcuM4 {
        doc /* Traces requirement POSIX-2024-XCU-M4 to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-M4";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuParsers.hpp, ports/xcu/m4.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_m4_pax_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuM4Utility;
        }
    }

    verification def TracePosix2024XcuMan {
        doc /* Traces requirement POSIX-2024-XCU-MAN to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-MAN";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/MdocParser.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_nroff_mdoc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuManUtility;
        }
    }

    verification def TracePosix2024XcuMkdir {
        doc /* Traces requirement POSIX-2024-XCU-MKDIR to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-MKDIR";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuMkdirUtility;
        }
    }

    verification def TracePosix2024XcuMkfifo {
        doc /* Traces requirement POSIX-2024-XCU-MKFIFO to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-MKFIFO";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuMkfifoUtility;
        }
    }

    verification def TracePosix2024XcuMore {
        doc /* Traces requirement POSIX-2024-XCU-MORE to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-MORE";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuMoreUtility;
        }
    }

    verification def TracePosix2024XcuMv {
        doc /* Traces requirement POSIX-2024-XCU-MV to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-MV";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuMvUtility;
        }
    }

    verification def TracePosix2024XcuNgettext {
        doc /* Traces requirement POSIX-2024-XCU-NGETTEXT to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-NGETTEXT";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSystemUtils.hpp, ports/xcu/ngettext.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_config_locale_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuNgettextUtility;
        }
    }

    verification def TracePosix2024XcuNohup {
        doc /* Traces requirement POSIX-2024-XCU-NOHUP to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-NOHUP";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuNohupUtility;
        }
    }

    verification def TracePosix2024XcuNroff {
        doc /* Traces requirement POSIX-2024-XCU-NROFF to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-NROFF";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/MdocParser.hpp, ports/xcu/nroff.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_nroff_mdoc_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuNroffUtility;
        }
    }

    verification def TracePosix2024XcuOd {
        doc /* Traces requirement POSIX-2024-XCU-OD to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-OD";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuOdUtility;
        }
    }

    verification def TracePosix2024XcuPaste {
        doc /* Traces requirement POSIX-2024-XCU-PASTE to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-PASTE";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuPasteUtility;
        }
    }

    verification def TracePosix2024XcuPatch {
        doc /* Traces requirement POSIX-2024-XCU-PATCH to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-PATCH";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSearchCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_search_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuPatchUtility;
        }
    }

    verification def TracePosix2024XcuPathchk {
        doc /* Traces requirement POSIX-2024-XCU-PATHCHK to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-PATHCHK";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuParsers.hpp, ports/xcu/pathchk.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_gencat_pathchk_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuPathchkUtility;
        }
    }

    verification def TracePosix2024XcuPax {
        doc /* Traces requirement POSIX-2024-XCU-PAX to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-PAX";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuParsers.hpp, ports/xcu/pax.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_m4_pax_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuPaxUtility;
        }
    }

    verification def TracePosix2024XcuPr {
        doc /* Traces requirement POSIX-2024-XCU-PR to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-PR";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuParsers.hpp, ports/xcu/pr.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_join_pr_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuPrUtility;
        }
    }

    verification def TracePosix2024XcuPrintf {
        doc /* Traces requirement POSIX-2024-XCU-PRINTF to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-PRINTF";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuPrintfUtility;
        }
    }

    verification def TracePosix2024XcuPs {
        doc /* Traces requirement POSIX-2024-XCU-PS to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-PS";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuPsUtility;
        }
    }

    verification def TracePosix2024XcuPwd {
        doc /* Traces requirement POSIX-2024-XCU-PWD to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-PWD";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuPwdUtility;
        }
    }

    verification def TracePosix2024XcuReadlink {
        doc /* Traces requirement POSIX-2024-XCU-READLINK to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-READLINK";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuReadlinkUtility;
        }
    }

    verification def TracePosix2024XcuRealpath {
        doc /* Traces requirement POSIX-2024-XCU-REALPATH to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-REALPATH";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuRealpathUtility;
        }
    }

    verification def TracePosix2024XcuRm {
        doc /* Traces requirement POSIX-2024-XCU-RM to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-RM";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuRmUtility;
        }
    }

    verification def TracePosix2024XcuRmdir {
        doc /* Traces requirement POSIX-2024-XCU-RMDIR to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-RMDIR";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuRmdirUtility;
        }
    }

    verification def TracePosix2024XcuSed {
        doc /* Traces requirement POSIX-2024-XCU-SED to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-SED";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuSearchCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_search_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuSedUtility;
        }
    }

    verification def TracePosix2024XcuSh {
        doc /* Traces requirement POSIX-2024-XCU-SH to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-SH";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/ShellCore.hpp, ports/xcu/xcu.h, ports/xcu/xcu_main.c, ports/xcu/xcu_sh.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_shell_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuShUtility;
        }
    }

    verification def TracePosix2024XcuSleep {
        doc /* Traces requirement POSIX-2024-XCU-SLEEP to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-SLEEP";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuSleepUtility;
        }
    }

    verification def TracePosix2024XcuSort {
        doc /* Traces requirement POSIX-2024-XCU-SORT to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-SORT";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuSortUtility;
        }
    }

    verification def TracePosix2024XcuSplit {
        doc /* Traces requirement POSIX-2024-XCU-SPLIT to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-SPLIT";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuSplitUtility;
        }
    }

    verification def TracePosix2024XcuStty {
        doc /* Traces requirement POSIX-2024-XCU-STTY to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-STTY";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuSttyUtility;
        }
    }

    verification def TracePosix2024XcuTail {
        doc /* Traces requirement POSIX-2024-XCU-TAIL to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TAIL";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTailUtility;
        }
    }

    verification def TracePosix2024XcuTee {
        doc /* Traces requirement POSIX-2024-XCU-TEE to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TEE";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTeeUtility;
        }
    }

    verification def TracePosix2024XcuTest {
        doc /* Traces requirement POSIX-2024-XCU-TEST to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TEST";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp, ports/xcu/xcu_sys.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTestUtility;
        }
    }

    verification def TracePosix2024XcuTime {
        doc /* Traces requirement POSIX-2024-XCU-TIME to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TIME";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTimeUtility;
        }
    }

    verification def TracePosix2024XcuTouch {
        doc /* Traces requirement POSIX-2024-XCU-TOUCH to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TOUCH";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuFsCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_fs_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTouchUtility;
        }
    }

    verification def TracePosix2024XcuTr {
        doc /* Traces requirement POSIX-2024-XCU-TR to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TR";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTrUtility;
        }
    }

    verification def TracePosix2024XcuTrue {
        doc /* Traces requirement POSIX-2024-XCU-TRUE to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TRUE";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTrueUtility;
        }
    }

    verification def TracePosix2024XcuTsort {
        doc /* Traces requirement POSIX-2024-XCU-TSORT to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TSORT";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTsortUtility;
        }
    }

    verification def TracePosix2024XcuTty {
        doc /* Traces requirement POSIX-2024-XCU-TTY to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-TTY";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuTtyUtility;
        }
    }

    verification def TracePosix2024XcuUname {
        doc /* Traces requirement POSIX-2024-XCU-UNAME to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-UNAME";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuUnameUtility;
        }
    }

    verification def TracePosix2024XcuUnexpand {
        doc /* Traces requirement POSIX-2024-XCU-UNEXPAND to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-UNEXPAND";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuUnexpandUtility;
        }
    }

    verification def TracePosix2024XcuUniq {
        doc /* Traces requirement POSIX-2024-XCU-UNIQ to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-UNIQ";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuUniqUtility;
        }
    }

    verification def TracePosix2024XcuUnlink {
        doc /* Traces requirement POSIX-2024-XCU-UNLINK to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-UNLINK";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuUnlinkUtility;
        }
    }

    verification def TracePosix2024XcuWc {
        doc /* Traces requirement POSIX-2024-XCU-WC to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-WC";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuTextCore.hpp, ports/xcu/xcu_text.c";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_text_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuWcUtility;
        }
    }

    verification def TracePosix2024XcuWho {
        doc /* Traces requirement POSIX-2024-XCU-WHO to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-WHO";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuWhoUtility;
        }
    }

    verification def TracePosix2024XcuXargs {
        doc /* Traces requirement POSIX-2024-XCU-XARGS to component, formal proofs, and runtime test. */
        @VerificationTrace {
            requirementId = "POSIX-2024-XCU-XARGS";
            subsystem = "XCU";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/xcu/XcuProgCore.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/xcu_prog_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tools/verify_posix_compliance.py";
        }
        objective {
            verify requirement req : XcuXargsUtility;
        }
    }
}
