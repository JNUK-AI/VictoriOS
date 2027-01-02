# Phase 006: Formal Proofs, `QEMU`/`OVMF` Suites & Regression Gates

[Back to Plan Index](../PLAN.md) | Previous: [Phase 004](./phase-004.MD) | Next: None

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `006` |
| Title | Formal Proofs, `QEMU`/`OVMF` Suites & Regression Gates |
| Covered Regions | `R6` |
| Prerequisite Phases | `004`, `005` |
| Assigned Requirement Deltas | `VICTORIOS-IRONDUKE-006`, `VICTORIOS-IRONDUKE-006-01`, `VICTORIOS-IRONDUKE-006-02`, `VICTORIOS-IRONDUKE-006-03`, `VICTORIOS-IRONDUKE-006-04` |
| Status | `PLANNED` |

## Objective

Close full formal and runtime assurance for VictoriOS's Iron Duke integration layer. Add `Z3` `SMT`, `TLA+`/`TLC`, and vacuity-checked `ESBMC` proofs for the bridge and `IPC` lock protocol, achieve `gcov` floors and `>= 5000` `libFuzzer` runs on `IronDukeBridgeOps.hpp`, and add `QEMU`/`OVMF` tests for secondary `/mnt/ironduke` mounts (`-smp 1` and `-smp 4`) plus opt-in `UEFI` `GPT` rootfs handoff, fallback, and tampered-volume fail-closed halts. Pass all `13` VictoriOS quality gates with zero new waivers.

## Entry Criteria

- Phase 004 and Phase 005 exit criteria verified and green.
- `irondukectl-host`, `/bin/irondukectl`, `ironduke.elf`, and `BOOTX64.EFI` all build cleanly.
- No stale `qemu-system-x86_64` processes hold `build/posix_compliance/compliance-esp.img`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-IRONDUKE-006` | — | `R6` | The verification suites shall prove Iron Duke bridge safety formally and validate secondary mounts and `UEFI` rootfs boot inside `QEMU`. | `models/sysml/requirements/ironduke_reqs.sysml` (modified) | `sysml-verify`, `test-matrix` |
| `VICTORIOS-IRONDUKE-006-01` | `VICTORIOS-IRONDUKE-006` | `R6` | The formal verification suite shall prove bridge arithmetic, lock-rank ordering, and vacuity-checked memory safety via `Z3`, `TLA+`, and `ESBMC`. | `verification/smt/ironduke_bridge_proof.py` (new) | `smt`, `tla`, `bmc` |
| `VICTORIOS-IRONDUKE-006-02` | `VICTORIOS-IRONDUKE-006` | `R6` | The fuzz target shall exercise Iron Duke bridge codecs under `ASan`, `UBSan`, and `unsigned-integer-overflow` across at least `5000` `libFuzzer` runs. | `tests/fuzz/FuzzIronDukeBridge.cpp` (new) | `fuzz`, `sanitisers`, `coverage` |
| `VICTORIOS-IRONDUKE-006-03` | `VICTORIOS-IRONDUKE-006` | `R6` | The `QEMU` Iron Duke suite shall verify secondary `/mnt/ironduke` mounts alongside `ext2` under single-core and four-core `SMP` boots within `180 s`. | `tests/qemu/test_qemu_ironduke.py` (new) | `integration`, `system`, `resilience` |
| `VICTORIOS-IRONDUKE-006-04` | `VICTORIOS-IRONDUKE-006` | `R6` | The `QEMU` boot test shall validate opt-in `UEFI` `GPT` rootfs handoff, Boot Environment fallback, and tampered-volume halts within `180 s`. | `tests/qemu/test_qemu_ironduke_boot.py` (new) | `smoke`, `security`, `resilience` |

### Modified Requirements (`MODIFY`)

None in this phase.

### Deprecated Requirements (`DEPRECATE`)

None in this phase.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before creating proofs and test suites:

- `models/sysml/requirements/ironduke_reqs.sysml` (modified): Add `VICTORIOS-IRONDUKE-006` and leaves `-01` through `-04` with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/traceability.sysml` (modified): Bind all `30` plan requirement deltas (`VICTORIOS-IRONDUKE-001`..`006` and `VICTORIOS-SRV-BLK-001`) to their verified proof files, unit tests, fuzz targets, and `QEMU` tests.
- `verification/tcb_assumptions.md`: Verify `strict_tcb_paths` holds across all entries added in Phases 003 and 004.

## Implementation Work Packages

Respect Clean Code limits (`<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity), `MISRA C++:2023` rules, and bounded leaf fan-out (`<= 1` file and `<= 10` symbols per leaf).

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols / Elements (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-006-01` | `ADD VICTORIOS-IRONDUKE-006-01` | `verification/smt/ironduke_bridge_proof.py`, `verification/tla/IronDukeIpcProtocol.{tla,cfg}`, `verification/bmc/ironduke_bridge_bmc.cpp` (new) | `Z3` soundness (`unsat`), valid (`sat`), and mutant (`sat`); `TLC` lock-rank and disconnect model; `ESBMC` harness with `--unwind` and `VICTORIOS_BMC_VACUITY_PROBE` | Zero new `bmc_mutator_waivers` in `vanguard.toml`. |
| `WP-006-02` | `ADD VICTORIOS-IRONDUKE-006-02` | `tests/host/IronDukeBridgeTest.cpp`, `tests/fuzz/FuzzIronDukeBridge.cpp` (new) | `IronDukeBridgeTest` (`gcov >= 90%` lines, `>= 95%` functions, `>= 70%` branches); `LLVMFuzzerTestOneInput` stateful differential fuzz (`>= 5000` runs) | Register both in `vanguard.toml` `[sanitisers]` and `CMakeLists.txt`. |
| `WP-006-03` | `ADD VICTORIOS-IRONDUKE-006-03` | `tools/run_qemu.py` (modified), `tests/qemu/test_qemu_ironduke.py` (new) | `--ironduke-img`, `--ironduke-rootfs`, `test_secondary_mount_smp1`, `test_secondary_mount_smp4`, `test_live_irondukectl_snapshot_scrub` | Provisions Iron Duke disk via `irondukectl-host`; runs under `RESOURCE_LOCK qemu_esp_lock` (`<= 180 s`). |
| `WP-006-04` | `ADD VICTORIOS-IRONDUKE-006-04` | `tests/qemu/test_qemu_ironduke_boot.py` (new) | `test_opt_in_uefi_rootfs_handoff`, `test_boot_env_trial_to_active_fallback`, `test_all_corrupt_halts_fail_closed`, `test_absent_cfg_preserves_esp_boot` | Runs under `RESOURCE_LOCK qemu_esp_lock` (`<= 180 s`). |
| `WP-006-05` | Gate registration & closure | `CMakeLists.txt`, `vanguard.toml` (modified) | CTest entries `qemu_ironduke_mount_test` and `qemu_ironduke_uefi_boot_test` (`RESOURCE_LOCK qemu_esp_lock`, `LABELS`), `[testing.gates]` entries | Leave `tools/bench_core_os.py` and Core OS benchmarks untouched. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `ctest --test-dir build --output-on-failure -V -j 8` | All phase leaves | Non-zero executed tests, zero failures. |
| `smoke` | `qemu_uefi_boot_test`, `qemu_ironduke_uefi_boot_test` | `VICTORIOS-IRONDUKE-006-04` | Opt-in rootfs handoff and default `ESP` boot both pass within `180 s`. |
| `integration` | `qemu_smp4_boot_test`, `qemu_ironduke_mount_test` (`-smp 4`) | `VICTORIOS-IRONDUKE-006-03` | Concurrent `/mnt/ironduke` and `ext2` I/O pass under `-smp 4`. |
| `system` | `qemu_xcu_utilities_test`, `/bin/irondukectl` live commands in `QEMU` | `VICTORIOS-IRONDUKE-006-03` | All `89` `XCU` utilities plus live snapshot/scrub succeed. |
| `coverage` | `host_coverage_check` (`gcov`) | `VICTORIOS-IRONDUKE-006-02` | `>= 90%` lines, `>= 95%` functions, `>= 70%` branches (`>= 80%` / `>= 60%` per file). |
| `fuzz` | `host_sanitisers_and_fuzz_check` (`FuzzIronDukeBridge.cpp`) | `VICTORIOS-IRONDUKE-006-02` | `>= 5000` runs under `ASan`/`UBSan`/`unsigned-integer-overflow`, zero crashes. |
| `performance` | `performance_host_budget` (existing untouched benchmark suite) | Baseline OS budget | Passes existing wall-time and RSS budgets (`<= 5.0 s`, `<= 256 MB`). |
| `security` | `security_static_scan`, tampered-volume halt test, unauthenticated frame tests | `VICTORIOS-IRONDUKE-006-04` | Zero static findings; full corruption halts fail-closed. |
| `resilience` | `resilience_fault_paths`, `Trial` → `Active` fallback, disconnect recovery | `VICTORIOS-IRONDUKE-006-03`, `-04` | Every fault path rolls back or halts fail-closed cleanly. |
| `usability` | `usability_qemu_cli`, `irondukectl-host --help` | `VICTORIOS-IRONDUKE-005-01` | Zero regressions in CLI ergonomics. |
| `accessibility` | `accessibility_qemu_cli`, `accessibility_svg_diagrams`, `irondukectl --no-colour` | `VICTORIOS-IRONDUKE-005-03` | Zero accessibility regressions. |
| Formal Proof (`Z3` / `TLA+` / `ESBMC`) | `ironduke_bridge_proof.py`, `IronDukeIpcProtocol.tla`, `ironduke_bridge_bmc.cpp` | `VICTORIOS-IRONDUKE-006-01` | `unsat`/`sat`/mutant `sat`, `TLC` clean, `ESBMC` vacuity probe fails as expected. |
| `sysml-verify` & `test-matrix` | `python3 tools/vanguard/vanguard.py {dag,ste100,code-standards,test-matrix,sysml-verify} . build` | All `30` deltas | All `13` VictoriOS gates green; zero new waivers. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-ironduke-phase006-verification.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Concurrent `QEMU` tests collide on `compliance-esp.img` | High | Attach `RESOURCE_LOCK qemu_esp_lock` to both new `QEMU` CTest targets and verify no stale `qemu-system-x86_64` processes exist. |
| `ESBMC` state explosion on handle table loops | Medium | Keep `kMaxIronDukeHandles` statically bounded in harnesses and verify `--unwind <K>` without `no-unwinding-assertions`. |
| Upstream `external/fs/ironduke` proofs confused with VictoriOS `sysml_verify` | Low | Document boundary explicitly: VictoriOS pins an upstream-verified commit and runs VictoriOS bridge proofs locally. |

- **Rollback Strategy:** Revert Phase 006 test-gate registrations if a flaky `QEMU` target blocks CI while fixing the root cause; never add permanent waivers to `vanguard.toml`.

## Exit Criteria Checklist

- [ ] `Z3`, `TLA+`/`TLC`, and vacuity-checked `ESBMC` bridge proofs pass with zero new `bmc_mutator_waivers`.
- [ ] `IronDukeBridgeTest.cpp` meets `gcov` thresholds and `FuzzIronDukeBridge.cpp` completes `>= 5000` clean runs.
- [ ] `qemu_ironduke_mount_test` (`-smp 1` and `-smp 4`) and `qemu_ironduke_uefi_boot_test` pass within `<= 180 s` each.
- [ ] All `13` VictoriOS quality gates (`ctest --test-dir build --output-on-failure -V -j 8` and `vanguard.py`) pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
