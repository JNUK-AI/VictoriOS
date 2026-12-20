package VictoriosCapabilityVerification {
    doc /* Verification cases tracing Capability.hpp security requirements to formal proofs. */
    private import VictoriosNormativeRef::*;
    private import VictoriosCapabilityRequirements::*;

    verification def VerifyCapabilityAttenuation {
        doc /* Verifies monotonic rights attenuation on CapabilityRights and Capability::mint. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-CAP-001";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 0";
            component = "include/victorios/ipc/Capability.hpp";
            smtProof = "verification/smt/capability_proof.py";
            bmcProof = "verification/bmc/capability_bmc.cpp";
            tlaModel = "verification/tla/CapabilityDelegation.tla";
            runtimeTest = "tests/host/CapabilityTest.cpp";
        }
        objective {
            verify requirement req : CapabilityMonotonicAttenuation;
        }
    }

    verification def VerifyCapabilityBadgeImmutability {
        doc /* Verifies badge immutability and null handling on Capability::mint. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-CAP-002";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 0";
            component = "include/victorios/ipc/Capability.hpp";
            smtProof = "verification/smt/capability_proof.py";
            bmcProof = "verification/bmc/capability_bmc.cpp";
            tlaModel = "verification/tla/CapabilityDelegation.tla";
            runtimeTest = "tests/host/CapabilityTest.cpp";
        }
        objective {
            verify requirement req : CapabilityBadgeImmutability;
        }
    }

    verification def VerifyCapabilityResourceEncoding {
        doc /* Verifies IO port range packing and IRQ GSI round-trip encoding. */
        @VerificationTrace {
            requirementId = "VICTORIOS-SEC-CAP-003";
            subsystem = "Microkernel";
            status = "verified";
            targetPhase = "Phase 0";
            component = "include/victorios/ipc/Capability.hpp";
            smtProof = "verification/smt/capability_proof.py";
            bmcProof = "verification/bmc/capability_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CapabilityTest.cpp";
        }
        objective {
            verify requirement req : CapabilityResourceEncoding;
        }
    }
}
