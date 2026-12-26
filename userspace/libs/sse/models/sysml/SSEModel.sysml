package SSEStandards {
    doc /* Standalone normative standards catalog for the reusable SSE encoder library.
           Scoped strictly to Herald requirements REQ-003, REQ-007, REQ-010, and REQ-011. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata item describing an external normative standard or specification governing userspace/libs/sse. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

item WHATWG_HTML_SSE : NormativeSpecification {
        doc /* WHATWG HTML Living Standard section 9.2 defining text/event-stream framing. */
        :>> identifier = "WHATWG HTML Living Standard §9.2";
        :>> title = "Server-Sent Events";
        :>> version = "Living Standard";
        :>> uri = "https://html.spec.whatwg.org/multipage/server-sent-events.html";
    }

    item OpenAIChatCompletionsStreaming : NormativeSpecification {
        doc /* OpenAI Chat Completions streaming chunk format and data: [DONE] terminator. */
        :>> identifier = "OpenAI Chat Completions API";
        :>> title = "Chat Completions Streaming API Reference";
        :>> version = "v1";
        :>> uri = "https://platform.openai.com/docs/api-reference/chat/streaming";
    }

    item RFC9112_HTTP11_Framing : NormativeSpecification {
        doc /* IETF HTTP/1.1 section 6 irreversible response header commitment rules. */
        :>> identifier = "RFC 9112";
        :>> title = "HTTP/1.1 Message Body Length and Header Commitment";
        :>> version = "June 2022";
        :>> uri = "https://www.rfc-editor.org/rfc/rfc9112#section-6";
    }

    item ISO_IEC_14882_2024_Cpp23 : NormativeSpecification {
        doc /* ISO/IEC 14882:2024 C++23 language and standard library specification. */
        :>> identifier = "ISO/IEC 14882:2024";
        :>> title = "Programming Languages — C++ (C++23)";
        :>> version = "2024";
        :>> uri = "https://www.iso.org/standard/83626.html";
    }
}

package SSETypes {
    doc /* Value types and enumerations for the standalone SSE encoder library (REQ-003, REQ-010, REQ-011). */
    private import ScalarValues::*;

    enum def FrameKind {
        doc /* Classification of outbound SSE frames emitted by the encoder. */
        enum chunk;
        enum final_chunk;
        enum done_marker;
    }

    enum def StreamState {
        doc /* Monotonic lifecycle states of an outbound SSE stream. */
        enum open;
        enum finalized;
        enum closed;
    }

    item def EncodedFrame {
        doc /* Single outbound SSE event frame and its structural validation flags. */
        attribute kind : FrameKind;
        attribute payload : String;
        attribute is_non_empty : Boolean;
        attribute has_embedded_newline : Boolean;
    }

    attribute def StreamProfile {
        doc /* Lifecycle and post-commit invariants of an active SSE stream. */
        attribute stream_state : StreamState;
        attribute is_closed : Boolean;
        attribute done_emitted : Boolean;
        attribute allows_error_reset : Boolean;
    }

    attribute def LibraryImplementationProfile {
        doc /* Language standard, dependency budget, and isolation profile for userspace/libs/sse. */
        attribute language_standard : String;
        attribute third_party_dep_count : Natural;
        attribute has_herald_back_deps : Boolean;
    }
}

package SSERequirements {
    doc /* Scoped requirements for userspace/libs/sse derived from Herald REQ-003, REQ-007, REQ-010, and REQ-011. */
    private import SSETypes::*;
    private import SSEStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'SSE-001'> DataFrameSyntaxRequirement {
        doc /* Event frames shall use single-line payloads with no embedded newline characters. */
        @NormativeRef {
            'standard' = "WHATWG HTML Living Standard §9.2";
            volume = "Living Standard";
            clause = "§9.2.6 Interpreting an event stream";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "OpenAI Chat Completions API";
            volume = "API Reference";
            clause = "Streaming data event framing";
            normType = "shall";
        }
        subject encoded_frame : EncodedFrame;
        require constraint {
            encoded_frame.is_non_empty and not encoded_frame.has_embedded_newline
        }
    }

    requirement def <'SSE-002'> DoneTerminatorRequirement {
        doc /* An event stream shall emit the terminal marker once before closing. */
        @NormativeRef {
            'standard' = "OpenAI Chat Completions API";
            volume = "API Reference";
            clause = "data: [DONE] terminal marker";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "WHATWG HTML Living Standard §9.2";
            volume = "Living Standard";
            clause = "§9.2.6 Interpreting an event stream";
            normType = "shall";
        }
        subject profile : StreamProfile;
        require constraint {
            profile.is_closed implies profile.done_emitted
        }
    }

    requirement def <'SSE-003'> PostCommitNoErrorResetRequirement {
        doc /* The encoder shall expose no error reset after response headers commit. */
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§6 Message Body Length (irreversible header commit boundary)";
            normType = "shall";
        }
        subject profile : StreamProfile;
        require constraint {
            not profile.allows_error_reset
        }
    }

    requirement def <'SSE-004'> StdlibOnlyIsolationRequirement {
        doc /* The streaming library shall depend only on C++23 and standard library headers. */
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

    dependency sse001_standards from DataFrameSyntaxRequirement to WHATWG_HTML_SSE, OpenAIChatCompletionsStreaming;
    dependency sse002_standards from DoneTerminatorRequirement to OpenAIChatCompletionsStreaming, WHATWG_HTML_SSE;
    dependency sse003_standards from PostCommitNoErrorResetRequirement to RFC9112_HTTP11_Framing;
    dependency sse004_standards from StdlibOnlyIsolationRequirement to ISO_IEC_14882_2024_Cpp23;


    requirement def <'SSE-001-01'> DataFrameSyntaxRequirementHeader {
        @NormativeRef {
            'standard' = "WHATWG SSE";
            volume = "Living Standard";
            clause = "§9.2.6 Interpreting an event stream";
            normType = "shall";
        }
        doc /* The SSE encoder header shall declare event framing and data formatting interfaces. */
    }

    requirement def <'SSE-001-02'> DataFrameSyntaxRequirementImpl {
        @NormativeRef {
            'standard' = "WHATWG SSE";
            volume = "Living Standard";
            clause = "§9.2.6 Interpreting an event stream";
            normType = "shall";
        }
        doc /* The SSE encoder implementation shall prefix each payload line with data and close events with blank lines. */
    }

    requirement def <'SSE-002-01'> DoneTerminatorRequirementHeader {
        @NormativeRef {
            'standard' = "OpenAI Chat Completions";
            volume = "API Reference";
            clause = "Streaming [DONE] terminator";
            normType = "shall";
        }
        doc /* The SSE encoder header shall declare the terminal done frame helper. */
    }

    requirement def <'SSE-002-02'> DoneTerminatorRequirementImpl {
        @NormativeRef {
            'standard' = "OpenAI Chat Completions";
            volume = "API Reference";
            clause = "Streaming [DONE] terminator";
            normType = "shall";
        }
        doc /* The SSE encoder implementation shall emit the done frame exactly once on stream close. */
    }

    requirement def <'SSE-003-01'> PostCommitNoErrorResetRequirementHeader {
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§6 Message Body Length";
            normType = "shall";
        }
        doc /* The SSE encoder header shall declare the post-commit lifecycle state contract. */
    }

    requirement def <'SSE-003-02'> PostCommitNoErrorResetRequirementImpl {
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§6 Message Body Length";
            normType = "shall";
        }
        doc /* The SSE encoder implementation shall forbid status resets after the stream commits. */
    }

}

package SSEBlocks {
    doc /* Structural contract for the standalone SSEStreamEncoder component (REQ-003, REQ-010, REQ-011). */
    private import SSETypes::*;
    private import SSERequirements::*;

    part def SSEStreamEncoder {
        doc /* Stateful outbound text/event-stream encoder enforcing frame syntax, [DONE] termination, and no post-commit error reset. */
        item current_frame : EncodedFrame;
        attribute stream_profile : StreamProfile;
        attribute implementation : LibraryImplementationProfile;

        assert satisfy requirement sse001 : DataFrameSyntaxRequirement by current_frame;
        assert satisfy requirement sse002 : DoneTerminatorRequirement by stream_profile;
        assert satisfy requirement sse003 : PostCommitNoErrorResetRequirement by stream_profile;
        assert satisfy requirement sse004 : StdlibOnlyIsolationRequirement by implementation;
    }
}

package SSEVerification {
    doc /* Verification objectives for userspace/libs/sse requirements SSE-001..SSE-004 (REQ-003, REQ-007, REQ-010, REQ-011). */
    private import SSERequirements::*;
    private import SSEBlocks::*;
    private import SSEStandards::*;
    private import VictoriosNormativeRef::*;

    verification def VerifySSE001 {
        doc /* Traces requirement SSE-001 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "SSE-001";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/include/sse/SSEEncoder.hpp, userspace/libs/sse/src/SSEEncoder.cpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : DataFrameSyntaxRequirement;
        }
    }

    verification def TraceSSE00101 {
        doc /* Traces leaf requirement SSE-001-01 to SSEEncoder.hpp. */
        @VerificationTrace {
            requirementId = "SSE-001-01";
            parentRequirementId = "SSE-001";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/include/sse/SSEEncoder.hpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : DataFrameSyntaxRequirementHeader;
        }
    }

    verification def TraceSSE00102 {
        doc /* Traces leaf requirement SSE-001-02 to SSEEncoder.cpp. */
        @VerificationTrace {
            requirementId = "SSE-001-02";
            parentRequirementId = "SSE-001";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/src/SSEEncoder.cpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : DataFrameSyntaxRequirementImpl;
        }
    }

    verification def VerifySSE002 {
        doc /* Traces requirement SSE-002 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "SSE-002";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/include/sse/SSEEncoder.hpp, userspace/libs/sse/src/SSEEncoder.cpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : DoneTerminatorRequirement;
        }
    }

    verification def TraceSSE00201 {
        doc /* Traces leaf requirement SSE-002-01 to SSEEncoder.hpp. */
        @VerificationTrace {
            requirementId = "SSE-002-01";
            parentRequirementId = "SSE-002";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/include/sse/SSEEncoder.hpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : DoneTerminatorRequirementHeader;
        }
    }

    verification def TraceSSE00202 {
        doc /* Traces leaf requirement SSE-002-02 to SSEEncoder.cpp. */
        @VerificationTrace {
            requirementId = "SSE-002-02";
            parentRequirementId = "SSE-002";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/src/SSEEncoder.cpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : DoneTerminatorRequirementImpl;
        }
    }

    verification def VerifySSE003 {
        doc /* Traces requirement SSE-003 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "SSE-003";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/include/sse/SSEEncoder.hpp, userspace/libs/sse/src/SSEEncoder.cpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : PostCommitNoErrorResetRequirement;
        }
    }

    verification def TraceSSE00301 {
        doc /* Traces leaf requirement SSE-003-01 to SSEEncoder.hpp. */
        @VerificationTrace {
            requirementId = "SSE-003-01";
            parentRequirementId = "SSE-003";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/include/sse/SSEEncoder.hpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : PostCommitNoErrorResetRequirementHeader;
        }
    }

    verification def TraceSSE00302 {
        doc /* Traces leaf requirement SSE-003-02 to SSEEncoder.cpp. */
        @VerificationTrace {
            requirementId = "SSE-003-02";
            parentRequirementId = "SSE-003";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/src/SSEEncoder.cpp";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/sse/verification/tla/SSEEncoder.tla";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : PostCommitNoErrorResetRequirementImpl;
        }
    }

    verification def VerifySSE004 {
        doc /* Traces requirement SSE-004 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "SSE-004";
            subsystem = "sse";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/sse/CMakeLists.txt";
            smtProof = "userspace/libs/sse/verification/smt/sse_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/sse/tests/SSEEncoderTest.cpp";
        }
        objective {
            verify requirement req : StdlibOnlyIsolationRequirement;
        }
    }
}
