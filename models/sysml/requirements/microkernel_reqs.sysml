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
        doc /* Enforce W^X page permissions, CR0.WP, IA32_EFER.NXE, SMEP, and SMAP across all Ring-0 transitions. */
    }

    requirement def <'VICTORIOS-SEC-MEM-002'> VerifiedUserCopyBoundary {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-MEM-002";
            normType = "shall";
        }
        doc /* Route every Ring-3 memory access through a single verified copyFromUser/copyToUser canonical range boundary. */
    }

    requirement def <'VICTORIOS-SEC-MEM-003'> MemoryAndStateZeroization {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-MEM-003";
            normType = "shall";
        }
        doc /* Zero recycled physical frames, heap blocks, IPC registers, kernel stacks, and FPU/SSE state before reuse. */
    }

    requirement def <'VICTORIOS-SEC-RES-001'> FailClosedAndBoundedKernel {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-RES-001";
            normType = "shall";
        }
        doc /* Prove atomic rollback on ENOMEM, EMFILE, and EAGAIN with zero leaks and statically bounded Ring-0 loops. */
    }

    requirement def <'VICTORIOS-MM-001'> PhysicalAllocatorDisjointness {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Boot Services";
            clause = "Sec. 7.2";
            normType = "shall";
        }
        doc /* Preserve physical frame disjointness, non-aliasing, and free-list conservation across allocation and release. */
    }

    requirement def <'VICTORIOS-MM-002'> PageTableAndCowInvariants {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 4.5";
            normType = "shall";
        }
        doc /* Enforce 4-level page-table safety, copy-on-write refcount invariants, RLIMIT_AS, and RLIMIT_MEMLOCK. */
    }

    requirement def <'VICTORIOS-IPC-001'> SynchronousEndpointRendezvous {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* Guarantee synchronous Endpoint rendezvous, IpcCall/IpcReply deadlock freedom, and bounded CNode slot access. */
    }

    requirement def <'VICTORIOS-ABI-001'> SyscallEntryAndFrameAbi {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* Maintain IA32_STAR/LSTAR/FMASK MSR setup, 128-byte SyscallFrame layout, and callee register preservation. */
    }

    requirement def <'VICTORIOS-ELF-001'> Elf64AndTlsValidation {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Object Files";
            clause = "Sec. 4 / 5";
            normType = "shall";
        }
        doc /* Validate ELF64 headers, program headers, Variant 2 static TLS segments, and dynamic relocation bounds. */
    }
}
