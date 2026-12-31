# Phase 005: CLI, Snapshot Output, and Guarded Interactivity

[Back to Plan Index](../PLAN.md) | Previous: [Phase 004](./phase-004.MD) | Next: [Phase 006](./phase-006.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `005` |
| Title | CLI, Snapshot Output, and Guarded Interactivity |
| Covered Regions | `R5` |
| Prerequisite Phases | `003`, `004` |
| Assigned Leaf Requirements | `VTOP-008-01`, `VTOP-008-02`, `VTOP-009-01`, `VTOP-009-02`, `VTOP-009-03` |
| Status | `COMPLETED` |

## Objective

Implement command-line argument validation, non-interactive plain-text and `JSON` snapshots (`--once`), strict read-only default mode, explicit runtime switching into interactive mode, and two-step confirmed process signalling.
Prove the mode and signal-confirmation safety invariants mechanically with `TLA+` (`TLC`).

## Entry Criteria

- Phase `003` metric aggregation structs and process model pass all tests and proofs.
- Phase `004` dashboard view router and alert formatter pass all unit and accessibility tests.

## Regions and Assigned Requirements

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VTOP-008-01` | `VTOP-008` | `R5` | The CLI parser shall validate intervals from `100 ms` to `10000 ms`, views, flags, and `NO_COLOR` with exit code `2` on errors. | `userspace/programs/vtop/src/CliOptions.cpp` | `unit`, `smoke`, `fuzz`, `usability` |
| `VTOP-008-02` | `VTOP-008` | `R5` | The snapshot writer shall emit deterministic plain-text or JSON host telemetry under `--once` without entering raw terminal mode. | `userspace/programs/vtop/src/SnapshotWriter.cpp` | `unit`, `integration`, `accessibility`, `usability` |
| `VTOP-009-01` | `VTOP-009` | `R5` | The mode controller shall start read-only by default, accept only quit or mode-switch keys, and block every signal. | `userspace/programs/vtop/src/InteractionController.cpp` | `unit`, `security`, `TLA+` |
| `VTOP-009-02` | `VTOP-009` | `R5` | The interactive controller shall handle view selection, pause, process scrolling, sorting, filtering, help display, and read-only return. | `userspace/programs/vtop/src/InteractionController.cpp` | `unit`, `integration`, `usability`, `TLA+` |
| `VTOP-009-03` | `VTOP-009` | `R5` | The signal dispatcher shall require interactive confirmation for termination signals and reject `PID 1` or self. | `userspace/programs/vtop/src/ProcessSignaller.cpp` | `unit`, `security`, `resilience`, `TLA+` |

## Model-First and `SysML` v2 Deliverables

Extend `userspace/programs/vtop/models/sysml/` before implementing CLI and interactivity modules:

- `userspace/programs/vtop/models/sysml/vtop_requirements.sysml`: Add `VTOP-008` and `VTOP-009` parent and leaf `requirement def` blocks with `@NormativeRef` tags.
- `userspace/programs/vtop/models/sysml/vtop_architecture.sysml`: Declare `CliOptions`, `SnapshotWriter`, `InteractionController`, and `ProcessSignaller` parts, ports, and `ModuleDagSpec` dependencies.
- `userspace/programs/vtop/models/sysml/vtop_verification.sysml`: Bind `VTOP-008-01`..`VTOP-009-03` to sources, `TLA+` specification, and host tests via `@VerificationTrace`.

## Implementation Work Packages

Each leaf targets at most one implementation file and at most ten symbols.
Respect Clean Code limits (`<= 800` lines per file, `<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity) and `MISRA C++:2023` rules.

| Work Package | Requirement ID | Target File | Planned Symbols (`<= 10`) | Key Implementation Notes |
| :--- | :--- | :--- | :--- | :--- |
| `WP-005-01` | `VTOP-008-01` | `userspace/programs/vtop/src/CliOptions.cpp` | `CliConfig`, `CliParseResult`, `parseCliArgs`, `formatHelpText`, `formatVersionText` | Validate `--interval`, `--view`, `--once`, `--format`, `--interactive`, `--no-colour`, `--ascii`, `--proc-root`, and `NO_COLOR`; return exit code `2` on invalid input. |
| `WP-005-02` | `VTOP-008-02` | `userspace/programs/vtop/src/SnapshotWriter.cpp` | `SnapshotWriter`, `SnapshotWriter::writeText`, `SnapshotWriter::writeJson`, `escapeJsonString` | Emit self-contained deterministic `JSON` (with proper string escaping) or plain text with metric `SI` units; zero raw `termios` calls. |
| `WP-005-03` | `VTOP-009-01` | `userspace/programs/vtop/src/InteractionController.cpp` | `UiMode`, `UiState`, `InteractionController::handleReadOnlyKey`, `InteractionController::isReadOnly` | Default to `UiMode::ReadOnly`; accept only `q`, `Ctrl-C`, and `i`; guarantee zero signal requests in read-only mode. |
| `WP-005-04` | `VTOP-009-02` | `userspace/programs/vtop/src/InteractionController.cpp` | `InteractionController::handleKey`, `InteractionController::handleFilterKey`, `InteractionController::handleConfirmKey`, `InteractionController::cycleSort` | Support `1`–`7` views, `p` pause, arrows/`PgUp`/`PgDn`, `s`/`R` sort, `/` filter, `?` help, `r` return to read-only. |
| `WP-005-05` | `VTOP-009-03` | `userspace/programs/vtop/src/ProcessSignaller.cpp` | `SignalRequest`, `SignalOutcome`, `ProcessSignaller::validateTarget`, `ProcessSignaller::dispatch` | Reject `PID <= 1`, `selfPid`, non-interactive mode, and unconfirmed requests; map `EPERM` and `ESRCH` into status messages. |

## Verification and Testing Matrix Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `ctest --test-dir build -R '^vtop_tests$' --output-on-failure` | `VTOP-008-01`..`VTOP-009-03` | All CLI, snapshot, mode-transition, and signal-guard unit tests pass. |
| `smoke` | CLI `--help`, `--version`, and invalid flag tests | `VTOP-008-01` | `--help`/`--version` return `0`; bad flags return `2` with stderr diagnostic. |
| `integration` | `--once --format json` and interactive key-sequence flows | `VTOP-008-02`, `VTOP-009-02` | Valid `JSON` parses cleanly; interactive view/filter/sort sequences update state deterministically. |
| `fuzz` | Mutated argv vectors fed into `parseCliArgs` | `VTOP-008-01` | Zero crashes, zero UB, deterministic error codes. |
| `security` | Read-only signal block, unconfirmed signal block, `PID 1` and self-PID rejection | `VTOP-009-01`, `VTOP-009-03` | Zero disallowed `kill` calls ever reach the OS seam. |
| `resilience` | Simulated `EPERM`, `ESRCH`, and rapid key-cancellation sequences | `VTOP-009-03` | Errors display cleanly in status bar without crashing or exiting. |
| `usability` | Help text, key hints, and confirmation prompt assertions | `VTOP-008-01`, `VTOP-008-02`, `VTOP-009-02` | Clear British English messages and unambiguous `[y/N]` confirmation prompt. |
| `accessibility` | Plain-text `--once --format text` output check | `VTOP-008-02` | Zero terminal control escapes in snapshot output. |
| Formal Proof (`TLA+`) | `userspace/programs/vtop/verification/tla/InteractionSafety.tla` | `VTOP-009-01`, `VTOP-009-02`, `VTOP-009-03` | `TLC` proves `NoSignalInReadOnly`, `SignalRequiresExplicitConfirm`, and `ProtectedPidNeverSignalled`. |
| Shared Vanguard Gates | `webkit_format_check`, `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check` | All Phase `005` leaves | All five CTest gates exit with code `0`. |

**Discipline Waivers (Phase 005):**
- `coverage`, `performance`, `system`: Aggregated across the full `vtop` executable in Phase `006` once `VtopApp` and `main.cpp` integrate all modules.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Accidental keypress sends `SIGKILL` to a live system process. | High | Start in read-only mode by default, require `i` then `K` then `y`, reject `PID <= 1` and self, and prove safety in `TLA+`. |
| Unescaped characters in process `cmdline` break `--once --format json` output. | Medium | Escape quotes, backslashes, and control bytes inside `escapeJsonString` and fuzz with arbitrary byte strings. |

## Exit Criteria Checklist

- [ ] `SysML` v2 models declare and trace `VTOP-008-01` through `VTOP-009-03` cleanly.
- [ ] Every source file and top-level symbol carries `@satisfies VTOP-...` annotations.
- [ ] `TLA+` (`TLC`) proves read-only safety, confirmation gating, and protected-PID invariants.
- [ ] Unit, smoke, fuzz, security, usability, and accessibility tests pass.
- [ ] Shared Vanguard gates pass with exit code `0`.
