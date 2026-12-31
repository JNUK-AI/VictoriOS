package VshBlocks {
    doc /* Sovereign modern interactive shell built atop lineedit, json, and wsbc. */
    part def VshShell {
        doc /* Command-first brace-delimited shell with typed values, unified pipelines, and sandboxed plugins. */
    }
}

package VshRequirements {
    doc /* Requirements governing userspace/programs/vsh language semantics, pipelines, and session safety. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-VSH-001'> ValueKinds {
        doc /* The value header shall define typed scalars, lists, ordered records, and tables. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Variant";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-002'> ValueCodecsApi {
        doc /* The value header shall declare iterative JSON, line, and terminal table conversion operations. */
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "2";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-003'> ValueCodecsImpl {
        doc /* The value implementation shall convert typed values without direct recursion. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-004'> ValueTableFormatImpl {
        doc /* The value formatter shall align tables within the requested terminal column width. */
        @NormativeRef {
            'standard' = "ECMA-48";
            volume = "5th Edition";
            clause = "8.3";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-005'> LexerTokens {
        doc /* The lexer header shall enumerate command, literal, operator, redirection, and keyword tokens. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Lexical";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-006'> LexerApi {
        doc /* The lexer header shall declare bounded tokenisation and live highlight classification functions. */
        @NormativeRef {
            'standard' = "ECMA-48";
            volume = "5th Edition";
            clause = "8.3";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-007'> LexerImpl {
        doc /* The lexer shall reject unterminated quotes and input exceeding the token ceiling. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-008'> AstNodes {
        doc /* The syntax tree header shall define arena-indexed nodes for expressions, pipelines, and blocks. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Containers";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-009'> ParserApi {
        doc /* The parser header shall declare bounded iterative parsing and diagnostic error structures. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-010'> ParserImpl {
        doc /* The parser shall enforce maximum nesting depth without direct recursion. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-011'> ParserCommandsImpl {
        doc /* The parser shall preserve variables as single arguments unless explicitly spread. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XCU";
            clause = "2";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-012'> EvaluatorTypes {
        doc /* The evaluator header shall define structured errors, lexical scopes, and function records. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Runtime";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-013'> EvaluatorClass {
        doc /* The evaluator header shall declare iterative execution over parsed program arenas. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Runtime";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-014'> EvaluatorScopesImpl {
        doc /* The evaluator shall fail closed when referencing unset variables outside catch blocks. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-015'> EvaluatorControlImpl {
        doc /* The evaluator shall execute blocks, functions, and error handlers with bounded call depth. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-016'> BuiltinsApi {
        doc /* The builtins header shall declare structured data, navigation, environment, and plugin commands. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XCU";
            clause = "2.14";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-017'> BuiltinsDataImpl {
        doc /* The data builtins shall filter, project, sort, slice, and convert typed collections. */
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "3";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-018'> BuiltinsEnvImpl {
        doc /* The navigation builtins shall update frecency rankings and guard directory environments. */
        @NormativeRef {
            'standard' = "FIPS 180-4";
            volume = "Secure Hash Standard";
            clause = "6.2";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-019'> PipelineApi {
        doc /* The pipeline header shall define scoped descriptor guards and unified stage descriptors. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "pipe";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-020'> PipelineExecImpl {
        doc /* The pipeline executor shall close every opened descriptor on success or failure. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "close";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-021'> PipelineBridgeImpl {
        doc /* The pipeline bridge shall serialise typed values for external commands and propagate failures. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XCU";
            clause = "2.9.2";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-022'> ConfigApi {
        doc /* The configuration loader shall validate shell JSON settings against the embedded schema. */
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "Draft-07";
            clause = "6";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-023'> ShellSession {
        doc /* The shell session shall coordinate line editing, completions, prompt plugins, and execution. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "64";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-024'> ShellEntry {
        doc /* The executable entry point shall parse flags and run interactive or script sessions. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XCU";
            clause = "sh";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-025'> ConfigImpl {
        doc /* The configuration implementation shall validate settings, hooks, and plugin grants strictly. */
        @NormativeRef {
            'standard' = "JSON Schema Draft-07";
            volume = "Draft-07";
            clause = "6";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-026'> ShellImpl {
        doc /* The shell session implementation shall manage state files, prompts, and command execution. */
        @NormativeRef {
            'standard' = "Warspite WS-001";
            volume = "Issue 0.6";
            clause = "64";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-027'> ValueHelpersImpl {
        doc /* The value conversion helpers shall expand and finalise container frames iteratively. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Safety";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-028'> LexerTablesImpl {
        doc /* The lexer lookup tables shall classify keywords, operators, and highlight styles. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Lexical";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-029'> BuiltinsHelpersImpl {
        doc /* The builtin helper functions shall compare cells, parse counts, and dispatch data commands. */
        @NormativeRef {
            'standard' = "RFC 8259";
            volume = "IETF RFC";
            clause = "3";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-030'> PipelineMultiplexImpl {
        doc /* The pipeline multiplexer shall pump non-blocking stdin and stdout pipes without deadlock. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "poll";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-031'> BuiltinsFastSortFilter {
        doc /* The data builtins shall pre-parse numeric sort keys and filter predicates once per command. */
        @NormativeRef {
            'standard' = "ISO/IEC 14882:2024";
            volume = "C++23";
            clause = "Algorithms";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-032'> SecurityHardening {
        doc /* The shell shall enforce iterative evaluation, cumulative step budgets, terminal sanitisation, safe defaults, and run-command permission checks. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "fstat";
            normType = "shall";
        }
    }

    requirement def <'VICTORIOS-VSH-033'> RcFilePermissionGuard {
        doc /* The shell session shall refuse to auto-execute run-command scripts that are non-regular, foreign-owned, or writable by group or others. */
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "XSH";
            clause = "stat";
            normType = "shall";
        }
    }
}

package VshVerification {
    doc /* Traceability links from vsh requirements to proofs, tests, and implementation files. */
    private import VictoriosNormativeRef::*;
    private import VshRequirements::*;

    verification def TraceVsh001 {
        doc /* Trace VICTORIOS-VSH-001 to Value.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-001";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Value.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ValueKinds;
        }
    }

    verification def TraceVsh002 {
        doc /* Trace VICTORIOS-VSH-002 to Value.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-002";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Value.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ValueCodecsApi;
        }
    }

    verification def TraceVsh003 {
        doc /* Trace VICTORIOS-VSH-003 to Value.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-003";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Value.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ValueCodecsImpl;
        }
    }

    verification def TraceVsh004 {
        doc /* Trace VICTORIOS-VSH-004 to Value.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-004";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Value.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ValueTableFormatImpl;
        }
    }

    verification def TraceVsh005 {
        doc /* Trace VICTORIOS-VSH-005 to Lexer.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-005";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Lexer.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : LexerTokens;
        }
    }

    verification def TraceVsh006 {
        doc /* Trace VICTORIOS-VSH-006 to Lexer.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-006";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Lexer.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : LexerApi;
        }
    }

    verification def TraceVsh007 {
        doc /* Trace VICTORIOS-VSH-007 to Lexer.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-007";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Lexer.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : LexerImpl;
        }
    }

    verification def TraceVsh008 {
        doc /* Trace VICTORIOS-VSH-008 to Ast.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-008";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Ast.hpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : AstNodes;
        }
    }

    verification def TraceVsh009 {
        doc /* Trace VICTORIOS-VSH-009 to Parser.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-009";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Parser.hpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ParserApi;
        }
    }

    verification def TraceVsh010 {
        doc /* Trace VICTORIOS-VSH-010 to Parser.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-010";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Parser.cpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ParserImpl;
        }
    }

    verification def TraceVsh011 {
        doc /* Trace VICTORIOS-VSH-011 to Parser.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-011";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Parser.cpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ParserCommandsImpl;
        }
    }

    verification def TraceVsh012 {
        doc /* Trace VICTORIOS-VSH-012 to Evaluator.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-012";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Evaluator.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : EvaluatorTypes;
        }
    }

    verification def TraceVsh013 {
        doc /* Trace VICTORIOS-VSH-013 to Evaluator.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-013";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Evaluator.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : EvaluatorClass;
        }
    }

    verification def TraceVsh014 {
        doc /* Trace VICTORIOS-VSH-014 to Evaluator.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-014";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Evaluator.cpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : EvaluatorScopesImpl;
        }
    }

    verification def TraceVsh015 {
        doc /* Trace VICTORIOS-VSH-015 to Evaluator.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-015";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Evaluator.cpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : EvaluatorControlImpl;
        }
    }

    verification def TraceVsh016 {
        doc /* Trace VICTORIOS-VSH-016 to Builtins.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-016";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Builtins.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : BuiltinsApi;
        }
    }

    verification def TraceVsh017 {
        doc /* Trace VICTORIOS-VSH-017 to Builtins.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-017";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Builtins.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : BuiltinsDataImpl;
        }
    }

    verification def TraceVsh018 {
        doc /* Trace VICTORIOS-VSH-018 to Builtins.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-018";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Builtins.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : BuiltinsEnvImpl;
        }
    }

    verification def TraceVsh019 {
        doc /* Trace VICTORIOS-VSH-019 to Pipeline.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-019";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Pipeline.hpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : PipelineApi;
        }
    }

    verification def TraceVsh020 {
        doc /* Trace VICTORIOS-VSH-020 to Pipeline.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-020";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Pipeline.cpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : PipelineExecImpl;
        }
    }

    verification def TraceVsh021 {
        doc /* Trace VICTORIOS-VSH-021 to Pipeline.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-021";
            subsystem = "vsh";
            status = "verified";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Pipeline.cpp";
            smtProof = "userspace/programs/vsh/verification/smt/vsh_proof.py";
            bmcProof = "";
            tlaModel = "userspace/programs/vsh/verification/tla/VshPipeline.tla";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : PipelineBridgeImpl;
        }
    }

    verification def TraceVsh022 {
        doc /* Trace VICTORIOS-VSH-022 to Config.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-022";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Config.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ConfigApi;
        }
    }

    verification def TraceVsh023 {
        doc /* Trace VICTORIOS-VSH-023 to Shell.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-023";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/include/vsh/Shell.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ShellSession;
        }
    }

    verification def TraceVsh024 {
        doc /* Trace VICTORIOS-VSH-024 to Main.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-024";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Main.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ShellEntry;
        }
    }

    verification def TraceVsh025 {
        doc /* Trace VICTORIOS-VSH-025 to Config.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-025";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Config.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ConfigImpl;
        }
    }

    verification def TraceVsh026 {
        doc /* Trace VICTORIOS-VSH-026 to Shell.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-026";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Shell.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ShellImpl;
        }
    }

    verification def TraceVsh027 {
        doc /* Trace VICTORIOS-VSH-027 to Value.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-027";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Value.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : ValueHelpersImpl;
        }
    }

    verification def TraceVsh028 {
        doc /* Trace VICTORIOS-VSH-028 to Lexer.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-028";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Lexer.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : LexerTablesImpl;
        }
    }

    verification def TraceVsh029 {
        doc /* Trace VICTORIOS-VSH-029 to Builtins.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-029";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Builtins.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : BuiltinsHelpersImpl;
        }
    }

    verification def TraceVsh030 {
        doc /* Trace VICTORIOS-VSH-030 to Pipeline.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-030";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Pipeline.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : PipelineMultiplexImpl;
        }
    }

    verification def TraceVsh031 {
        doc /* Trace VICTORIOS-VSH-031 to Builtins.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-031";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Builtins.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : BuiltinsFastSortFilter;
        }
    }

    verification def TraceVsh032 {
        doc /* Trace VICTORIOS-VSH-032 to Evaluator.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-032";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Evaluator.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : SecurityHardening;
        }
    }

    verification def TraceVsh033 {
        doc /* Trace VICTORIOS-VSH-033 to Shell.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-VSH-033";
            subsystem = "vsh";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "userspace/programs/vsh/src/Shell.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/vsh/tests/VshTest.cpp";
        }
        objective {
            verify requirement req : RcFilePermissionGuard;
        }
    }
}
