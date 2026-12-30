package VictoriosRedundancyRequirements {
    doc /* Configurable server redundancy groups with quorum voting and hot-standby failover. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-REDUND-001'> RedundancyConfigAndQuorumVoting {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-001";
            normType = "shall";
        }
        doc /* The redundancy subsystem shall validate group policy tuples with deterministic quorum voting. */
    }

    requirement def <'VICTORIOS-REDUND-001-01'> RedundancyConfigAndQuorumVotingLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-001-01";
            normType = "shall";
        }
        doc /* The configuration parser shall validate redundancy tuples, hybrid watchdog deadlines, and build ceilings. */
    }

    requirement def <'VICTORIOS-REDUND-001-02'> RedundancyConfigAndQuorumVotingLeaf02 {
        @NormativeRef {
            'standard' = "IEEE Std 1003.1-2024";
            volume = "System Interfaces";
            clause = "Sec. 2.4";
            normType = "shall";
        }
        doc /* The quorum voter shall commit replies matching the threshold while flagging dissenting replicas. */
    }

    requirement def <'VICTORIOS-REDUND-002'> RedundancyGroupLifecycleAndSupervision {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-002";
            normType = "shall";
        }
        doc /* The redundancy subsystem shall manage capability-gated failover groups with authenticated server supervision. */
    }

    requirement def <'VICTORIOS-REDUND-002-01'> RedundancyGroupLifecycleAndSupervisionLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-002-01";
            normType = "shall";
        }
        doc /* The group table shall revoke failing, expired, or stalled replicas before promoting standbys or Simplex fallback. */
    }

    requirement def <'VICTORIOS-REDUND-002-02'> RedundancyGroupLifecycleAndSupervisionLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Supervision";
            clause = "VICTORIOS-REDUND-002-02";
            normType = "shall";
        }
        doc /* The init server shall handle badge-authenticated redundancy heartbeat, fault, and status operations. */
    }

    requirement def <'VICTORIOS-REDUND-002-03'> RedundancyGroupLifecycleAndSupervisionLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-002-03";
            normType = "shall";
        }
        doc /* The standby failover model shall define phase, action, codec, and panic helpers for driver cutover. */
    }

    requirement def <'VICTORIOS-REDUND-002-04'> RedundancyGroupLifecycleAndSupervisionLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-002-04";
            normType = "shall";
        }
        doc /* The standby failover controller shall enforce revoke-before-promote cutover, single fault reporting, and off-CPU reclamation. */
    }

    requirement def <'VICTORIOS-REDUND-003'> KernelRedundancyRuntimeAndTelemetry {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Microkernel";
            clause = "VICTORIOS-REDUND-003";
            normType = "shall";
        }
        doc /* The microkernel shall integrate redundancy runtime orchestration with read-only telemetry reporting. */
    }

    requirement def <'VICTORIOS-REDUND-003-01'> KernelRedundancyRuntimeAndTelemetryLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel redundancy runtime shall execute boot self-tests, heartbeat monitoring, and EDAC cutover. */
    }

    requirement def <'VICTORIOS-REDUND-003-02'> KernelRedundancyRuntimeAndTelemetryLeaf02 {
        @NormativeRef {
            'standard' = "System V AMD64 ABI";
            volume = "Kernel Interface";
            clause = "Sec. A.2";
            normType = "shall";
        }
        doc /* The syscall ABI shall expose RedundancyInfo and kernel-authenticated RedundancyHeartbeat operations. */
    }

    requirement def <'VICTORIOS-REDUND-003-03'> KernelRedundancyRuntimeAndTelemetryLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Diagnostics";
            clause = "VICTORIOS-REDUND-003-03";
            normType = "shall";
        }
        doc /* The procfs module shall recognise the /proc/redundancy path and format bounded telemetry lines. */
    }

    requirement def <'VICTORIOS-REDUND-003-04'> KernelRedundancyRuntimeAndTelemetryLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel fault-injection runner shall verify live EDAC migration, quarantine, and redundancy cutover under explicit test triggers. */
    }

    requirement def <'VICTORIOS-REDUND-003-05'> KernelRedundancyRuntimeAndTelemetryLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare EDAC, redundancy, fault-injection, and standby failover interfaces cleanly. */
    }

    requirement def <'VICTORIOS-REDUND-003-06'> KernelRedundancyRuntimeAndTelemetryLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel standby controller shall provision an output-gated driver standby replica and revoke the primary before failover. */
    }

    requirement def <'VICTORIOS-REDUND-003-07'> KernelRedundancyRuntimeAndTelemetryLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel standby controller shall promote the standby driver replica, inject test faults, and stop unused replicas. */
    }

    requirement def <'VICTORIOS-REDUND-003-08'> KernelRedundancyRuntimeAndTelemetryLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel redundancy runtime shall handle EDAC faults, heartbeat ticks, and syscall telemetry queries. */
    }

    requirement def <'VICTORIOS-REDUND-003-09'> KernelRedundancyRuntimeAndTelemetryLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel standby controller shall plant live scrub and page-fault EDAC errors into primary driver pages without bypassing detection. */
    }
}
