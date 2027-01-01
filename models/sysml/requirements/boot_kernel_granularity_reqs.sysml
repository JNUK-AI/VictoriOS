package VictoriosBootKernelGranularityRequirements {
    doc /* Granular leaf requirements covering bootloader and microkernel C++ symbols for strict traceability closure. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-BOOT-002'> UefiBootloaderComponents {
        @NormativeRef {
            'standard' = "UEFI Spec 2.10";
            volume = "Core";
            clause = "Boot Services";
            normType = "shall";
        }
        doc /* The UEFI bootloader shall define firmware ABI types, construct initial page tables, and transfer control to the microkernel. */
    }

    requirement def <'VICTORIOS-BOOT-002-01'> UefiBootloaderLeaf01 {
        @NormativeRef {
            'standard' = "UEFI Spec 2.10";
            volume = "Core";
            clause = "2.3.4";
            normType = "shall";
        }
        doc /* The UEFI bootloader main unit shall initialise console diagnostics and locate boot media handles. */
    }

    requirement def <'VICTORIOS-BOOT-002-02'> UefiBootloaderLeaf02 {
        @NormativeRef {
            'standard' = "UEFI Spec 2.10";
            volume = "Core";
            clause = "7.4";
            normType = "shall";
        }
        doc /* The UEFI bootloader main unit shall load the kernel image and hand off the boot structure. */
    }

    requirement def <'VICTORIOS-BOOT-002-03'> UefiBootloaderLeaf03 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "5.3";
            normType = "shall";
        }
        doc /* The UEFI paging unit shall allocate zeroed page-table frames and map direct physical memory. */
    }

    requirement def <'VICTORIOS-BOOT-002-04'> UefiBootloaderLeaf04 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "5.3";
            normType = "shall";
        }
        doc /* The UEFI paging unit shall install higher-half kernel mappings before jumping to Ring 0. */
    }

    requirement def <'VICTORIOS-BOOT-002-05'> UefiBootloaderLeaf05 {
        @NormativeRef {
            'standard' = "UEFI Spec 2.10";
            volume = "Core";
            clause = "2.3.1";
            normType = "shall";
        }
        doc /* The UEFI types header shall declare firmware status codes, GUID layouts, and text console protocols. */
    }

    requirement def <'VICTORIOS-BOOT-002-06'> UefiBootloaderLeaf06 {
        @NormativeRef {
            'standard' = "UEFI Spec 2.10";
            volume = "Core";
            clause = "7.2";
            normType = "shall";
        }
        doc /* The UEFI types header shall declare memory descriptor layouts and boot-services dispatch tables. */
    }

    requirement def <'VICTORIOS-BOOT-002-07'> UefiBootloaderLeaf07 {
        @NormativeRef {
            'standard' = "UEFI Spec 2.10";
            volume = "Core";
            clause = "12.9";
            normType = "shall";
        }
        doc /* The UEFI types header shall declare graphics output protocol structures and loaded-image descriptors. */
    }

    requirement def <'VICTORIOS-BOOT-002-08'> UefiBootloaderLeaf08 {
        @NormativeRef {
            'standard' = "UEFI Spec 2.10";
            volume = "Core";
            clause = "13.5";
            normType = "shall";
        }
        doc /* The UEFI types header shall declare file-system protocol tables and firmware system tables. */
    }

    requirement def <'VICTORIOS-ABI-001-09'> KernelDeviceSyscallLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-09";
            normType = "shall";
        }
        doc /* The kernel device syscall unit shall validate port I/O, interrupt routing, and DMA buffer registration requests. */
    }

    requirement def <'VICTORIOS-ABI-001-10'> KernelDeviceSyscallLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-10";
            normType = "shall";
        }
        doc /* The kernel device syscall unit shall enforce device-capability checks during MMIO and framebuffer mapping. */
    }

    requirement def <'VICTORIOS-ABI-001-11'> KernelM6Leaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-11";
            normType = "shall";
        }
        doc /* The kernel M6 syscall unit shall manage per-process limits, credentials, and timer queries safely. */
    }

    requirement def <'VICTORIOS-ABI-001-12'> KernelSignalLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "2.4 Signal Concepts";
            normType = "shall";
        }
        doc /* The kernel signal unit shall deliver pending signals and restore saved user contexts on return. */
    }

    requirement def <'VICTORIOS-ABI-001-13'> KernelSyscallLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Syscall ABI";
            clause = "VICTORIOS-ABI-001-13";
            normType = "shall";
        }
        doc /* The kernel syscall unit shall validate user pointers and dispatch system call handlers safely. */
    }

    requirement def <'VICTORIOS-ABI-001-14'> KernelTimerSignalLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "clock_gettime";
            normType = "shall";
        }
        doc /* The kernel timer-signal unit shall arm interval timers and enqueue deadline expirations safely. */
    }

    requirement def <'VICTORIOS-ELF-001-17'> KernelExecLeaf02 {
        @NormativeRef {
            'standard' = "System V ABI";
            volume = "AMD64";
            clause = "3.4 Process Initialization";
            normType = "shall";
        }
        doc /* The kernel exec unit shall stage ELF64 executable images and validate segment permissions. */
    }

    requirement def <'VICTORIOS-ELF-001-18'> KernelExecLeaf03 {
        @NormativeRef {
            'standard' = "System V ABI";
            volume = "AMD64";
            clause = "3.4 Process Initialization";
            normType = "shall";
        }
        doc /* The kernel exec unit shall construct initial user stacks and commit new address spaces atomically. */
    }

    requirement def <'VICTORIOS-IPC-001-08'> KernelIpcLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "IPC Protocol";
            clause = "VICTORIOS-IPC-001-08";
            normType = "shall";
        }
        doc /* The kernel IPC unit shall transfer capability slots and copy message registers during rendezvous. */
    }

    requirement def <'VICTORIOS-IPC-001-09'> KernelIpcLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "IPC Protocol";
            clause = "VICTORIOS-IPC-001-09";
            normType = "shall";
        }
        doc /* The kernel IPC unit shall manage fast-path replies and roll back cancelled calls cleanly. */
    }

    requirement def <'VICTORIOS-MM-002-06'> KernelMmLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "mmap";
            normType = "shall";
        }
        doc /* The kernel memory unit shall map, protect, and unmap anonymous user regions safely. */
    }

    requirement def <'VICTORIOS-MM-002-07'> KernelSharedMmLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "mmap";
            normType = "shall";
        }
        doc /* The kernel shared-memory unit shall issue shared capabilities and reclaim unreferenced frame regions. */
    }

    requirement def <'VICTORIOS-MM-002-08'> KernelMmReclaimEvictLeaf08 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "mmap";
            normType = "shall";
        }
        doc /* The kernel memory syscall unit shall evict unreferenced PML4 entries synchronously when the queue saturates. */
    }

    requirement def <'VICTORIOS-SMP-001-13'> KernelInternalLeaf02 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "12.1 Multiprocessing";
            normType = "shall";
        }
        doc /* The kernel internal header shall declare lock-protected state tables and scheduler helper structures. */
    }

    requirement def <'VICTORIOS-SMP-001-14'> KernelInternalLeaf03 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "12.1 Multiprocessing";
            normType = "shall";
        }
        doc /* The kernel internal header shall declare per-CPU descriptors and inter-processor state invariants. */
    }

    requirement def <'VICTORIOS-SMP-001-15'> KernelIrqLeaf02 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "8.2 Interrupts";
            normType = "shall";
        }
        doc /* The kernel interrupt unit shall route external IRQ vectors and acknowledge APIC completions. */
    }

    requirement def <'VICTORIOS-SMP-001-16'> KernelIrqLeaf03 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "8.2 Interrupts";
            normType = "shall";
        }
        doc /* The kernel interrupt unit shall handle hardware exceptions and forward user faults cleanly. */
    }

    requirement def <'VICTORIOS-SMP-001-17'> KernelSchedLeaf02 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "12.1 Multiprocessing";
            normType = "shall";
        }
        doc /* The kernel scheduler unit shall switch thread contexts and balance runnable queues safely. */
    }

    requirement def <'VICTORIOS-SMP-001-18'> KernelSmpLeaf02 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "15.14 APIC";
            normType = "shall";
        }
        doc /* The kernel SMP unit shall initialise local APIC timers and execute startup IPI sequences. */
    }

    requirement def <'VICTORIOS-SMP-001-19'> KernelSmpLeaf03 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "15.14 APIC";
            normType = "shall";
        }
        doc /* The kernel SMP unit shall coordinate cross-CPU TLB shootdowns with bounded waits. */
    }

    requirement def <'VICTORIOS-SMP-001-20'> KernelSmpLeaf04 {
        @NormativeRef {
            'standard' = "AMD64 APM";
            volume = "Vol. 2";
            clause = "15.14 APIC";
            normType = "shall";
        }
        doc /* The kernel SMP unit shall bring application processors online and verify per-CPU GS state. */
    }

    requirement def <'VICTORIOS-SMP-001-21'> KernelThreadLifecycleLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "XSH";
            clause = "pthread_create";
            normType = "shall";
        }
        doc /* The kernel thread-lifecycle unit shall spawn, exit, and reap thread control blocks without leaks. */
    }

    requirement def <'VICTORIOS-SMP-001-22'> KernelBssStorageLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel BSS header shall hold guarded stacks, cache-flush helpers, and static kernel buffers cleanly. */
    }

    requirement def <'VICTORIOS-SMP-001-24'> KernelMainIoApicRouterLeaf24 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 11.4";
            normType = "shall";
        }
        doc /* The kernel startup unit shall map and initialise all discovered IOAPIC controllers safely. */
    }

    requirement def <'VICTORIOS-SMP-001-25'> KernelIrqMcaLeaf25 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3B";
            clause = "Sec. 16.3";
            normType = "shall";
        }
        doc /* The kernel interrupt unit shall scan MCA banks and log machine-check records before halting. */
    }

    requirement def <'VICTORIOS-SMP-001-26'> KernelPlatformDevicesLeaf26 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3B";
            clause = "Sec. 10.4 / PCIe / xHCI / EHCI / HDA";
            normType = "shall";
        }
        doc /* The kernel platform probe unit shall discover, isolate via VT-d, and mint capabilities for SMBus, xHCI, EHCI, and HDA devices. */
    }

    requirement def <'VICTORIOS-SMP-001-27'> KernelGk107glProbeLeaf27 {
        @NormativeRef {
            'standard' = "NVIDIA Open GPU Documentation";
            volume = "GK107 / NVE7";
            clause = "PCIe BAR0 / VT-d Isolation";
            normType = "shall";
        }
        doc /* The kernel platform probe unit shall discover, isolate via VT-d, and mint capabilities for GK107GL GPU devices. */
    }

    requirement def <'VICTORIOS-SMP-001-28'> KernelEllesmereProbeLeaf28 {
        @NormativeRef {
            'standard' = "AMD Polaris / Ellesmere Register Reference";
            volume = "GFX8 / Polaris 10";
            clause = "PCIe BAR5 / BAR2 / VT-d Isolation";
            normType = "shall";
        }
        doc /* The kernel platform probe unit shall discover, isolate via VT-d, and mint capabilities for AMD Ellesmere GPU devices. */
    }

    requirement def <'VICTORIOS-SMP-001-29'> KernelPlatformMcfgRasLeaf29 {
        @NormativeRef {
            'standard' = "PCI Firmware Specification";
            volume = "Rev. 3.2";
            clause = "Sec. 4.1";
            normType = "shall";
        }
        doc /* The kernel platform RAS unit shall register read-only MCFG ECAM frames and probe Xeon RAS functions. */
    }

    requirement def <'VICTORIOS-SMP-001-30'> KernelPlatformMsiIrqLeaf30 {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A";
            clause = "Sec. 10.11";
            normType = "shall";
        }
        doc /* The kernel platform IRQ unit shall allocate MSI or high-GSI routes and mint Irq capabilities. */
    }

    requirement def <'VICTORIOS-SMP-001-31'> KernelDualEhciAndNicLeaf31 {
        @NormativeRef {
            'standard' = "Intel I210 Ethernet Controller Datasheet";
            volume = "Rev. 3.7";
            clause = "PCIe Function Discovery";
            normType = "shall";
        }
        doc /* The kernel probe units shall attach dual EHCI controllers and select among discovered I210 NIC ports. */
    }

    requirement def <'VICTORIOS-SMP-001-32'> KernelPlatformDevicesHeaderLeaf32 {
        @NormativeRef {
            'standard' = "PCI Local Bus Specification";
            volume = "Rev. 3.0";
            clause = "Sec. 6.2";
            normType = "shall";
        }
        doc /* The KernelPlatformDevices header shall declare platform device state, probing, and capability helpers. */
    }
}
