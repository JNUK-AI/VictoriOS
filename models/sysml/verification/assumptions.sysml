package VictoriosTcbAssumptions {
    doc /* Explicit Trusted Computing Base (TCB) assumptions outside automated C++ proofs. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-TCB-001'> KernelAssemblyTcb {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Microkernel";
            clause = "VICTORIOS-TCB-001";
            normType = "shall";
        }
        doc /*
         * Kernel x86_64 assembly and linker script sit outside automated C++
         * proofs: Start.S, ApTrampoline.S (real-to-long-mode AP trampoline at 0x8000), ContextSwitch.S,
         * Interrupts.S, Syscall.S, UserEntry.S (writes IA32_FS_BASE after
         * clearing segment selectors), UserSmokeTest.S, linker.ld.
         * kernel.elf enables -fstack-protector-strong with a ChaCha20-seeded
         * __stack_chk_guard initialized inside kernelMain.
         */
        assume constraint startEntryCorrectness;
        assume constraint apTrampolineRealToLongMode;
        assume constraint contextSwitchPreservesCalleeRegs;
        assume constraint interruptStubsSaveFullFrame;
        assume constraint syscallEntrySwapgsAndStackSwitch;
        assume constraint userEntryDropsToRing3;
        assume constraint userSmokeTestIsolation;
        assume constraint kernelLinkerScriptLayout;
    }

    requirement def <'VICTORIOS-TCB-002'> UserspaceAssemblyTcb {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Userspace";
            clause = "VICTORIOS-TCB-002";
            normType = "shall";
        }
        doc /*
         * Userspace CRT/loader assembly and linker script sit outside C++
         * proofs: crt0.S, crt0_pic.S, crti.S, crtn.S, loader_entry.S,
         * setjmp.S, sigrestorer.S, thread_entry.S, and userspace/user.ld
         * (page-disjoint RX .text, RO .rodata, and RW .data/.bss segments
         * for static ET_EXEC compliance builds). Core Ring-3 servers, xcu.elf,
         * and ld-victorios.so link as static ET_DYN position-independent
         * executables (PIE) with -z separate-code -z relro -z now and
         * kernel-sealed PT_GNU_RELRO.
         */
        assume constraint crtStartupAndFinisCorrectness;
        assume constraint loaderEntryHandoff;
        assume constraint setjmpLongjmpCalleeState;
        assume constraint sigrestorerInvokesSigReturn;
        assume constraint threadEntryStackAlignment;
        assume constraint userLinkerScriptLayout;
    }

    requirement def <'VICTORIOS-TCB-003'> UefiBootTcb {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Boot Services";
            clause = "Sec. 7.2 / 7.4";
            normType = "shall";
        }
        doc /*
         * UEFI bootloader (boot/uefi/EfiMain.cpp, boot/uefi/UefiTypes.hpp)
         * captures the firmware memory map, allocates the page-table pool below
         * 4 GiB via AllocateMaxAddress, maps full physical RAM in HHDM, remaps
         * kernel .text/.rodata read-only in HHDM, classifies ptPoolBase as
         * KernelAndModules, gathers EFI_RNG_PROTOCOL and RDSEED/RDRAND boot
         * entropy into BootInfo v4, loads kernel.elf, and transfers control
         * before Ring-0 invariants begin.
         */
        assume constraint uefiMemoryMapCaptureIntegrity;
        assume constraint uefiElfLoadAndHandoff;
        assume constraint uefiTypesMatchSpecAbi;
    }

    requirement def <'VICTORIOS-TCB-004'> HardwareSemanticsTcb {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A / 3B";
            clause = "Sec. 4 / 8 / 11";
            normType = "shall";
        }
        doc /*
         * Hardware semantics assumed by formal proofs: x86_64 MMU (including
         * CR4.UMIP), RDSEED/RDRAND, x86-TSO memory ordering, LAPIC/IPI,
         * IOAPIC, PCI, AHCI, e1000, CMOS RTC, and COM1 UART MMIO/PortIO.
         * When ACPI DMAR is present, Intel VT-d hardware enforces per-device
         * DMA isolation for net.elf (e1000) and blk.elf (AHCI).
         * Hosts without ACPI DMAR leave Ring-3 bus-master DMA unconfined.
         */
        assume constraint x86MmuAndPrivilegeRings;
        assume constraint x86TsoMemoryOrdering;
        assume constraint lapicIpiAndIoApicDelivery;
        assume constraint pciAhciE1000DmaSemantics;
        assume constraint rtcAndCom1PortIoSemantics;
        assume constraint iommuVtdDmaEnforcement;
    }
}
