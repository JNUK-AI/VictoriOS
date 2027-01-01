package VictoriosEdacExtVerify {
    doc /* Verification cases tracing UEFI pre-boot RAM screening and persistent bad-RAM quarantine requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosEdacRequirements::*;

    verification def TraceEdac004 {
        doc /* Traces requirement VICTORIOS-EDAC-004 to UEFI pre-scan, kernel import, and procfs persistence export. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-004";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/boot/BootInfo.hpp, include/victorios/boot/BootBadRam.hpp, boot/uefi/EfiPreScan.cpp, kernel/KernelEdacBootRo.cpp, include/victorios/sys/ProcFs.hpp, userspace/posix/PosixProcFsOps.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/boot_badram_bmc.cpp";
            tlaModel = "verification/tla/EdacLifecycle.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : UefiPreBootRamScreeningAndPersistentQuarantine;
        }
    }

    verification def TraceEdac00401 {
        doc /* Traces leaf requirement VICTORIOS-EDAC-004-01 to include/victorios/boot/BootInfo.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-004-01";
            parentRequirementId = "VICTORIOS-EDAC-004";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/boot/BootInfo.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/boot_badram_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/BootInfoTest.cpp";
        }
        objective {
            verify requirement req : UefiPreBootRamScreeningAndPersistentQuarantineLeaf01;
        }
    }

    verification def TraceEdac00402 {
        doc /* Traces leaf requirement VICTORIOS-EDAC-004-02 to include/victorios/boot/BootBadRam.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-004-02";
            parentRequirementId = "VICTORIOS-EDAC-004";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/boot/BootBadRam.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/boot_badram_config_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/BootBadRamTest.cpp";
        }
        objective {
            verify requirement req : UefiPreBootRamScreeningAndPersistentQuarantineLeaf02;
        }
    }

    verification def TraceEdac00403 {
        doc /* Traces leaf requirement VICTORIOS-EDAC-004-03 to boot/uefi/EfiPreScan.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-004-03";
            parentRequirementId = "VICTORIOS-EDAC-004";
            subsystem = "Memory Management";
            status = "audited_tcb";
            targetPhase = "Phase 2";
            component = "boot/uefi/EfiPreScan.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : UefiPreBootRamScreeningAndPersistentQuarantineLeaf03;
        }
    }

    verification def TraceEdac00404 {
        doc /* Traces leaf requirement VICTORIOS-EDAC-004-04 to kernel/KernelEdacBootRo.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-004-04";
            parentRequirementId = "VICTORIOS-EDAC-004";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "kernel/KernelEdacBootRo.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "verification/tla/EdacLifecycle.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : UefiPreBootRamScreeningAndPersistentQuarantineLeaf04;
        }
    }

    verification def TraceEdac00405 {
        doc /* Traces leaf requirement VICTORIOS-EDAC-004-05 to include/victorios/sys/ProcFs.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-004-05";
            parentRequirementId = "VICTORIOS-EDAC-004";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/ProcFs.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/boot_badram_config_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/BootBadRamTest.cpp";
        }
        objective {
            verify requirement req : UefiPreBootRamScreeningAndPersistentQuarantineLeaf05;
        }
    }

    verification def TraceEdac00406 {
        doc /* Traces leaf requirement VICTORIOS-EDAC-004-06 to userspace/posix/PosixProcFsOps.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-004-06";
            parentRequirementId = "VICTORIOS-EDAC-004";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/posix/PosixProcFsOps.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/boot_badram_config_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : UefiPreBootRamScreeningAndPersistentQuarantineLeaf06;
        }
    }

    verification def TraceEdac005 {
        doc /* Traces requirement VICTORIOS-EDAC-005 to kernel immutable-page scrubber and live CE migration gate. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-005";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/mm/KernelRoScrubber.hpp, kernel/KernelEdacBootRo.cpp";
            smtProof = "";
            bmcProof = "verification/bmc/kernel_ro_scrubber_bmc.cpp";
            tlaModel = "verification/tla/EdacLifecycle.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : KernelImmutableScrubAndLiveCeMigration;
        }
    }

    verification def TraceEdac00501 {
        doc /* Traces leaf requirement VICTORIOS-EDAC-005-01 to include/victorios/mm/KernelRoScrubber.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-005-01";
            parentRequirementId = "VICTORIOS-EDAC-005";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/mm/KernelRoScrubber.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/kernel_ro_scrubber_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/KernelRoScrubberTest.cpp";
        }
        objective {
            verify requirement req : KernelImmutableScrubAndLiveCeMigrationLeaf01;
        }
    }

    verification def TraceEdac00502 {
        doc /* Traces leaf requirement VICTORIOS-EDAC-005-02 to kernel/KernelEdacBootRo.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-EDAC-005-02";
            parentRequirementId = "VICTORIOS-EDAC-005";
            subsystem = "Memory Management";
            status = "verified";
            targetPhase = "Phase 2";
            component = "kernel/KernelEdacBootRo.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "verification/tla/EdacLifecycle.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : KernelImmutableScrubAndLiveCeMigrationLeaf02;
        }
    }
}
