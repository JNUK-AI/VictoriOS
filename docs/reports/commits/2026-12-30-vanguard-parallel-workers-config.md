# Engineering Report: Vanguard Parallel Workers Config

- **Date:** `2026-12-30`
- **Scope:** `3` non-report file(s), `+11` / `-3` lines (`Delta = +8` LOC)

## 1. Executive Summary

This change advances `tools/vanguard` to `dbea860`, enabling bounded parallel worker pools and verified test-matrix reuse. It fixes the `DEPENDS` property overwrite on `sysml_verify` inside `CMakeLists.txt` and sets `PROCESSORS 4` on heavy gates. It configures higher worker counts in `vanguard.toml` for the `44`-core build host (`workers = 8` for proofs and `12` for Doxygen, coverage, and sanitisers). Full `36/36` CTest verification (`-j 8`) passed and cut wall time from `2,586.91 s` to `585.80 s` (`4.42×` speedup).

## 2. Architectural and Behavioural Analysis

Previously, `set_tests_properties(sysml_verify ... DEPENDS host_coverage_check)` overwrote dependencies appended by `VanguardGates.cmake`. Changing that line to `set_property(TEST sysml_verify APPEND PROPERTY DEPENDS host_coverage_check)` preserves all three edges (`doxygen_coverage_check`, `test_matrix_check`, and `host_coverage_check`). Under parallel CTest, `test_matrix_check` now runs once and `sysml_verify` reuses its provenance-verified report via `--reuse-verified-matrix`.

```mermaid
flowchart LR
    Cov["host_coverage_check (23.17 s)"] --> Mat["test_matrix_check (65.78 s)"]
    Dox["doxygen_coverage_check (236.61 s)"] --> Ste["ste100_style_check (6.18 s)"]
    Dox --> Sys["sysml_verify (324.03 s)"]
    Mat --> Sys
    Cov --> Sys
```

```mermaid
sequenceDiagram
    autonumber
    participant CTest as CTest (-j 8)
    participant Mat as test_matrix_check
    participant Disk as build/verification
    participant Sys as sysml_verify
    CTest->>Mat: Run 12 matrix gates in parallel
    Mat->>Disk: Write test_matrix_report.json and run_manifest.json
    CTest->>Sys: Start with --reuse-verified-matrix
    Sys->>Disk: Verify digest, revision, and run_id
    Sys-->>CTest: Reuse report without re-running QEMU
```

## 3. Mathematical and Scientific Formulation

The observed end-to-end speedup across the full `36`-test CTest suite is:

$$
S = \frac{T_{\text{seq}}}{T_{\text{par}}} = \frac{2586.91\ \text{s}}{585.80\ \text{s}} \approx 4.42
$$

Each heavy gate bounds active workers below host concurrency (`44` logical CPUs):

$$
W_{\text{proofs}} = 8, \qquad W_{\text{doxygen}} = W_{\text{cov}} = W_{\text{san}} = 12
$$

Diff-scale statistics across the `3` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 11 - 3 = 8, \qquad \mu_L = 4.67\ \text{LOC/file}, \qquad \sigma_L = 2.49\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for vanguard-parallel-workers-config](figures/2026-12-30-vanguard-parallel-workers-config-diff-profile.svg)

```mermaid
xychart-beta
    title "Heavy Gate Wall Time Before vs After Parallelisation (s)"
    x-axis ["cov", "matrix", "dox", "san", "sysml", "total"]
    y-axis "Wall Time (s)" 0 --> 2600
    bar [178.84, 219.51, 253.21, 758.16, 1060.44, 2586.91]
    line [23.17, 65.78, 236.61, 255.28, 324.03, 585.80]
```

| Gate | Sequential (s) | Parallel `-j 8` (s) | Speedup |
| :--- | ---: | ---: | ---: |
| `host_coverage_check` | 178.84 | 23.17 | `7.72×` |
| `test_matrix_check` | 219.51 | 65.78 | `3.34×` |
| `doxygen_coverage_check` | 253.21 | 236.61 | `1.07×` |
| `host_sanitisers_and_fuzz_check` | 758.16 | 255.28 | `2.97×` |
| `sysml_verify` | 1,060.44 | 324.03 | `3.27×` |
| **Total CTest (36/36)** | **2,586.91** | **585.80** | **`4.42×`** |

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `(root)` | 2 | +10 | -2 | 12 |
| `tools` | 1 | +1 | -1 | 2 |

## 5. Verification Evidence

- Reconfigure (`cmake -B build -G Ninja ...`) exited `0` in `3.1 s` and emitted `--reuse-verified-matrix` plus all three `DEPENDS` edges in `build/CTestTestfile.cmake`.
- Full parallel CTest (`ctest --test-dir build -j 8 --output-on-failure`) exited `0` with `36/36` tests passed in `585.80 s`.
- Provenance reuse confirmed: `test_matrix_report.json`, `run_manifest.json`, and `sysml_verify_report.json` share identical `run_id` `67a8a5abacd04fffbb33563d4c1e12be`.

## 6. Risks, Limitations, and Trade-Offs

- Higher `workers` values (`8` and `12`) increase peak RAM during concurrent `ESBMC`, `Clang`, and sanitiser runs. The `44`-core host holds `31 GiB` RAM, so smaller machines can lower `workers` or set `0` for `min(4, cpu_count)`.
- `RESOURCE_LOCK qemu` keeps QEMU suites sequential to avoid image-lock contention on `compliance-esp.img`.
- Reverting this commit restores the prior submodule pin, sequential defaults, and original `CMakeLists.txt` property line cleanly.
