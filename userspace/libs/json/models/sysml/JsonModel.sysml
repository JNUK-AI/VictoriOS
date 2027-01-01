package JsonStandards {
    doc /* Standalone normative standards catalog for the reusable JSON codec, Draft-07 subset validator, and constrained decoding engine.
           Scoped strictly to Herald requirements REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-007, REQ-010, REQ-011, and REQ-015. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata item describing an external normative standard or specification governing userspace/libs/json. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

item RFC8259_JSON : NormativeSpecification {
        doc /* IETF RFC 8259 defining JSON grammar, UTF-8 encoding, numbers, strings, arrays, and objects. */
        :>> identifier = "RFC 8259";
        :>> title = "The JavaScript Object Notation (JSON) Data Interchange Format";
        :>> version = "December 2017";
        :>> uri = "https://www.rfc-editor.org/rfc/rfc8259";
    }

    item JSONSchemaDraft07 : NormativeSpecification {
        doc /* JSON Schema Draft-07 validation specification scoped to Herald's 13-keyword subset. */
        :>> identifier = "JSON Schema Draft-07";
        :>> title = "JSON Schema Validation (draft-handrews-json-schema-01)";
        :>> version = "Draft-07";
        :>> uri = "https://json-schema.org/draft-07/json-schema-release-notes";
    }

    item ISO_IEC_14882_2024_Cpp23 : NormativeSpecification {
        doc /* ISO/IEC 14882:2024 C++23 language and standard library specification. */
        :>> identifier = "ISO/IEC 14882:2024";
        :>> title = "Programming Languages — C++ (C++23)";
        :>> version = "2024";
        :>> uri = "https://www.iso.org/standard/83626.html";
    }
}

package JsonTypes {
    doc /* Value types and enumerations for the standalone JSON library (REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-010, REQ-011, REQ-015). */
    private import ScalarValues::*;

    enum def JsonValueKind {
        doc /* Discriminant of JSON value kinds represented by json::Value. */
        enum null_value;
        enum boolean_value;
        enum integer_value;
        enum number_value;
        enum string_value;
        enum array_value;
        enum object_value;
    }

    item def JsonDocument {
        doc /* Structural and framing properties of a parsed or serialized JSON document. */
        attribute is_accepted : Boolean;
        attribute has_valid_syntax : Boolean;
        attribute has_trailing_tokens : Boolean;
        attribute within_depth_limit : Boolean;
        attribute is_compact_single_line : Boolean;
    }

    attribute def SchemaValidationProfile {
        doc /* Scoped JSON Schema Draft-07 validation profile covering Herald's 13-keyword subset. */
        attribute uses_herald_keyword_subset : Boolean;
        attribute rejects_unknown_properties : Boolean;
        attribute validates_all_constraints : Boolean;
    }

    attribute def LibraryImplementationProfile {
        doc /* Language standard, dependency budget, and isolation profile for userspace/libs/json. */
        attribute language_standard : String;
        attribute third_party_dep_count : Natural;
        attribute has_herald_back_deps : Boolean;
    }

    attribute def ConstrainedDecodingProfile {
        doc /* Token-level incremental JSON and Draft-07 schema constrained decoding profile (REQ-015). */
        attribute guarantees_rfc8259_syntax : Boolean;
        attribute enforces_schema_constraints : Boolean;
        attribute gates_eos_on_completeness : Boolean;
    }
}

package JsonRequirements {
    doc /* Scoped requirements for userspace/libs/json derived from Herald REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-007, REQ-010, REQ-011, and REQ-015. */
    private import JsonTypes::*;
    private import JsonStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'JSON-001'> Rfc8259ParseRequirement {
        doc /* The parser shall accept valid text within depth limits and reject malformed syntax. */
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§2 JSON Grammar, §6 Numbers, §7 Strings, §8 String and Character Issues";
            normType = "shall";
        }
        subject doc_input : JsonDocument;
        require constraint {
            doc_input.is_accepted == (
                doc_input.has_valid_syntax
                and not doc_input.has_trailing_tokens
                and doc_input.within_depth_limit
            )
        }
    }

    requirement def <'JSON-002'> CompactSingleLineSerializeRequirement {
        doc /* The serialiser shall emit compact single-line output and reject non-finite numbers. */
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§6 Numbers, §7 Strings";
            normType = "shall";
        }
        subject doc_output : JsonDocument;
        require constraint {
            doc_output.has_valid_syntax and doc_output.is_compact_single_line
        }
    }

    requirement def <'JSON-003'> Draft07SubsetValidationRequirement {
        doc /* The validator shall enforce the 13 supported schema keywords strictly. */
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "Draft-07";
            clause = "draft-handrews-json-schema-01 (§6 Validation Keywords)";
            normType = "shall";
        }
        subject profile : SchemaValidationProfile;
        require constraint {
            profile.uses_herald_keyword_subset and profile.validates_all_constraints
        }
    }

    requirement def <'JSON-004'> StdlibOnlyIsolationRequirement {
        doc /* The data library shall depend only on C++23 and standard library headers. */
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

    requirement def <'JSON-005'> ConstrainedJsonDecodingRequirement {
        doc /* Constrained decoding shall enforce syntax and schema rules byte by byte. */
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§2 JSON Grammar (incremental syntax enforcement)";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "Draft-07";
            clause = "draft-handrews-json-schema-01 (schema-constrained decoding)";
            normType = "shall";
        }
        subject decoding : ConstrainedDecodingProfile;
        require constraint {
            decoding.guarantees_rfc8259_syntax
            and decoding.enforces_schema_constraints
            and decoding.gates_eos_on_completeness
        }
    }

    dependency json001_standards from Rfc8259ParseRequirement to RFC8259_JSON;
    dependency json002_standards from CompactSingleLineSerializeRequirement to RFC8259_JSON;
    dependency json003_standards from Draft07SubsetValidationRequirement to JSONSchemaDraft07;
    dependency json004_standards from StdlibOnlyIsolationRequirement to ISO_IEC_14882_2024_Cpp23;
    dependency json005_standards from ConstrainedJsonDecodingRequirement to RFC8259_JSON, JSONSchemaDraft07;


    requirement def <'JSON-001-01'> Rfc8259ParseRequirementParserHeader {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§2 JSON Grammar";
            normType = "shall";
        }
        doc /* The parser header shall declare RFC 8259 parse entry points and nesting limits. */
    }

    requirement def <'JSON-001-02'> Rfc8259ParseRequirementParserImpl {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§7 Strings";
            normType = "shall";
        }
        doc /* The parser implementation shall reject trailing tokens, invalid escapes, and excessive nesting depth. */
    }

    requirement def <'JSON-001-03'> Rfc8259ParseRequirementValueHeader {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§3 Values";
            normType = "shall";
        }
        doc /* The value header shall define tagged JSON value variants and typed accessors. */
    }

    requirement def <'JSON-001-04'> Rfc8259ParseRequirementValueImpl {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§3 Values";
            normType = "shall";
        }
        doc /* The value implementation shall preserve type safety across object and array lookups. */
    }

    requirement def <'JSON-002-01'> CompactSingleLineSerializeRequirementHeader {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§6 Numbers";
            normType = "shall";
        }
        doc /* The serialiser header shall declare compact single-line JSON output functions. */
    }

    requirement def <'JSON-002-02'> CompactSingleLineSerializeRequirementImpl {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§6 Numbers";
            normType = "shall";
        }
        doc /* The serialiser implementation shall escape control characters and reject non-finite numbers. */
    }

    requirement def <'JSON-003-01'> Draft07SubsetValidationRequirementHeader {
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "draft-handrews-json-schema-01";
            clause = "Core Validation";
            normType = "shall";
        }
        doc /* The schema header shall declare Draft-07 validation structures and keyword checks. */
    }

    requirement def <'JSON-003-02'> Draft07SubsetValidationRequirementImpl {
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "draft-handrews-json-schema-01";
            clause = "Core Validation";
            normType = "shall";
        }
        doc /* The schema implementation shall enforce types, bounds, required fields, and unknown property rejection. */
    }

    requirement def <'JSON-005-01'> ConstrainedJsonDecodingRequirementHeader {
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "draft-handrews-json-schema-01";
            clause = "Constrained Decoding";
            normType = "shall";
        }
        doc /* The constraint header shall declare incremental token-masking state machine interfaces. */
    }

    requirement def <'JSON-005-02'> ConstrainedJsonDecodingRequirementImpl {
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "draft-handrews-json-schema-01";
            clause = "Constrained Decoding";
            normType = "shall";
        }
        doc /* The constraint implementation shall gate end-of-sequence tokens on complete schema-valid JSON. */
    }

    requirement def <'JSON-005-03'> ConstrainedJsonDecodingRequirementSchema {
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "draft-handrews-json-schema-01";
            clause = "Constrained Decoding";
            normType = "shall";
        }
        doc /* The schema constraint unit shall compile property masks, type rules, and numeric bounds without recursion overflow. */
    }

    requirement def <'JSON-005-04'> ConstrainedJsonDecodingRequirementMask {
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "draft-handrews-json-schema-01";
            clause = "Constrained Decoding";
            normType = "shall";
        }
        doc /* The token mask unit shall filter vocabulary entries against active grammar states within bounded latency. */
    }


    requirement def <'JSON-005-05'> ConstraintJSON005Leaf05 {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "JSON-005-05";
            normType = "shall";
        }
        doc /* The Constraint module in json shall implement assigned library symbols for group 05. */
    }

    requirement def <'JSON-005-06'> ConstraintJSON005Leaf06 {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "JSON-005-06";
            normType = "shall";
        }
        doc /* The Constraint module in json shall implement assigned library symbols for group 06. */
    }

    requirement def <'JSON-005-07'> ConstraintJSON005Leaf07 {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "JSON-005-07";
            normType = "shall";
        }
        doc /* The Constraint module in json shall implement assigned library symbols for group 07. */
    }

    requirement def <'JSON-005-08'> ConstraintMaskJSON005Leaf08 {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "JSON-005-08";
            normType = "shall";
        }
        doc /* The ConstraintMask module in json shall implement assigned library symbols for group 08. */
    }

    requirement def <'JSON-005-09'> ConstraintSchemaJSON005Leaf09 {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "§7 Strings";
            normType = "shall";
        }
        doc /* The ConstraintSchema module in json shall decode escaped object keys and Unicode scalars safely. */
    }

    requirement def <'JSON-003-03'> SchemaJSON003Leaf03 {
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "JSON-003-03";
            normType = "shall";
        }
        doc /* The Schema module in json shall implement assigned library symbols for group 03. */
    }
}

package JsonBlocks {
    doc /* Structural contract for the standalone JsonCodecAndValidator component (REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-010, REQ-011, REQ-015). */
    private import JsonTypes::*;
    private import JsonRequirements::*;

    part def JsonCodecAndValidator {
        doc /* Self-contained RFC 8259 JSON parser, compact serializer, and 13-keyword Draft-07 schema validator. */
        item parsed_doc : JsonDocument;
        item serialized_doc : JsonDocument;
        attribute validation_profile : SchemaValidationProfile;
        attribute implementation : LibraryImplementationProfile;
        attribute constrained_decoding : ConstrainedDecodingProfile;

        assert satisfy requirement json001 : Rfc8259ParseRequirement by parsed_doc;
        assert satisfy requirement json002 : CompactSingleLineSerializeRequirement by serialized_doc;
        assert satisfy requirement json003 : Draft07SubsetValidationRequirement by validation_profile;
        assert satisfy requirement json004 : StdlibOnlyIsolationRequirement by implementation;
        assert satisfy requirement json005 : ConstrainedJsonDecodingRequirement by constrained_decoding;
    }
}

package JsonVerification {
    doc /* Verification objectives for userspace/libs/json requirements JSON-001..JSON-005 (REQ-001, REQ-002, REQ-004, REQ-005, REQ-006, REQ-007, REQ-010, REQ-011, REQ-015). */
    private import JsonRequirements::*;
    private import JsonBlocks::*;
    private import JsonStandards::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyJSON001 {
        doc /* Traces requirement JSON-001 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "JSON-001";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Parser.hpp, userspace/libs/json/src/Parser.cpp, userspace/libs/json/include/json/Value.hpp, userspace/libs/json/src/Value.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonCodec.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : Rfc8259ParseRequirement;
        }
    }

    verification def TraceJSON00101 {
        doc /* Traces leaf requirement JSON-001-01 to Parser.hpp. */
        @VerificationTrace {
            requirementId = "JSON-001-01";
            parentRequirementId = "JSON-001";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Parser.hpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonCodec.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : Rfc8259ParseRequirementParserHeader;
        }
    }

    verification def TraceJSON00102 {
        doc /* Traces JSON-001-02 to Parser.cpp. The history tests check valid records, incomplete objects and trailing commas. */
        @VerificationTrace {
            requirementId = "JSON-001-02";
            parentRequirementId = "JSON-001";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/Parser.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonCodec.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : Rfc8259ParseRequirementParserImpl;
        }
    }

    verification def TraceJSON00103 {
        doc /* Traces leaf requirement JSON-001-03 to Value.hpp. */
        @VerificationTrace {
            requirementId = "JSON-001-03";
            parentRequirementId = "JSON-001";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Value.hpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonCodec.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : Rfc8259ParseRequirementValueHeader;
        }
    }

    verification def TraceJSON00104 {
        doc /* Traces leaf requirement JSON-001-04 to Value.cpp. */
        @VerificationTrace {
            requirementId = "JSON-001-04";
            parentRequirementId = "JSON-001";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/Value.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonCodec.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : Rfc8259ParseRequirementValueImpl;
        }
    }

    verification def VerifyJSON002 {
        doc /* Traces requirement JSON-002 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "JSON-002";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Serializer.hpp, userspace/libs/json/src/Serializer.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonCodec.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : CompactSingleLineSerializeRequirement;
        }
    }

    verification def TraceJSON00201 {
        doc /* Traces leaf requirement JSON-002-01 to Serializer.hpp. */
        @VerificationTrace {
            requirementId = "JSON-002-01";
            parentRequirementId = "JSON-002";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Serializer.hpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonCodec.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : CompactSingleLineSerializeRequirementHeader;
        }
    }

    verification def TraceJSON00202 {
        doc /* Traces leaf requirement JSON-002-02 to Serializer.cpp. */
        @VerificationTrace {
            requirementId = "JSON-002-02";
            parentRequirementId = "JSON-002";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/Serializer.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonCodec.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : CompactSingleLineSerializeRequirementImpl;
        }
    }

    verification def VerifyJSON003 {
        doc /* Traces requirement JSON-003 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "JSON-003";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Schema.hpp, userspace/libs/json/src/Schema.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : Draft07SubsetValidationRequirement;
        }
    }

    verification def TraceJSON00301 {
        doc /* Traces leaf requirement JSON-003-01 to Schema.hpp. */
        @VerificationTrace {
            requirementId = "JSON-003-01";
            parentRequirementId = "JSON-003";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Schema.hpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : Draft07SubsetValidationRequirementHeader;
        }
    }

    verification def TraceJSON00302 {
        doc /* Traces leaf requirement JSON-003-02 to Schema.cpp. */
        @VerificationTrace {
            requirementId = "JSON-003-02";
            parentRequirementId = "JSON-003";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/Schema.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : Draft07SubsetValidationRequirementImpl;
        }
    }

    verification def VerifyJSON004 {
        doc /* Traces requirement JSON-004 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "JSON-004";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/CMakeLists.txt";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : StdlibOnlyIsolationRequirement;
        }
    }

    verification def VerifyJSON005 {
        doc /* Traces requirement JSON-005 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Constraint.hpp, userspace/libs/json/src/Constraint.cpp, userspace/libs/json/src/ConstraintSchema.cpp, userspace/libs/json/src/ConstraintMask.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstrainedJsonDecodingRequirement;
        }
    }

    verification def TraceJSON00501 {
        doc /* Traces leaf requirement JSON-005-01 to Constraint.hpp. */
        @VerificationTrace {
            requirementId = "JSON-005-01";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Constraint.hpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstrainedJsonDecodingRequirementHeader;
        }
    }

    verification def TraceJSON00502 {
        doc /* Traces leaf requirement JSON-005-02 to Constraint.cpp. */
        @VerificationTrace {
            requirementId = "JSON-005-02";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/Constraint.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstrainedJsonDecodingRequirementImpl;
        }
    }

    verification def TraceJSON00503 {
        doc /* Traces leaf requirement JSON-005-03 to ConstraintSchema.cpp. */
        @VerificationTrace {
            requirementId = "JSON-005-03";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/ConstraintSchema.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstrainedJsonDecodingRequirementSchema;
        }
    }

    verification def TraceJSON00504 {
        doc /* Traces leaf requirement JSON-005-04 to ConstraintMask.cpp. */
        @VerificationTrace {
            requirementId = "JSON-005-04";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/ConstraintMask.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstrainedJsonDecodingRequirementMask;
        }
    }

    verification def TraceJSON00505 {
        doc /* Traces leaf requirement JSON-005-05 to userspace/libs/json/include/json/Constraint.hpp. */
        @VerificationTrace {
            requirementId = "JSON-005-05";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/include/json/Constraint.hpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstraintJSON005Leaf05;
        }
    }

    verification def TraceJSON00506 {
        doc /* Traces leaf requirement JSON-005-06 to userspace/libs/json/src/Constraint.cpp. */
        @VerificationTrace {
            requirementId = "JSON-005-06";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/Constraint.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstraintJSON005Leaf06;
        }
    }

    verification def TraceJSON00507 {
        doc /* Traces leaf requirement JSON-005-07 to userspace/libs/json/src/Constraint.cpp. */
        @VerificationTrace {
            requirementId = "JSON-005-07";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/Constraint.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstraintJSON005Leaf07;
        }
    }

    verification def TraceJSON00508 {
        doc /* Traces leaf requirement JSON-005-08 to userspace/libs/json/src/ConstraintMask.cpp. */
        @VerificationTrace {
            requirementId = "JSON-005-08";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/ConstraintMask.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstraintMaskJSON005Leaf08;
        }
    }

    verification def TraceJSON00509 {
        doc /* Traces leaf requirement JSON-005-09 to userspace/libs/json/src/ConstraintSchema.cpp. */
        @VerificationTrace {
            requirementId = "JSON-005-09";
            parentRequirementId = "JSON-005";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/ConstraintSchema.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : ConstraintSchemaJSON005Leaf09;
        }
    }

    verification def TraceJSON00303 {
        doc /* Traces leaf requirement JSON-003-03 to userspace/libs/json/src/Schema.cpp. */
        @VerificationTrace {
            requirementId = "JSON-003-03";
            parentRequirementId = "JSON-003";
            subsystem = "json";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/json/src/Schema.cpp";
            smtProof = "userspace/libs/json/verification/smt/json_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/json/verification/tla/JsonConstraint.tla";
            runtimeTest = "userspace/libs/json/tests/JsonTest.cpp";
        }
        objective {
            verify requirement req : SchemaJSON003Leaf03;
        }
    }
}
