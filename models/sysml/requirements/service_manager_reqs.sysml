package VictoriosServiceManagerRequirements {
    doc /* Capability-routed userspace service manifest, dependency graph, hierarchical supervision, generation rollback, and log capture requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-SVC-001'> ServiceManifestAndGraph {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-001";
            normType = "shall";
        }
        doc /* The service manager model shall parse bounded service manifests and validate acyclic capability-routed dependency graphs before execution. */
    }

    requirement def <'VICTORIOS-SVC-001-01'> ServiceManifestSchemaLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-001-01";
            normType = "shall";
        }
        doc /* The service manifest schema shall define bounded service tiers, supervision strategies, capability bindings, and restart budgets without heap allocation. */
    }

    requirement def <'VICTORIOS-SVC-001-02'> ServiceManifestParserLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-001-02";
            normType = "shall";
        }
        doc /* The service manifest parser shall parse version-two manifests, enforce posture digest policy, and compile monotonic confinement bundles. */
    }

    requirement def <'VICTORIOS-SVC-001-03'> ServiceGraphResolverLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-001-03";
            normType = "shall";
        }
        doc /* The service graph header shall validate capability uniqueness, acyclic dependency edges, and topological start orders across 32 services. */
    }

    requirement def <'VICTORIOS-SVC-002'> ServiceSupervisionAndObservability {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-002";
            normType = "shall";
        }
        doc /* The service supervision subsystem shall enforce hierarchical restart trees, standby cutover, atomic generations, and bounded ring-buffer logs. */
    }

    requirement def <'VICTORIOS-SVC-002-01'> ServiceSupervisorTreeLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-002-01";
            normType = "shall";
        }
        doc /* The service supervisor header shall enforce bounded lifecycle transitions, supervision tree escalation, and warm standby cutover. */
    }

    requirement def <'VICTORIOS-SVC-002-02'> ServiceGenerationCommitLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-002-02";
            normType = "shall";
        }
        doc /* The service supervisor header shall commit hashed service generations atomically and roll back failed critical services cleanly. */
    }

    requirement def <'VICTORIOS-SVC-002-03'> ServiceLogRingLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-002-03";
            normType = "shall";
        }
        doc /* The service log ring header shall capture background service output inside bounded 4 kB circular buffers without heap allocation. */
    }

    requirement def <'VICTORIOS-SVC-003'> ServiceManagerRuntimeAndBridge {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-003";
            normType = "shall";
        }
        doc /* The service manager runtime shall expose badged IPC control, bridge confined process execution, and report telemetry through /proc/services. */
    }

    requirement def <'VICTORIOS-SVC-003-01'> SvcProtocolHeaderLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-003-01";
            normType = "shall";
        }
        doc /* The service control protocol header shall define badged SvcOp opcodes and fixed-size wire snapshots for service queries. */
    }

    requirement def <'VICTORIOS-SVC-003-02'> ServiceProcFmtHeaderLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-003-02";
            normType = "shall";
        }
        doc /* The service telemetry formatter shall render /proc/services summaries and seal lifecycle events into the forward-secure audit chain. */
    }

    requirement def <'VICTORIOS-SVC-003-03'> PosixSvcBridgeHeaderLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-003-03";
            normType = "shall";
        }
        doc /* The POSIX service bridge header shall declare badged bridge dispatch, channel setup, /proc/services rendering, and shutdown entry points. */
    }

    requirement def <'VICTORIOS-SVC-003-04'> PosixSvcBridgeExecLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-003-04";
            normType = "shall";
        }
        doc /* The POSIX service bridge execution handlers shall enforce confinement attenuation for spawn, signal reaping, and pre-bound sockets. */
    }

    requirement def <'VICTORIOS-SVC-003-05'> PosixSvcBridgeChannelLeaf05 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-003-05";
            normType = "shall";
        }
        doc /* The POSIX service bridge channel shall map the shared 8 kB buffer, render /proc/services, and relay shutdown cleanly. */
    }

    requirement def <'VICTORIOS-SVC-003-06'> SvcServerStateHandlersLeaf06 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-003-06";
            normType = "shall";
        }
        doc /* The Ring-3 service manager server shall parse generation commits, serve status and log queries, and seal audit records. */
    }

    requirement def <'VICTORIOS-SVC-003-07'> SvcServerLifecycleLoopLeaf07 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-003-07";
            normType = "shall";
        }
        doc /* The Ring-3 service manager server loop shall dispatch badged lifecycle operations and drain services in reverse topological order. */
    }

    requirement def <'VICTORIOS-SVC-003-08'> KernelSvcLaunchHeaderLeaf08 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Kernel";
            clause = "VICTORIOS-SVC-003-08";
            normType = "shall";
        }
        doc /* The kernel service launch header shall declare boot module registration, capability setup, scheduler wiring, and shutdown hooks. */
    }

    requirement def <'VICTORIOS-SVC-003-09'> KernelSvcLaunchUnitLeaf09 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Kernel";
            clause = "VICTORIOS-SVC-003-09";
            normType = "shall";
        }
        doc /* The kernel service launch unit shall allocate badged svc.elf capabilities, register its protected server thread, and drain shutdown cleanly. */
    }

    requirement def <'VICTORIOS-SVC-004'> ServiceGenerationsAndCli {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-004";
            normType = "shall";
        }
        doc /* The service control toolchain shall parse immutable generation bundles, relay root-authorised commands, and expose a sovereign svcctl utility. */
    }

    requirement def <'VICTORIOS-SVC-004-01'> ServiceGenerationLoaderLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-004-01";
            normType = "shall";
        }
        doc /* The generation loader header shall parse multi-service generation bundles, validate acyclic graphs, and verify generation digests without heap allocation. */
    }

    requirement def <'VICTORIOS-SVC-004-02'> SvcCtlLibcHeaderLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-004-02";
            normType = "shall";
        }
        doc /* The service control C header shall declare userspace control functions for generation commit, rollback, status, logs, and lifecycle commands. */
    }

    requirement def <'VICTORIOS-SVC-004-03'> SvcCtlLibcUnitLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-004-03";
            normType = "shall";
        }
        doc /* The service control libc unit shall marshal bounded payloads over PosixOp::SvcCtl and translate negative kernel errors to errno. */
    }

    requirement def <'VICTORIOS-SVC-004-04'> SvcCtlCliProgramLeaf04 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Userspace";
            clause = "VICTORIOS-SVC-004-04";
            normType = "shall";
        }
        doc /* The sovereign svcctl utility shall execute status, graph, logs, start, stop, restart, commit, and rollback commands against svc.elf. */
    }
}
