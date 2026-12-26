package TokenizerStandards {
    doc /* Standalone normative standards catalog for the reusable GPT-2 byte-level BPE tokenizer library.
           Scoped strictly to Herald requirements REQ-007, REQ-009, REQ-010, and REQ-011. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata item describing an external normative standard or specification governing userspace/libs/tokenizer. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

item GGUF_v3_Spec : NormativeSpecification {
        doc /* GGML Universal File Format v3 tokenizer metadata keys (tokens, token_type, merges, pre, eos_token_id). */
        :>> identifier = "GGUF v3";
        :>> title = "GGML Universal File Format Specification (v3, Tokenizer Metadata)";
        :>> version = "v3";
        :>> uri = "https://github.com/ggml-org/ggml/blob/master/docs/gguf.md";
    }

    item RFC_3629_UTF8 : NormativeSpecification {
        doc /* IETF RFC 3629 UTF-8 encoding specification for lossless byte-level round-trip decoding. */
        :>> identifier = "RFC 3629";
        :>> title = "UTF-8, a transformation format of ISO 10646";
        :>> version = "2003";
        :>> uri = "https://www.rfc-editor.org/rfc/rfc3629";
    }

    item ISO_IEC_14882_2024_Cpp23 : NormativeSpecification {
        doc /* ISO/IEC 14882:2024 C++23 language and standard library specification. */
        :>> identifier = "ISO/IEC 14882:2024";
        :>> title = "Programming Languages — C++ (C++23)";
        :>> version = "2024";
        :>> uri = "https://www.iso.org/standard/83626.html";
    }
}

package TokenizerTypes {
    doc /* Value types and enumerations for the standalone BPE tokenizer (REQ-009, REQ-010, REQ-011). */
    private import ScalarValues::*;

    enum def TokenClass {
        doc /* Classification of vocabulary entries per GGUF tokenizer.ggml.token_type. */
        enum normal;
        enum unknown;
        enum control;
        enum user_defined;
        enum byte;
    }

    item def TokenizerVocabulary {
        doc /* Structural properties of a loaded GGUF v3 BPE vocabulary and merge table. */
        attribute is_non_empty : Boolean;
        attribute has_valid_ids : Boolean;
        attribute preserves_special_tokens : Boolean;
    }

    attribute def EncodingProfile {
        doc /* Losslessness and stop-token handling guarantees of the BPE encoder/decoder. */
        attribute byte_round_trip_lossless : Boolean;
        attribute terminates_bpe_merges : Boolean;
        attribute recognizes_stop_tokens : Boolean;
    }

    attribute def LibraryImplementationProfile {
        doc /* Language standard, dependency budget, and isolation profile for userspace/libs/tokenizer. */
        attribute language_standard : String;
        attribute third_party_dep_count : Natural;
        attribute has_herald_back_deps : Boolean;
    }
}

package TokenizerRequirements {
    doc /* Scoped requirements for userspace/libs/tokenizer derived from Herald REQ-007, REQ-009, REQ-010, and REQ-011. */
    private import TokenizerTypes::*;
    private import TokenizerStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'TOK-001'> GgufVocabularyLoadRequirement {
        doc /* The tokeniser shall load vocabulary, merges, and stop identifiers from model metadata. */
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "tokenizer.ggml.* metadata keys";
            normType = "shall";
        }
        subject vocab : TokenizerVocabulary;
        require constraint {
            vocab.is_non_empty and vocab.has_valid_ids
        }
    }

    requirement def <'TOK-002'> SpecialTokenPreservationRequirement {
        doc /* Special tokens shall match verbatim before splitting and never fragment during merges. */
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "tokenizer.ggml.token_type (control=3, user_defined=4)";
            normType = "shall";
        }
        subject vocab : TokenizerVocabulary;
        require constraint {
            vocab.preserves_special_tokens
        }
    }

    requirement def <'TOK-003'> LosslessByteRoundTripRequirement {
        doc /* Byte-level encoding and decoding shall finish and keep all byte sequences intact. */
        @NormativeRef {
            'standard' = "RFC 3629";
            volume = "IETF RFC";
            clause = "UTF-8 byte sequence preservation";
            normType = "shall";
        }
        subject profile : EncodingProfile;
        require constraint {
            profile.byte_round_trip_lossless
            and profile.terminates_bpe_merges
            and profile.recognizes_stop_tokens
        }
    }

    requirement def <'TOK-004'> StdlibOnlyIsolationRequirement {
        doc /* The tokeniser library shall use only C++23, standard headers, and the model loader. */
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

    dependency tok001_standards from GgufVocabularyLoadRequirement to GGUF_v3_Spec;
    dependency tok002_standards from SpecialTokenPreservationRequirement to GGUF_v3_Spec;
    dependency tok003_standards from LosslessByteRoundTripRequirement to RFC_3629_UTF8;
    dependency tok004_standards from StdlibOnlyIsolationRequirement to ISO_IEC_14882_2024_Cpp23;


    requirement def <'TOK-001-01'> GgufVocabularyLoadRequirementHeader {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Tokenizer Metadata Keys";
            normType = "shall";
        }
        doc /* The tokenizer header shall declare vocabulary loading and token identifier lookup interfaces. */
    }

    requirement def <'TOK-001-02'> GgufVocabularyLoadRequirementImpl {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Tokenizer Metadata Keys";
            normType = "shall";
        }
        doc /* The tokenizer implementation shall load GGUF vocabulary entries and reject malformed merge records. */
    }

    requirement def <'TOK-002-01'> SpecialTokenPreservationRequirementHeader {
        @NormativeRef {
            'standard' = "Qwen3.5-4B";
            volume = "Tokenizer Contract";
            clause = "Special Tokens";
            normType = "shall";
        }
        doc /* The tokenizer header shall expose special control token predicates. */
    }

    requirement def <'TOK-002-02'> SpecialTokenPreservationRequirementImpl {
        @NormativeRef {
            'standard' = "Qwen3.5-4B";
            volume = "Tokenizer Contract";
            clause = "Special Tokens";
            normType = "shall";
        }
        doc /* The tokenizer implementation shall keep special tokens unsplit during encoding. */
    }

    requirement def <'TOK-003-01'> LosslessByteRoundTripRequirementHeader {
        @NormativeRef {
            'standard' = "Unicode / GPT-2 BPE";
            volume = "Algorithmic Spec";
            clause = "Byte-level BPE";
            normType = "shall";
        }
        doc /* The tokenizer header shall declare lossless byte encoding and decoding interfaces. */
    }

    requirement def <'TOK-003-02'> LosslessByteRoundTripRequirementImpl {
        @NormativeRef {
            'standard' = "Unicode / GPT-2 BPE";
            volume = "Algorithmic Spec";
            clause = "Byte-level BPE";
            normType = "shall";
        }
        doc /* The tokenizer implementation shall preserve arbitrary byte sequences across encode and decode. */
    }

}

package TokenizerBlocks {
    doc /* Structural contract for the standalone BpeTokenizerComponent (REQ-009, REQ-010, REQ-011). */
    private import TokenizerTypes::*;
    private import TokenizerRequirements::*;

    part def BpeTokenizerComponent {
        doc /* Self-contained GPT-2 byte-level BPE tokenizer with Qwen3.5/Qwen4 pre-tokenization and ChatML formatting backed by userspace/libs/gguf metadata. */
        item vocab : TokenizerVocabulary;
        attribute encoding_profile : EncodingProfile;
        attribute implementation : LibraryImplementationProfile;

        assert satisfy requirement tok001 : GgufVocabularyLoadRequirement by vocab;
        assert satisfy requirement tok002 : SpecialTokenPreservationRequirement by vocab;
        assert satisfy requirement tok003 : LosslessByteRoundTripRequirement by encoding_profile;
        assert satisfy requirement tok004 : StdlibOnlyIsolationRequirement by implementation;
    }
}

package TokenizerVerification {
    doc /* Verification objectives for userspace/libs/tokenizer requirements TOK-001..TOK-004 (REQ-007, REQ-009, REQ-010, REQ-011). */
    private import TokenizerRequirements::*;
    private import TokenizerBlocks::*;
    private import TokenizerStandards::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyTOK001 {
        doc /* Traces requirement TOK-001 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "TOK-001";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/include/tokenizer/BpeTokenizer.hpp, userspace/libs/tokenizer/src/BpeTokenizer.cpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : GgufVocabularyLoadRequirement;
        }
    }

    verification def TraceTOK00101 {
        doc /* Traces leaf requirement TOK-001-01 to BpeTokenizer.hpp. */
        @VerificationTrace {
            requirementId = "TOK-001-01";
            parentRequirementId = "TOK-001";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/include/tokenizer/BpeTokenizer.hpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : GgufVocabularyLoadRequirementHeader;
        }
    }

    verification def TraceTOK00102 {
        doc /* Traces leaf requirement TOK-001-02 to BpeTokenizer.cpp. */
        @VerificationTrace {
            requirementId = "TOK-001-02";
            parentRequirementId = "TOK-001";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/src/BpeTokenizer.cpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : GgufVocabularyLoadRequirementImpl;
        }
    }

    verification def VerifyTOK002 {
        doc /* Traces requirement TOK-002 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "TOK-002";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/include/tokenizer/BpeTokenizer.hpp, userspace/libs/tokenizer/src/BpeTokenizer.cpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : SpecialTokenPreservationRequirement;
        }
    }

    verification def TraceTOK00201 {
        doc /* Traces leaf requirement TOK-002-01 to BpeTokenizer.hpp. */
        @VerificationTrace {
            requirementId = "TOK-002-01";
            parentRequirementId = "TOK-002";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/include/tokenizer/BpeTokenizer.hpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : SpecialTokenPreservationRequirementHeader;
        }
    }

    verification def TraceTOK00202 {
        doc /* Traces leaf requirement TOK-002-02 to BpeTokenizer.cpp. */
        @VerificationTrace {
            requirementId = "TOK-002-02";
            parentRequirementId = "TOK-002";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/src/BpeTokenizer.cpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : SpecialTokenPreservationRequirementImpl;
        }
    }

    verification def VerifyTOK003 {
        doc /* Traces requirement TOK-003 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "TOK-003";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/include/tokenizer/BpeTokenizer.hpp, userspace/libs/tokenizer/src/BpeTokenizer.cpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : LosslessByteRoundTripRequirement;
        }
    }

    verification def TraceTOK00301 {
        doc /* Traces leaf requirement TOK-003-01 to BpeTokenizer.hpp. */
        @VerificationTrace {
            requirementId = "TOK-003-01";
            parentRequirementId = "TOK-003";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/include/tokenizer/BpeTokenizer.hpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : LosslessByteRoundTripRequirementHeader;
        }
    }

    verification def TraceTOK00302 {
        doc /* Traces leaf requirement TOK-003-02 to BpeTokenizer.cpp. */
        @VerificationTrace {
            requirementId = "TOK-003-02";
            parentRequirementId = "TOK-003";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/src/BpeTokenizer.cpp";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tokenizer/verification/tla/BpeTokenizer.tla";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : LosslessByteRoundTripRequirementImpl;
        }
    }

    verification def VerifyTOK004 {
        doc /* Traces requirement TOK-004 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "TOK-004";
            subsystem = "tokenizer";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/tokenizer/CMakeLists.txt";
            smtProof = "userspace/libs/tokenizer/verification/smt/tokenizer_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tokenizer/tests/TokenizerTest.cpp";
        }
        objective {
            verify requirement req : StdlibOnlyIsolationRequirement;
        }
    }
}
