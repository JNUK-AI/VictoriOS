# Phase 006: Runtime Integration, `SI` Budgets, and Full Assurance

[Back to Plan Index](../PLAN.md) | Previous: [Phase 005](./phase-005.MD) | Next: None

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `006` |
| Title | Runtime Integration, `SI` Budgets, and Full Assurance |
| Covered Regions | `R6` |
| Prerequisite Phases | `001`, `005` |
| Assigned Leaf Requirements | `VTOP-010-01`, `VTOP-010-02`, `VTOP-011-01`, `VTOP-011-02` |
| Status | `COMPLETED` |

## Objective

Wire the complete `vtop` executable (`VtopApp` and `main.cpp`) over `userspace/libs/tui/`.
Enforce startup (`<= 100 ms`), `CPU` (`< 2%`), and `RSS` (`<= 16 MB`) budgets, and verify all eleven Vanguard disciplines with zero orphan traces.

## Entry Criteria

- Phase `001` (`userspace/libs/tui/`) passes all tests, proofs, and shared Vanguard gates.
- Phases `002` through `005` pass all unit, integration, fuzz, `Z3 SMT`, `ESBMC`, and `TLA+` checks.

## Regions and Assigned Requirements

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VTOP-010-01` | `VTOP-010` | `R6` | The application loop shall complete startup within `100 ms` and cap resident memory at `16 MB`. | `userspace/programs/vtop/src/VtopApp.cpp` | `system`, `performance`, `resilience` |
| `VTOP-010-02` | `VTOP-010` | `R6` | The program entry point shall wire CLI parsing, session guards, and steady-state polling below `2` percent single-core CPU. | `userspace/programs/vtop/src/main.cpp` | `smoke`, `system`, `performance`, `security` |
| `VTOP-011-01` | `VTOP-011` | `R6` | The vtop build shall link only the `TUI` library with strict C++23 warnings and zero circular module dependencies. | `userspace/programs/vtop/CMakeLists.txt` | `smoke`, `integration`, `security` |
| `VTOP-011-02` | `VTOP-011` | `R6` | The vtop verification suite shall execute host tests, fuzzing, performance checks, and formal proofs with zero orphan traces. | `userspace/programs/vtop/tests/VtopTest.cpp` | `unit`, `integration`, `system`, `coverage`, `fuzz`, `performance`, `security`, `resilience`, `usability`, `accessibility`, `Z3 SMT`, `ESBMC`, `TLA+` |

## Model-First and `SysML` v2 Deliverables

Complete the `userspace/programs/vtop/models/sysml/` suite and repository wiring:

- `userspace/programs/vtop/models/sysml/vtop_requirements.sysml`: Add `VTOP-010` and `VTOP-011` parent and leaf `requirement def` blocks with `@NormativeRef` tags.
- `userspace/programs/vtop/models/sysml/vtop_architecture.sysml`: Finalise `VtopApp` and `main` wiring and confirm the complete acyclic `ModuleDagSpec` (`vtop -> tui`, zero back-dependencies).
- `userspace/programs/vtop/models/sysml/vtop_verification.sysml`: Complete `@VerificationTrace` coverage across every file under `userspace/programs/vtop/` with zero orphan symbols.
- Repository registration: Add `tui` to `userspace/libs/CMakeLists.txt`, wire `vtop` under `userspace/programs/CMakeLists.txt`, and register `VTOP` and `TUI` in `vanguard.toml`.

## Implementation Work Packages

Each leaf targets at most one implementation file and at most ten symbols.
Respect Clean Code limits (`<= 800` lines per file, `<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity) and `MISRA C++:2023` rules.

| Work Package | Requirement ID | Target File | Planned Symbols (`<= 10`) | Key Implementation Notes |
| :--- | :--- | :--- | :--- | :--- |
| `WP-006-01` | `VTOP-010-01` | `userspace/programs/vtop/src/VtopApp.cpp` | `VtopApp`, `VtopApp::runOnce`, `VtopApp::runLoop`, `VtopApp::tickOnce`, `VtopApp::pollInput` | Drive `poll()` with exact remaining interval `ms`; avoid busy-waiting; keep startup `<= 100 ms` and `RSS <= 16 MB`. |
| `WP-006-02` | `VTOP-010-02` | `userspace/programs/vtop/src/main.cpp` | `main`, `installSignalHandlers` | Parse CLI arguments, choose `--once` or guarded `TerminalSession` loop, restore terminal unconditionally, and keep steady-state `CPU < 2%`. |
| `WP-006-03` | `VTOP-011-01` | `userspace/programs/vtop/CMakeLists.txt` | `vtop_core`, `vtop`, `vtop_tests` | Link `vtop` exclusively against `tui` and standard C++23 runtime with `-Wall -Wextra -Wpedantic -Werror`. |
| `WP-006-04` | `VTOP-011-02` | `userspace/programs/vtop/tests/VtopTest.cpp` | `StartupPerfTest`, `RssBudgetTest`, `SteadyCpuBudgetTest`, `EndToEndOnceTest`, `EndToEndInteractiveTest`, `A11yMatrixTest` | Consolidate all eleven Vanguard disciplines against synthetic VictoriOS `/proc` trees and mock signal seams. |

## Verification and Testing Matrix Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `ctest --test-dir build -R '^(tui_tests|vtop_tests)$' --output-on-failure` | All `TUI-*` and `VTOP-*` | Non-zero executed tests, zero failures. |
| `smoke` | `vtop --help`, `vtop --version`, `vtop --once --proc-root <fixture>` | `VTOP-010-02`, `VTOP-011-01`, `VTOP-011-02` | Exit code `0` and expected summary output. |
| `integration` | `vtop` linking `tui` across `--once`, read-only, and interactive mode | `VTOP-011-01`, `VTOP-011-02` | All module boundaries integrate cleanly with zero circular dependencies. |
| `system` | End-to-end synthetic host run exercising read-only -> `i` -> filter -> sort -> confirm -> `r` -> `q` | `VTOP-010-01`, `VTOP-010-02`, `VTOP-011-02` | Clean lifecycle, accurate frames, and zero stray terminal state. |
| `coverage` | Host `gcov` report across `userspace/libs/tui/` and `userspace/programs/vtop/` | `VTOP-011-02` | Aggregate line `>= 90%`, function `>= 95%`, branch `>= 70%`. |
| `fuzz` | Bounded corpus across `/proc` parsers, `VT100` key decoder, and CLI args | `VTOP-011-02` | Zero crashes, zero `ASan`/`UBSan` findings. |
| `performance` | Startup (`<= 100 ms`), acquisition (`<= 500 ms`), aggregation (`<= 5 ms`), frame (`<= 10 ms`), `CPU < 2%`, `RSS <= 16 MB` | `VTOP-010-01`, `VTOP-010-02`, `VTOP-011-02` | Every `SI` metric stays strictly inside budget. |
| `security` | `ASan`/`UBSan`, zero signal leaks from read-only mode, `PID 1`/self refusal, sanitised control bytes | `VTOP-010-02`, `VTOP-011-01`, `VTOP-011-02` | Zero sanitiser findings and zero unsafe signal dispatches. |
| `resilience` | Missing optional endpoints, vanished PIDs, `EPERM`/`ESRCH`, `SIGINT`/`SIGTERM`, tiny terminals | `VTOP-010-01`, `VTOP-011-02` | Graceful degradation and clean terminal restoration on every path. |
| `usability` | CLI diagnostics, readable overview and zoomed views, help overlay | `VTOP-011-02` | Clear British English labels, units, and key legends. |
| `accessibility` | `NO_COLOR`, `--no-colour`, `--ascii`, `--once --format text`, `[WARN]`/`[CRIT]` markers | `VTOP-011-02` | Full operational parity without colour or Unicode glyphs. |
| Formal Proofs (`Z3`, `ESBMC`, `TLA+`) | All proofs in `userspace/libs/tui/verification/` and `userspace/programs/vtop/verification/` | `VTOP-011-02` | Every soundness, mutant, vacuity, and `TLC` invariant check passes. |
| Shared Vanguard Gates | `webkit_format_check`, `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check` | All `TUI-*` and `VTOP-*` | All five CTest gates pass with exit code `0`. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-vtop.md` | Release commit | Executive summary, Mermaid diagrams, and measured `SI` benchmarks. |

**Discipline Waivers (Phase 006):**
- None. All eleven Vanguard disciplines execute and pass in Phase `006`.

## Risks and Mitigations

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Tight polling loop burns `> 2%` single-core `CPU` on VictoriOS or QEMU. | High | Sleep via `poll()` for the exact remaining tick duration and avoid waking except on key input, resize, or tick expiry. |
| Host verification environment lacks `syster`, `esbmc`, `z3`, `tlc`, `ninja`, or `doxygen`. | Medium | Install or populate `.cache/verify-tools/` per `verification/toolchain.lock` before claiming full formal gate sign-off. |
| Root `vanguard.toml` rejects `VTOP-*` or `TUI-*` IDs during `sysml_verify`. | Low | Add `VTOP` and `TUI` to `satisfies_id_regex` in `vanguard.toml` as part of Phase `006` wiring. |

## Exit Criteria Checklist

- [ ] `SysML` v2 models for both `userspace/libs/tui/` and `userspace/programs/vtop/` pass `syster` and Vanguard traceability with zero orphans.
- [ ] Every source file and top-level symbol carries `@satisfies` annotations matching the Master Requirements Traceability Registry.
- [ ] All eleven Vanguard disciplines plus `Z3 SMT`, `ESBMC`, and `TLA+` proofs pass with zero failures.
- [ ] Measured startup (`<= 100 ms`), acquisition (`<= 500 ms`), aggregation (`<= 5 ms`), frame diff (`<= 10 ms`), `CPU` (`< 2%`), and `RSS` (`<= 16 MB`) budgets pass.
- [ ] All five shared Vanguard CTest gates pass with exit code `0`.
- [ ] Release commit engineering report saved under `docs/reports/commits/`.
