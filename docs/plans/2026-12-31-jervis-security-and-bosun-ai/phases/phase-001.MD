# Phase 001: Unified Posture Profiles, App Manifests & Offline Build Spec

[Back to Plan Index](../PLAN.md) | Previous: None | Next: [Phase 002](./phase-002.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `001` |
| Title | Unified Posture Profiles, App Manifests & Offline Build Spec |
| Covered Regions | `R1` |
| Prerequisite Phases | None |
| Assigned Requirement Deltas | `VICTORIOS-POSTURE-001` (`-01..-03`), `VICTORIOS-POSTURE-002` (`-01..-03`) |
| Status | `PLANNED` |

## Objective

Collapse raw reliability and security knobs into unified deployment posture presets (`workstation`, `aging_homelab`, `internet_service`, `critical_infrastructure`, and `custom`). Add restricted Draft-07 `JSON` schemas (`13` keywords only), a freestanding `AppManifest.hpp` parser, an embedded `<= 500 kB` `os_spec.json` generator, and a `Z3` posture contradiction solver.

## Entry Criteria

- Branch `security` sits cleanly at baseline `472c3f0` (`origin/jervis`).
- Baseline `ctest --test-dir build --output-on-failure -j 8` passes with zero regressions.
- `models/sysml/` validation and `verification/toolchain.lock` pass under `tools/vanguard`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-POSTURE-001` | — | `R1` | The deployment posture subsystem shall map build presets and security profiles onto compile-time reliability and confinement flags. | `CMakeLists.txt`, `include/victorios/sys/SecurityPosture.hpp`, `include/victorios/sys/RedundancyConfig.hpp` | Parent trace |
| `VICTORIOS-POSTURE-001-01` | `VICTORIOS-POSTURE-001` | `R1` | The build configuration shall resolve unified posture presets and security profiles while preserving custom reliability defaults. | `CMakeLists.txt` (`modified`) | `unit`, `integration` |
| `VICTORIOS-POSTURE-001-02` | `VICTORIOS-POSTURE-001` | `R1` | The security posture header shall resolve preset floors, memory budgets in MB, and runtime security flags without heap allocation. | `include/victorios/sys/SecurityPosture.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-POSTURE-001-03` | `VICTORIOS-POSTURE-001` | `R1` | The redundancy configuration header shall derive default quorum and standby settings from the active deployment posture preset. | `include/victorios/sys/RedundancyConfig.hpp` (`modified`) | `unit`, `coverage`, `Z3`, `ESBMC` |
| `VICTORIOS-POSTURE-002` | — | `R1` | The offline specification toolchain shall validate restricted schemas, emit the embedded build reference, and reject contradictory postures. | `include/victorios/sys/AppManifest.hpp`, `tools/gen_os_spec.py`, `tools/verify_posture_z3.py` | Parent trace |
| `VICTORIOS-POSTURE-002-01` | `VICTORIOS-POSTURE-002` | `R1` | The application manifest header shall parse capability manifests constrained to the thirteen Draft-07 schema keywords. | `include/victorios/sys/AppManifest.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-POSTURE-002-02` | `VICTORIOS-POSTURE-002` | `R1` | The specification generator shall validate restricted schemas and emit an os_spec.json artefact within 500 kB stamped with Git HEAD. | `tools/gen_os_spec.py` (`new`) | `unit`, `smoke`, `integration` |
| `VICTORIOS-POSTURE-002-03` | `VICTORIOS-POSTURE-002` | `R1` | The posture solver tool shall reject contradictory memory floors, quorum bounds, and firewall listener rules via Z3. | `tools/verify_posture_z3.py` (`new`) | `unit`, `security`, `Z3` |

### Modified Requirements (`MODIFY`)

None. Existing `VICTORIOS-REDUND-001-01` stays intact under `VICTORIOS_POSTURE="custom"`.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these updates before editing source files:

- `models/sysml/requirements/posture_reqs.sysml`: Add `VICTORIOS-POSTURE-001` (`-01..-03`) and `VICTORIOS-POSTURE-002` (`-01..-03`) with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/posture_verify.sysml`: Add `@VerificationTrace` definitions binding every leaf to its single file, proofs, and tests.
- `models/sysml/architecture/system.sysml`: Add `PostureSubsystem` part inside `Microkernel` and wire its definition to a usage. Keep `ModuleDagSpec` acyclic (`sys` already covers `SecurityPosture.hpp` and `AppManifest.hpp`).
- `verification/tcb_assumptions.md`: No change. Both new headers contain pure verifiable freestanding logic outside `TCB`.

## Implementation Work Packages

Respect Clean Code limits (`<= 50` lines, `<= 5` parameters, `<= 4` nesting, `<= 12` complexity). Keep files within `<= 800` lines (`CC-009`) and leaves within `<= 10` symbols.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-001-01` | `ADD VICTORIOS-POSTURE-001-01` | `CMakeLists.txt` (`modified`) | `VICTORIOS_POSTURE`, `VICTORIOS_SECURITY_PROFILE`, `resolve_posture_profile` | Append dependencies using `set_property(TEST sysml_verify APPEND PROPERTY DEPENDS ...)`. |
| `WP-001-02` | `ADD VICTORIOS-POSTURE-001-02` | `include/victorios/sys/SecurityPosture.hpp` (`new`) | `PostureId`, `SecurityProfileId`, `PosturePolicy`, `resolvePosturePolicy`, `parseSecurityPostureConfig`, `checkHostRamFloor` | Add `@satisfies VICTORIOS-POSTURE-001-02` to every top-level symbol. |
| `WP-001-03` | `ADD VICTORIOS-POSTURE-001-03` | `include/victorios/sys/RedundancyConfig.hpp` (`modified`) | `defaultRedundancyForPosture` plus existing `VICTORIOS-REDUND-001-01` symbols | Retain existing tags; keep file `<= 800` lines (currently `668`). |
| `WP-001-04` | `ADD VICTORIOS-POSTURE-002-01` | `include/victorios/sys/AppManifest.hpp` (`new`) | `ManifestError`, `ManifestPledgeMask`, `ManifestUnveilRule`, `ManifestSocketRule`, `AppManifest`, `parseAppManifest`, `validateAppManifest` | Add `@satisfies VICTORIOS-POSTURE-002-01` to every top-level symbol. |
| `WP-001-05` | `ADD VICTORIOS-POSTURE-002-02` | `tools/gen_os_spec.py` (`new`) | `ALLOWED_SCHEMA_KEYWORDS`, `validate_restricted_schema`, `collect_os_spec`, `write_os_spec` | Author `models/schemas/{posture,redundancy,firewall,app_manifest}.schema.json` with `13` Herald keywords only. |
| `WP-001-06` | `ADD VICTORIOS-POSTURE-002-03` | `tools/verify_posture_z3.py` (`new`) | `check_ram_floor`, `check_quorum_bounds`, `check_listener_firewall`, `verify_posture_bundle` | Enforce `Z3` rejection of contradictory posture and manifest inputs. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/host/SecurityPostureTest.cpp`, `tests/host/AppManifestTest.cpp`, `tests/ci/test_posture_build.py`, `tests/ci/test_os_spec.py` | `VICTORIOS-POSTURE-001..002` | Non-zero executed tests, zero failures. |
| `smoke` | `tools/gen_os_spec.py --check-size` | `VICTORIOS-POSTURE-002-02` | `os_spec.json` emits cleanly within `<= 500 kB`. |
| `integration` | `cmake` configure across all `5` `VICTORIOS_POSTURE` presets | `VICTORIOS-POSTURE-001-01`, `002-02` | `custom` matches baseline; unknown preset fails closed. |
| `coverage` | `host_coverage_check` | `SecurityPosture.hpp`, `RedundancyConfig.hpp`, `AppManifest.hpp` | Meets `>= 90%` line, `>= 95%` function, `>= 70%` branch floors. |
| `fuzz` | `tests/fuzz/FuzzParsers.cpp` (extend with manifest/posture inputs) | `VICTORIOS-POSTURE-001-02`, `002-01` | `5000+` runs under `ASan`/`UBSan`/unsigned overflow, zero crashes. |
| `security` | `tools/verify_posture_z3.py` negative test fixtures | `VICTORIOS-POSTURE-002-03` | Rejects `RAM < TMR + replica_crc` and public listener under local firewall. |
| Formal Proof (`Z3` / `ESBMC`) | `verification/smt/posture_proof.py`, `verification/bmc/posture_bmc.cpp`, `verification/bmc/manifest_bmc.cpp` | `VICTORIOS-POSTURE-001-02..03`, `002-01`, `002-03` | `Z3` soundness `unsat`, valid model `sat`, mutant `sat`; `ESBMC` vacuity probe fails. |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, zero violations. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-posture-os-spec.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **11-Discipline Waivers:** `system`, `performance`, `resilience`, `usability`, and `accessibility` receive phase waivers. Phase `001` introduces build presets, schemas, and pure parsers without runtime UI or fault-injection changes.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| `RedundancyConfig.hpp` approaches `800`-line `CC-009` limit (`668` lines) | Medium | Keep preset mapping helper compact (`<= 40` lines) or place lookup constants inside `SecurityPosture.hpp`. |
| `set_tests_properties(sysml_verify PROPERTIES DEPENDS ...)` overwrites gate dependencies | High | Use `set_property(TEST sysml_verify APPEND PROPERTY DEPENDS ...)` exclusively. |
| `os_spec.json` exceeds `500 kB` budget as utilities grow | Medium | Emit compact minified `JSON` and assert byte size `<= 512000` in `gen_os_spec.py`. |

- **Rollback Strategy:** Revert Phase `001` commit or keep `VICTORIOS_POSTURE="custom"` to restore identical baseline flags and `ramdisk.tar` contents.

## Exit Criteria Checklist

- [ ] `models/sysml/requirements/posture_reqs.sysml`, `models/sysml/verification/posture_verify.sysml`, and `system.sysml` validated first.
- [ ] All four `models/schemas/*.schema.json` files pass the `13`-keyword Herald validator.
- [ ] Every new and modified file satisfies `@satisfies` bindings and `<= 10` symbols per leaf.
- [ ] `Z3` and `ESBMC` proofs pass with mutant and vacuity checks green (`0` new waivers).
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
