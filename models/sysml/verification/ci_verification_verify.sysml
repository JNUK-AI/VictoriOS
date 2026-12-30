package VictoriosCiVerificationVerify {
    doc /* Verification cases tracing offline container runner and parallel CTest scheduling requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosCiVerificationRequirements::*;

    verification def TraceCi001 {
        doc /* Traces requirement VICTORIOS-CI-001 to container runner and CTest configuration. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-001";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tools/ci_container.py, CMakeLists.txt";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_ci_container.py";
        }
        objective {
            verify requirement req : VerificationHarnessAndParallelGates;
        }
    }

    verification def TraceCi00101 {
        doc /* Traces leaf requirement VICTORIOS-CI-001-01 to tools/ci_container.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-001-01";
            parentRequirementId = "VICTORIOS-CI-001";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tools/ci_container.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_ci_container.py";
        }
        objective {
            verify requirement req : PinnedOfflineContainerRunner;
        }
    }

    verification def TraceCi00102 {
        doc /* Traces leaf requirement VICTORIOS-CI-001-02 to CMakeLists.txt. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-001-02";
            parentRequirementId = "VICTORIOS-CI-001";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "CMakeLists.txt";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_ci_container.py";
        }
        objective {
            verify requirement req : ParallelCtestGateScheduling;
        }
    }
}
