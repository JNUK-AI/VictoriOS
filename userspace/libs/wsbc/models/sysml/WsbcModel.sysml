package WsbcBlocks {
    doc /* Hosted Warspite bytecode execution independent of the compiler. */
    part def BytecodeRuntime {
        doc /* A verified module with bounded synchronous host calls. */
    }
}

package WsbcRequirements {
    doc /* VictoriOS obligations from the Warspite bytecode (WSBC) version 1 contract. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-WSBC-001'> WsbcNames {
        doc /* The verifier shall recognise canonical value and type identifiers. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "54";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-002'> WsbcTypeTokens {
        doc /* The type scanner shall delimit one canonical token per step. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "54";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-003'> WsbcDefinitions {
        doc /* The declaration table shall preserve the field types of each record or union. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "54";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-004'> WsbcEnvironment {
        doc /* The verifier shall isolate capability definitions from data types. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "54";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-005'> WsbcTypeDepth {
        doc /* The verifier shall bound constructed type depth at 128 levels. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "54";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-006'> WsbcTypeProperties {
        doc /* The verifier shall recompute equality and boundary copy properties. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "54";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-007'> WsbcIntrinsics {
        doc /* The verifier shall resolve the signature of each intrinsic operation. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "54";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-114'> WsbcSections {
        doc /* The reader shall represent the five module sections in encoded order. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "50";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-117'> WsbcDecode {
        doc /* The reader shall reject truncated or noncanonical bytecode streams. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "53";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-118'> WsbcDeclarations {
        doc /* The verifier shall reject invalid references in module declarations. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "54";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-119'> WsbcFlow {
        doc /* The verifier shall check operand types at reachable instruction boundaries. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "55";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-120'> WsbcValues {
        doc /* The runtime shall preserve tagged values across the host boundary. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "56";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-121'> WsbcIntegers {
        doc /* The runtime shall enforce the specified integer arithmetic semantics. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "57";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-122'> WsbcFloating {
        doc /* The runtime shall check floating conversions before narrowing. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "58";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-123'> WsbcSequences {
        doc /* The runtime shall account for list and text operations before allocation. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "59";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-124'> WsbcBytes {
        doc /* The runtime shall reject invalid UTF-8 byte sequences during text conversion. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "60";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-125'> WsbcMaps {
        doc /* The runtime shall preserve canonical map ordering. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "61";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-126'> WsbcInput {
        doc /* The runtime shall validate host arguments before instruction dispatch. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "62";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-127'> WsbcOutput {
        doc /* The runtime shall charge for boundary copies before releasing results. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "63";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-128'> WsbcExecution {
        doc /* The runtime shall reject reentry during synchronous capability dispatch. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "64";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-129'> WsbcRequest {
        doc /* The host shall decode one complete request per batch. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "65";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-130'> WsbcTags {
        doc /* The host shall distinguish values by explicit tags. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "66";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-131'> WsbcBatch {
        doc /* The host shall verify bytecode before executing scripted calls. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "67";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-132'> WsbcScalars {
        doc /* The host shall reject invalid scalar encodings. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "69";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-133'> WsbcEncoding {
        doc /* The host shall encode returned values with their declared types. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "70";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-134'> WsbcCallback {
        doc /* The interface shall bind synchronous operations to explicit host capabilities. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "62";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-135'> WsbcInvocation {
        doc /* The interface shall expose invocation budgets and committed transcripts. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "64";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-136'> WsbcAdmission {
        doc /* The library shall prevent execution until decoding and verification succeed. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "67";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-137'> WsbcStreams {
        doc /* The decoder shall verify the module header and consume every encoded section exactly once. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "53";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-138'> WsbcMerges {
        doc /* The verifier shall reject unreachable instructions and inconsistent operand stacks at control flow joins. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "55";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-139'> WsbcGrants {
        doc /* The adapter shall bind only scripted operations supplied by the caller. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "67";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-WSBC-140'> WsbcStack {
        doc /* The interpreter shall consume operands in the order specified by each opcode. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "64";
            normType = "shall";
        }
    }
}

package WsbcVerification {
    doc /* Runtime tests and the bounded admission model for the hosted bytecode engine. */
    private import VictoriosNormativeRef::*;
    private import WsbcRequirements::*;

    verification def VerifyWsbcNames {
        doc /* Exercise the names contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-001";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Names.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcNames;
        }
    }

    verification def VerifyWsbcTypeTokens {
        doc /* Exercise the typetokens contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-002";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Names.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcTypeTokens;
        }
    }

    verification def VerifyWsbcDefinitions {
        doc /* Exercise the definitions contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-003";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Types.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcDefinitions;
        }
    }

    verification def VerifyWsbcEnvironment {
        doc /* Exercise the environment contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-004";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Types.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcEnvironment;
        }
    }

    verification def VerifyWsbcTypeDepth {
        doc /* Exercise the typedepth contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-005";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Types.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcTypeDepth;
        }
    }

    verification def VerifyWsbcTypeProperties {
        doc /* Exercise the typeproperties contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-006";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Types.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcTypeProperties;
        }
    }

    verification def VerifyWsbcIntrinsics {
        doc /* Exercise the intrinsics contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-007";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Intrinsics.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcIntrinsics;
        }
    }

    verification def VerifyWsbcSections {
        doc /* Exercise the sections contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-114";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Module.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcSections;
        }
    }

    verification def VerifyWsbcDecode {
        doc /* Exercise the decode contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-117";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Reader.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcDecode;
        }
    }

    verification def VerifyWsbcDeclarations {
        doc /* Exercise the declarations contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-118";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Reader.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcDeclarations;
        }
    }

    verification def VerifyWsbcFlow {
        doc /* Exercise the flow contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-119";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Flow.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcFlow;
        }
    }

    verification def VerifyWsbcValues {
        doc /* Exercise the values contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-120";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/include/wsbc/Value.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcValues;
        }
    }

    verification def VerifyWsbcIntegers {
        doc /* Exercise the integers contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-121";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Numeric.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcIntegers;
        }
    }

    verification def VerifyWsbcFloating {
        doc /* Exercise the floating contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-122";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Numeric.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcFloating;
        }
    }

    verification def VerifyWsbcSequences {
        doc /* Exercise the sequences contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-123";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Operations.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcSequences;
        }
    }

    verification def VerifyWsbcBytes {
        doc /* Exercise the bytes contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-124";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Operations.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcBytes;
        }
    }

    verification def VerifyWsbcMaps {
        doc /* Exercise the maps contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-125";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Operations.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcMaps;
        }
    }

    verification def VerifyWsbcInput {
        doc /* Exercise the input contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-126";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Boundary.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcInput;
        }
    }

    verification def VerifyWsbcOutput {
        doc /* Exercise the output contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-127";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Boundary.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcOutput;
        }
    }

    verification def VerifyWsbcExecution {
        doc /* Exercise the execution contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-128";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Execute.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcExecution;
        }
    }

    verification def VerifyWsbcRequest {
        doc /* Exercise the request contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-129";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Json.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcRequest;
        }
    }

    verification def VerifyWsbcTags {
        doc /* Exercise the tags contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-130";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Batch.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcTags;
        }
    }

    verification def VerifyWsbcBatch {
        doc /* Exercise the batch contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-131";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Batch.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcBatch;
        }
    }

    verification def VerifyWsbcScalars {
        doc /* Exercise the scalars contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-132";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Json.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcScalars;
        }
    }

    verification def VerifyWsbcEncoding {
        doc /* Exercise the encoding contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-133";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Output.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcEncoding;
        }
    }

    verification def VerifyWsbcCallback {
        doc /* Exercise the callback contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-134";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/include/wsbc/Runtime.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcCallback;
        }
    }

    verification def VerifyWsbcInvocation {
        doc /* Exercise the invocation contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-135";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/include/wsbc/Runtime.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcInvocation;
        }
    }

    verification def VerifyWsbcAdmission {
        doc /* Exercise the admission contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-136";
            subsystem = "wsbc";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Runtime.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/wsbc/verification/tla/Admission.tla";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcAdmission;
        }
    }

    verification def VerifyWsbcStreams {
        doc /* Exercise the streams contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-137";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Reader.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcStreams;
        }
    }

    verification def VerifyWsbcMerges {
        doc /* Exercise the merges contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-138";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Flow.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcMerges;
        }
    }

    verification def VerifyWsbcGrants {
        doc /* Exercise the grants contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-139";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Batch.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcGrants;
        }
    }

    verification def VerifyWsbcStack {
        doc /* Exercise the stack contract through the native host. */
        @VerificationTrace {
            requirementId = "VICTORIOS-WSBC-140";
            subsystem = "wsbc";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/wsbc/src/Execute.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/wsbc/tests/RuntimeTest.cpp";
        }
        objective {
            verify requirement req : WsbcStack;
        }
    }
}
