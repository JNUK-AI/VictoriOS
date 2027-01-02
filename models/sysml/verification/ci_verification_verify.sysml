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
            component = "tools/ci_container.py, cmake/TestingAndGates.cmake, tools/cmake_audits.py";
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
        doc /* Traces leaf requirement VICTORIOS-CI-001-02 to cmake/TestingAndGates.cmake. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-001-02";
            parentRequirementId = "VICTORIOS-CI-001";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "cmake/TestingAndGates.cmake";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_ci_container.py";
        }
        objective {
            verify requirement req : ParallelCtestGateScheduling;
        }
    }

    verification def TraceCi00103 {
        doc /* Traces leaf requirement VICTORIOS-CI-001-03 to tools/cmake_audits.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-001-03";
            parentRequirementId = "VICTORIOS-CI-001";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tools/cmake_audits.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_cmake_audits.py";
        }
        objective {
            verify requirement req : CmakeBuildFileLengthGate;
        }
    }

    verification def TraceCi002 {
        doc /* Traces requirement VICTORIOS-CI-002 to the two-tier dataset pipeline scripts. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-002";
            subsystem = "Verification";
            status = "verified";
            targetPhase = "Phase 5";
            component = "tools/bosun_dataset/extract_tier_a.py, tools/bosun_dataset/synthesise_tier_b.py, tools/bosun_dataset/oracle_filter.py, tools/bosun_dataset/assemble_and_train.py";
            smtProof = "verification/smt/dataset_manifest_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_bosun_dataset.py";
        }
        objective {
            verify requirement req : BosunDatasetPipeline;
        }
    }

    verification def TraceCi00201 {
        doc /* Traces leaf requirement VICTORIOS-CI-002-01 to tools/bosun_dataset/extract_tier_a.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-002-01";
            parentRequirementId = "VICTORIOS-CI-002";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tools/bosun_dataset/extract_tier_a.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_bosun_dataset.py";
        }
        objective {
            verify requirement req : TierADeterministicExtractor;
        }
    }

    verification def TraceCi00202 {
        doc /* Traces leaf requirement VICTORIOS-CI-002-02 to tools/bosun_dataset/synthesise_tier_b.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-002-02";
            parentRequirementId = "VICTORIOS-CI-002";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tools/bosun_dataset/synthesise_tier_b.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_bosun_dataset.py";
        }
        objective {
            verify requirement req : TierBCachedSynthesiser;
        }
    }

    verification def TraceCi00203 {
        doc /* Traces leaf requirement VICTORIOS-CI-002-03 to tools/bosun_dataset/oracle_filter.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-002-03";
            parentRequirementId = "VICTORIOS-CI-002";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "tools/bosun_dataset/oracle_filter.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_bosun_dataset.py";
        }
        objective {
            verify requirement req : TierBOracleFilter;
        }
    }

    verification def TraceCi00204 {
        doc /* Traces leaf requirement VICTORIOS-CI-002-04 to tools/bosun_dataset/assemble_and_train.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CI-002-04";
            parentRequirementId = "VICTORIOS-CI-002";
            subsystem = "Verification";
            status = "verified";
            targetPhase = "Phase 5";
            component = "tools/bosun_dataset/assemble_and_train.py";
            smtProof = "verification/smt/dataset_manifest_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_bosun_dataset.py";
        }
        objective {
            verify requirement req : DatasetAssemblerAndQualGate;
        }
    }
}
