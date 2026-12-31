package HeraldProgramVerify {
    doc /* Verification cases tracing local CPU-only Herald requirements. */
    private import VictoriosNormativeRef::*;
    private import HeraldProgramRequirements::*;

    verification def TraceHerald001 {
        doc /* Traces requirement VICTORIOS-HERALD-001 to HostedCxxShim.cpp, CpuHeraldEngine.hpp, and HeraldMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-HERALD-001";
            subsystem = "Herald";
            status = "verified";
            targetPhase = "Phase 6";
            component = "libc/src/HostedCxxShim.cpp, userspace/programs/herald/include/herald_app/CpuHeraldEngine.hpp, userspace/programs/herald/src/HeraldMain.cpp";
            smtProof = "userspace/programs/herald/verification/smt/herald_sandbox_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/herald/tests/CpuHeraldEngineTest.cpp";
        }
        objective {
            verify requirement req : LocalHeraldInferenceService;
        }
    }

    verification def TraceHerald00101 {
        doc /* Traces leaf requirement VICTORIOS-HERALD-001-01 to libc/src/HostedCxxShim.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-HERALD-001-01";
            parentRequirementId = "VICTORIOS-HERALD-001";
            subsystem = "Herald";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "libc/src/HostedCxxShim.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/herald/tests/CpuHeraldEngineTest.cpp";
        }
        objective {
            verify requirement req : HostedCxxShimReq;
        }
    }

    verification def TraceHerald00102 {
        doc /* Traces leaf requirement VICTORIOS-HERALD-001-02 to CpuHeraldEngine.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-HERALD-001-02";
            parentRequirementId = "VICTORIOS-HERALD-001";
            subsystem = "Herald";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/programs/herald/include/herald_app/CpuHeraldEngine.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/herald/tests/CpuHeraldEngineTest.cpp";
        }
        objective {
            verify requirement req : CpuHeraldEngineHeaderReq;
        }
    }

    verification def TraceHerald00103 {
        doc /* Traces leaf requirement VICTORIOS-HERALD-001-03 to HeraldMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-HERALD-001-03";
            parentRequirementId = "VICTORIOS-HERALD-001";
            subsystem = "Herald";
            status = "verified";
            targetPhase = "Phase 6";
            component = "userspace/programs/herald/src/HeraldMain.cpp";
            smtProof = "userspace/programs/herald/verification/smt/herald_sandbox_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_airgapped_bosun.py";
        }
        objective {
            verify requirement req : HeraldMainServerReq;
        }
    }
}
