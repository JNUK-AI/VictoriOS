package HttpStandards {
    doc /* Standalone normative standards catalog for the reusable HTTP/1.1 subset library.
           Scoped strictly to Herald requirements REQ-001, REQ-003, REQ-004, REQ-007, REQ-010, REQ-011, and REQ-017. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata item describing an external normative standard or specification governing userspace/libs/http. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

item RFC9110_HTTPSemantics : NormativeSpecification {
        doc /* IETF HTTP Semantics covering methods, header field names, and status codes. */
        :>> identifier = "RFC 9110";
        :>> title = "HTTP Semantics";
        :>> version = "June 2022";
        :>> uri = "https://www.rfc-editor.org/rfc/rfc9110";
    }

    item RFC9112_HTTP11 : NormativeSpecification {
        doc /* IETF HTTP/1.1 message syntax, Content-Length framing, and irreversible header commit rules. */
        :>> identifier = "RFC 9112";
        :>> title = "HTTP/1.1";
        :>> version = "June 2022";
        :>> uri = "https://www.rfc-editor.org/rfc/rfc9112";
    }

    item RFC6750_BearerToken : NormativeSpecification {
        doc /* OAuth 2.0 Bearer Token Usage defining the Authorization: Bearer request header. */
        :>> identifier = "RFC 6750";
        :>> title = "The OAuth 2.0 Authorization Framework: Bearer Token Usage";
        :>> version = "October 2012";
        :>> uri = "https://www.rfc-editor.org/rfc/rfc6750";
    }

    item ISO_IEC_14882_2024_Cpp23 : NormativeSpecification {
        doc /* ISO/IEC 14882:2024 C++23 language and standard library specification. */
        :>> identifier = "ISO/IEC 14882:2024";
        :>> title = "Programming Languages — C++ (C++23)";
        :>> version = "2024";
        :>> uri = "https://www.iso.org/standard/83626.html";
    }
}

package HttpTypes {
    doc /* Value types and enumerations for the standalone HTTP/1.1 subset library (REQ-001, REQ-003, REQ-004, REQ-010, REQ-011, REQ-017). */
    private import ScalarValues::*;

    enum def Method {
        doc /* HTTP request method parsed from the HTTP/1.1 request line. */
        enum GET;
        enum POST;
        enum PUT;
        enum DELETE;
        enum OPTIONS;
        enum OTHER;
    }

    enum def ResponseWriterState {
        doc /* Monotonic lifecycle states of http::ResponseWriter. */
        enum open;
        enum headers_committed;
        enum closed;
    }

    item def ParsedRequest {
        doc /* Structural validation flags of a parsed HTTP/1.1 request message. */
        attribute is_accepted : Boolean;
        attribute has_valid_request_line : Boolean;
        attribute has_valid_headers : Boolean;
        attribute has_valid_content_length : Boolean;
        attribute has_bearer_auth_header : Boolean;
        attribute bearer_token_nonempty : Boolean;
        attribute has_valid_bearer_token : Boolean;
    }

    attribute def ResponseCommitProfile {
        doc /* Header commitment boundary invariant profile enforced by http::ResponseWriter. */
        attribute headers_committed : Boolean;
        attribute is_streaming : Boolean;
        attribute allows_status_override_after_commit : Boolean;
    }

    attribute def LibraryImplementationProfile {
        doc /* Language standard, dependency budget, and isolation profile for userspace/libs/http. */
        attribute language_standard : String;
        attribute third_party_dep_count : Natural;
        attribute has_herald_back_deps : Boolean;
    }

    attribute def ChunkedAndCorsProfile {
        doc /* Chunked request decoding, smuggling defense, keep-alive, and extra response header profile (REQ-017). */
        attribute supports_chunked_decoding : Boolean;
        attribute rejects_te_cl_smuggling : Boolean;
        attribute supports_keep_alive_connection_header : Boolean;
        attribute validates_extra_response_headers : Boolean;
    }
}

package HttpRequirements {
    doc /* Scoped requirements for userspace/libs/http derived from Herald REQ-001, REQ-003, REQ-004, REQ-007, REQ-010, REQ-011, and REQ-017. */
    private import HttpTypes::*;
    private import HttpStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'HTTP-001'> RequestParsingRequirement {
        doc /* The parser shall accept valid requests and reject smuggling or malformed messages. */
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§3 Message Format, §6.3 Message Body Length";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "RFC 9110";
            volume = "IETF RFC";
            clause = "§5.1 Field Names, §9.3.3 POST";
            normType = "shall";
        }
        subject req : ParsedRequest;
        require constraint {
            req.is_accepted == (
                req.has_valid_request_line
                and req.has_valid_headers
                and req.has_valid_content_length
            )
        }
    }

    requirement def <'HTTP-002'> BearerAuthExtractionRequirement {
        doc /* Bearer extraction shall match the scheme case-insensitively and require non-empty tokens. */
        @NormativeRef {
            'standard' = "RFC 6750";
            volume = "IETF RFC";
            clause = "§2.1 Authorization Request Header Field";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "RFC 9110";
            volume = "IETF RFC";
            clause = "§11.6.2 Authorization";
            normType = "shall";
        }
        subject req : ParsedRequest;
        require constraint {
            req.has_valid_bearer_token == (
                req.has_valid_headers
                and req.has_bearer_auth_header
                and req.bearer_token_nonempty
            )
        }
    }

    requirement def <'HTTP-003'> IrreversibleHeaderCommitRequirement {
        doc /* The response writer shall forbid status changes after streaming headers commit. */
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§6 Message Body Length (irreversible header commit boundary)";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "RFC 9110";
            volume = "IETF RFC";
            clause = "§15 Status Codes";
            normType = "shall";
        }
        subject profile : ResponseCommitProfile;
        require constraint {
            profile.headers_committed implies not profile.allows_status_override_after_commit
        }
    }

    requirement def <'HTTP-004'> StdlibOnlyIsolationRequirement {
        doc /* The protocol library shall depend only on C++23 and standard library headers. */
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

    requirement def <'HTTP-005'> ChunkedAndTransportErgonomicsRequirement {
        doc /* The protocol library shall decode chunked bodies and validate response headers safely. */
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§6.3 Message Body Length, §7.1 Chunked Transfer Coding, §9.3 Persistence";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "RFC 9110";
            volume = "IETF RFC";
            clause = "§9.3.7 OPTIONS, §15.3.5 204 No Content";
            normType = "shall";
        }
        subject transport : ChunkedAndCorsProfile;
        require constraint {
            transport.supports_chunked_decoding
            and transport.rejects_te_cl_smuggling
            and transport.supports_keep_alive_connection_header
            and transport.validates_extra_response_headers
        }
    }

    dependency http001_standards from RequestParsingRequirement to RFC9112_HTTP11, RFC9110_HTTPSemantics;
    dependency http002_standards from BearerAuthExtractionRequirement to RFC6750_BearerToken, RFC9110_HTTPSemantics;
    dependency http003_standards from IrreversibleHeaderCommitRequirement to RFC9112_HTTP11, RFC9110_HTTPSemantics;
    dependency http004_standards from StdlibOnlyIsolationRequirement to ISO_IEC_14882_2024_Cpp23;
    dependency http005_standards from ChunkedAndTransportErgonomicsRequirement to RFC9112_HTTP11, RFC9110_HTTPSemantics;


    requirement def <'HTTP-001-01'> RequestParsingRequirementParserHeader {
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§3 Message Format";
            normType = "shall";
        }
        doc /* The parser header shall declare HTTP request parsing entry points and framing bounds. */
    }

    requirement def <'HTTP-001-02'> RequestParsingRequirementParserImpl {
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§6.3 Message Body Length";
            normType = "shall";
        }
        doc /* The parser implementation shall validate request lines, headers, and content lengths safely. */
    }

    requirement def <'HTTP-001-03'> RequestParsingRequirementTypesHeader {
        @NormativeRef {
            'standard' = "RFC 9110";
            volume = "IETF RFC";
            clause = "§5.1 Field Names";
            normType = "shall";
        }
        doc /* The types header shall define HTTP method enumerations and parsed request structures. */
    }

    requirement def <'HTTP-001-04'> RequestParsingRequirementTypesImpl {
        @NormativeRef {
            'standard' = "RFC 9110";
            volume = "IETF RFC";
            clause = "§9.3 Methods";
            normType = "shall";
        }
        doc /* The types implementation shall perform case-insensitive header lookup and method conversion. */
    }

    requirement def <'HTTP-002-01'> BearerAuthExtractionRequirementHeader {
        @NormativeRef {
            'standard' = "RFC 6750";
            volume = "IETF RFC";
            clause = "§2.1 Authorization Request Header Field";
            normType = "shall";
        }
        doc /* The parser header shall declare bearer token extraction from parsed request headers. */
    }

    requirement def <'HTTP-002-02'> BearerAuthExtractionRequirementImpl {
        @NormativeRef {
            'standard' = "RFC 6750";
            volume = "IETF RFC";
            clause = "§2.1 Authorization Request Header Field";
            normType = "shall";
        }
        doc /* The parser implementation shall match the bearer scheme case-insensitively and reject empty tokens. */
    }

    requirement def <'HTTP-003-01'> IrreversibleHeaderCommitRequirementHeader {
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§6 Message Body Length";
            normType = "shall";
        }
        doc /* The response writer header shall declare monotonic header commitment and streaming interfaces. */
    }

    requirement def <'HTTP-003-02'> IrreversibleHeaderCommitRequirementImpl {
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§6 Message Body Length";
            normType = "shall";
        }
        doc /* The response writer implementation shall reject status overrides after headers commit. */
    }

    requirement def <'HTTP-005-01'> ChunkedAndTransportErgonomicsRequirementChunkedHeader {
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§7.1 Chunked Transfer Coding";
            normType = "shall";
        }
        doc /* The parser header shall declare chunked body decoding and smuggling checks. */
    }

    requirement def <'HTTP-005-02'> ChunkedAndTransportErgonomicsRequirementChunkedImpl {
        @NormativeRef {
            'standard' = "RFC 9112";
            volume = "IETF RFC";
            clause = "§7.1 Chunked Transfer Coding";
            normType = "shall";
        }
        doc /* The parser implementation shall decode bounded chunked bodies and reject conflicting framing headers. */
    }

    requirement def <'HTTP-005-03'> ChunkedAndTransportErgonomicsRequirementWriterHeader {
        @NormativeRef {
            'standard' = "RFC 9110";
            volume = "IETF RFC";
            clause = "§15.3.5 204 No Content";
            normType = "shall";
        }
        doc /* The response writer header shall declare extra header validation and keep-alive controls. */
    }

    requirement def <'HTTP-005-04'> ChunkedAndTransportErgonomicsRequirementWriterImpl {
        @NormativeRef {
            'standard' = "RFC 9110";
            volume = "IETF RFC";
            clause = "§15.3.5 204 No Content";
            normType = "shall";
        }
        doc /* The response writer implementation shall reject carriage-return injection in response header values. */
    }

}

package HttpBlocks {
    doc /* Structural contract for the standalone HttpCodec component (REQ-001, REQ-003, REQ-004, REQ-010, REQ-011, REQ-017). */
    private import HttpTypes::*;
    private import HttpRequirements::*;

    part def HttpCodec {
        doc /* Self-contained HTTP/1.1 subset request parser, Bearer extractor, and irreversible-commit response writer. */
        item parsed_request : ParsedRequest;
        attribute commit_profile : ResponseCommitProfile;
        attribute implementation : LibraryImplementationProfile;
        attribute transport_profile : ChunkedAndCorsProfile;

        assert satisfy requirement http001 : RequestParsingRequirement by parsed_request;
        assert satisfy requirement http002 : BearerAuthExtractionRequirement by parsed_request;
        assert satisfy requirement http003 : IrreversibleHeaderCommitRequirement by commit_profile;
        assert satisfy requirement http004 : StdlibOnlyIsolationRequirement by implementation;
        assert satisfy requirement http005 : ChunkedAndTransportErgonomicsRequirement by transport_profile;
    }
}

package HttpVerification {
    doc /* Verification objectives for userspace/libs/http requirements HTTP-001..HTTP-005 (REQ-001, REQ-003, REQ-004, REQ-007, REQ-010, REQ-011, REQ-017). */
    private import HttpRequirements::*;
    private import HttpBlocks::*;
    private import HttpStandards::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyHTTP001 {
        doc /* Traces requirement HTTP-001 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "HTTP-001";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/Parser.hpp, userspace/libs/http/src/Parser.cpp, userspace/libs/http/include/http/Types.hpp, userspace/libs/http/src/Types.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : RequestParsingRequirement;
        }
    }

    verification def TraceHTTP00101 {
        doc /* Traces leaf requirement HTTP-001-01 to Parser.hpp. */
        @VerificationTrace {
            requirementId = "HTTP-001-01";
            parentRequirementId = "HTTP-001";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/Parser.hpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : RequestParsingRequirementParserHeader;
        }
    }

    verification def TraceHTTP00102 {
        doc /* Traces leaf requirement HTTP-001-02 to Parser.cpp. */
        @VerificationTrace {
            requirementId = "HTTP-001-02";
            parentRequirementId = "HTTP-001";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/src/Parser.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : RequestParsingRequirementParserImpl;
        }
    }

    verification def TraceHTTP00103 {
        doc /* Traces leaf requirement HTTP-001-03 to Types.hpp. */
        @VerificationTrace {
            requirementId = "HTTP-001-03";
            parentRequirementId = "HTTP-001";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/Types.hpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : RequestParsingRequirementTypesHeader;
        }
    }

    verification def TraceHTTP00104 {
        doc /* Traces leaf requirement HTTP-001-04 to Types.cpp. */
        @VerificationTrace {
            requirementId = "HTTP-001-04";
            parentRequirementId = "HTTP-001";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/src/Types.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : RequestParsingRequirementTypesImpl;
        }
    }

    verification def VerifyHTTP002 {
        doc /* Traces requirement HTTP-002 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "HTTP-002";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/Parser.hpp, userspace/libs/http/src/Parser.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : BearerAuthExtractionRequirement;
        }
    }

    verification def TraceHTTP00201 {
        doc /* Traces leaf requirement HTTP-002-01 to Parser.hpp. */
        @VerificationTrace {
            requirementId = "HTTP-002-01";
            parentRequirementId = "HTTP-002";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/Parser.hpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : BearerAuthExtractionRequirementHeader;
        }
    }

    verification def TraceHTTP00202 {
        doc /* Traces leaf requirement HTTP-002-02 to Parser.cpp. */
        @VerificationTrace {
            requirementId = "HTTP-002-02";
            parentRequirementId = "HTTP-002";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/src/Parser.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : BearerAuthExtractionRequirementImpl;
        }
    }

    verification def VerifyHTTP003 {
        doc /* Traces requirement HTTP-003 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "HTTP-003";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/ResponseWriter.hpp, userspace/libs/http/src/ResponseWriter.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : IrreversibleHeaderCommitRequirement;
        }
    }

    verification def TraceHTTP00301 {
        doc /* Traces leaf requirement HTTP-003-01 to ResponseWriter.hpp. */
        @VerificationTrace {
            requirementId = "HTTP-003-01";
            parentRequirementId = "HTTP-003";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/ResponseWriter.hpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : IrreversibleHeaderCommitRequirementHeader;
        }
    }

    verification def TraceHTTP00302 {
        doc /* Traces leaf requirement HTTP-003-02 to ResponseWriter.cpp. */
        @VerificationTrace {
            requirementId = "HTTP-003-02";
            parentRequirementId = "HTTP-003";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/src/ResponseWriter.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : IrreversibleHeaderCommitRequirementImpl;
        }
    }

    verification def VerifyHTTP004 {
        doc /* Traces requirement HTTP-004 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "HTTP-004";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/CMakeLists.txt";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : StdlibOnlyIsolationRequirement;
        }
    }

    verification def VerifyHTTP005 {
        doc /* Traces requirement HTTP-005 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "HTTP-005";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/Parser.hpp, userspace/libs/http/src/Parser.cpp, userspace/libs/http/include/http/ResponseWriter.hpp, userspace/libs/http/src/ResponseWriter.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : ChunkedAndTransportErgonomicsRequirement;
        }
    }

    verification def TraceHTTP00501 {
        doc /* Traces leaf requirement HTTP-005-01 to Parser.hpp. */
        @VerificationTrace {
            requirementId = "HTTP-005-01";
            parentRequirementId = "HTTP-005";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/Parser.hpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : ChunkedAndTransportErgonomicsRequirementChunkedHeader;
        }
    }

    verification def TraceHTTP00502 {
        doc /* Traces leaf requirement HTTP-005-02 to Parser.cpp. */
        @VerificationTrace {
            requirementId = "HTTP-005-02";
            parentRequirementId = "HTTP-005";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/src/Parser.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : ChunkedAndTransportErgonomicsRequirementChunkedImpl;
        }
    }

    verification def TraceHTTP00503 {
        doc /* Traces leaf requirement HTTP-005-03 to ResponseWriter.hpp. */
        @VerificationTrace {
            requirementId = "HTTP-005-03";
            parentRequirementId = "HTTP-005";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/include/http/ResponseWriter.hpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : ChunkedAndTransportErgonomicsRequirementWriterHeader;
        }
    }

    verification def TraceHTTP00504 {
        doc /* Traces leaf requirement HTTP-005-04 to ResponseWriter.cpp. */
        @VerificationTrace {
            requirementId = "HTTP-005-04";
            parentRequirementId = "HTTP-005";
            subsystem = "http";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/http/src/ResponseWriter.cpp";
            smtProof = "userspace/libs/http/verification/smt/http_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/http/verification/tla/HttpResponseCommit.tla";
            runtimeTest = "userspace/libs/http/tests/HttpTest.cpp";
        }
        objective {
            verify requirement req : ChunkedAndTransportErgonomicsRequirementWriterImpl;
        }
    }
}
