package VictoriosTier8ReliabilityVerify {
    doc /* Verification cases tracing Tier T8 quantitative CTMC reliability solver and table checks. */
    private import VictoriosNormativeRef::*;
    private import VictoriosTier8ReliabilityRequirements::*;

    verification def TraceRel008 {
        doc /* Traces requirement VICTORIOS-REL-008 to Tier T8 CTMC solver, verifier, Z3 proof, and tests. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REL-008";
            subsystem = "Verification";
            status = "verified";
            targetPhase = "Phase 2";
            component = "tools/tier8_ctmc.py, tools/verify_tier8_ctmc.py";
            smtProof = "verification/smt/tier8_reliability_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_tier8_ctmc.py";
        }
        objective {
            verify requirement req : QuantitativeReliabilityCtmcVerification;
        }
    }

    verification def TraceRel00801 {
        doc /* Traces leaf requirement VICTORIOS-REL-008-01 to tools/tier8_ctmc.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REL-008-01";
            parentRequirementId = "VICTORIOS-REL-008";
            subsystem = "Verification";
            status = "verified";
            targetPhase = "Phase 2";
            component = "tools/tier8_ctmc.py";
            smtProof = "verification/smt/tier8_reliability_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_tier8_ctmc.py";
        }
        objective {
            verify requirement req : ExactRationalCtmcSolver;
        }
    }

    verification def TraceRel00802 {
        doc /* Traces leaf requirement VICTORIOS-REL-008-02 to tools/verify_tier8_ctmc.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-REL-008-02";
            parentRequirementId = "VICTORIOS-REL-008";
            subsystem = "Verification";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "tools/verify_tier8_ctmc.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_tier8_ctmc.py";
        }
        objective {
            verify requirement req : QuantitativeReliabilityGateAndTables;
        }
    }
}
