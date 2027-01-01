package TuiRequirements {
    doc /* Normative requirements for the reusable C++23 terminal user interface library under userspace/libs/tui/. */
    private import VictoriosNormativeRef::*;

    requirement def <'TUI-001'> CellCanvasAndEmitter {
        doc /* The TUI library shall render bounded double-buffered cell frames into minimal VT100 escape streams with accessible fallbacks. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-001";
            normType = "shall";
        }
        requirement <'TUI-001-01'> canvasBounds : CanvasBoundsReq;
        requirement <'TUI-001-02'> emitterPerf : EmitterDiffPerfReq;
        requirement <'TUI-001-03'> styleFallback : StyleEncoderFallbackReq;
    }

    requirement def <'TUI-001-01'> CanvasBoundsReq {
        doc /* The screen canvas shall bound dimensions to 320 by 120 cells and clip every out-of-bounds cell write silently. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-001-01";
            normType = "shall";
        }
    }

    requirement def <'TUI-001-02'> EmitterDiffPerfReq {
        doc /* The VT100 emitter shall diff consecutive cell buffers and serialise one 128 by 48 frame within 10 ms. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-001-02";
            normType = "shall";
        }
    }

    requirement def <'TUI-001-03'> StyleEncoderFallbackReq {
        doc /* The style encoder shall suppress ANSI colour escapes under NO_COLOR mode and substitute pure ASCII glyphs on request. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-001-03";
            normType = "shall";
        }
    }

    requirement def <'TUI-002'> LayoutAndWidgets {
        doc /* The TUI library shall partition terminal viewports deterministically and provide reusable panel, bar, sparkline, and table widgets. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-002";
            normType = "shall";
        }
        requirement <'TUI-002-01'> layoutSplit : LayoutSplitReq;
        requirement <'TUI-002-02'> graphWidgets : GraphWidgetsReq;
        requirement <'TUI-002-03'> tableWidget : TableWidgetReq;
    }

    requirement def <'TUI-002-01'> LayoutSplitReq {
        doc /* The layout engine shall split rectangles horizontally or vertically with weighted bounds preserving exact viewport area conservation. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-002-01";
            normType = "shall";
        }
    }

    requirement def <'TUI-002-02'> GraphWidgetsReq {
        doc /* The graph widgets shall draw titled boxes, utilisation bars, and time-series sparklines using Unicode or ASCII glyphs. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-002-02";
            normType = "shall";
        }
    }

    requirement def <'TUI-002-03'> TableWidgetReq {
        doc /* The table widget shall render scrollable selectable rows with aligned columns and bounded ellipsis truncation. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-002-03";
            normType = "shall";
        }
    }

    requirement def <'TUI-003'> TerminalLifecycleAndInput {
        doc /* The TUI library shall guard raw terminal state safely and decode bounded VT100 keyboard input streams. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-003";
            normType = "shall";
        }
        requirement <'TUI-003-01'> sessionGuard : TerminalSessionReq;
        requirement <'TUI-003-02'> keyDecoder : KeyDecoderReq;
    }

    requirement def <'TUI-003-01'> TerminalSessionReq {
        doc /* The session guard shall enter raw termios mode, track resize signals, and restore terminal state on exit. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-003-01";
            normType = "shall";
        }
    }

    requirement def <'TUI-003-02'> KeyDecoderReq {
        doc /* The key decoder shall parse printable keys and VT100 navigation sequences within 50 ms without stalling malformed bytes. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-003-02";
            normType = "shall";
        }
    }

    requirement def <'TUI-004'> TuiAssuranceAndBuild {
        doc /* The TUI library shall maintain traceable SysML v2 models, zero external runtime dependencies, and full host verification. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-004";
            normType = "shall";
        }
        requirement <'TUI-004-01'> libraryBuild : TuiLibraryBuildReq;
        requirement <'TUI-004-02'> verificationSuite : TuiVerificationSuiteReq;
    }

    requirement def <'TUI-004-01'> TuiLibraryBuildReq {
        doc /* The TUI library build shall compile cleanly under strict C++23 warnings with zero third-party runtime dependencies. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-004-01";
            normType = "shall";
        }
    }

    requirement def <'TUI-004-02'> TuiVerificationSuiteReq {
        doc /* The TUI verification suite shall validate canvas bounds, layout conservation, and session restoration across host tests and proofs. */
        @NormativeRef {
            'standard' = "VictoriOS vtop Implementation Plan";
            volume = "Phase 001";
            clause = "TUI-004-02";
            normType = "shall";
        }
    }
}
