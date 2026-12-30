package VictoriosRedundancyVotingVerify {
    doc /* Verification cases tracing live voted IPC and self-healing standby respawn requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosRedundancyRequirements::*;

    verification def TraceRedund004 {
        doc /* Traces requirement VICTORIOS-REDUND-004 to voted IPC and standby respawn tests. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/VotedIpcProxy.hpp, kernel/KernelVotedIpc.cpp, kernel/KernelVotedIpcLifecycle.cpp, kernel/KernelStandby.cpp, kernel/KernelPlatformIrqRas.cpp, kernel/KernelReliability.hpp, kernel/KernelIrq.cpp, userspace/drv/DriverMain.cpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/redundancy_group_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawn;
        }
    }

    verification def TraceRedund00401 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-01 to VotedIpcProxy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-01";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/VotedIpcProxy.hpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/redundancy_group_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/host/VotedIpcProxyTest.cpp";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf01;
        }
    }

    verification def TraceRedund00402 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-02 to KernelVotedIpcLifecycle.cpp provisioning. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-02";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedIpcLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf02;
        }
    }

    verification def TraceRedund00403 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-03 to KernelVotedIpc.cpp round evaluation. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-03";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedIpc.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf03;
        }
    }

    verification def TraceRedund00404 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-04 to KernelStandby.cpp symmetric respawn. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-04";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "kernel/KernelStandby.cpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/redundancy_group_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf04;
        }
    }

    verification def TraceRedund00405 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-05 to KernelVotedIpcLifecycle.cpp slot and stop helpers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-05";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedIpcLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf05;
        }
    }

    verification def TraceRedund00406 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-06 to KernelReliability.hpp launch declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-06";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelReliability.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf06;
        }
    }

    verification def TraceRedund00407 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-07 to KernelReliability.hpp lifecycle declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-07";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelReliability.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf07;
        }
    }

    verification def TraceRedund00408 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-08 to KernelVotedIpc.cpp lifecycle entry points. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-08";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedIpc.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf08;
        }
    }

    verification def TraceRedund00409 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-09 to DriverMain.cpp stall helpers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-09";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/drv/DriverMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf09;
        }
    }

    verification def TraceRedund00410 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-10 to KernelIrq.cpp failover preemption check. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-10";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelIrq.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf10;
        }
    }

    verification def TraceRedund00411 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-11 to KernelVotedIpcLifecycle.cpp lifecycle entry points. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-11";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedIpcLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf11;
        }
    }

    verification def TraceRedund00412 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-004-12 to platform capability failover helpers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-004-12";
            parentRequirementId = "VICTORIOS-REDUND-004";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "kernel/KernelPlatformIrqRas.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_platform_drivers.py";
        }
        objective {
            verify requirement req : LiveVotedIpcAndStandbyRespawnLeaf12;
        }
    }
}
