package VictoriosIntrusionToleranceVerify {
    doc /* Verification cases tracing Simplex worker containment, majority-voted policy gates, and forward-secure audit requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosIntrusionToleranceRequirements::*;

    verification def TraceIntrusion001 {
        doc /* Traces requirement VICTORIOS-INTRUSION-001 to SimplexWorkerSupervisor.hpp and VotedSecurityGate.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-INTRUSION-001";
            subsystem = "IntrusionTolerance";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/sys/SimplexWorkerSupervisor.hpp, include/victorios/sys/VotedSecurityGate.hpp";
            smtProof = "verification/smt/voted_security_gate_proof.py";
            bmcProof = "verification/bmc/intrusion_tolerance_bmc.cpp";
            tlaModel = "verification/tla/SimplexContainment.tla";
            runtimeTest = "tests/host/SimplexWorkerSupervisorTest.cpp";
        }
        objective {
            verify requirement req : IntrusionTolerantSupervisor;
        }
    }

    verification def TraceIntrusion00101 {
        doc /* Traces leaf requirement VICTORIOS-INTRUSION-001-01 to SimplexWorkerSupervisor.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-INTRUSION-001-01";
            parentRequirementId = "VICTORIOS-INTRUSION-001";
            subsystem = "IntrusionTolerance";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/sys/SimplexWorkerSupervisor.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/intrusion_tolerance_bmc.cpp";
            tlaModel = "verification/tla/SimplexContainment.tla";
            runtimeTest = "tests/host/SimplexWorkerSupervisorTest.cpp";
        }
        objective {
            verify requirement req : SimplexWorkerSupervisorHeaderReq;
        }
    }

    verification def TraceIntrusion00102 {
        doc /* Traces leaf requirement VICTORIOS-INTRUSION-001-02 to VotedSecurityGate.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-INTRUSION-001-02";
            parentRequirementId = "VICTORIOS-INTRUSION-001";
            subsystem = "IntrusionTolerance";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/sys/VotedSecurityGate.hpp";
            smtProof = "verification/smt/voted_security_gate_proof.py";
            bmcProof = "verification/bmc/intrusion_tolerance_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/VotedSecurityGateTest.cpp";
        }
        objective {
            verify requirement req : VotedSecurityGateHeaderReq;
        }
    }

    verification def TraceIntrusion002 {
        doc /* Traces requirement VICTORIOS-INTRUSION-002 to ForwardSecureAudit.hpp and KernelSecurityAudit.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-INTRUSION-002";
            subsystem = "IntrusionTolerance";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/sys/ForwardSecureAudit.hpp, kernel/KernelSecurityAudit.cpp";
            smtProof = "verification/smt/audit_ratchet_proof.py";
            bmcProof = "verification/bmc/intrusion_tolerance_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ForwardSecureAuditTest.cpp";
        }
        objective {
            verify requirement req : ForwardSecureAuditSubsystem;
        }
    }

    verification def TraceIntrusion00201 {
        doc /* Traces leaf requirement VICTORIOS-INTRUSION-002-01 to ForwardSecureAudit.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-INTRUSION-002-01";
            parentRequirementId = "VICTORIOS-INTRUSION-002";
            subsystem = "IntrusionTolerance";
            status = "verified";
            targetPhase = "Phase 6";
            component = "include/victorios/sys/ForwardSecureAudit.hpp";
            smtProof = "verification/smt/audit_ratchet_proof.py";
            bmcProof = "verification/bmc/intrusion_tolerance_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ForwardSecureAuditTest.cpp";
        }
        objective {
            verify requirement req : ForwardSecureAuditHeaderReq;
        }
    }

    verification def TraceIntrusion00202 {
        doc /* Traces leaf requirement VICTORIOS-INTRUSION-002-02 to kernel/KernelSecurityAudit.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-INTRUSION-002-02";
            parentRequirementId = "VICTORIOS-INTRUSION-002";
            subsystem = "IntrusionTolerance";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "kernel/KernelSecurityAudit.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_intrusion_tolerance.py";
        }
        objective {
            verify requirement req : KernelSecurityAuditUnitReq;
        }
    }
}
