package GgufStandards {
    doc /* Standalone normative standards catalog for the reusable GGUF v3 reader and Q4_K/Q5_K/Q6_K library.
           Scoped strictly to Herald requirements REQ-007, REQ-009, REQ-010, and REQ-011. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata item describing an external normative standard or specification governing userspace/libs/gguf. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

item GGUF_v3_Spec : NormativeSpecification {
        doc /* GGML Universal File Format v3 binary specification and Q4_K/Q5_K/Q6_K super-block layouts. */
        :>> identifier = "GGUF v3";
        :>> title = "GGML Universal File Format Specification (v3, Q4_K/Q5_K/Q6_K)";
        :>> version = "v3";
        :>> uri = "https://github.com/ggml-org/ggml/blob/master/docs/gguf.md";
    }

    item POSIX_2017_Mmap : NormativeSpecification {
        doc /* IEEE Std 1003.1-2017 POSIX read-only file mapping (open, fstat, mmap, munmap). */
        :>> identifier = "POSIX.1-2017";
        :>> title = "IEEE Std 1003.1-2017 mmap / munmap Interface";
        :>> version = "2017";
        :>> uri = "https://pubs.opengroup.org/onlinepubs/9699919799/";
    }

    item ISO_IEC_14882_2024_Cpp23 : NormativeSpecification {
        doc /* ISO/IEC 14882:2024 C++23 language and standard library specification. */
        :>> identifier = "ISO/IEC 14882:2024";
        :>> title = "Programming Languages — C++ (C++23)";
        :>> version = "2024";
        :>> uri = "https://www.iso.org/standard/83626.html";
    }
}

package GgufTypes {
    doc /* Value types and enumerations for the standalone GGUF v3 library (REQ-009, REQ-010, REQ-011). */
    private import ScalarValues::*;

    enum def TensorQuantType {
        doc /* Core tensor element and quantization formats used by Qwen3.5-4B-Q4_K_M and Qwen4-35B-A3B-UD-Q4_K_M GGUF files. */
        enum f32;
        enum f16;
        enum bf16;
        enum q4_0;
        enum q2_0;
        enum q8_0;
        enum q4_k;
        enum q5_k;
        enum q6_k;
        enum iq4_nl;
        enum iq4_xs;
        enum iq2_xxs;
        enum iq2_xs;
        enum iq3_xxs;
        enum iq3_s;
        enum iq2_s;
        enum iq1_m;
    }

    enum def LoaderPhase {
        doc /* Lifecycle phases of the read-only GGUF file loader. */
        enum unopened;
        enum mapped;
        enum parsed;
        enum closed;
    }

    item def GgufFileArtifact {
        doc /* Structural and bounds-safety properties of a mapped GGUF v3 model file. */
        attribute is_accepted : Boolean;
        attribute has_valid_magic : Boolean;
        attribute is_version_three : Boolean;
        attribute has_valid_metadata : Boolean;
        attribute all_tensors_in_bounds : Boolean;
        attribute is_read_only_mapped : Boolean;
        attribute supports_sharded_files : Boolean;
    }

    attribute def QuantizationSupportProfile {
        doc /* Super-block dequantization capability profile required by Q4_K_M artifacts. */
        attribute supports_q4_k : Boolean;
        attribute supports_q6_k : Boolean;
        attribute super_block_size : Natural;
    }

    attribute def LibraryImplementationProfile {
        doc /* Language standard, dependency budget, and isolation profile for userspace/libs/gguf. */
        attribute language_standard : String;
        attribute third_party_dep_count : Natural;
        attribute has_herald_back_deps : Boolean;
    }
}

package GgufRequirements {
    doc /* Scoped requirements for userspace/libs/gguf derived from Herald REQ-007, REQ-009, REQ-010, and REQ-011. */
    private import GgufTypes::*;
    private import GgufStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'GGUF-001'> HeaderAndMetadataParseRequirement {
        doc /* The model reader shall validate magic bytes, version three, and typed metadata entries. */
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "File Structure: Header & Metadata KV pairs";
            normType = "shall";
        }
        subject artifact : GgufFileArtifact;
        require constraint {
            artifact.is_accepted == (
                artifact.has_valid_magic
                and artifact.is_version_three
                and artifact.has_valid_metadata
            )
        }
    }

    requirement def <'GGUF-002'> MmapTensorBoundsSafetyRequirement {
        doc /* Mapped file loading shall verify all tensor bounds fit inside the file. */
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Tensor Info Table & Alignment";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "POSIX.1-2017";
            volume = "System Interfaces";
            clause = "mmap / munmap PROT_READ MAP_PRIVATE";
            normType = "shall";
        }
        subject artifact : GgufFileArtifact;
        require constraint {
            artifact.is_read_only_mapped implies artifact.all_tensors_in_bounds
        }
    }

    requirement def <'GGUF-003'> Q4KAndQ6KDequantRequirement {
        doc /* The model library shall define packed block layouts and dequantisation routines. */
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "K-Quant Super-Blocks (Q4_K, Q5_K, Q6_K, IQ4_XS, IQ3_S, IQ3_XXS, IQ2_S, IQ2_XS, IQ2_XXS, IQ1_M, QK_K = 256), 64-elem blocks (Q2_0), and 32-elem blocks (Q8_0, Q4_0, IQ4_NL)";
            normType = "shall";
        }
        subject quant : QuantizationSupportProfile;
        require constraint {
            quant.supports_q4_k and quant.supports_q6_k and quant.super_block_size == 256
        }
    }

    requirement def <'GGUF-004'> StdlibOnlyIsolationRequirement {
        doc /* The model library shall use only C++23, standard headers, and system mapping calls. */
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

    requirement def <'GGUF-005'> ShardedGgufLoadingRequirement {
        doc /* The sharded loader shall validate split indices and expose bounds-checked tensor lookup. */
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Split GGUF Sharding Metadata (split.no, split.count, split.tensors.count)";
            normType = "shall";
        }
        @NormativeRef {
            'standard' = "POSIX.1-2017";
            volume = "System Interfaces";
            clause = "mmap / munmap PROT_READ MAP_PRIVATE across shards";
            normType = "shall";
        }
        subject artifact : GgufFileArtifact;
        require constraint {
            artifact.supports_sharded_files and artifact.all_tensors_in_bounds
        }
    }

    dependency gguf001_standards from HeaderAndMetadataParseRequirement to GGUF_v3_Spec;
    dependency gguf002_standards from MmapTensorBoundsSafetyRequirement to GGUF_v3_Spec, POSIX_2017_Mmap;
    dependency gguf003_standards from Q4KAndQ6KDequantRequirement to GGUF_v3_Spec;
    dependency gguf004_standards from StdlibOnlyIsolationRequirement to ISO_IEC_14882_2024_Cpp23;
    dependency gguf005_standards from ShardedGgufLoadingRequirement to GGUF_v3_Spec, POSIX_2017_Mmap;


    requirement def <'GGUF-001-01'> HeaderAndMetadataParseRequirementTypesHeader {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Header & Tensor Types";
            normType = "shall";
        }
        doc /* The GGUF types header shall define quantisation enums and header metadata structures. */
    }

    requirement def <'GGUF-001-02'> HeaderAndMetadataParseRequirementReaderHeader {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Header & Metadata KV";
            normType = "shall";
        }
        doc /* The GGUF reader header shall declare bounds-checked header and metadata parsing interfaces. */
    }

    requirement def <'GGUF-001-03'> HeaderAndMetadataParseRequirementReaderImpl {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Header & Metadata KV";
            normType = "shall";
        }
        doc /* The GGUF reader implementation shall validate magic bytes, version three, and metadata bounds. */
    }

    requirement def <'GGUF-001-04'> HeaderAndMetadataParseRequirementMetadata {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Header & Metadata KV";
            normType = "shall";
        }
        doc /* The metadata reader unit shall decode typed key-value entries and string lengths without integer overflow. */
    }

    requirement def <'GGUF-002-01'> MmapTensorBoundsSafetyRequirementMappedHeader {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "System Interfaces";
            clause = "mmap / munmap";
            normType = "shall";
        }
        doc /* The mapped-file header shall declare read-only mapping ownership and byte-span bounds. */
    }

    requirement def <'GGUF-002-02'> MmapTensorBoundsSafetyRequirementMappedImpl {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "System Interfaces";
            clause = "mmap / munmap";
            normType = "shall";
        }
        doc /* The mapped-file wrapper shall map model files read-only and release mappings on destruction. */
    }

    requirement def <'GGUF-003-01'> Q4KAndQ6KDequantRequirementHeader {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "K-Quant Super-Blocks";
            normType = "shall";
        }
        doc /* The quantisation header shall declare packed block layouts and dequantisation interfaces. */
    }

    requirement def <'GGUF-003-02'> Q4KAndQ6KDequantRequirementImpl {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "K-Quant Super-Blocks";
            normType = "shall";
        }
        doc /* The quantisation implementation shall dequantise packed blocks within exact element bounds. */
    }

    requirement def <'GGUF-003-03'> Q4KAndQ6KDequantRequirementIq {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "IQ Super-Blocks";
            normType = "shall";
        }
        doc /* The importance-quantisation unit shall dequantise `IQ1`, `IQ2`, `IQ3`, and `IQ4` blocks within exact output bounds. */
    }

    requirement def <'GGUF-005-01'> ShardedGgufLoadingRequirementHeader {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Split Sharding Metadata";
            normType = "shall";
        }
        doc /* The sharded-file header shall declare split-index validation and tensor lookup interfaces. */
    }

    requirement def <'GGUF-005-02'> ShardedGgufLoadingRequirementImpl {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "Split Sharding Metadata";
            normType = "shall";
        }
        doc /* The sharded-file implementation shall validate shard counts and reject overlapping tensor indices. */
    }


    requirement def <'GGUF-003-04'> QuantGGUF003Leaf04 {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "GGUF-003-04";
            normType = "shall";
        }
        doc /* The Quant module in gguf shall implement assigned library symbols for group 04. */
    }

    requirement def <'GGUF-003-05'> QuantGGUF003Leaf05 {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "GGUF-003-05";
            normType = "shall";
        }
        doc /* The Quant module in gguf shall implement assigned library symbols for group 05. */
    }

    requirement def <'GGUF-003-06'> QuantIqGGUF003Leaf06 {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "GGUF-003-06";
            normType = "shall";
        }
        doc /* The QuantIq module in gguf shall implement assigned library symbols for group 06. */
    }

    requirement def <'GGUF-001-05'> ReaderGGUF001Leaf05 {
        @NormativeRef {
            'standard' = "GGUF v3";
            volume = "Format Specification";
            clause = "GGUF-001-05";
            normType = "shall";
        }
        doc /* The Reader module in gguf shall implement assigned library symbols for group 05. */
    }
}

package GgufBlocks {
    doc /* Structural contract for the standalone GgufReader component (REQ-009, REQ-010, REQ-011). */
    private import GgufTypes::*;
    private import GgufRequirements::*;

    part def GgufReader {
        doc /* Self-contained GGUF v3 binary parser, POSIX mmap RAII wrapper, and Q4_K/Q5_K/Q6_K super-block dequantizer. */
        item artifact : GgufFileArtifact;
        attribute quant_profile : QuantizationSupportProfile;
        attribute implementation : LibraryImplementationProfile;

        assert satisfy requirement gguf001 : HeaderAndMetadataParseRequirement by artifact;
        assert satisfy requirement gguf002 : MmapTensorBoundsSafetyRequirement by artifact;
        assert satisfy requirement gguf003 : Q4KAndQ6KDequantRequirement by quant_profile;
        assert satisfy requirement gguf004 : StdlibOnlyIsolationRequirement by implementation;
        assert satisfy requirement gguf005 : ShardedGgufLoadingRequirement by artifact;
    }
}

package GgufVerification {
    doc /* Verification objectives for userspace/libs/gguf requirements GGUF-001..GGUF-004 (REQ-007, REQ-009, REQ-010, REQ-011). */
    private import GgufRequirements::*;
    private import GgufBlocks::*;
    private import GgufStandards::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyGGUF001 {
        doc /* Traces requirement GGUF-001 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "GGUF-001";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/Types.hpp, userspace/libs/gguf/include/gguf/Reader.hpp, userspace/libs/gguf/src/Reader.cpp, userspace/libs/gguf/src/ReaderMetadata.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : HeaderAndMetadataParseRequirement;
        }
    }

    verification def TraceGGUF00101 {
        doc /* Traces leaf requirement GGUF-001-01 to Types.hpp. */
        @VerificationTrace {
            requirementId = "GGUF-001-01";
            parentRequirementId = "GGUF-001";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/Types.hpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : HeaderAndMetadataParseRequirementTypesHeader;
        }
    }

    verification def TraceGGUF00102 {
        doc /* Traces leaf requirement GGUF-001-02 to Reader.hpp. */
        @VerificationTrace {
            requirementId = "GGUF-001-02";
            parentRequirementId = "GGUF-001";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/Reader.hpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : HeaderAndMetadataParseRequirementReaderHeader;
        }
    }

    verification def TraceGGUF00103 {
        doc /* Traces leaf requirement GGUF-001-03 to Reader.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-001-03";
            parentRequirementId = "GGUF-001";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/Reader.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : HeaderAndMetadataParseRequirementReaderImpl;
        }
    }

    verification def TraceGGUF00104 {
        doc /* Traces leaf requirement GGUF-001-04 to ReaderMetadata.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-001-04";
            parentRequirementId = "GGUF-001";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/ReaderMetadata.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : HeaderAndMetadataParseRequirementMetadata;
        }
    }

    verification def VerifyGGUF002 {
        doc /* Traces requirement GGUF-002 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "GGUF-002";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/MappedFile.hpp, userspace/libs/gguf/src/MappedFile.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : MmapTensorBoundsSafetyRequirement;
        }
    }

    verification def TraceGGUF00201 {
        doc /* Traces leaf requirement GGUF-002-01 to MappedFile.hpp. */
        @VerificationTrace {
            requirementId = "GGUF-002-01";
            parentRequirementId = "GGUF-002";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/MappedFile.hpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : MmapTensorBoundsSafetyRequirementMappedHeader;
        }
    }

    verification def TraceGGUF00202 {
        doc /* Traces leaf requirement GGUF-002-02 to MappedFile.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-002-02";
            parentRequirementId = "GGUF-002";
            subsystem = "gguf";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/MappedFile.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : MmapTensorBoundsSafetyRequirementMappedImpl;
        }
    }

    verification def VerifyGGUF003 {
        doc /* Traces requirement GGUF-003 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "GGUF-003";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/Quant.hpp, userspace/libs/gguf/src/Quant.cpp, userspace/libs/gguf/src/QuantIq.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : Q4KAndQ6KDequantRequirement;
        }
    }

    verification def TraceGGUF00301 {
        doc /* Traces leaf requirement GGUF-003-01 to Quant.hpp. */
        @VerificationTrace {
            requirementId = "GGUF-003-01";
            parentRequirementId = "GGUF-003";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/Quant.hpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : Q4KAndQ6KDequantRequirementHeader;
        }
    }

    verification def TraceGGUF00302 {
        doc /* Traces leaf requirement GGUF-003-02 to Quant.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-003-02";
            parentRequirementId = "GGUF-003";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/Quant.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : Q4KAndQ6KDequantRequirementImpl;
        }
    }

    verification def TraceGGUF00303 {
        doc /* Traces leaf requirement GGUF-003-03 to QuantIq.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-003-03";
            parentRequirementId = "GGUF-003";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/QuantIq.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : Q4KAndQ6KDequantRequirementIq;
        }
    }

    verification def VerifyGGUF004 {
        doc /* Traces requirement GGUF-004 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "GGUF-004";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/CMakeLists.txt";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : StdlibOnlyIsolationRequirement;
        }
    }

    verification def VerifyGGUF005 {
        doc /* Traces requirement GGUF-005 to its assigned components, proofs, and test suite. */
        @VerificationTrace {
            requirementId = "GGUF-005";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/ShardedFile.hpp, userspace/libs/gguf/src/ShardedFile.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : ShardedGgufLoadingRequirement;
        }
    }

    verification def TraceGGUF00501 {
        doc /* Traces leaf requirement GGUF-005-01 to ShardedFile.hpp. */
        @VerificationTrace {
            requirementId = "GGUF-005-01";
            parentRequirementId = "GGUF-005";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/ShardedFile.hpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : ShardedGgufLoadingRequirementHeader;
        }
    }

    verification def TraceGGUF00502 {
        doc /* Traces leaf requirement GGUF-005-02 to ShardedFile.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-005-02";
            parentRequirementId = "GGUF-005";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/ShardedFile.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : ShardedGgufLoadingRequirementImpl;
        }
    }

    verification def TraceGGUF00304 {
        doc /* Traces leaf requirement GGUF-003-04 to userspace/libs/gguf/include/gguf/Quant.hpp. */
        @VerificationTrace {
            requirementId = "GGUF-003-04";
            parentRequirementId = "GGUF-003";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/include/gguf/Quant.hpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : QuantGGUF003Leaf04;
        }
    }

    verification def TraceGGUF00305 {
        doc /* Traces leaf requirement GGUF-003-05 to userspace/libs/gguf/src/Quant.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-003-05";
            parentRequirementId = "GGUF-003";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/Quant.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : QuantGGUF003Leaf05;
        }
    }

    verification def TraceGGUF00306 {
        doc /* Traces leaf requirement GGUF-003-06 to userspace/libs/gguf/src/QuantIq.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-003-06";
            parentRequirementId = "GGUF-003";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/QuantIq.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : QuantIqGGUF003Leaf06;
        }
    }

    verification def TraceGGUF00105 {
        doc /* Traces leaf requirement GGUF-001-05 to userspace/libs/gguf/src/Reader.cpp. */
        @VerificationTrace {
            requirementId = "GGUF-001-05";
            parentRequirementId = "GGUF-001";
            subsystem = "gguf";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/libs/gguf/src/Reader.cpp";
            smtProof = "userspace/libs/gguf/verification/smt/gguf_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/gguf/verification/tla/GgufLoader.tla";
            runtimeTest = "userspace/libs/gguf/tests/GgufTest.cpp";
        }
        objective {
            verify requirement req : ReaderGGUF001Leaf05;
        }
    }
}
