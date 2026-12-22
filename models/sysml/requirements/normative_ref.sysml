package VictoriosNormativeRef {
    doc /* Metadata definitions for normative citations and formal verification traceability. */
    private import ScalarValues::*;

    metadata def NormativeRef {
        doc /* Normative standard, volume, clause, and keyword attached to a requirement. */
        attribute 'standard' : String;
        attribute volume : String;
        attribute clause : String;
        attribute normType : String;
    }

    metadata def VerificationTrace {
        doc /* Machine-readable link from a requirement to component, proofs, and runtime tests. */
        attribute requirementId : String;
        attribute parentRequirementId : String[0..1];
        attribute subsystem : String;
        attribute status : String;
        attribute targetPhase : String;
        attribute component : String;
        attribute proofScope : String[0..1];
        attribute smtProof : String;
        attribute bmcProof : String;
        attribute tlaModel : String;
        attribute runtimeTest : String;
        attribute testCategories : String[0..1];
        attribute testTargets : String[0..1];
    }
}
