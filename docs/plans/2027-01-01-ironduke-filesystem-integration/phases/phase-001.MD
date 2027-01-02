# Phase 001: Submodule, Build & `Vanguard` Wiring

[Back to Plan Index](../PLAN.md) | Previous: None | Next: [Phase 002](./phase-002.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `001` |
| Title | Submodule, Build & `Vanguard` Wiring |
| Covered Regions | `R1` |
| Prerequisite Phases | `None` |
| Assigned Requirement Deltas | `VICTORIOS-IRONDUKE-001`, `VICTORIOS-IRONDUKE-001-01`, `VICTORIOS-IRONDUKE-001-02`, `VICTORIOS-IRONDUKE-001-03` |
| Status | `PLANNED` |

## Objective

Register the non-recursive Iron Duke Git submodule at `external/fs/ironduke`, expose its `74` freestanding `C++23` headers through a fail-closed CMake `INTERFACE` target, and configure `Vanguard` include paths without scanning upstream sources. Wire the external submodule and server boundaries into `models/sysml/architecture/system.sysml` while keeping `ModuleDagSpec` acyclic.

## Entry Criteria

- Repository baseline sits at `bada0a8` with a clean working tree outside pre-existing `tools/vanguard` state.
- All existing VictoriOS `Vanguard` gates pass before starting Model-First edits.
- Network or mirrored Git access resolves `https://github.com/JNUK-AI/Iron-Duke.git`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-IRONDUKE-001` | — | `R1` | The build and verification system shall integrate the Iron Duke submodule under `external/fs/ironduke` without breaking VictoriOS quality gates. | `models/sysml/requirements/ironduke_reqs.sysml` (new) | `sysml-verify`, `dag`, `code-standards` |
| `VICTORIOS-IRONDUKE-001-01` | `VICTORIOS-IRONDUKE-001` | `R1` | The CMake configuration shall expose `external/fs/ironduke` headers as an interface target and fail closed when `VICTORIOS_ENABLE_IRONDUKE` lacks an initialised submodule. | `CMakeLists.txt` (modified) | `unit`, `smoke` |
| `VICTORIOS-IRONDUKE-001-02` | `VICTORIOS-IRONDUKE-001` | `R1` | The Vanguard configuration shall add `external/fs/ironduke/include` to compiler include paths while isolating upstream submodule sources from VictoriOS recursive sweeps. | `vanguard.toml` (modified) | `doxygen`, `code-standards`, `ste100`, `sanitisers` |
| `VICTORIOS-IRONDUKE-001-03` | `VICTORIOS-IRONDUKE-001` | `R1` | The system architecture model shall wire the Iron Duke server and external submodule boundary into VictoriOS without introducing `DAG` cycles. | `models/sysml/architecture/system.sysml` (modified) | `dag`, `sysml-verify` |

### Modified Requirements (`MODIFY`)

None in this phase.

### Deprecated Requirements (`DEPRECATE`)

None in this phase.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before editing build files or adding the submodule:

- `models/sysml/requirements/ironduke_reqs.sysml` (new): Create package `VictoriosIronDukeRequirements` with direct `doc /* ... */` text and `@NormativeRef` tags (`standard`, `volume`, `clause`, `normType`) for `VICTORIOS-IRONDUKE-001` and leaves `-01` through `-03`.
- `models/sysml/architecture/system.sysml` (modified): Add `IronDukeServer`, `ExternalEcosystemSubmodules`, and `IronDukeSubmodule` part definitions, wire `VfsToIronDuke`, `IronDukeToBlk`, and `InitSupervisesIronDuke` connections inside `UserspaceServers`, and keep `ModuleDagSpec` strictly acyclic.
- `models/sysml/verification/traceability.sysml` (modified): Add `@VerificationTrace` entries binding `VICTORIOS-IRONDUKE-001` through `-03` to their target files and tests.
- `verification/tcb_assumptions.md`: No change in Phase 001 (`0 B` new `TCB` files).

## Implementation Work Packages

Respect Clean Code limits (`<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity), `MISRA C++:2023` rules for C++23 code, and bounded leaf fan-out (`<= 1` file and `<= 10` symbols per leaf).

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols / Elements (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-001-01` | `ADD VICTORIOS-IRONDUKE-001-01` | `.gitmodules` (modified) | Submodule entry `external/fs/ironduke` pointing to `https://github.com/JNUK-AI/Iron-Duke.git` (non-recursive checkout) | Trace via `CMakeLists.txt` submodule presence check. |
| `WP-001-02` | `ADD VICTORIOS-IRONDUKE-001-01` | `CMakeLists.txt` (modified) | `VICTORIOS_ENABLE_IRONDUKE` (default `ON`), `ironduke_headers` `INTERFACE` target, `ironduke_freestanding_headers_smoke` CTest | Checks `external/fs/ironduke/include/ironduke/disk/DiskGeometry.hpp` and compiles under `--target=x86_64-unknown-none-elf -ffreestanding -nostdinc++`. |
| `WP-001-03` | `ADD VICTORIOS-IRONDUKE-001-02` | `vanguard.toml` (modified) | `include_dirs` under `[code_standards]` and `[sanitisers]`, `-I{source_root}/external/fs/ironduke/include` in `core` `doxygen.ast_profiles` | Confirm `external/` stays outside `impl_roots`, `Doxyfile.in`, `format`, and `ste100`. |
| `WP-001-04` | `ADD VICTORIOS-IRONDUKE-001-03` | `models/sysml/architecture/system.sysml` (modified) | `IronDukeServer`, `ExternalEcosystemSubmodules`, `VfsToIronDuke`, `IronDukeToBlk`, `InitSupervisesIronDuke` | Wire every new definition to a usage inside `VictoriOsSystem`. |
| `WP-001-05` | Documentation update | `AGENTS.md`, `ARCHITECTURE.md` (modified) | Add `external/<category>/<name>/` row to Repository Layout table | Note non-recursive self-verified submodule policy. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `ctest --test-dir build --output-on-failure -R '^ironduke_freestanding_headers_smoke$'` | `VICTORIOS-IRONDUKE-001-01` | Freestanding `-ffreestanding -nostdinc++` compile succeeds with zero warnings. |
| `smoke` | Configure with `-DVICTORIOS_ENABLE_IRONDUKE=ON` on uninitialised path and with `=OFF` | `VICTORIOS-IRONDUKE-001-01` | `ON` fails closed when missing; `OFF` configures cleanly. |
| `regression` | Existing CTest suite (`webkit_format_check`, `doxygen_coverage_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check`) | Baseline OS gates | Zero failures and zero upstream `external/` files swept. |
| `dag` | `python3 tools/vanguard/vanguard.py dag .` | `VICTORIOS-IRONDUKE-001-03` | Acyclic graph verified against `ModuleDagSpec`. |
| `ste100` | `python3 tools/vanguard/vanguard.py ste100 . build` | Docs, models | Zero style, British English, or `SI` unit violations. |
| `code-standards` | `python3 tools/vanguard/vanguard.py code-standards . build` | Repository sources | Zero Clean Code or `MISRA C++:2023` violations. |
| Formal Proof (`Z3` / `TLA+` / `ESBMC`) | N/A in Phase 001 (build and `SysML` wiring only; bridge proofs land in Phase 006) | `VICTORIOS-IRONDUKE-001` | Recorded as deferred to Phase 006. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-ironduke-phase001-submodule.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

*Phase 001 discipline waivers (deferred, zero permanent `vanguard.toml` waivers):* `coverage`, `fuzz`, `integration`, `system`, `performance`, `security`, `resilience`, `usability`, and `accessibility` execute in Phases 002 through 006 once runtime and CLI targets exist.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Recursive clone pulls duplicate nested `tools/vanguard` inside `external/fs/ironduke` | Medium | Add submodule with non-recursive checkout (`git submodule add`, no `--recurse-submodules`) and document policy in `AGENTS.md`. |
| `add_subdirectory(external/fs/ironduke)` triggers colliding `vanguard_register_gates` targets | High | Expose a pure `INTERFACE` target (`ironduke_headers`) in root `CMakeLists.txt` without calling `add_subdirectory`. |
| Upstream `REQ-ID-*` files break VictoriOS `Doxygen`, `format`, or `STE100` gates | High | Keep `external/` outside `impl_roots`, `Doxyfile.in`, `format.targets`, and `ste100` roots. |

- **Rollback Strategy:** Configure with `-DVICTORIOS_ENABLE_IRONDUKE=OFF` to disable immediately, or revert the Phase 001 commit and run `git submodule deinit -f external/fs/ironduke`.

## Exit Criteria Checklist

- [ ] `SysML` v2 model deltas updated first and validated with `sysml-verify`.
- [ ] `external/fs/ironduke` submodule registered non-recursively to `https://github.com/JNUK-AI/Iron-Duke.git`.
- [ ] `VICTORIOS_ENABLE_IRONDUKE=ON` fails closed when the submodule header is absent; `=OFF` builds cleanly.
- [ ] `ironduke_freestanding_headers_smoke` passes under `--target=x86_64-unknown-none-elf -ffreestanding -nostdinc++`.
- [ ] `dag`, `ste100`, `code-standards`, `doxygen`, and `format` pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
