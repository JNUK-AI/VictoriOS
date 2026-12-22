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
        doc /* Enforce W^X, CR0.WP, NXE, SMEP, SMAP, UMIP, RO HHDM, guarded stacks, ASLR, PIE servers, sealed RELRO, and kernel/user stack canaries. */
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
        doc /* Zero recycled physical frames, KernelHeap allocations, IPC registers and buffer tails, kernel stacks, XCR0=0x3 fxsave64/fxrstor64 buffers, and execve FPU/SSE state before reuse. */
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
        doc /* Enforce 4-level page-table safety, CoW refcounts, shared-page write sealing, kFlagRelroSealed pages, 4 MiB shared regions, and Ring-0 RLIMIT_AS/RLIMIT_MEMLOCK hard ceilings. */
    }

    requirement def <'VICTORIOS-IPC-001'> SynchronousEndpointRendezvous {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-IPC-001";
            normType = "shall";
        }
        doc /* Guarantee synchronous Endpoint rendezvous, kernel-authenticated sender thread and thread-group identifiers, IpcCall/IpcReply deadlock freedom, waiter unlinking, and bounded CNode slot access. */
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
        doc /* Validate ELF64 headers, PT_PHDR and dynamic tables inside PT_LOAD, Variant 2 TLS, PT_GNU_RELRO, writable relocation targets, symbol bounds, and AT_SECURE loading. */
    }

    requirement def <'VICTORIOS-SEC-DISP-001'> VerifiedDispatchGuards {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-SEC-DISP-001";
            normType = "shall";
        }
        doc /* Enforce verified dispatch guards for system servers, Ring-3 exceptions, ProcSpawn FS_BASE, supervision, SHM/RLIMIT hard ceilings, RELRO sealing, sockets, chroot, and renames. */
    }

    requirement def <'VICTORIOS-SEC-IOMMU-001'> IommuDmaConfinement {
        @NormativeRef {
            'standard' = "Intel VT-d";
            volume = "Architecture Spec";
            clause = "Sec. 3 / 8 / 9 / 10";
            normType = "shall";
        }
        doc /* Parse ACPI DMAR, build per-device second-level page tables, and enable Intel VT-d translation to confine Ring-3 e1000 and AHCI DMA strictly to kernel-allocated buffers. */
    }
}
