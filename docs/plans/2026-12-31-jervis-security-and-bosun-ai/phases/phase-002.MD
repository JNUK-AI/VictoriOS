# Phase 002: Untracked Per-Commit Dataset Generator & `Unsloth` `QLoRA` Gate

[Back to Plan Index](../PLAN.md) | Previous: [Phase 001](./phase-001.MD) | Next: [Phase 003](./phase-003.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `002` |
| Title | Untracked Per-Commit Dataset Generator & `Unsloth` `QLoRA` Gate |
| Covered Regions | `R2` |
| Prerequisite Phases | `001` |
| Assigned Requirement Deltas | `VICTORIOS-CI-002` (`-01..-04`) |
| Status | `PLANNED` |

## Objective

Automate per-commit two-tier training dataset generation into untracked local caches (`.cache/os-dataset/` and `build/training/`) so every subsequent phase emits oracle-verified training shards. Standard offline `CTest` executes deterministic `CPU`-only Tier A extraction and oracle-filter checks. Live teacher synthesis (`Qwen4-35B-A3B`) and `Unsloth` `GPU` `QLoRA` runs (`Qwen3.5-2B` and `Qwen3.5-4B`) stay explicit opt-in targets.

## Entry Criteria

- Phase `001` exit criteria verified, including `models/schemas/*.schema.json`, `tools/gen_os_spec.py`, and `tools/verify_posture_z3.py`.
- `build/verification/sysml_verify_report.json` and `build/docs/doxygen/xml/` generated locally.
- `.gitignore` ready to exclude `.cache/os-dataset/` and `build/training/`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-CI-002` | — | `R2` | The dataset pipeline shall extract deterministic facts, synthesise oracle-filtered dialogues into untracked caches, and qualify fine-tuned models offline. | `tools/bosun_dataset/extract_tier_a.py`, `tools/bosun_dataset/synthesise_tier_b.py`, `tools/bosun_dataset/oracle_filter.py`, `tools/bosun_dataset/assemble_and_train.py` | Parent trace |
| `VICTORIOS-CI-002-01` | `VICTORIOS-CI-002` | `R2` | The Tier A extractor shall emit deterministic XCU contracts, quorum facts, and anti-Linux refusals within 2 s on CPU. | `tools/bosun_dataset/extract_tier_a.py` (`new`) | `unit`, `performance` |
| `VICTORIOS-CI-002-02` | `VICTORIOS-CI-002` | `R2` | The Tier B synthesiser shall hash source artefacts with SHA-256 and query the local Herald teacher on cache misses. | `tools/bosun_dataset/synthesise_tier_b.py` (`new`) | `unit`, `integration` |
| `VICTORIOS-CI-002-03` | `VICTORIOS-CI-002` | `R2` | The oracle filter shall reject Tier B dialogues failing schema bounds, Z3 quorum invariants, or VictoriOS shell syntax. | `tools/bosun_dataset/oracle_filter.py` (`new`) | `unit`, `security` |
| `VICTORIOS-CI-002-04` | `VICTORIOS-CI-002` | `R2` | The training assembler shall mix untracked shards, run QLoRA exports within 2.6 GB, and enforce offline qualification gates. | `tools/bosun_dataset/assemble_and_train.py` (`new`) | `unit`, `Z3`, `security` |

### Modified Requirements (`MODIFY`)

None. Existing `VICTORIOS-CI-001` (`-01..-02`) remains unchanged.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these updates before editing Python tools:

- `models/sysml/requirements/ci_verification_reqs.sysml`: Add `VICTORIOS-CI-002` (`-01..-04`) with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/ci_verification_verify.sysml`: Add `@VerificationTrace` entries binding each leaf to its single script, `Z3` manifest proof, and Python test suite.
- `models/sysml/architecture/system.sysml`: Update `VerificationHarness` documentation to reference the two-tier dataset pipeline.
- `verification/tcb_assumptions.md`: No change. Dataset and training scripts run purely on the build host outside OS `TCB`.

## Implementation Work Packages

Update `.gitignore` first to ignore `.cache/os-dataset/` and `build/training/`. Keep Python functions within `<= 50` lines and `<= 5` parameters.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-002-01` | `ADD VICTORIOS-CI-002-01` | `tools/bosun_dataset/extract_tier_a.py` (`new`) | `extract_xcu_contracts`, `extract_quorum_facts`, `build_anti_linux_refusals`, `extract_tier_a` | Extracts `89` `XCU` flags, `/etc` schemas, `(V, K, S)` rules, and `systemctl`/`apt`/`iptables` refusals from `os_spec.json`, `mdoc(7)`, handbook, and reports. |
| `WP-002-02` | `ADD VICTORIOS-CI-002-02` | `tools/bosun_dataset/synthesise_tier_b.py` (`new`) | `hash_source_artefact`, `load_cached_shard`, `query_herald_teacher`, `synthesise_tier_b` | Hashes each input with `SHA-256`; skips cached shards; grounds teacher prompts on Tier A facts. |
| `WP-002-03` | `ADD VICTORIOS-CI-002-03` | `tools/bosun_dataset/oracle_filter.py` (`new`) | `check_schema_turn`, `check_z3_turn`, `check_xcu_syntax`, `filter_dialogue_shard` | Validates `JSON` against Phase `001` `13`-keyword schemas, `Z3` invariants, and VictoriOS `/bin/sh` + `89`-utility syntax. |
| `WP-002-04` | `ADD VICTORIOS-CI-002-04` | `tools/bosun_dataset/assemble_and_train.py` (`new`) | `mix_dataset_shards`, `write_dataset_manifest`, `export_qlora_gguf`, `run_offline_qualification` | Mixes `~25%` Tier A and `~75%` Tier B; exports `Qwen3.5-2B-Q4_K_M.gguf` (`<= 1.5 GB`) and `Qwen3.5-4B-Q4_K_M.gguf` (`<= 2.6 GB`); enforces `unshare --net` qualification. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/ci/test_bosun_dataset.py` (deterministic `CPU`-only in standard `CTest`) | `VICTORIOS-CI-002-01..04` | Mocked teacher replay, cache hit/miss, anti-Linux refusal, and oracle rejection pass. |
| `integration` | `tests/ci/test_bosun_dataset.py` end-to-end shard pipeline | `VICTORIOS-CI-002-02..03` | Tier A grounds Tier B prompt; oracle rejects invalid `JSON` and bogus `systemctl` turns. |
| `performance` | Tier A extraction benchmark timer in `test_bosun_dataset.py` | `VICTORIOS-CI-002-01` | Completes within `< 2 s` on `CPU`. |
| `security` | `unshare --net` qualification replay gate in `assemble_and_train.py` | `VICTORIOS-CI-002-03..04` | `100%` schema validity and `0` Linux command hallucinations on held-out eval split. |
| Formal Proof (`Z3`) | `verification/smt/dataset_manifest_proof.py` | `VICTORIOS-CI-002-04` | Proves train/holdout split disjointness (`unsat` overlap), valid mix ratio (`sat`), and relaxed-guard mutant (`sat`). |
| `ste100` / `code-standards` | `python3 tools/vanguard/vanguard.py {ste100,code-standards} . build` | All new Python tools | Zero violations; register `tools/bosun_dataset` in `vanguard.toml` `python_roots`. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-bosun-dataset-pipeline.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **Offline CI Separation:** Standard `ctest` executes deterministic `CPU`-only Tier A extraction, mocked Tier B cache tests, and oracle-filter checks. Live `Qwen4-35B-A3B` synthesis and `Unsloth` `GPU` `QLoRA` training execute exclusively as opt-in release commands.
- **11-Discipline Waivers:** `smoke`, `system`, `coverage` (`gcov` applies to `include/victorios/`), `fuzz`, `resilience`, `usability`, and `accessibility` receive waivers because Phase `002` adds host Python dataset tooling only.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Large `.jsonl` or `.gguf` files accidentally committed to Git | High | Add `.cache/os-dataset/` and `build/training/` to `.gitignore` before running any generator. |
| Teacher synthesis generates subtle Linux CLI hallucinations | High | Run `oracle_filter.py` against exact `os_spec.json` utility sets and `Z3` invariants before caching. |
| `GPU`-less CI containers hang waiting for `Herald` teacher endpoint | High | Gate live teacher synthesis and `Unsloth` training behind explicit opt-in CLI flags; default `CTest` runs mocked fixtures only. |

- **Rollback Strategy:** Revert Phase `002` scripts and remove untracked `.cache/os-dataset/` and `build/training/` directories.

## Exit Criteria Checklist

- [ ] `.gitignore` excludes `.cache/os-dataset/` and `build/training/`.
- [ ] `models/sysml/requirements/ci_verification_reqs.sysml` and `ci_verification_verify.sysml` validated first.
- [ ] `extract_tier_a.py` completes in `< 2 s` on `CPU` with deterministic output hashes.
- [ ] `assemble_and_train.py` enforces `Qwen3.5-2B` (`<= 1.5 GB`) and `Qwen3.5-4B` (`<= 2.6 GB`) ceilings.
- [ ] `verification/smt/dataset_manifest_proof.py` passes soundness, satisfiability, and mutant checks.
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
