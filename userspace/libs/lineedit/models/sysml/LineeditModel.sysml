package LineeditBlocks {
    doc /* Reusable hosted C++23 interactive line editor, completion engine, and sandboxed plugin host. */
    part def LineeditEngine {
        doc /* Raw-mode VT100 line editor with declarative completions, directory guards, and bytecode plugins. */
    }
}

package LineeditRequirements {
    doc /* Requirements governing userspace/libs/lineedit interactive editing, safety, and plugin isolation. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-LINEEDIT-001'> Sha256Api {
        doc /* The digest header shall declare bounded SHA-256 byte and file hashing entry points. */
        @NormativeRef {
            'standard' = "FIPS 180-4";
            volume = "Secure Hash Standard";
            clause = "6.2";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-002'> Sha256Impl {
        doc /* The digest implementation shall compute exact 64-character lowercase hexadecimal SHA-256 digests. */
        @NormativeRef {
            'standard' = "FIPS 180-4";
            volume = "Secure Hash Standard";
            clause = "6.2";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-003'> Vt100Types {
        doc /* The terminal header shall define key event kinds and 16-colour highlight style tokens. */
        @NormativeRef {
            'standard' = "ECMA-48";
            volume = "5th Edition";
            clause = "8.3";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-004'> Vt100Interfaces {
        doc /* The terminal header shall declare the bounded decoder, renderer, and terminal input interfaces. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "termios";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-005'> Vt100DecoderImpl {
        doc /* The terminal decoder shall translate raw bytes and escape sequences into key events. */
        @NormativeRef {
            'standard' = "ECMA-48";
            volume = "5th Edition";
            clause = "5.4";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-006'> Vt100RendererImpl {
        doc /* The terminal renderer shall emit bounded 16-colour cursor control sequences for every redraw. */
        @NormativeRef {
            'standard' = "ECMA-48";
            volume = "5th Edition";
            clause = "8.3.117";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-007'> HistoryApi {
        doc /* The history header shall define bounded entry storage, prefix lookup, and fuzzy ranking types. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Containers";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-008'> HistoryImpl {
        doc /* The history store shall deduplicate entries, persist JSON arrays, and rank fuzzy matches. */
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "5";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-009'> CompletionApi {
        doc /* The completion header shall declare candidate records, menu navigation, and schema registry types. */
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "Draft-07";
            clause = "6";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-010'> CompletionImpl {
        doc /* The completion registry shall validate JSON command schemas before returning filtered candidates. */
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "Draft-07";
            clause = "6";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-011'> CompletionMenuImpl {
        doc /* The completion menu shall clamp selection indices within available candidate bounds. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-012'> FrecencyApi {
        doc /* The frecency header shall declare directory visit records and bounded ranking operations. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Containers";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-013'> FrecencyImpl {
        doc /* The frecency store shall rank visited directories by fuzzy relevance and recency decay. */
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "5";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-014'> EnvGuardTypes {
        doc /* The environment guard header shall define declarative patch records and environment operation interfaces. */
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "Draft-07";
            clause = "6";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-015'> EnvGuardClasses {
        doc /* The environment guard header shall declare the hash allowlist and directory rollback guard. */
        @NormativeRef {
            'standard' = "FIPS 180-4";
            volume = "Secure Hash Standard";
            clause = "6.2";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-016'> EnvGuardImpl {
        doc /* The environment guard shall reject unapproved manifests and restore prior snapshots on exit. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XBD";
            clause = "8";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-017'> PluginHostApi {
        doc /* The plugin host header shall define hook kinds, pinned specifications, and capability grants. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "64";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-018'> PluginHostImpl {
        doc /* The plugin host shall verify pinned SHA-256 digests before admitting bytecode modules. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "64";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-019'> EditorTypes {
        doc /* The editor header shall declare highlight spans, read results, and bounded line buffers. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Strings";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-020'> EditorClass {
        doc /* The editor header shall declare the interactive line editor and key dispatch API. */
        @NormativeRef {
            'standard' = "ECMA-48";
            volume = "5th Edition";
            clause = "8.3";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-021'> EditorBufferImpl {
        doc /* The line buffer shall maintain cursor indices inside zero through text length. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-022'> EditorLoopImpl {
        doc /* The line editor shall handle autosuggestions, fuzzy history search, and completion menus. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "termios";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-023'> SafeIoApi {
        doc /* The safe input/output header shall declare bounded regular-file reads, private atomic writes, constant-time equality, and terminal sanitisation. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "fstat";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-024'> SafeIoImpl {
        doc /* The safe input/output module shall reject non-regular files, write mode 0600 files atomically, and strip control bytes. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "rename";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-025'> SafeIoHelpers {
        doc /* The safe input/output helpers shall guard descriptors, retry interrupted system calls, and detect control sequences. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "open";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-LINEEDIT-026'> EnvPatchValidation {
        doc /* The environment patch validator shall accept only valid variable names and separator-free path entries. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XBD";
            clause = "8";
            normType = "shall";
        }
    }
}

package LineeditVerification {
    doc /* Traceability links from lineedit requirements to proofs, tests, and implementation files. */
    private import VictoriosNormativeRef::*;
    private import LineeditRequirements::*;

    verification def TraceLineedit001 {
        doc /* Trace VICTORIOS-LINEEDIT-001 to Sha256.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-001";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/Sha256.hpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : Sha256Api;
        }
    }

    verification def TraceLineedit002 {
        doc /* Trace VICTORIOS-LINEEDIT-002 to Sha256.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-002";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/Sha256.cpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : Sha256Impl;
        }
    }

    verification def TraceLineedit003 {
        doc /* Trace VICTORIOS-LINEEDIT-003 to Vt100.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-003";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/Vt100.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : Vt100Types;
        }
    }

    verification def TraceLineedit004 {
        doc /* Trace VICTORIOS-LINEEDIT-004 to Vt100.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-004";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/Vt100.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : Vt100Interfaces;
        }
    }

    verification def TraceLineedit005 {
        doc /* Trace VICTORIOS-LINEEDIT-005 to Vt100.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-005";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/Vt100.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : Vt100DecoderImpl;
        }
    }

    verification def TraceLineedit006 {
        doc /* Trace VICTORIOS-LINEEDIT-006 to Vt100.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-006";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/Vt100.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : Vt100RendererImpl;
        }
    }

    verification def TraceLineedit007 {
        doc /* Trace VICTORIOS-LINEEDIT-007 to History.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-007";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/History.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : HistoryApi;
        }
    }

    verification def TraceLineedit008 {
        doc /* Trace VICTORIOS-LINEEDIT-008 to History.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-008";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/History.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : HistoryImpl;
        }
    }

    verification def TraceLineedit009 {
        doc /* Trace VICTORIOS-LINEEDIT-009 to Completion.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-009";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/Completion.hpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : CompletionApi;
        }
    }

    verification def TraceLineedit010 {
        doc /* Trace VICTORIOS-LINEEDIT-010 to Completion.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-010";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/Completion.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : CompletionImpl;
        }
    }

    verification def TraceLineedit011 {
        doc /* Trace VICTORIOS-LINEEDIT-011 to Completion.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-011";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/Completion.cpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : CompletionMenuImpl;
        }
    }

    verification def TraceLineedit012 {
        doc /* Trace VICTORIOS-LINEEDIT-012 to Frecency.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-012";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/Frecency.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : FrecencyApi;
        }
    }

    verification def TraceLineedit013 {
        doc /* Trace VICTORIOS-LINEEDIT-013 to Frecency.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-013";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/Frecency.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : FrecencyImpl;
        }
    }

    verification def TraceLineedit014 {
        doc /* Trace VICTORIOS-LINEEDIT-014 to EnvGuard.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-014";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/EnvGuard.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : EnvGuardTypes;
        }
    }

    verification def TraceLineedit015 {
        doc /* Trace VICTORIOS-LINEEDIT-015 to EnvGuard.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-015";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/EnvGuard.hpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : EnvGuardClasses;
        }
    }

    verification def TraceLineedit016 {
        doc /* Trace VICTORIOS-LINEEDIT-016 to EnvGuard.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-016";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/EnvGuard.cpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : EnvGuardImpl;
        }
    }

    verification def TraceLineedit017 {
        doc /* Trace VICTORIOS-LINEEDIT-017 to PluginHost.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-017";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/PluginHost.hpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : PluginHostApi;
        }
    }

    verification def TraceLineedit018 {
        doc /* Trace VICTORIOS-LINEEDIT-018 to PluginHost.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-018";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/PluginHost.cpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : PluginHostImpl;
        }
    }

    verification def TraceLineedit019 {
        doc /* Trace VICTORIOS-LINEEDIT-019 to Editor.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-019";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/Editor.hpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : EditorTypes;
        }
    }

    verification def TraceLineedit020 {
        doc /* Trace VICTORIOS-LINEEDIT-020 to Editor.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-020";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/Editor.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : EditorClass;
        }
    }

    verification def TraceLineedit021 {
        doc /* Trace VICTORIOS-LINEEDIT-021 to Editor.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-021";
            subsystem = "lineedit";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/Editor.cpp";
            smtProof = "userspace/libs/lineedit/verification/smt/lineedit_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/lineedit/verification/tla/LineeditSafety.tla";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : EditorBufferImpl;
        }
    }

    verification def TraceLineedit022 {
        doc /* Trace VICTORIOS-LINEEDIT-022 to Editor.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-022";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/Editor.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : EditorLoopImpl;
        }
    }

    verification def TraceLineedit023 {
        doc /* Trace VICTORIOS-LINEEDIT-023 to SafeIo.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-023";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/include/lineedit/SafeIo.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : SafeIoApi;
        }
    }

    verification def TraceLineedit024 {
        doc /* Trace VICTORIOS-LINEEDIT-024 to SafeIo.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-024";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/SafeIo.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : SafeIoImpl;
        }
    }

    verification def TraceLineedit025 {
        doc /* Trace VICTORIOS-LINEEDIT-025 to SafeIo.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-025";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/SafeIo.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : SafeIoHelpers;
        }
    }

    verification def TraceLineedit026 {
        doc /* Trace VICTORIOS-LINEEDIT-026 to EnvGuard.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-LINEEDIT-026";
            subsystem = "lineedit";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/libs/lineedit/src/EnvGuard.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/lineedit/tests/LineeditTest.cpp";
        }
        objective {
            verify requirement req : EnvPatchValidation;
        }
    }
}
