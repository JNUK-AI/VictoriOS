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
        doc /* Kernel assembly and linker scripts shall establish entry, traps, switching, and stack guards. */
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
        doc /* Userspace startup assembly and linker scripts shall isolate code, constants, and writable data. */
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
        doc /* The bootloader shall capture memory maps, graphics modes, and entropy before launching the kernel. */
        assume constraint uefiMemoryMapCaptureIntegrity;
        assume constraint uefiElfLoadAndHandoff;
        assume constraint uefiTypesMatchSpecAbi;
        assume constraint uefiGopFramebufferDiscovery;
        assume constraint uefiVerifiedBootAndBusMasterClear;
        assume constraint uefiIronDukeReadOnlyBoot;
    }

    requirement def <'VICTORIOS-TCB-004'> HardwareSemanticsTcb {
        @NormativeRef {
            'standard' = "Intel SDM";
            volume = "Vol. 3A / 3B";
            clause = "Sec. 4 / 8 / 11";
            normType = "shall";
        }
        doc /* Hardware semantics shall enforce memory protection, ordering, interrupts, and device confinement. */
        assume constraint x86MmuAndPrivilegeRings;
        assume constraint x86TsoMemoryOrdering;
        assume constraint lapicIpiAndIoApicDelivery;
        assume constraint pciAhciE1000DmaSemantics;
        assume constraint rtcAndCom1PortIoSemantics;
        assume constraint iommuVtdDmaEnforcement;
        assume constraint ps2AndFramebufferMmioSemantics;
        assume constraint pcieEcamAndMsiDeliverySemantics;
        assume constraint mcaAndRasRegisterSemantics;
        assume constraint aesNiHardwareInstructions;
        assume constraint tpm2PcrHardwareSemantics;
        assume constraint cetSpecCtrlPkruHardwareSemantics;
    }

    requirement def <'VICTORIOS-TCB-005'> IntegrationOrchestrationBoundary {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* Kernel, server, and runtime orchestration files shall enforce lock ordering, sanitisers, and runtime integration checks. */
        assume constraint kernelOrchestrationRefinementGap;
        assume constraint serverDispatchRefinementGap;
    }
}
