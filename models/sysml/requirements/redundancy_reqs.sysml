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

    requirement def <'VICTORIOS-REDUND-004'> LiveVotedIpcAndStandbyRespawn {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-004";
            normType = "shall";
        }
        doc /* The redundancy subsystem shall provide live voted IPC with self-healing standby respawn. */
    }

    requirement def <'VICTORIOS-REDUND-004-01'> LiveVotedIpcAndStandbyRespawnLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-004-01";
            normType = "shall";
        }
        doc /* The voted IPC proxy shall build payload digests, map active slots, and classify hardware passthrough operations. */
    }

    requirement def <'VICTORIOS-REDUND-004-02'> LiveVotedIpcAndStandbyRespawnLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel voted IPC runtime shall provision isolated replica buffers, wire CNodes, and attach groups. */
    }

    requirement def <'VICTORIOS-REDUND-004-03'> LiveVotedIpcAndStandbyRespawnLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel voted IPC runtime shall serialise voting rounds, hash replies, and commit quorum decisions. */
    }

    requirement def <'VICTORIOS-REDUND-004-04'> LiveVotedIpcAndStandbyRespawnLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel standby controller shall switch active slots symmetrically and respawn standbys on clean frames. */
    }

    requirement def <'VICTORIOS-REDUND-004-05'> LiveVotedIpcAndStandbyRespawnLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel voted IPC runtime shall resolve replica slots, stop failing threads, and identify active endpoints. */
    }

    requirement def <'VICTORIOS-REDUND-004-06'> LiveVotedIpcAndStandbyRespawnLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare symmetric driver slot helpers and voted network launch descriptors. */
    }

    requirement def <'VICTORIOS-REDUND-004-07'> LiveVotedIpcAndStandbyRespawnLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare voted IPC execution, quarantine, shutdown, and reclamation hooks. */
    }

    requirement def <'VICTORIOS-REDUND-004-08'> LiveVotedIpcAndStandbyRespawnLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel voted IPC runtime shall schedule replicas, execute fan-out rounds, quarantine dissenters, and reclaim memory. */
    }

    requirement def <'VICTORIOS-REDUND-004-09'> LiveVotedIpcAndStandbyRespawnLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-004-09";
            normType = "shall";
        }
        doc /* The driver server shall parse stall fault modes and trigger one-shot stalls for watchdog verification. */
    }

    requirement def <'VICTORIOS-REDUND-004-10'> LiveVotedIpcAndStandbyRespawnLeaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The timer interrupt handler shall detect pending driver failover or respawn work for immediate bootstrap preemption. */
    }

    requirement def <'VICTORIOS-REDUND-004-11'> LiveVotedIpcAndStandbyRespawnLeaf11 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted IPC lifecycle module shall schedule replicas, reclaim quarantined slots, check clean exits, and drain shutdown. */
    }

    requirement def <'VICTORIOS-REDUND-005'> LiveVotedVfsAndEdacContainment {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-005";
            normType = "shall";
        }
        doc /* The redundancy subsystem shall replicate the VFS server deterministically and contain uncorrectable EDAC errors. */
    }

    requirement def <'VICTORIOS-REDUND-005-01'> LiveVotedVfsAndEdacContainmentLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-005-01";
            normType = "shall";
        }
        doc /* The voted VFS proxy shall classify reply payloads, replay outbound calls deterministically, and manage replica states. */
    }

    requirement def <'VICTORIOS-REDUND-005-02'> LiveVotedVfsAndEdacContainmentLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted VFS lifecycle module shall provision isolated replica buffers, wire CNodes, and roll back failures. */
    }

    requirement def <'VICTORIOS-REDUND-005-03'> LiveVotedVfsAndEdacContainmentLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted VFS lifecycle module shall schedule replicas, reclaim quarantined slots, drain shutdown, and plant test faults. */
    }

    requirement def <'VICTORIOS-REDUND-005-04'> LiveVotedVfsAndEdacContainmentLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted VFS runtime shall serialise voting rounds and intercept outbound driver and block calls for replay. */
    }

    requirement def <'VICTORIOS-REDUND-005-05'> LiveVotedVfsAndEdacContainmentLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted VFS runtime shall fan out requests, hash replies, commit quorum verdicts, and fan out shutdown. */
    }

    requirement def <'VICTORIOS-REDUND-005-06'> LiveVotedVfsAndEdacContainmentLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare voted VFS lifecycle hooks and live EDAC fault-injection entry points. */
    }

    requirement def <'VICTORIOS-REDUND-005-07'> LiveVotedVfsAndEdacContainmentLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel EDAC runtime shall deliver SIGBUS on userspace scrub errors and plant CRC32C test faults. */
    }

    requirement def <'VICTORIOS-REDUND-005-08'> LiveVotedVfsAndEdacContainmentLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted network lifecycle module shall plant live scrub EDAC faults into an active voter replica. */
    }

    requirement def <'VICTORIOS-REDUND-005-09'> LiveVotedVfsAndEdacContainmentLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted VFS lifecycle module shall track ensemble liveness, verify clean exits, and reclaim drained slots. */
    }

    requirement def <'VICTORIOS-REDUND-005-10'> LiveVotedVfsAndEdacContainmentLeaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted VFS runtime shall execute leader outbound replay, digest voting, and active-standby failover. */
    }

    requirement def <'VICTORIOS-REDUND-005-11'> LiveVotedVfsAndEdacContainmentLeaf11 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare voted VFS execution, quarantine, shutdown, and fault hooks. */
    }

    requirement def <'VICTORIOS-REDUND-005-12'> LiveVotedVfsAndEdacContainmentLeaf12 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The VFS outbound replay log shall record leader calls, latch overflows, and reject mismatched follower replays. */
    }

    requirement def <'VICTORIOS-REDUND-005-13'> LiveVotedVfsAndEdacContainmentLeaf13 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The VFS staged write log shall buffer voter block writes, overlay local reads, and compute summary digests. */
    }

    requirement def <'VICTORIOS-REDUND-005-14'> LiveVotedVfsAndEdacContainmentLeaf14 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The voted VFS outbound unit shall acquire CAS locks, intercept downstream calls, and flush committed writes. */
    }

    requirement def <'VICTORIOS-REDUND-006'> LiveBlkStandbyFailoverAndWatchdog {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-006";
            normType = "shall";
        }
        doc /* The redundancy subsystem shall run Active-Standby failover, respawn, and watchdogs for the block server. */
    }

    requirement def <'VICTORIOS-REDUND-006-01'> LiveBlkStandbyFailoverAndWatchdogLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The block standby module shall manage replica slots, closed CNodes, attachment, revocation, and teardown. */
    }

    requirement def <'VICTORIOS-REDUND-006-02'> LiveBlkStandbyFailoverAndWatchdogLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The block standby module shall promote standbys, respawn clean replicas, drain shutdown, and reclaim state. */
    }

    requirement def <'VICTORIOS-REDUND-006-03'> LiveBlkStandbyFailoverAndWatchdogLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The block standby module shall expose lifecycle queries, service failover, and plant scrub test faults. */
    }

    requirement def <'VICTORIOS-REDUND-006-04'> LiveBlkStandbyFailoverAndWatchdogLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare block standby launch descriptors and lifecycle hooks. */
    }

    requirement def <'VICTORIOS-REDUND-006-05'> LiveBlkStandbyFailoverAndWatchdogLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-006-05";
            normType = "shall";
        }
        doc /* The block server shall refresh hybrid heartbeats, re-initialise AHCI on promotion, and trigger stall faults. */
    }

    requirement def <'VICTORIOS-REDUND-006-06'> LiveBlkStandbyFailoverAndWatchdogLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel redundancy module shall unify M6 replica scheduling, servicing, shutdown, and reclamation. */
    }

    requirement def <'VICTORIOS-REDUND-006-07'> LiveBlkStandbyFailoverAndWatchdogLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare unified M6 redundancy lifecycle and block standby queries. */
    }

    requirement def <'VICTORIOS-REDUND-007'> LivePosixStandbyAndReplay {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-007";
            normType = "shall";
        }
        doc /* The redundancy subsystem shall run Active-Standby replication with IPC and syscall replay for the POSIX server. */
    }

    requirement def <'VICTORIOS-REDUND-007-01'> LivePosixStandbyAndReplayLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Redundancy";
            clause = "VICTORIOS-REDUND-007-01";
            normType = "shall";
        }
        doc /* The POSIX proxy header shall model Active-Standby cutover, outbound IPC replay, and syscall replay logs. */
    }

    requirement def <'VICTORIOS-REDUND-007-02'> LivePosixStandbyAndReplayLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX replica lifecycle module shall provision private buffers, omit worker slots, and roll back failed launches. */
    }

    requirement def <'VICTORIOS-REDUND-007-03'> LivePosixStandbyAndReplayLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX replica lifecycle module shall quarantine faulted slots, inject scrub errors, shut down, and reclaim state. */
    }

    requirement def <'VICTORIOS-REDUND-007-04'> LivePosixStandbyAndReplayLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX replica runtime module shall replay outbound VFS, network, init, and side-effecting kernel syscalls. */
    }

    requirement def <'VICTORIOS-REDUND-007-05'> LivePosixStandbyAndReplayLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX replica runtime module shall snapshot client buffers, dispatch rounds, verify digests, and cut over cleanly. */
    }

    requirement def <'VICTORIOS-REDUND-007-06'> LivePosixStandbyAndReplayLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare POSIX standby launch descriptors, queries, and IPC hooks. */
    }

    requirement def <'VICTORIOS-REDUND-007-07'> LivePosixStandbyAndReplayLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The kernel reliability header shall declare POSIX syscall replay, quarantine, fault, and shutdown hooks. */
    }

    requirement def <'VICTORIOS-REDUND-007-08'> LivePosixStandbyAndReplayLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX replica lifecycle module shall expose atomic endpoint queries and ensemble exit status checks. */
    }

    requirement def <'VICTORIOS-REDUND-007-09'> LivePosixStandbyAndReplayLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX replica runtime module shall classify replayed syscalls and bundle round context descriptors. */
    }

    requirement def <'VICTORIOS-REDUND-007-10'> LivePosixStandbyAndReplayLeaf10 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX replica lifecycle module shall revoke worker slots, insert core capabilities, attach groups, and roll back. */
    }

    requirement def <'VICTORIOS-REDUND-007-11'> LivePosixStandbyAndReplayLeaf11 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-005";
            normType = "shall";
        }
        doc /* The POSIX replica runtime shall clear reply slices before running standby verification rounds. */
    }

    requirement def <'VICTORIOS-REDUND-004-12'> LiveVotedIpcAndStandbyRespawnLeaf12 {
        @NormativeRef {
            'standard' = "VICTORIOS-TCB";
            volume = "Assurance Boundary";
            clause = "VICTORIOS-TCB-006";
            normType = "shall";
        }
        doc /* The standby failover path shall revoke and re-grant driver platform capability slots atomically. */
    }
}
