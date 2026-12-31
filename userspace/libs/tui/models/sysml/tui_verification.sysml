package TuiVerification {
    doc /* Formal proofs and host GTest verification bindings for userspace/libs/tui/. */
    private import VictoriosNormativeRef::*;
    private import TuiRequirements::*;

    verification def VerifyTui001 {
        doc /* Parent trace for TUI-001 canvas, emitter, and style encoder components. */
        @VerificationTrace {
            requirementId = "TUI-001";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/include/tui/Canvas.hpp, userspace/libs/tui/src/Canvas.cpp, userspace/libs/tui/include/tui/Vt100Emitter.hpp, userspace/libs/tui/src/Vt100Emitter.cpp, userspace/libs/tui/include/tui/StyleEncoder.hpp, userspace/libs/tui/src/StyleEncoder.cpp";
            smtProof = "userspace/libs/tui/verification/smt/canvas_layout_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : CellCanvasAndEmitter;
        }
    }

    verification def VerifyCanvasBounds {
        doc /* Verify bounded 320 by 120 cell canvas and silent out-of-bounds clipping. */
        @VerificationTrace {
            requirementId = "TUI-001-01";
            parentRequirementId = "TUI-001";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/src/Canvas.cpp";
            smtProof = "userspace/libs/tui/verification/smt/canvas_layout_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : CanvasBoundsReq;
        }
    }

    verification def VerifyEmitterDiffPerf {
        doc /* Verify cell diffing and 10 ms frame serialisation performance. */
        @VerificationTrace {
            requirementId = "TUI-001-02";
            parentRequirementId = "TUI-001";
            subsystem = "tui";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/src/Vt100Emitter.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : EmitterDiffPerfReq;
        }
    }

    verification def VerifyStyleFallback {
        doc /* Verify NO_COLOR suppression and ASCII glyph fallback encoding. */
        @VerificationTrace {
            requirementId = "TUI-001-03";
            parentRequirementId = "TUI-001";
            subsystem = "tui";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/src/StyleEncoder.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : StyleEncoderFallbackReq;
        }
    }

    verification def VerifyTui002 {
        doc /* Parent trace for TUI-002 layout and widget components. */
        @VerificationTrace {
            requirementId = "TUI-002";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/include/tui/Layout.hpp, userspace/libs/tui/src/Layout.cpp, userspace/libs/tui/include/tui/GraphWidgets.hpp, userspace/libs/tui/src/GraphWidgets.cpp, userspace/libs/tui/include/tui/TableWidget.hpp, userspace/libs/tui/src/TableWidget.cpp";
            smtProof = "userspace/libs/tui/verification/smt/canvas_layout_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : LayoutAndWidgets;
        }
    }

    verification def VerifyLayoutSplit {
        doc /* Verify horizontal and vertical layout area conservation via Z3 SMT and GTest. */
        @VerificationTrace {
            requirementId = "TUI-002-01";
            parentRequirementId = "TUI-002";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/src/Layout.cpp";
            smtProof = "userspace/libs/tui/verification/smt/canvas_layout_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : LayoutSplitReq;
        }
    }

    verification def VerifyGraphWidgets {
        doc /* Verify titled boxes, utilisation bars, and sparklines across Unicode and ASCII modes. */
        @VerificationTrace {
            requirementId = "TUI-002-02";
            parentRequirementId = "TUI-002";
            subsystem = "tui";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/src/GraphWidgets.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : GraphWidgetsReq;
        }
    }

    verification def VerifyTableWidget {
        doc /* Verify scrollable selectable table alignment and bounded truncation. */
        @VerificationTrace {
            requirementId = "TUI-002-03";
            parentRequirementId = "TUI-002";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/src/TableWidget.cpp";
            smtProof = "userspace/libs/tui/verification/smt/key_decoder_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : TableWidgetReq;
        }
    }

    verification def VerifyTui003 {
        doc /* Parent trace for TUI-003 terminal session guard and key decoder. */
        @VerificationTrace {
            requirementId = "TUI-003";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/include/tui/TerminalSession.hpp, userspace/libs/tui/src/TerminalSession.cpp, userspace/libs/tui/include/tui/KeyDecoder.hpp, userspace/libs/tui/src/KeyDecoder.cpp";
            smtProof = "userspace/libs/tui/verification/smt/key_decoder_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tui/verification/tla/TerminalSession.tla";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : TerminalLifecycleAndInput;
        }
    }

    verification def VerifyTerminalSession {
        doc /* Verify raw termios entry, SIGWINCH tracking, and unconditional exit restoration. */
        @VerificationTrace {
            requirementId = "TUI-003-01";
            parentRequirementId = "TUI-003";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/src/TerminalSession.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/libs/tui/verification/tla/TerminalSession.tla";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : TerminalSessionReq;
        }
    }

    verification def VerifyKeyDecoder {
        doc /* Verify bounded VT100 escape sequence decoding and 50 ms timeout handling. */
        @VerificationTrace {
            requirementId = "TUI-003-02";
            parentRequirementId = "TUI-003";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/src/KeyDecoder.cpp";
            smtProof = "userspace/libs/tui/verification/smt/key_decoder_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : KeyDecoderReq;
        }
    }

    verification def VerifyTui004 {
        doc /* Parent trace for TUI-004 build hygiene and verification suite. */
        @VerificationTrace {
            requirementId = "TUI-004";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/CMakeLists.txt, userspace/libs/tui/include/tui/Canvas.hpp";
            smtProof = "userspace/libs/tui/verification/smt/canvas_layout_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tui/verification/tla/TerminalSession.tla";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : TuiAssuranceAndBuild;
        }
    }

    verification def VerifyTuiBuild {
        doc /* Verify strict C++23 warning hygiene and zero external runtime dependencies. */
        @VerificationTrace {
            requirementId = "TUI-004-01";
            parentRequirementId = "TUI-004";
            subsystem = "tui";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/CMakeLists.txt";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : TuiLibraryBuildReq;
        }
    }

    verification def VerifyTuiSuite {
        doc /* Verify combined host tests, accessibility checks, and formal proofs for tui. */
        @VerificationTrace {
            requirementId = "TUI-004-02";
            parentRequirementId = "TUI-004";
            subsystem = "tui";
            status = "verified";
            targetPhase = "Phase 3";
            component = "userspace/libs/tui/include/tui/Canvas.hpp";
            smtProof = "userspace/libs/tui/verification/smt/canvas_layout_proof.py";
            bmcProof = "";
            tlaModel = "userspace/libs/tui/verification/tla/TerminalSession.tla";
            runtimeTest = "userspace/libs/tui/tests/TuiTest.cpp";
        }
        objective {
            verify requirement req : TuiVerificationSuiteReq;
        }
    }
}
