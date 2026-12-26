package VictoriosMicrokernelRequirements {
    doc /* Core memory, IPC, ABI, and ELF64 requirements for the Ring-0 microkernel. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-SEC-MEM-001'> MemoryProtectionAndHardening {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.6 / 4.13";
            normType = "shall";
        }
        doc /* The microkernel shall enforce hardware write protection, no-execute pages, guarded stacks, and stack canaries. */
    }

    requirement def <'VICTORIOS-SEC-MEM-002'> VerifiedUserCopyBoundary {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-MEM-002";
            normType = "shall";
        }
        doc /* The microkernel shall route every user memory access through verified copy helpers. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003'> MemoryAndStateZeroization {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-MEM-003";
            normType = "shall";
        }
        doc /* The microkernel shall zero recycled frames, heap blocks, buffers, and floating-point state before reuse. */
    }

    requirement def <'VICTORIOS-SEC-RES-001'> FailClosedAndBoundedKernel {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-RES-001";
            normType = "shall";
        }
        doc /* The microkernel shall roll back failed allocations atomically and bound every kernel loop. */
    }

    requirement def <'VICTORIOS-MM-001'> PhysicalAllocatorDisjointness {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Boot Services";
            clause = "Sec. 7.2";
            normType = "shall";
        }
        doc /* The physical allocator shall preserve frame disjointness and free-list conservation across allocations. */
    }

    requirement def <'VICTORIOS-MM-002'> PageTableAndCowInvariants {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.5";
            normType = "shall";
        }
        doc /* The memory manager shall enforce page-table safety, reference counts, and resource limits. */
    }

    requirement def <'VICTORIOS-IPC-001'> SynchronousEndpointRendezvous {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* Endpoints shall provide deadlock-free synchronous rendezvous with kernel-authenticated sender identifiers. */
    }

    requirement def <'VICTORIOS-ABI-001'> SyscallEntryAndFrameAbi {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* System call entry shall maintain model-specific register setup and callee register preservation. */
    }

    requirement def <'VICTORIOS-ELF-001'> Elf64AndTlsValidation {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The binary loader shall validate headers, segments, relocations, symbol bounds, and thread-local storage. */
    }

    requirement def <'VICTORIOS-SEC-DISP-001'> VerifiedDispatchGuards {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-DISP-001";
            normType = "shall";
        }
        doc /* Dispatch guards shall validate server operations, resource ceilings, sockets, and path confinement. */
    }

    requirement def <'VICTORIOS-SEC-IOMMU-001'> IommuDmaConfinement {
        @NormativeRef {
            'standard' = "Intel VT-d";
            volume = "Architecture Spec";
            clause = "Sec. 3 / 8 / 9 / 10";
            normType = "shall";
        }
        doc /* The input-output memory management unit shall confine device memory transfers to kernel buffers. */
    }

    requirement def <'VICTORIOS-SEC-MEM-001-01'> MemoryProtectionAndHardeningLeaf01 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.6 / 4.13";
            normType = "shall";
        }
        doc /* The page-table mapper shall enforce W^X flags, canonical addresses, and safe 4-level translation. */
    }

    requirement def <'VICTORIOS-SEC-MEM-001-02'> MemoryProtectionAndHardeningLeaf02 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.6 / 4.13";
            normType = "shall";
        }
        doc /* The virtual memory layout shall define disjoint user, mmap, IPC, vDSO, stack, and kernel regions. */
    }

    requirement def <'VICTORIOS-SEC-MEM-001-03'> MemoryProtectionAndHardeningLeaf03 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Freestanding C++23";
            clause = "Sec. 16.4.2.5";
            normType = "shall";
        }
        doc /* The kernel memory primitives shall implement freestanding copy, move, fill, and compare without UB. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003-01'> MemoryAndStateZeroizationLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-MEM-003";
            normType = "shall";
        }
        doc /* The zeroization helpers shall scrub recycled pages, buffers, and FPU state before reuse. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003-02'> MemoryAndStateZeroizationLeaf02 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Freestanding C++23";
            clause = "Sec. 16.4.2.5";
            normType = "shall";
        }
        doc /* The freestanding types module shall provide bounds-checked spans and string views without host STL. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003-03'> MemoryAndStateZeroizationLeaf03 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Freestanding C++23";
            clause = "Sec. 16.4.2.5";
            normType = "shall";
        }
        doc /* The ownership helpers shall guarantee deterministic scope-exit cleanup and rollback on allocation failure. */
    }

    requirement def <'VICTORIOS-SEC-DISP-001-01'> VerifiedDispatchGuardsLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-DISP-001";
            normType = "shall";
        }
        doc /* The dispatch guards shall validate target threads, W^X requests, ports, rlimits, and chroot paths. */
    }

    requirement def <'VICTORIOS-SEC-DISP-001-02'> VerifiedDispatchGuardsLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-DISP-001";
            normType = "shall";
        }
        doc /* The init supervisor shall track service states and enforce bounded exponential restart backoff. */
    }

    requirement def <'VICTORIOS-MM-002-01'> PageTableAndCowInvariantsLeaf01 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.5";
            normType = "shall";
        }
        doc /* The user address-space manager shall enforce CoW cloning, RELRO sealing, and leak-free teardown. */
    }

    requirement def <'VICTORIOS-MM-002-02'> PageTableAndCowInvariantsLeaf02 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.5";
            normType = "shall";
        }
        doc /* The shared-region table shall retain and release capability-backed physical page arrays without leaks. */
    }

    requirement def <'VICTORIOS-IPC-001-01'> SynchronousEndpointRendezvousLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* The IPC endpoint shall execute synchronous rendezvous, capability grants, and bounded wait queues. */
    }

    requirement def <'VICTORIOS-IPC-001-02'> SynchronousEndpointRendezvousLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* The capability table shall enforce fixed slot bounds for insert, lookup, mint, copy, and revoke. */
    }

    requirement def <'VICTORIOS-IPC-001-03'> SynchronousEndpointRendezvousLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* The capability descriptor shall enforce monotonic rights attenuation and immutable non-zero badges. */
    }

    requirement def <'VICTORIOS-IPC-001-04'> SynchronousEndpointRendezvousLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* The kernel object table shall allocate, look up, and unlink endpoints and shared frames safely. */
    }

    requirement def <'VICTORIOS-IPC-001-05'> SynchronousEndpointRendezvousLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* The service protocol header shall define fixed-size wire structs and server IPC opcodes. */
    }

    requirement def <'VICTORIOS-ABI-001-01'> SyscallEntryAndFrameAbiLeaf01 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* The syscall ABI header shall define register frames, MSR encodings, resource ceilings, and canonical user-range validators. */
    }

    requirement def <'VICTORIOS-ABI-001-02'> SyscallEntryAndFrameAbiLeaf02 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* The userspace memory helpers shall provide freestanding buffer operations without host STL dependencies. */
    }

    requirement def <'VICTORIOS-ABI-001-03'> SyscallEntryAndFrameAbiLeaf03 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* The syscall stubs shall marshal Ring-3 arguments into the x86_64 syscall register convention. */
    }

    requirement def <'VICTORIOS-ELF-001-01'> Elf64AndTlsValidationLeaf01 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The ELF64 parser shall validate file headers, program headers, and loadable segment bounds. */
    }

    requirement def <'VICTORIOS-ELF-001-02'> Elf64AndTlsValidationLeaf02 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The auxiliary vector header shall define System V AMD64 auxv tag constants and entry layout. */
    }

    requirement def <'VICTORIOS-ELF-001-03'> Elf64AndTlsValidationLeaf03 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The dynamic-section parser shall bound PT_DYNAMIC entries and extract symbol and relocation tables. */
    }

    requirement def <'VICTORIOS-ELF-001-04'> Elf64AndTlsValidationLeaf04 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The link map shall track loaded shared objects and resolve symbols without cycles. */
    }

    requirement def <'VICTORIOS-ELF-001-05'> Elf64AndTlsValidationLeaf05 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The loader operations shall validate SONAME paths, search orders, and dependency graph bounds. */
    }

    requirement def <'VICTORIOS-ELF-001-06'> Elf64AndTlsValidationLeaf06 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The relocation engine shall apply x86_64 ELF64 relocations within mapped segment bounds. */
    }

    requirement def <'VICTORIOS-ELF-001-07'> Elf64AndTlsValidationLeaf07 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The symbol hash module shall compute SysV and GNU ELF hash lookups within table bounds. */
    }

    requirement def <'VICTORIOS-ELF-001-08'> Elf64AndTlsValidationLeaf08 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The TLS module shall validate PT_TLS alignment and compute thread-local block offsets safely. */
    }

    requirement def <'VICTORIOS-ELF-001-09'> Elf64AndTlsValidationLeaf09 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The user stack builder shall align initial stacks and pack argv, envp, and auxv without overflow. */
    }

    requirement def <'VICTORIOS-ELF-001-10'> Elf64AndTlsValidationLeaf10 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The loader adoption module shall register preloaded executables and shared libraries into the link map. */
    }

    requirement def <'VICTORIOS-ELF-001-11'> Elf64AndTlsValidationLeaf11 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The dynamic linker core shall load, relocate, seal RELRO, and initialise ELF64 shared objects. */
    }

    requirement def <'VICTORIOS-ELF-001-12'> Elf64AndTlsValidationLeaf12 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The dynamic linker header shall declare bounded runtime loader entry points and state structures. */
    }

    requirement def <'VICTORIOS-MK-VDSO'> ReadOnlyVdsoClockPage {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "System Interfaces";
            clause = "clock_gettime";
            normType = "shall";
        }
        doc /* The read-only clock page shall provide seqlock-synchronised monotonic and wall-clock time without system calls. */
    }

    requirement def <'VICTORIOS-IPC-002'> VerifiedIpcAndCapSyscallOps {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "IPC and Capability Syscall State Transitions";
            normType = "shall";
        }
        doc /* Kernel syscall operations shall validate capability slots, pack fast-path messages, and compute futex timeouts without integer overflow. */
    }

    requirement def <'VICTORIOS-MM-003'> VerifiedVmSyscallOps {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "Virtual Memory Syscall State Transitions";
            normType = "shall";
        }
        doc /* Virtual memory syscall operations shall enforce W^X, resource limits, capability bounds, and overflow-safe fault classification. */
    }

    requirement def <'VICTORIOS-ELF-002'> VerifiedExecAndSpawnOps {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "Process Exec, Fork, and Spawn State Transitions";
            normType = "shall";
        }
        doc /* Kernel image execution operations shall resolve bounded paths, verify secure digests, scrub registers, and bound process affinity. */
    }

    requirement def <'VICTORIOS-SIG-001'> VerifiedSignalSyscallOps {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "System Interfaces";
            clause = "Signal Concepts";
            normType = "shall";
        }
        doc /* Signal syscall operations shall validate signal numbers, sanitise return frames, and bound alternate stacks without integer overflow. */
    }

    requirement def <'VICTORIOS-SEC-MEM-001-04'> MemoryProtectionAndHardeningLeaf04 {
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "Freestanding C++23";
            clause = "Sec. 16.4.2.5";
            normType = "shall";
        }
        doc /* The kernel memory unit shall export freestanding copy, move, fill, and compare symbols. */
    }

    requirement def <'VICTORIOS-MM-002-03'> PageTableAndCowInvariantsLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel memory manager shall coordinate address spaces, page faults, and lock ordering. */
    }

    requirement def <'VICTORIOS-IPC-001-06'> SynchronousEndpointRendezvousLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel IPC unit shall orchestrate endpoint rendezvous, futexes, and lock ordering. */
    }

    requirement def <'VICTORIOS-ABI-001-04'> SyscallEntryAndFrameAbiLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel syscall dispatcher shall validate user frames and invoke subsystem handlers. */
    }

    requirement def <'VICTORIOS-ABI-001-05'> SyscallEntryAndFrameAbiLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel signal unit shall coordinate pending signal delivery and frame restoration. */
    }

    requirement def <'VICTORIOS-ABI-001-06'> SyscallEntryAndFrameAbiLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel bring-up unit shall execute early Ring-3 service integration checks. */
    }

    requirement def <'VICTORIOS-ELF-001-13'> Elf64AndTlsValidationLeaf13 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel exec unit shall load executables, interpreters, and initial user stacks. */
    }

    requirement def <'VICTORIOS-SEC-MEM-001-05'> MemoryProtectionAndHardeningLeaf05 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.6 / 4.13";
            normType = "shall";
        }
        doc /* The page-table walker shall traverse 4-level hierarchies, inspect leaf permissions, and release empty intermediate tables. */
    }

    requirement def <'VICTORIOS-MM-002-04'> PageTableAndCowInvariantsLeaf04 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.5";
            normType = "shall";
        }
        doc /* The copy-on-write helper shall duplicate shared user frames, update reference counts, and resolve write faults atomically. */
    }

    requirement def <'VICTORIOS-ELF-001-14'> Elf64AndTlsValidationLeaf14 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* The user ELF loader shall validate loadable segments, enforce write-xor-execute permissions, and map biased images. */
    }

    requirement def <'VICTORIOS-ELF-001-15'> Elf64AndTlsValidationLeaf15 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel fork unit shall clone user address spaces, duplicate capability tables, and initialise child contexts. */
    }

    requirement def <'VICTORIOS-IPC-001-07'> SynchronousEndpointRendezvousLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel futex unit shall key wait queues by physical address and wake highest-priority waiters. */
    }

    requirement def <'VICTORIOS-MM-002-05'> PageTableAndCowInvariantsLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel shared-memory unit shall allocate frame capabilities, map shared regions, and release unreferenced backing pages. */
    }

    requirement def <'VICTORIOS-ABI-001-07'> SyscallEntryAndFrameAbiLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel device-syscall unit shall validate console, port-I/O, interrupt, clock, and scheduling-policy requests. */
    }

    requirement def <'VICTORIOS-ABI-001-08'> SyscallEntryAndFrameAbiLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel timer-signal unit shall advance interval timers, enqueue alarm signals, and restore sigsuspend masks. */
    }

    requirement def <'VICTORIOS-ELF-001-16'> Elf64AndTlsValidationLeaf16 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The dynamic-handle unit shall execute dlopen, dlsym, dlclose, and dlerror symbol lookups across loaded objects. */
    }
}
