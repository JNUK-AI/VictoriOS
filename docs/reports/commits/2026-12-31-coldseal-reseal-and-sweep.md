# Engineering Report: Coldseal Reseal And Sweep

- **Date:** `2026-12-31`
- **Scope:** `25` non-report file(s), `+1248` / `-217` lines (`Delta = +1031` LOC)

## 1. Executive Summary

This change adds two-phase idle `ColdSeal` page re-sealing (`VICTORIOS-EDAC-003-08`), fixes four review bugs, adds a three-profile reliability benchmark sweep, and publishes Handbook `v1.4.0`.
It also fixes kernel-writer unsealing, `fork()` Copy-on-Write (`CoW`) isolation, and symmetric multiprocessing (`SMP`) stale translation lookaside buffer (`TLB`) recovery.
All `11/11` targeted `CTest` gates, `16/16` bounded model checking (`BMC`) seeds, and `34/34` benchmarks across six sweep runs passed.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["kernel (6 files, +383/-107)"]
    Commit --> S0
    S1["tools (2 files, +300/-19)"]
    Commit --> S1
    S2["include (4 files, +145/-38)"]
    Commit --> S2
    S3["tests (1 files, +167/-0)"]
    Commit --> S3
    S4["docs (6 files, +114/-50)"]
    Commit --> S4
    S5["(root) (2 files, +86/-1)"]
    Commit --> S5
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
    S4 --> Gate
    S5 --> Gate
```

```mermaid
sequenceDiagram
    autonumber
    participant Dev as Developer or Agent
    participant Git as Git Hook or CI
    participant Gate as Vanguard Verification
    Dev->>Git: Stage changes and commit message
    Git->>Gate: Classify diff and validate report
    Gate-->>Git: PASS, EXEMPT, or FAIL verdict
    Git-->>Dev: Accept or block commit
```

## 3. Mathematical and Scientific Formulation

The two-phase idle `ColdSeal` state machine clears hardware dirty state before it write-protects and re-encodes an unsealed writable page.
Let `d` represent the leaf `Dirty` bit and `s` represent consecutive clean observations (`s` in `{0, 1}`).
The transition returns `ClearDirtyAndFlush` with `s' = 1` when `d = 1` or `s = 0`, and `ProtectFlushAndEncode` with `s' = 0` otherwise.
Each drain iteration processes at most `16` slots under strict `L2 -> L3` lock ordering with lock-free global `TLB` shootdowns.
On `fork()`, `edacPrepareAddressSpaceForForkLocked()` unseals parent writable sealed pages and `cloneLowerHalfCow()` strips `kFlagEdacSealed` from child page-table entries (`PTE`s).
Benchmark medians use `n = 3` sequential runs under `QEMU 10.0.13` Tiny Code Generator (`TCG`) emulation on commit `c5def70+`.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 1248 - 217 = 1031
$$

$$
\mu_L = 58.60\ \text{LOC/file}, \qquad \sigma_L = 80.53\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for coldseal-reseal-and-sweep](figures/2026-12-31-coldseal-reseal-and-sweep-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["kernel", "tools", "include", "tests", "docs", "(root)"]
    y-axis "Changed Lines" 0 --> 490
    bar [490, 319, 183, 167, 164, 87]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `kernel` | 6 | +383 | -107 | 490 |
| `tools` | 2 | +300 | -19 | 319 |
| `include` | 4 | +145 | -38 | 183 |
| `tests` | 1 | +167 | -0 | 167 |
| `docs` | 6 | +114 | -50 | 164 |
| `(root)` | 2 | +86 | -1 | 87 |
| `models` | 2 | +29 | -0 | 29 |
| `verification` | 2 | +24 | -2 | 26 |

## 5. Verification Evidence

- `host_unit_tests`: `500/500` tests passed across `95` suites (`0.19 s`).
- `qemu_uefi_boot_test`, `qemu_smp4_boot_test`, `qemu_xcu_utilities_test`, `qemu_fault_injection_test`, `qemu_i210_net_test`, and `qemu_platform_drivers_test`: passed (`96.47 s` combined).
- `doxygen_coverage_check`: passed (`2,596` HTML files, `1,751` XML files, `18,311` declarations `100%` documented).
- `host_coverage_check`: passed (`93.2%` lines, `96.8%` functions, `78.1%` branches).
- `host_sanitisers_and_fuzz_check`: passed (`78/78` files, `280.55 s`).
- `test_matrix_check`: passed (`12` gates, `11/11` categories, `0` waivers, `110.28 s`).
- `edac_tracker_bmc.cpp` (`ASan`, `UBSan`, unsigned-integer overflow): passed `16/16` seeds.
- `vanguard.py` gates: `dag` passed, `ste100` passed (`794` files, `49,594` sentences), and `code-standards` passed (`68` Python, `391` C++23, `0` findings).
- `bench_reliability_sweep` (`--smp-list 1,4 --runs 3 --skip-selftests`): `34/34` passed on all six runs (`QEMU 10.0.13 TCG`, `Intel i7-4790K`).
  - `-smp 1` suite wall: `performance` `1,236.4 ms`, `aging_ram` `2,266.0 ms` (`1.83x`), `extreme_assurance` `2,768.8 ms` (`2.24x`).
  - `-smp 4` suite wall: `performance` `1,166.5 ms`, `aging_ram` `2,601.3 ms` (`2.23x`), `extreme_assurance` `2,790.7 ms` (`2.39x`).
- `make -C docs/handbook pdf`: generated `docs/handbook/victorios-handbook.pdf` (`26` pages, `700,319` bytes).
- Container `pre-commit` hooks: `format` (`686` files), `ste100`, `code-standards`, and `dag` passed.

## 6. Risks, Limitations, and Trade-Offs

- All QEMU benchmark timings ran under `accel=tcg` and do not predict bare-metal `CLFLUSH` or cache-coherency latencies.
- Parallel 4-process synchronous voting contention still produces `6.36x` to `11.33x` latency overhead on `-smp 4`.
- Host `sysml-verify` remains gated by the host `clang 19.1.7` hash mismatch against pinned `clang 22` in `verification/toolchain.lock`.
- `kernel/KernelMm.cpp` sits at `800/800` lines and requires refactoring before further additions.
- Reverting this single commit restores the rebased `c5def70` baseline cleanly without database or disk-format migration.
