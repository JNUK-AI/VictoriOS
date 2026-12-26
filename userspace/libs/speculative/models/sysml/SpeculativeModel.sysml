package SpeculativeStandards {
    doc /* Standalone normative standards catalog for the reusable draftless speculative decoding library.
           Scoped strictly to Herald requirements REQ-007, REQ-010, REQ-011, and REQ-020. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata item describing an external normative standard or specification governing userspace/libs/speculative. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

item SAM_Decoding_Spec : NormativeSpecification {
        doc /* Draftless Suffix Automaton (SAM) and Prompt Lookup Decoding (PLD) speculative decoding reference. */
        :>> identifier = "SAM-Decoding / Prompt Lookup Decoding";
        :>> title = "SAM-Decoding: Speculative Decoding via Suffix Automaton & Prompt Lookup Decoding";
        :>> version = "2024";
        :>> uri = "https://arxiv.org/abs/2411.10666";
    }

    item ISO_IEC_14882_2024_Cpp23 : NormativeSpecification {
        doc /* ISO/IEC 14882:2024 C++23 language and standard library specification. */
        :>> identifier = "ISO/IEC 14882:2024";
        :>> title = "Programming Languages — C++ (C++23)";
        :>> version = "2024";
        :>> uri = "https://www.iso.org/standard/83626.html";
    }
}

package SpeculativeTypes {
    doc /* Value types and enumerations for userspace/libs/speculative (REQ-010, REQ-011, REQ-020). */
    private import ScalarValues::*;

    enum def ProposerKind {
        doc /* Supported draftless speculative proposer strategies. */
        enum off;
        enum simple;
        enum map_k;
        enum sam;
    }

    attribute def ProposerProfile {
        doc /* Memory-boundedness, alignment, and greedy-equivalence guarantees of NgramProposer. */
        attribute enforces_bounded_index : Boolean;
        attribute guarantees_follower_exists : Boolean;
        attribute preserves_exact_greedy : Boolean;
        attribute enforces_zero_refeed_rollback : Boolean;
    }

    attribute def LibraryImplementationProfile {
        doc /* Language standard, dependency budget, and isolation profile for userspace/libs/speculative. */
        attribute language_standard : String;
        attribute third_party_dep_count : Natural;
        attribute has_herald_back_deps : Boolean;
    }
}

package SpeculativeRequirements {
    doc /* Scoped requirements for userspace/libs/speculative derived from Herald REQ-007, REQ-010, REQ-011, and REQ-020. */
    private import SpeculativeTypes::*;
    private import SpeculativeStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'SPEC-001'> BoundedProposerIndexRequirement {
        doc /* Proposer indexes shall enforce memory bounds and record only followed token positions. */
        @NormativeRef {
            'standard' = "SAM-Decoding / Prompt Lookup Decoding";
            volume = "Algorithm Specification";
            clause = "Bounded online Suffix Automaton and position-indexed n-gram lookup";
            normType = "shall";
        }
        subject profile : ProposerProfile;
        require constraint {
            profile.enforces_bounded_index and profile.guarantees_follower_exists
        }
    }

    requirement def <'SPEC-002'> ExactGreedyVerifyRollbackRequirement {
        doc /* Verification shall emit only confirmed tokens and restore state on mismatch. */
        @NormativeRef {
            'standard' = "SAM-Decoding / Prompt Lookup Decoding";
            volume = "Algorithm Specification";
            clause = "Speculative greedy accept-prefix verification and exact rollback";
            normType = "shall";
        }
        subject profile : ProposerProfile;
        require constraint {
            profile.preserves_exact_greedy and profile.enforces_zero_refeed_rollback
        }
    }

    requirement def <'SPEC-003'> StdlibOnlyIsolationRequirement {
        doc /* The speculative library shall depend only on C++23 and standard library headers. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23 Standard";
            clause = "C++23 language, standard library, and header isolation";
            normType = "shall";
        }
        subject impl : LibraryImplementationProfile;
        require constraint {
            impl.language_standard == "ISO/IEC 14882:2024"
            and impl.third_party_dep_count == 0
            and not impl.has_herald_back_deps
        }
    }

    dependency spec001_standards from BoundedProposerIndexRequirement to SAM_Decoding_Spec;
    dependency spec002_standards from ExactGreedyVerifyRollbackRequirement to SAM_Decoding_Spec;
    dependency spec003_standards from StdlibOnlyIsolationRequirement to ISO_IEC_14882_2024_Cpp23;


    requirement def <'SPEC-001-01'> BoundedProposerIndexRequirementHeader {
        @NormativeRef {
            'standard' = "Speculative Decoding";
            volume = "Algorithmic Spec";
            clause = "Prompt Lookup Bounds";
            normType = "shall";
        }
        doc /* The proposer header shall declare bounded n-gram lookup parameters and draft interfaces. */
    }

    requirement def <'SPEC-001-02'> BoundedProposerIndexRequirementImpl {
        @NormativeRef {
            'standard' = "Speculative Decoding";
            volume = "Algorithmic Spec";
            clause = "Prompt Lookup Bounds";
            normType = "shall";
        }
        doc /* The proposer implementation shall cap suffix length and index capacity during drafting. */
    }

    requirement def <'SPEC-002-01'> ExactGreedyVerifyRollbackRequirementHeader {
        @NormativeRef {
            'standard' = "Speculative Decoding";
            volume = "Algorithmic Spec";
            clause = "Exact Target Equivalence";
            normType = "shall";
        }
        doc /* The proposer header shall declare prefix verification and rollback result records. */
    }

    requirement def <'SPEC-002-02'> ExactGreedyVerifyRollbackRequirementImpl {
        @NormativeRef {
            'standard' = "Speculative Decoding";
            volume = "Algorithmic Spec";
            clause = "Exact Target Equivalence";
            normType = "shall";
        }
        doc /* The proposer implementation shall accept matching prefixes and emit the exact target token on mismatch. */
    }

}

package SpeculativeBlocks {
    doc /* Structural contract for the standalone NgramProposerComponent (REQ-010, REQ-011, REQ-020). */
    private import SpeculativeTypes::*;
    private import SpeculativeRequirements::*;

    part def NgramProposerComponent {
        doc /* Self-contained draftless SAM/PLD, ngram-simple, and ngram-map-k proposer library. */
        attribute proposer_profile : ProposerProfile;
        attribute implementation : LibraryImplementationProfile;

        assert satisfy requirement spec001 : BoundedProposerIndexRequirement by proposer_profile;
        assert satisfy requirement spec002 : ExactGreedyVerifyRollbackRequirement by proposer_profile;
        assert satisfy requirement spec003 : StdlibOnlyIsolationRequirement by implementation;
    }
}

package SpeculativeVerification {
    doc /* Verification objectives for userspace/libs/speculative requirements SPEC-001..SPEC-003 (REQ-007, REQ-010, REQ-011, REQ-020). */
    private import SpeculativeRequirements::*;
    private import SpeculativeBlocks::*;
    private import SpeculativeStandards::*;
    private import VictoriosNormativeRef::*;

    verification def VerifySPEC001 {
        doc /* Traces requirement SPEC-001 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "SPEC-001";
            subsystem = "speculative";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/speculative/include/speculative/NgramProposer.hpp, userspace/libs/speculative/src/NgramProposer.cpp";
            smtProof = "userspace/libs/speculative/verification/smt/speculative_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/speculative/verification/tla/NgramProposer.tla";
            runtimeTest = "userspace/libs/speculative/tests/SpeculativeTest.cpp";
        }
        objective {
            verify requirement req : BoundedProposerIndexRequirement;
        }
    }

    verification def TraceSPEC00101 {
        doc /* Traces leaf requirement SPEC-001-01 to NgramProposer.hpp. */
        @VerificationTrace {
            requirementId = "SPEC-001-01";
            parentRequirementId = "SPEC-001";
            subsystem = "speculative";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/speculative/include/speculative/NgramProposer.hpp";
            smtProof = "userspace/libs/speculative/verification/smt/speculative_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/speculative/verification/tla/NgramProposer.tla";
            runtimeTest = "userspace/libs/speculative/tests/SpeculativeTest.cpp";
        }
        objective {
            verify requirement req : BoundedProposerIndexRequirementHeader;
        }
    }

    verification def TraceSPEC00102 {
        doc /* Traces leaf requirement SPEC-001-02 to NgramProposer.cpp. */
        @VerificationTrace {
            requirementId = "SPEC-001-02";
            parentRequirementId = "SPEC-001";
            subsystem = "speculative";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/speculative/src/NgramProposer.cpp";
            smtProof = "userspace/libs/speculative/verification/smt/speculative_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/speculative/verification/tla/NgramProposer.tla";
            runtimeTest = "userspace/libs/speculative/tests/SpeculativeTest.cpp";
        }
        objective {
            verify requirement req : BoundedProposerIndexRequirementImpl;
        }
    }

    verification def VerifySPEC002 {
        doc /* Traces requirement SPEC-002 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "SPEC-002";
            subsystem = "speculative";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/speculative/include/speculative/NgramProposer.hpp, userspace/libs/speculative/src/NgramProposer.cpp";
            smtProof = "userspace/libs/speculative/verification/smt/speculative_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/speculative/verification/tla/NgramProposer.tla";
            runtimeTest = "userspace/libs/speculative/tests/SpeculativeTest.cpp";
        }
        objective {
            verify requirement req : ExactGreedyVerifyRollbackRequirement;
        }
    }

    verification def TraceSPEC00201 {
        doc /* Traces leaf requirement SPEC-002-01 to NgramProposer.hpp. */
        @VerificationTrace {
            requirementId = "SPEC-002-01";
            parentRequirementId = "SPEC-002";
            subsystem = "speculative";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/speculative/include/speculative/NgramProposer.hpp";
            smtProof = "userspace/libs/speculative/verification/smt/speculative_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/speculative/verification/tla/NgramProposer.tla";
            runtimeTest = "userspace/libs/speculative/tests/SpeculativeTest.cpp";
        }
        objective {
            verify requirement req : ExactGreedyVerifyRollbackRequirementHeader;
        }
    }

    verification def TraceSPEC00202 {
        doc /* Traces leaf requirement SPEC-002-02 to NgramProposer.cpp. */
        @VerificationTrace {
            requirementId = "SPEC-002-02";
            parentRequirementId = "SPEC-002";
            subsystem = "speculative";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/speculative/src/NgramProposer.cpp";
            smtProof = "userspace/libs/speculative/verification/smt/speculative_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/speculative/verification/tla/NgramProposer.tla";
            runtimeTest = "userspace/libs/speculative/tests/SpeculativeTest.cpp";
        }
        objective {
            verify requirement req : ExactGreedyVerifyRollbackRequirementImpl;
        }
    }

    verification def VerifySPEC003 {
        doc /* Traces requirement SPEC-003 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "SPEC-003";
            subsystem = "speculative";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/speculative/CMakeLists.txt";
            smtProof = "userspace/libs/speculative/verification/smt/speculative_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/speculative/tests/SpeculativeTest.cpp";
        }
        objective {
            verify requirement req : StdlibOnlyIsolationRequirement;
        }
    }
}
