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
        doc /* Component leaf 01 shall enforce VICTORIOS-SEC-MEM-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SEC-MEM-001-02'> MemoryProtectionAndHardeningLeaf02 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.6 / 4.13";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-SEC-MEM-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SEC-MEM-001-03'> MemoryProtectionAndHardeningLeaf03 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.6 / 4.13";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-SEC-MEM-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003-01'> MemoryAndStateZeroizationLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-MEM-003";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-SEC-MEM-003 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003-02'> MemoryAndStateZeroizationLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-MEM-003";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-SEC-MEM-003 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003-03'> MemoryAndStateZeroizationLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-MEM-003";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-SEC-MEM-003 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SEC-DISP-001-01'> VerifiedDispatchGuardsLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-DISP-001";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-SEC-DISP-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-SEC-DISP-001-02'> VerifiedDispatchGuardsLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-DISP-001";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-SEC-DISP-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-MM-002-01'> PageTableAndCowInvariantsLeaf01 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.5";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-MM-002 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-MM-002-02'> PageTableAndCowInvariantsLeaf02 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.5";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-MM-002 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-IPC-001-01'> SynchronousEndpointRendezvousLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-IPC-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-IPC-001-02'> SynchronousEndpointRendezvousLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-IPC-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-IPC-001-03'> SynchronousEndpointRendezvousLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-IPC-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-IPC-001-04'> SynchronousEndpointRendezvousLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* Component leaf 04 shall enforce VICTORIOS-IPC-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-IPC-001-05'> SynchronousEndpointRendezvousLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* Component leaf 05 shall enforce VICTORIOS-IPC-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ABI-001-01'> SyscallEntryAndFrameAbiLeaf01 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-ABI-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ABI-001-02'> SyscallEntryAndFrameAbiLeaf02 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-ABI-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ABI-001-03'> SyscallEntryAndFrameAbiLeaf03 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-ABI-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-01'> Elf64AndTlsValidationLeaf01 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 01 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-02'> Elf64AndTlsValidationLeaf02 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 02 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-03'> Elf64AndTlsValidationLeaf03 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 03 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-04'> Elf64AndTlsValidationLeaf04 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 04 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-05'> Elf64AndTlsValidationLeaf05 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 05 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-06'> Elf64AndTlsValidationLeaf06 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 06 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-07'> Elf64AndTlsValidationLeaf07 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 07 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-08'> Elf64AndTlsValidationLeaf08 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 08 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-09'> Elf64AndTlsValidationLeaf09 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 09 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-10'> Elf64AndTlsValidationLeaf10 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 10 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-11'> Elf64AndTlsValidationLeaf11 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 11 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
    }

    requirement def <'VICTORIOS-ELF-001-12'> Elf64AndTlsValidationLeaf12 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Component leaf 12 shall enforce VICTORIOS-ELF-001 rules for its assigned source file. */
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
}
