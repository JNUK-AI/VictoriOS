package VictoriosIronDukeVerify {
    doc /* Verification cases tracing Iron Duke filesystem integration requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosIronDukeRequirements::*;

    verification def TraceIronDuke001 {
        doc /* Traces requirement VICTORIOS-IRONDUKE-001 to build, Vanguard, and architecture integration. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-001";
            subsystem = "Filesystem";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "cmake/OptionsAndPostures.cmake, vanguard.toml, models/sysml/architecture/system.sysml";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_ironduke_headers_smoke.py";
        }
        objective {
            verify requirement req : IronDukeSubmoduleIntegration;
        }
    }

    verification def TraceIronDuke00101 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-001-01 to cmake/OptionsAndPostures.cmake. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-001-01";
            parentRequirementId = "VICTORIOS-IRONDUKE-001";
            subsystem = "Filesystem";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "cmake/OptionsAndPostures.cmake";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_ironduke_headers_smoke.py";
        }
        objective {
            verify requirement req : IronDukeCmakeInterfaceLeaf01;
        }
    }

    verification def TraceIronDuke00102 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-001-02 to vanguard.toml. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-001-02";
            parentRequirementId = "VICTORIOS-IRONDUKE-001";
            subsystem = "Filesystem";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "vanguard.toml";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_ironduke_headers_smoke.py";
        }
        objective {
            verify requirement req : IronDukeVanguardIsolationLeaf02;
        }
    }

    verification def TraceIronDuke00103 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-001-03 to models/sysml/architecture/system.sysml. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-001-03";
            parentRequirementId = "VICTORIOS-IRONDUKE-001";
            subsystem = "Filesystem";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "models/sysml/architecture/system.sysml";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_ironduke_headers_smoke.py";
        }
        objective {
            verify requirement req : IronDukeArchitectureWiringLeaf03;
        }
    }

    verification def TraceIronDuke002 {
        doc /* Traces requirement VICTORIOS-IRONDUKE-002 to IPC protocol, block server, kernel loader, and init server. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-002";
            subsystem = "Server";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "include/victorios/ipc/ServiceProtocol.hpp, userspace/blk/BlkMain.cpp, kernel/KernelBootServers.cpp, userspace/init/InitMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeIpcAbiTest.cpp";
        }
        objective {
            verify requirement req : IronDukeIpcAndProvisioning;
        }
    }

    verification def TraceIronDuke00201 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-002-01 to include/victorios/ipc/ServiceProtocol.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-002-01";
            parentRequirementId = "VICTORIOS-IRONDUKE-002";
            subsystem = "Server";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "include/victorios/ipc/ServiceProtocol.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeIpcAbiTest.cpp";
        }
        objective {
            verify requirement req : IronDukeIpcProtocolLeaf01;
        }
    }

    verification def TraceIronDuke00202 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-002-02 to userspace/blk/BlkMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-002-02";
            parentRequirementId = "VICTORIOS-IRONDUKE-002";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/blk/BlkMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeIpcAbiTest.cpp";
        }
        objective {
            verify requirement req : IronDukeBlkMultiClientLeaf02;
        }
    }

    verification def TraceIronDuke00203 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-002-03 to kernel/KernelBootServers.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-002-03";
            parentRequirementId = "VICTORIOS-IRONDUKE-002";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "kernel/KernelBootServers.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : IronDukeKernelProvisionLeaf03;
        }
    }

    verification def TraceIronDuke00204 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-002-04 to userspace/init/InitMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-002-04";
            parentRequirementId = "VICTORIOS-IRONDUKE-002";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/init/InitMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeIpcAbiTest.cpp";
        }
        objective {
            verify requirement req : IronDukeInitSupervisionLeaf04;
        }
    }

    verification def TraceIronDuke003 {
        doc /* Traces requirement VICTORIOS-IRONDUKE-003 to the bridge header, Iron Duke server, and VFS bridge. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-003";
            subsystem = "Server";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/fs/IronDukeBridgeOps.hpp, userspace/ironduke/IronDukeBlkTransport.cpp, userspace/ironduke/IronDukeMain.cpp, userspace/ironduke/IronDukeDispatch.cpp, userspace/vfs/VfsIronDukeMount.cpp";
            smtProof = "verification/smt/ironduke_bridge_proof.py";
            bmcProof = "verification/bmc/ironduke_bridge_bmc.cpp";
            tlaModel = "verification/tla/IronDukeIpcProtocol.tla";
            runtimeTest = "tests/host/IronDukeBridgeTest.cpp";
        }
        objective {
            verify requirement req : IronDukeRing3ServerAndVfsBridge;
        }
    }

    verification def TraceIronDuke00301 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-003-01 to include/victorios/fs/IronDukeBridgeOps.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-003-01";
            parentRequirementId = "VICTORIOS-IRONDUKE-003";
            subsystem = "Server";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/fs/IronDukeBridgeOps.hpp";
            smtProof = "verification/smt/ironduke_bridge_proof.py";
            bmcProof = "verification/bmc/ironduke_bridge_bmc.cpp";
            tlaModel = "verification/tla/IronDukeIpcProtocol.tla";
            runtimeTest = "tests/host/IronDukeBridgeTest.cpp";
        }
        objective {
            verify requirement req : IronDukeBridgeOpsHeaderLeaf01;
        }
    }

    verification def TraceIronDuke00302 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-003-02 to userspace/ironduke/IronDukeBlkTransport.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-003-02";
            parentRequirementId = "VICTORIOS-IRONDUKE-003";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/ironduke/IronDukeBlkTransport.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeBridgeTest.cpp";
        }
        objective {
            verify requirement req : IronDukeBlkTransportLeaf02;
        }
    }

    verification def TraceIronDuke00303 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-003-03 to userspace/ironduke/IronDukeMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-003-03";
            parentRequirementId = "VICTORIOS-IRONDUKE-003";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/ironduke/IronDukeMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeBridgeTest.cpp";
        }
        objective {
            verify requirement req : IronDukeSmpServerMainLeaf03;
        }
    }

    verification def TraceIronDuke00304 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-003-04 to userspace/ironduke/IronDukeDispatch.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-003-04";
            parentRequirementId = "VICTORIOS-IRONDUKE-003";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/ironduke/IronDukeDispatch.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeBridgeTest.cpp";
        }
        objective {
            verify requirement req : IronDukeFrameDispatcherLeaf04;
        }
    }

    verification def TraceIronDuke00305 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-003-05 to userspace/vfs/VfsIronDukeMount.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-003-05";
            parentRequirementId = "VICTORIOS-IRONDUKE-003";
            subsystem = "Server";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/vfs/VfsIronDukeMount.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeBridgeTest.cpp";
        }
        objective {
            verify requirement req : VfsIronDukeMountBridgeLeaf05;
        }
    }

    verification def TraceIronDuke004 {
        doc /* Traces requirement VICTORIOS-IRONDUKE-004 to UEFI bootloader Iron Duke verified boot units. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-004";
            subsystem = "Boot";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "boot/uefi/UefiTypes.hpp, boot/uefi/EfiIronDukeBoot.cpp, boot/uefi/EfiMain.cpp, boot/uefi/EfiVerifiedBoot.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_qemu_ironduke_boot.py";
        }
        objective {
            verify requirement req : IronDukeUefiVerifiedBoot;
        }
    }

    verification def TraceIronDuke00401 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-004-01 to boot/uefi/UefiTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-004-01";
            parentRequirementId = "VICTORIOS-IRONDUKE-004";
            subsystem = "Boot";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "boot/uefi/UefiTypes.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_qemu_ironduke_boot.py";
        }
        objective {
            verify requirement req : IronDukeUefiTypesLeaf01;
        }
    }

    verification def TraceIronDuke00402 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-004-02 to boot/uefi/EfiIronDukeBoot.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-004-02";
            parentRequirementId = "VICTORIOS-IRONDUKE-004";
            subsystem = "Boot";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "boot/uefi/EfiIronDukeBoot.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_qemu_ironduke_boot.py";
        }
        objective {
            verify requirement req : IronDukeUefiBootUnitLeaf02;
        }
    }

    verification def TraceIronDuke00403 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-004-03 to boot/uefi/EfiMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-004-03";
            parentRequirementId = "VICTORIOS-IRONDUKE-004";
            subsystem = "Boot";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "boot/uefi/EfiMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_qemu_ironduke_boot.py";
        }
        objective {
            verify requirement req : IronDukeUefiMainLeaf03;
        }
    }

    verification def TraceIronDuke00404 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-004-04 to boot/uefi/EfiVerifiedBoot.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-004-04";
            parentRequirementId = "VICTORIOS-IRONDUKE-004";
            subsystem = "Boot";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "boot/uefi/EfiVerifiedBoot.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_qemu_ironduke_boot.py";
        }
        objective {
            verify requirement req : IronDukeUefiTcg2MeasureLeaf04;
        }
    }

    verification def TraceIronDuke006 {
        doc /* Traces requirement VICTORIOS-IRONDUKE-006 to formal proofs, fuzzing, and QEMU integration tests. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-006";
            subsystem = "Verification";
            status = "verified";
            targetPhase = "Phase 5";
            component = "verification/smt/ironduke_bridge_proof.py, tests/fuzz/FuzzIronDukeBridge.cpp, tests/qemu/test_qemu_ironduke.py, tests/qemu/test_qemu_ironduke_boot.py";
            smtProof = "verification/smt/ironduke_bridge_proof.py";
            bmcProof = "verification/bmc/ironduke_bridge_bmc.cpp";
            tlaModel = "verification/tla/IronDukeIpcProtocol.tla";
            runtimeTest = "tests/qemu/test_qemu_ironduke.py";
        }
        objective {
            verify requirement req : IronDukeVerificationAndQemuGates;
        }
    }

    verification def TraceIronDuke00601 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-006-01 to bridge formal proofs. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-006-01";
            parentRequirementId = "VICTORIOS-IRONDUKE-006";
            subsystem = "Verification";
            status = "verified";
            targetPhase = "Phase 5";
            component = "verification/smt/ironduke_bridge_proof.py";
            smtProof = "verification/smt/ironduke_bridge_proof.py";
            bmcProof = "verification/bmc/ironduke_bridge_bmc.cpp";
            tlaModel = "verification/tla/IronDukeIpcProtocol.tla";
            runtimeTest = "tests/host/IronDukeBridgeTest.cpp";
        }
        objective {
            verify requirement req : IronDukeFormalProofsLeaf01;
        }
    }

    verification def TraceIronDuke00602 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-006-02 to tests/fuzz/FuzzIronDukeBridge.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-006-02";
            parentRequirementId = "VICTORIOS-IRONDUKE-006";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tests/fuzz/FuzzIronDukeBridge.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/host/IronDukeBridgeTest.cpp";
        }
        objective {
            verify requirement req : IronDukeFuzzTargetLeaf02;
        }
    }

    verification def TraceIronDuke00603 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-006-03 to tests/qemu/test_qemu_ironduke.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-006-03";
            parentRequirementId = "VICTORIOS-IRONDUKE-006";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tests/qemu/test_qemu_ironduke.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_qemu_ironduke.py";
        }
        objective {
            verify requirement req : IronDukeQemuMountTestLeaf03;
        }
    }

    verification def TraceIronDuke00604 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-006-04 to tests/qemu/test_qemu_ironduke_boot.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-006-04";
            parentRequirementId = "VICTORIOS-IRONDUKE-006";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tests/qemu/test_qemu_ironduke_boot.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_qemu_ironduke_boot.py";
        }
        objective {
            verify requirement req : IronDukeQemuBootTestLeaf04;
        }
    }
}
