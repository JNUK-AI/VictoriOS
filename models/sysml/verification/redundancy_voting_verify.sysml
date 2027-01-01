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

    verification def TraceRedund005 {
        doc /* Traces requirement VICTORIOS-REDUND-005 to voted VFS and EDAC containment tests. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/VotedVfsProxy.hpp, include/victorios/sys/VotedVfsOutboundLog.hpp, kernel/KernelVotedVfs.cpp, kernel/KernelVotedVfsOutbound.cpp, kernel/KernelVotedVfsLifecycle.cpp, kernel/KernelReliability.hpp, kernel/KernelEdacScrub.cpp, kernel/KernelVotedIpcLifecycle.cpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/voted_vfs_proxy_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainment;
        }
    }

    verification def TraceRedund00501 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-01 to VotedVfsProxy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-01";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/VotedVfsProxy.hpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/voted_vfs_proxy_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/host/VotedVfsProxyTest.cpp";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf01;
        }
    }

    verification def TraceRedund00502 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-02 to KernelVotedVfsLifecycle.cpp provisioning. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-02";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedVfsLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf02;
        }
    }

    verification def TraceRedund00503 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-03 to KernelVotedVfsLifecycle.cpp lifecycle and fault injection. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-03";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedVfsLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf03;
        }
    }

    verification def TraceRedund00504 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-04 to KernelVotedVfsOutbound.cpp outbound replay. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-04";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedVfsOutbound.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf04;
        }
    }

    verification def TraceRedund00505 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-05 to KernelVotedVfs.cpp voting and shutdown. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-05";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedVfs.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf05;
        }
    }

    verification def TraceRedund00506 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-06 to KernelReliability.hpp declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-06";
            parentRequirementId = "VICTORIOS-REDUND-005";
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
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf06;
        }
    }

    verification def TraceRedund00507 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-07 to KernelEdacScrub.cpp scrub SIGBUS delivery. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-07";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelEdacScrub.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf07;
        }
    }

    verification def TraceRedund00508 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-08 to KernelVotedIpcLifecycle.cpp net UE fault planting. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-08";
            parentRequirementId = "VICTORIOS-REDUND-005";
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
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf08;
        }
    }

    verification def TraceRedund00509 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-09 to KernelVotedVfsLifecycle.cpp exit and drain helpers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-09";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedVfsLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf09;
        }
    }

    verification def TraceRedund00510 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-10 to KernelVotedVfs.cpp standby failover and commit. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-10";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedVfs.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf10;
        }
    }

    verification def TraceRedund00511 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-11 to KernelReliability.hpp voted VFS lifecycle declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-11";
            parentRequirementId = "VICTORIOS-REDUND-005";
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
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf11;
        }
    }

    verification def TraceRedund00512 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-12 to VotedVfsOutboundLog.hpp replay log types. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-12";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/VotedVfsOutboundLog.hpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/voted_vfs_proxy_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/host/VotedVfsProxyTest.cpp";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf12;
        }
    }

    verification def TraceRedund00513 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-13 to VotedVfsOutboundLog.hpp staged write log types. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-13";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/VotedVfsOutboundLog.hpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/voted_vfs_proxy_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/host/VotedVfsProxyTest.cpp";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf13;
        }
    }

    verification def TraceRedund00514 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-005-14 to KernelVotedVfsOutbound.cpp locking and write flush. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-005-14";
            parentRequirementId = "VICTORIOS-REDUND-005";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedVfsOutbound.cpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/voted_vfs_proxy_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveVotedVfsAndEdacContainmentLeaf14;
        }
    }

    verification def TraceRedund006 {
        doc /* Traces parent requirement VICTORIOS-REDUND-006 to live block standby failover and watchdogs. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-006";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "kernel/KernelBlkStandby.cpp, kernel/KernelReliability.hpp, kernel/KernelRedundancy.cpp, userspace/blk/BlkMain.cpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/redundancy_group_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveBlkStandbyFailoverAndWatchdog;
        }
    }

    verification def TraceRedund00601 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-006-01 to KernelBlkStandby.cpp slot and revoke helpers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-006-01";
            parentRequirementId = "VICTORIOS-REDUND-006";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelBlkStandby.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveBlkStandbyFailoverAndWatchdogLeaf01;
        }
    }

    verification def TraceRedund00602 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-006-02 to KernelBlkStandby.cpp promotion and respawn. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-006-02";
            parentRequirementId = "VICTORIOS-REDUND-006";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelBlkStandby.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveBlkStandbyFailoverAndWatchdogLeaf02;
        }
    }

    verification def TraceRedund00603 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-006-03 to KernelBlkStandby.cpp lifecycle and fault hooks. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-006-03";
            parentRequirementId = "VICTORIOS-REDUND-006";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelBlkStandby.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveBlkStandbyFailoverAndWatchdogLeaf03;
        }
    }

    verification def TraceRedund00604 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-006-04 to KernelReliability.hpp block standby declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-006-04";
            parentRequirementId = "VICTORIOS-REDUND-006";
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
            verify requirement req : LiveBlkStandbyFailoverAndWatchdogLeaf04;
        }
    }

    verification def TraceRedund00605 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-006-05 to BlkMain.cpp heartbeat and stall logic. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-006-05";
            parentRequirementId = "VICTORIOS-REDUND-006";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/blk/BlkMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveBlkStandbyFailoverAndWatchdogLeaf05;
        }
    }

    verification def TraceRedund00606 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-006-06 to KernelRedundancy.cpp unified M6 helpers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-006-06";
            parentRequirementId = "VICTORIOS-REDUND-006";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelRedundancy.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LiveBlkStandbyFailoverAndWatchdogLeaf06;
        }
    }

    verification def TraceRedund00607 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-006-07 to KernelReliability.hpp unified M6 declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-006-07";
            parentRequirementId = "VICTORIOS-REDUND-006";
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
            verify requirement req : LiveBlkStandbyFailoverAndWatchdogLeaf07;
        }
    }

    verification def TraceRedund007 {
        doc /* Traces parent requirement VICTORIOS-REDUND-007 to live POSIX Active-Standby replication and replay. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/VotedPosixProxy.hpp, kernel/KernelVotedPosix.cpp, kernel/KernelVotedPosixReplay.cpp, kernel/KernelVotedPosixLifecycle.cpp, kernel/KernelReliability.hpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/voted_posix_proxy_bmc.cpp";
            tlaModel = "verification/tla/RedundancyGroup.tla";
            runtimeTest = "tests/host/VotedPosixProxyTest.cpp";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplay;
        }
    }

    verification def TraceRedund00701 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-01 to VotedPosixProxy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-01";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/VotedPosixProxy.hpp";
            smtProof = "verification/smt/redundancy_quorum_proof.py";
            bmcProof = "verification/bmc/voted_posix_proxy_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/VotedPosixProxyTest.cpp";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf01;
        }
    }

    verification def TraceRedund00702 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-02 to KernelVotedPosixLifecycle.cpp provisioning. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-02";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedPosixLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf02;
        }
    }

    verification def TraceRedund00703 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-03 to KernelVotedPosixLifecycle.cpp quarantine and teardown. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-03";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedPosixLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf03;
        }
    }

    verification def TraceRedund00704 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-04 to KernelVotedPosixReplay.cpp replay intercept. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-04";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedPosixReplay.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf04;
        }
    }

    verification def TraceRedund00705 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-05 to KernelVotedPosix.cpp round dispatch. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-05";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedPosix.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf05;
        }
    }

    verification def TraceRedund00706 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-06 to KernelReliability.hpp POSIX standby declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-06";
            parentRequirementId = "VICTORIOS-REDUND-007";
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
            verify requirement req : LivePosixStandbyAndReplayLeaf06;
        }
    }

    verification def TraceRedund00707 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-07 to KernelReliability.hpp POSIX lifecycle declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-07";
            parentRequirementId = "VICTORIOS-REDUND-007";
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
            verify requirement req : LivePosixStandbyAndReplayLeaf07;
        }
    }

    verification def TraceRedund00708 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-08 to KernelVotedPosixLifecycle.cpp atomic queries. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-08";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedPosixLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf08;
        }
    }

    verification def TraceRedund00709 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-09 to KernelVotedPosixReplay.cpp syscall helpers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-09";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedPosixReplay.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf09;
        }
    }

    verification def TraceRedund00710 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-10 to KernelVotedPosixLifecycle.cpp CNode and attach helpers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-10";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedPosixLifecycle.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf10;
        }
    }

    verification def TraceRedund00711 {
        doc /* Traces leaf requirement VICTORIOS-REDUND-007-11 to KernelVotedPosix.cpp reply slice clearing. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REDUND-007-11";
            parentRequirementId = "VICTORIOS-REDUND-007";
            subsystem = "Redundancy";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "kernel/KernelVotedPosix.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_fault_injection.py";
        }
        objective {
            verify requirement req : LivePosixStandbyAndReplayLeaf11;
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
