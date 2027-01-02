# Phase 005: `irondukectl` Host Toolchain & `/bin/irondukectl`

[Back to Plan Index](../PLAN.md) | Previous: [Phase 003](./phase-003.MD) | Next: [Phase 006](./phase-006.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `005` |
| Title | `irondukectl` Host Toolchain & `/bin/irondukectl` |
| Covered Regions | `R5` |
| Prerequisite Phases | `003` |
| Assigned Requirement Deltas | `VICTORIOS-IRONDUKE-005`, `VICTORIOS-IRONDUKE-005-01`, `VICTORIOS-IRONDUKE-005-02`, `VICTORIOS-IRONDUKE-005-03` |
| Status | `PLANNED` |

## Objective

Build host `irondukectl-host` directly from unmodified upstream `external/fs/ironduke/src/irondukectl/main.cpp` for offline volume creation and `QEMU` disk-image provisioning. Add the Ring-3 VictoriOS `/bin/irondukectl` program under `userspace/programs/irondukectl/` supporting both live `/dev/ironduke` commands and offline image-file operations, packaged into `ramdisk.tar` with a FreeBSD `mdoc(7)` manual page, structured exit codes `0..4`, accessible `NO_COLOR`/`--no-colour`/`--json` output, and immediate `pledge`/`unveil` sandboxing.

## Entry Criteria

- Phase 003 exit criteria verified and green (`/dev/ironduke` and `VfsOp::IronDukeCtl` contract active).
- `external/fs/ironduke/src/irondukectl/main.cpp` exists and builds cleanly on the host.
- `userspace/programs/` conventions verified against `tools/victorios_verify_hooks.py`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-IRONDUKE-005` | — | `R5` | The Iron Duke operator toolchain shall provide host image formatting and a Ring-3 `/bin/irondukectl` utility with accessible diagnostics. | `userspace/programs/irondukectl/models/sysml/irondukectl_reqs.sysml` (new) | `sysml-verify`, `usability`, `accessibility` |
| `VICTORIOS-IRONDUKE-005-01` | `VICTORIOS-IRONDUKE-005` | `R5` | The build system shall compile host `irondukectl-host` from `external/fs/ironduke` sources for offline volume creation and `QEMU` image provisioning. | `CMakeLists.txt` (modified) | `unit`, `usability`, `accessibility` |
| `VICTORIOS-IRONDUKE-005-02` | `VICTORIOS-IRONDUKE-005` | `R5` | The VictoriOS `irondukectl` client shall marshal live `/dev/ironduke` commands and offline image operations while preserving exit codes zero through four. | `userspace/programs/irondukectl/src/IronDukeCtlClient.cpp` (new) | `unit`, `integration`, `sanitisers` |
| `VICTORIOS-IRONDUKE-005-03` | `VICTORIOS-IRONDUKE-005` | `R5` | The VictoriOS `irondukectl` entrypoint shall honour `NO_COLOR`, `--no-colour`, and `--json` flags while applying immediate pledge-unveil sandboxing. | `userspace/programs/irondukectl/src/Main.cpp` (new) | `unit`, `security`, `accessibility` |

### Modified Requirements (`MODIFY`)

None in this phase.

### Deprecated Requirements (`DEPRECATE`)

None in this phase.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these local model updates before writing program sources:

- `userspace/programs/irondukectl/models/sysml/irondukectl_reqs.sysml` (new): Declare `VICTORIOS-IRONDUKE-005` and leaves `-01` through `-03` with direct `doc /* ... */` text, `@NormativeRef`, and local `@VerificationTrace` bijection required by `tools/victorios_verify_hooks.py`.
- `userspace/programs/irondukectl/verification/smt/irondukectl_proof.py` (new): Local `Z3` proof covering exit-code classification (`0..4`) and `pledge`/`unveil` mode selection (`unsat`, valid `sat`, mutant `sat`).
- `userspace/programs/irondukectl/{AGENTS.md,ARCHITECTURE.md,README.md}` (new): Component documentation matching `userspace/programs/vsh/` and `vtop/`.
- `models/sysml/architecture/system.sysml` (modified): Register `irondukectl` under `ExternalUserspacePrograms`.
- `verification/tcb_assumptions.md`: No change (userspace CLI program stays outside `TCB`).

## Implementation Work Packages

Respect Clean Code limits (`<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity), `MISRA C++:2023` rules, and bounded leaf fan-out (`<= 1` file and `<= 10` symbols per leaf).

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-005-01` | `ADD VICTORIOS-IRONDUKE-005-01` | `CMakeLists.txt` (modified) | `irondukectl-host` executable target built from `external/fs/ironduke/src/irondukectl/main.cpp` | Do not modify upstream `main.cpp`; add `--help` and `--version` host smoke CTest. |
| `WP-005-02` | `ADD VICTORIOS-IRONDUKE-005-02` | `userspace/programs/irondukectl/include/irondukectl/IronDukeCtlClient.hpp`, `src/IronDukeCtlClient.cpp` (new) | `CtlTransportMode`, `executeLiveCommand`, `executeOfflineCommand`, `classifyExitCode`, `routeCommand` | Supports live `/dev/ironduke` commands (`subvol`, `snapshot`, `rollback`, `scrub`, `workspace`, `provenance`, `vector`, `bootenv`) and offline image commands (`mkfs`, `conformance`). |
| `WP-005-03` | `ADD VICTORIOS-IRONDUKE-005-03` | `userspace/programs/irondukectl/src/Main.cpp` (new) | `applyCtlSandbox`, `main` | Parses arguments, honours `NO_COLOR`/`--no-colour`/`--json` via `AccessibleDiagnostics`, applies `pledge`/`unveil` immediately (live: `/dev/ironduke` + `stdio`; offline: single image path). |
| `WP-005-04` | Packaging, docs, tests | `userspace/programs/irondukectl/CMakeLists.txt`, `tests/IronDukeCtlTest.cpp`, `userspace/programs/CMakeLists.txt`, `tools/make_ramdisk.py`, `docs/man/man1/irondukectl.1`, `vanguard.toml` | `irondukectl_tests`, `irondukectl_asan_tests`, AST profile, `ramdisk.tar` entry `/bin/irondukectl`, `mdoc(7)` manual page | Keep `docs/man/man1/irondukectl.1` complete with standard `mdoc(7)` sections. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `irondukectl_tests` + `irondukectl-host --help` / `--version` / `--no-colour --json` | `VICTORIOS-IRONDUKE-005-01`, `-02`, `-03` | Exit codes `0..4`, JSON schema, and sandbox mode selection verified. |
| `sanitisers` | `irondukectl_asan_tests` under `ASan`/`UBSan`/`unsigned-integer-overflow` | `VICTORIOS-IRONDUKE-005-02`, `-03` | Zero sanitiser findings. |
| `security` | Verify live mode restricts `unveil` strictly to `/dev/ironduke` and offline mode to the single target path | `VICTORIOS-IRONDUKE-005-03` | Confinement invoked before opening device or image. |
| `usability` | Verify `--help`, `--version`, and structured diagnostics for all exit codes `0..4` | `VICTORIOS-IRONDUKE-005-01`, `-02` | Clear active guidance for every error class. |
| `accessibility` | Verify `NO_COLOR=1`, `--no-colour`, and `--json` omit ANSI escape sequences | `VICTORIOS-IRONDUKE-005-03` | Zero ANSI escape bytes in monochrome or JSON output. |
| Formal Proof (`Z3`) | `userspace/programs/irondukectl/verification/smt/irondukectl_proof.py` | `VICTORIOS-IRONDUKE-005-02`, `-03` | Soundness `unsat`, valid model `sat`, relaxed-guard mutant `sat`. |
| `ste100` / `code-standards` / `sysml-verify` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,sysml-verify} . build` | All program files and docs | Zero violations; local `@VerificationTrace` bijection passes. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-ironduke-phase005-irondukectl.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

*Phase 005 discipline waivers (deferred, zero permanent `vanguard.toml` waivers):* `fuzz`, `coverage`, `system` `QEMU` live invocation, and `performance` execute in Phase 006.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Upstream `main.cpp` includes host headers incompatible with VictoriOS freestanding `libc` | Medium | Compile unmodified upstream `main.cpp` solely for `irondukectl-host`; keep VictoriOS `Main.cpp` and `IronDukeCtlClient.cpp` separate and clean. |
| `ramdisk.tar` exceeds boot memory budget after adding `/bin/irondukectl` | Medium | Compile with `-O2 -flto` and strip unused symbols; verify `ramdisk.tar` size in `qemu_uefi_boot_test`. |
| Missing `unveil` restriction allows offline mode to touch unrelated paths | High | Apply `pledge`/`unveil` immediately after argument parsing before opening files or `/dev/ironduke`. |

- **Rollback Strategy:** Remove `irondukectl` from `userspace/programs/CMakeLists.txt` and `tools/make_ramdisk.py`, or revert Phase 005 commits.

## Exit Criteria Checklist

- [ ] Local `models/sysml/`, `verification/smt/`, docs, `CMakeLists.txt`, and `@VerificationTrace` bijection pass `victorios_verify_hooks.py`.
- [ ] `irondukectl-host` builds from unmodified `external/fs/ironduke/src/irondukectl/main.cpp` and creates valid volumes.
- [ ] `/bin/irondukectl` is packaged in `ramdisk.tar` with `docs/man/man1/irondukectl.1`.
- [ ] `NO_COLOR`, `--no-colour`, `--json`, exit codes `0..4`, and immediate `pledge`/`unveil` confinement pass `irondukectl_tests` and `irondukectl_asan_tests`.
- [ ] `format`, `ste100`, `code-standards`, and `sysml-verify` pass with exit code `0`.
