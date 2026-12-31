# Phase 001: Reusable Terminal User Interface Library (`userspace/libs/tui/`)

[Back to Plan Index](../PLAN.md) | Previous: None | Next: [Phase 002](./phase-002.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `001` |
| Title | Reusable Terminal User Interface Library (`userspace/libs/tui/`) |
| Covered Regions | `R3`, `R6` |
| Prerequisite Phases | `None` |
| Assigned Leaf Requirements | `TUI-001-01`, `TUI-001-02`, `TUI-001-03`, `TUI-002-01`, `TUI-002-02`, `TUI-002-03`, `TUI-003-01`, `TUI-003-02`, `TUI-004-01`, `TUI-004-02` |
| Status | `COMPLETED` |

## Objective

Create the zero-dependency C++23 terminal user interface (`TUI`) library under `userspace/libs/tui/`.
Deliver bounded double-buffered cell rendering, responsive pane layout, reusable graph and table widgets, safe `termios` session restoration, and complete formal verification proofs.

## Entry Criteria

- Master requirements registry in [PLAN.md](../PLAN.md) carries `LOCKED` status.
- Host C++23 compiler (`clang++`), `CMake`, `Ninja`, `GTest`, and Vanguard verification tools stand ready.

## Regions and Assigned Requirements

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `TUI-001-01` | `TUI-001` | `R3` | The screen canvas shall bound dimensions to `320` by `120` cells and clip every out-of-bounds cell write silently. | `userspace/libs/tui/src/Canvas.cpp` | `unit`, `resilience`, `Z3 SMT`, `ESBMC` |
| `TUI-001-02` | `TUI-001` | `R3` | The VT100 emitter shall diff consecutive cell buffers and serialise one `128` by `48` frame within `10 ms`. | `userspace/libs/tui/src/Vt100Emitter.cpp` | `unit`, `performance`, `coverage` |
| `TUI-001-03` | `TUI-001` | `R3` | The style encoder shall suppress `ANSI` colour escapes under `NO_COLOR` mode and substitute pure ASCII glyphs on request. | `userspace/libs/tui/src/StyleEncoder.cpp` | `unit`, `accessibility`, `usability` |
| `TUI-002-01` | `TUI-002` | `R3` | The layout engine shall split rectangles horizontally or vertically with weighted bounds preserving exact viewport area conservation. | `userspace/libs/tui/src/Layout.cpp` | `unit`, `resilience`, `Z3 SMT` |
| `TUI-002-02` | `TUI-002` | `R3` | The graph widgets shall draw titled boxes, utilisation bars, and time-series sparklines using Unicode or ASCII glyphs. | `userspace/libs/tui/src/GraphWidgets.cpp` | `unit`, `accessibility`, `coverage` |
| `TUI-002-03` | `TUI-002` | `R3` | The table widget shall render scrollable selectable rows with aligned columns and bounded ellipsis truncation. | `userspace/libs/tui/src/TableWidget.cpp` | `unit`, `usability`, `ESBMC` |
| `TUI-003-01` | `TUI-003` | `R3` | The session guard shall enter raw termios mode, track resize signals, and restore terminal state on exit. | `userspace/libs/tui/src/TerminalSession.cpp` | `integration`, `resilience`, `TLA+` |
| `TUI-003-02` | `TUI-003` | `R3` | The key decoder shall parse printable keys and VT100 navigation sequences within `50 ms` without stalling malformed bytes. | `userspace/libs/tui/src/KeyDecoder.cpp` | `unit`, `fuzz`, `resilience`, `ESBMC` |
| `TUI-004-01` | `TUI-004` | `R6` | The `TUI` library build shall compile cleanly under strict C++23 warnings with zero third-party runtime dependencies. | `userspace/libs/tui/CMakeLists.txt` | `smoke`, `security`, `coverage` |
| `TUI-004-02` | `TUI-004` | `R6` | The `TUI` verification suite shall validate canvas bounds, layout conservation, and session restoration across host tests and proofs. | `userspace/libs/tui/tests/TuiTest.cpp` | `unit`, `integration`, `fuzz`, `accessibility`, `Z3 SMT`, `ESBMC`, `TLA+` |

## Model-First and `SysML` v2 Deliverables

Author `SysML` v2 models in `userspace/libs/tui/models/sysml/` before implementing any C++23 code:

- `userspace/libs/tui/models/sysml/tui_requirements.sysml`: Declare `TUI-001` through `TUI-004` parent and leaf `requirement def` blocks with `doc /* ... */` text and `@NormativeRef` tags.
- `userspace/libs/tui/models/sysml/tui_architecture.sysml`: Define `Canvas`, `Vt100Emitter`, `StyleEncoder`, `Layout`, `GraphWidgets`, `TableWidget`, `TerminalSession`, and `KeyDecoder` parts, ports, actions, and `ModuleDagSpec` edges with zero external library dependencies.
- `userspace/libs/tui/models/sysml/tui_verification.sysml`: Bind every `TUI-*` leaf with `@VerificationTrace` to its source file, proof file, and `tui_tests` target.
- `userspace/libs/tui/verification/tcb_assumptions.md`: Record `POSIX` `termios`, `TIOCGWINSZ`, signal handler, and `VT100` console assumptions.

## Implementation Work Packages

Each leaf targets at most one implementation file and at most ten symbols.
Respect Clean Code limits (`<= 800` lines per file, `<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity) and `MISRA C++:2023` namespace alignment (`userspace::libs::tui`).

| Work Package | Requirement ID | Target File | Planned Symbols (`<= 10`) | Key Implementation Notes |
| :--- | :--- | :--- | :--- | :--- |
| `WP-001-01` | `TUI-001-01` | `userspace/libs/tui/src/Canvas.cpp` | `Canvas`, `Canvas::resize`, `Canvas::clear`, `Canvas::putCell`, `Canvas::putText`, `Canvas::cellAt` | Clip negative and oversized coordinates silently; tag every top-level symbol with `@satisfies TUI-001-01`. |
| `WP-001-02` | `TUI-001-02` | `userspace/libs/tui/src/Vt100Emitter.cpp` | `Vt100Emitter`, `Vt100Emitter::diffFrame`, `Vt100Emitter::fullFrame`, `Vt100Emitter::appendMove` | Emit minimal cursor moves into a pre-reserved string buffer within `10 ms` for `128` by `48`. |
| `WP-001-03` | `TUI-001-03` | `userspace/libs/tui/src/StyleEncoder.cpp` | `StyleEncoder`, `StyleEncoder::encodeSgr`, `StyleEncoder::glyphFor`, `StyleEncoder::resolveNoColour` | Suppress all `SGR` colour sequences under `NO_COLOR`; map box and sparkline glyphs to pure `ASCII`. |
| `WP-001-04` | `TUI-002-01` | `userspace/libs/tui/src/Layout.cpp` | `Rect`, `Layout::splitHorizontal`, `Layout::splitVertical`, `Layout::inset` | Distribute remainder cells deterministically so child widths or heights sum exactly to parent bounds. |
| `WP-001-05` | `TUI-002-02` | `userspace/libs/tui/src/GraphWidgets.cpp` | `drawBox`, `drawBar`, `drawSparkline`, `drawLabel` | Render Unicode block characters with `ASCII` fallback via `StyleEncoder`; clip cleanly to target `Rect`. |
| `WP-001-06` | `TUI-002-03` | `userspace/libs/tui/src/TableWidget.cpp` | `TableColumn`, `TableView`, `TableWidget::render`, `TableWidget::truncateCell` | Support header row, scroll offset, selected row highlight, alignment, and bounded ellipsis truncation. |
| `WP-001-07` | `TUI-003-01` | `userspace/libs/tui/src/TerminalSession.cpp` | `TerminalSession`, `TerminalSession::enter`, `TerminalSession::restore`, `TerminalSession::querySize`, `TerminalSession::consumeResize` | Use `RAII` guard restoring `termios` and cursor on exit, `SIGINT`, and `SIGTERM`; default to `80` by `24`. |
| `WP-001-08` | `TUI-003-02` | `userspace/libs/tui/src/KeyDecoder.cpp` | `KeyEvent`, `KeyDecoder`, `KeyDecoder::feedByte`, `KeyDecoder::flushTimeout` | Decode printable keys and `CSI`/`SS3` sequences within `50 ms` using a bounded finite-state automaton. |
| `WP-001-09` | `TUI-004-01` | `userspace/libs/tui/CMakeLists.txt` | `tui`, `tui_tests` | Compile with `-Wall -Wextra -Wpedantic -Werror` and zero third-party links; wire into `userspace/libs/CMakeLists.txt`. |
| `WP-001-10` | `TUI-004-02` | `userspace/libs/tui/tests/TuiTest.cpp` | `CanvasBoundsTest`, `EmitterPerfTest`, `StyleA11yTest`, `LayoutAreaTest`, `KeyFuzzTest`, `SessionRestoreTest` | Exercise normal, boundary, malformed-input, `NO_COLOR`, `ASCII`, and `10 ms` frame timing cases. |

## Verification and Testing Matrix Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `ctest --test-dir build -R '^tui_tests$' --output-on-failure` | `TUI-001-01`..`TUI-003-02`, `TUI-004-02` | Non-zero executed tests, zero failures. |
| `smoke` | `cmake --build build --target tui_tests` | `TUI-004-01` | Zero warnings under `-Werror` and zero external runtime links. |
| `integration` | `tui_tests` `PTY` session lifecycle suite | `TUI-003-01`, `TUI-004-02` | Raw mode, `SIGWINCH`, and restoration verified end to end. |
| `coverage` | Host `gcov` summary on `userspace/libs/tui/` | `TUI-001-02`, `TUI-002-02`, `TUI-004-01` | Line `>= 90%`, function `>= 95%`, branch `>= 70%`. |
| `fuzz` | Bounded key-decoder byte mutation suite in `tui_tests` | `TUI-003-02`, `TUI-004-02` | Zero crashes, zero hangs, and bounded state transitions across mutated streams. |
| `performance` | `128` by `48` diff benchmark in `tui_tests` | `TUI-001-02` | Median frame diff and serialisation stays `<= 10 ms`. |
| `security` | Static warning gate and bounds checks | `TUI-004-01`, `TUI-001-01` | Zero out-of-bounds memory accesses under `ASan`/`UBSan`. |
| `resilience` | Degenerate sizes (`0` by `0`, `9999` by `9999`), malformed escapes, signal restore | `TUI-001-01`, `TUI-002-01`, `TUI-003-01`, `TUI-003-02` | Graceful clamping and clean terminal restoration. |
| `usability` | Table truncation and readable widget assertions | `TUI-001-03`, `TUI-002-03` | Deterministic aligned text and clean ellipsis behaviour. |
| `accessibility` | `NO_COLOR` and pure `ASCII` snapshot checks | `TUI-001-03`, `TUI-002-02`, `TUI-004-02` | Zero `ANSI` colour escapes under `NO_COLOR`; zero non-`ASCII` bytes in `ASCII` mode. |
| Formal Proof (`Z3 SMT`) | `userspace/libs/tui/verification/smt/canvas_layout_proof.py` | `TUI-001-01`, `TUI-002-01`, `TUI-004-02` | Soundness `unsat`, valid model `sat`, relaxed-guard mutant `sat`. |
| Formal Proof (`ESBMC`) | `userspace/libs/tui/verification/bmc/tui_bounds_bmc.cpp` | `TUI-001-01`, `TUI-002-03`, `TUI-003-02`, `TUI-004-02` | Bounds checks pass with `--unwind` and vacuity probe fails as expected. |
| Formal Proof (`TLA+`) | `userspace/libs/tui/verification/tla/TerminalSession.tla` | `TUI-003-01`, `TUI-004-02` | `TLC` verifies restoration invariant across exit, resize, and signal transitions. |
| Shared Vanguard Gates | `webkit_format_check`, `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check` | All Phase `001` leaves | All five CTest gates exit with code `0`. |

**Discipline Waivers (Phase 001):**
- `system`: Deferred to Phase `006` because `tui` is a reusable library with no standalone user executable; full end-to-end execution runs once `vtop` consumes `tui`.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| VictoriOS `VTY` or serial console lacks advanced `xterm` `256`-colour or true-colour sequences. | Medium | Restrict default palette to standard `16`-colour `ANSI` `SGR` codes with `NO_COLOR` and `ASCII` modes. |
| Unrestored raw `termios` state leaves `/bin/sh` unusable after crash or `SIGINT`. | High | Guard terminal state with `RAII`, install async-signal-safe restoration flags, and prove lifecycle invariants in `TLA+`. |
| Partial `VT100` escape sequence blocks keyboard polling indefinitely. | Medium | Bound escape buffering with a `50 ms` timeout and verify decoder termination via `ESBMC` and fuzz tests. |

## Exit Criteria Checklist

- [ ] `userspace/libs/tui/models/sysml/` models validate cleanly with `@NormativeRef` and `@VerificationTrace`.
- [ ] Every source file and top-level symbol under `userspace/libs/tui/` carries `@satisfies TUI-...` bindings.
- [ ] `tui_tests`, `Z3 SMT`, `ESBMC`, and `TLA+` proofs pass with zero failures.
- [ ] Shared Vanguard gates (`webkit_format_check`, `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check`) pass with exit code `0`.
- [ ] Local library-only Vanguard audit confirms zero orphan code in `userspace/libs/tui/`.
