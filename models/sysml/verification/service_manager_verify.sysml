package VictoriosServiceManagerVerify {
    doc /* Verification cases tracing capability-routed userspace service manifest, graph, supervision, generation, and ring-buffer log requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosServiceManagerRequirements::*;

    verification def TraceSvc001 {
        doc /* Traces requirement VICTORIOS-SVC-001 to ServiceManifest.hpp and ServiceGraph.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-001";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceManifest.hpp, include/victorios/sys/ServiceManifestParser.hpp, include/victorios/sys/ServiceGraph.hpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceGraphTest.cpp";
        }
        objective {
            verify requirement req : ServiceManifestAndGraph;
        }
    }

    verification def TraceSvc00101 {
        doc /* Traces leaf requirement VICTORIOS-SVC-001-01 to ServiceManifest.hpp schema types. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-001-01";
            parentRequirementId = "VICTORIOS-SVC-001";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceManifest.hpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceManifestTest.cpp";
        }
        objective {
            verify requirement req : ServiceManifestSchemaLeaf01;
        }
    }

    verification def TraceSvc00102 {
        doc /* Traces leaf requirement VICTORIOS-SVC-001-02 to ServiceManifestParser.hpp parser and confinement compiler. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-001-02";
            parentRequirementId = "VICTORIOS-SVC-001";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceManifestParser.hpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceManifestTest.cpp";
        }
        objective {
            verify requirement req : ServiceManifestParserLeaf02;
        }
    }

    verification def TraceSvc00103 {
        doc /* Traces leaf requirement VICTORIOS-SVC-001-03 to ServiceGraph.hpp dependency and capability resolver. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-001-03";
            parentRequirementId = "VICTORIOS-SVC-001";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceGraph.hpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceGraphTest.cpp";
        }
        objective {
            verify requirement req : ServiceGraphResolverLeaf03;
        }
    }

    verification def TraceSvc002 {
        doc /* Traces requirement VICTORIOS-SVC-002 to ServiceSupervisor.hpp and ServiceLogRing.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-002";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceSupervisor.hpp, include/victorios/sys/ServiceLogRing.hpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "verification/tla/ServiceSupervision.tla";
            runtimeTest = "tests/host/ServiceSupervisorTest.cpp";
        }
        objective {
            verify requirement req : ServiceSupervisionAndObservability;
        }
    }

    verification def TraceSvc00201 {
        doc /* Traces leaf requirement VICTORIOS-SVC-002-01 to ServiceSupervisor.hpp lifecycle and tree escalation. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-002-01";
            parentRequirementId = "VICTORIOS-SVC-002";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceSupervisor.hpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "verification/tla/ServiceSupervision.tla";
            runtimeTest = "tests/host/ServiceSupervisorTest.cpp";
        }
        objective {
            verify requirement req : ServiceSupervisorTreeLeaf01;
        }
    }

    verification def TraceSvc00202 {
        doc /* Traces leaf requirement VICTORIOS-SVC-002-02 to ServiceSupervisor.hpp atomic generations and rollback. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-002-02";
            parentRequirementId = "VICTORIOS-SVC-002";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceSupervisor.hpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "verification/tla/ServiceSupervision.tla";
            runtimeTest = "tests/host/ServiceSupervisorTest.cpp";
        }
        objective {
            verify requirement req : ServiceGenerationCommitLeaf02;
        }
    }

    verification def TraceSvc00203 {
        doc /* Traces leaf requirement VICTORIOS-SVC-002-03 to ServiceLogRing.hpp bounded log buffers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-002-03";
            parentRequirementId = "VICTORIOS-SVC-002";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceLogRing.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceLogRingTest.cpp";
        }
        objective {
            verify requirement req : ServiceLogRingLeaf03;
        }
    }

    verification def TraceSvc003 {
        doc /* Traces requirement VICTORIOS-SVC-003 to SvcProtocol.hpp, ServiceProcFmt.hpp, PosixSvcBridgeOps.cpp, SvcMain.cpp, and KernelSvcLaunch.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/ipc/SvcProtocol.hpp, include/victorios/sys/ServiceProcFmt.hpp, userspace/posix/PosixSvcBridgeOps.hpp, userspace/posix/PosixSvcBridgeOps.cpp, userspace/svc/SvcMain.cpp, kernel/KernelSvcLaunch.hpp, kernel/KernelSvcLaunch.cpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "verification/tla/ServiceSupervision.tla";
            runtimeTest = "tests/host/ServiceProcFmtTest.cpp";
        }
        objective {
            verify requirement req : ServiceManagerRuntimeAndBridge;
        }
    }

    verification def TraceSvc00301 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-01 to SvcProtocol.hpp wire structures and opcodes. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-01";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/ipc/SvcProtocol.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceProcFmtTest.cpp";
        }
        objective {
            verify requirement req : SvcProtocolHeaderLeaf01;
        }
    }

    verification def TraceSvc00302 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-02 to ServiceProcFmt.hpp telemetry formatting and audit sealing. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-02";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceProcFmt.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceProcFmtTest.cpp";
        }
        objective {
            verify requirement req : ServiceProcFmtHeaderLeaf02;
        }
    }

    verification def TraceSvc00303 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-03 to userspace/posix/PosixSvcBridgeOps.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-03";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/posix/PosixSvcBridgeOps.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : PosixSvcBridgeHeaderLeaf03;
        }
    }

    verification def TraceSvc00304 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-04 to userspace/posix/PosixSvcBridgeOps.cpp execution handlers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-04";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/posix/PosixSvcBridgeOps.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : PosixSvcBridgeExecLeaf04;
        }
    }

    verification def TraceSvc00305 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-05 to userspace/posix/PosixSvcBridgeOps.cpp channel and telemetry handlers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-05";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/posix/PosixSvcBridgeOps.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : PosixSvcBridgeChannelLeaf05;
        }
    }

    verification def TraceSvc00306 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-06 to userspace/svc/SvcMain.cpp state and query handlers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-06";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/svc/SvcMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : SvcServerStateHandlersLeaf06;
        }
    }

    verification def TraceSvc00307 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-07 to userspace/svc/SvcMain.cpp lifecycle loop and reverse drain. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-07";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/svc/SvcMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : SvcServerLifecycleLoopLeaf07;
        }
    }

    verification def TraceSvc00308 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-08 to kernel/KernelSvcLaunch.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-08";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "kernel/KernelSvcLaunch.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : KernelSvcLaunchHeaderLeaf08;
        }
    }

    verification def TraceSvc00309 {
        doc /* Traces leaf requirement VICTORIOS-SVC-003-09 to kernel/KernelSvcLaunch.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-003-09";
            parentRequirementId = "VICTORIOS-SVC-003";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "kernel/KernelSvcLaunch.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : KernelSvcLaunchUnitLeaf09;
        }
    }

    verification def TraceSvc004 {
        doc /* Traces requirement VICTORIOS-SVC-004 to ServiceGenerationLoader.hpp, libc sys/svc.h, SvcCtl.cpp, and ports/svcctl/svcctl.c. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-004";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceGenerationLoader.hpp, libc/include/sys/svc.h, libc/src/posix/SvcCtl.cpp, ports/svcctl/svcctl.c";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceGenerationLoaderTest.cpp";
        }
        objective {
            verify requirement req : ServiceGenerationsAndCli;
        }
    }

    verification def TraceSvc00401 {
        doc /* Traces leaf requirement VICTORIOS-SVC-004-01 to ServiceGenerationLoader.hpp multi-service bundle parsing. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-004-01";
            parentRequirementId = "VICTORIOS-SVC-004";
            subsystem = "ServiceManager";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ServiceGenerationLoader.hpp";
            smtProof = "verification/smt/service_manager_proof.py";
            bmcProof = "verification/bmc/service_manager_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ServiceGenerationLoaderTest.cpp";
        }
        objective {
            verify requirement req : ServiceGenerationLoaderLeaf01;
        }
    }

    verification def TraceSvc00402 {
        doc /* Traces leaf requirement VICTORIOS-SVC-004-02 to libc/include/sys/svc.h C control declarations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-004-02";
            parentRequirementId = "VICTORIOS-SVC-004";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "libc/include/sys/svc.h";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : SvcCtlLibcHeaderLeaf02;
        }
    }

    verification def TraceSvc00403 {
        doc /* Traces leaf requirement VICTORIOS-SVC-004-03 to libc/src/posix/SvcCtl.cpp IPC wrappers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-004-03";
            parentRequirementId = "VICTORIOS-SVC-004";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "libc/src/posix/SvcCtl.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : SvcCtlLibcUnitLeaf03;
        }
    }

    verification def TraceSvc00404 {
        doc /* Traces leaf requirement VICTORIOS-SVC-004-04 to ports/svcctl/svcctl.c sovereign CLI utility. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SVC-004-04";
            parentRequirementId = "VICTORIOS-SVC-004";
            subsystem = "ServiceManager";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "ports/svcctl/svcctl.c";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_boot.py";
        }
        objective {
            verify requirement req : SvcCtlCliProgramLeaf04;
        }
    }
}
