# Engineering Report: Verification Pipeline Speedup

- **Date:** `2027-01-01`
- **Scope:** `21` non-report file(s), `+391` / `-195` lines (`Delta = +196` LOC)

## 1. Executive Summary

This commit accelerates the VictoriOS verification pipeline across static checks, `QEMU` integration suites, container runs, and bounded model checking (`BMC`).
It updates the `tools/vanguard` submodule to `421a054` for Abstract Syntax Tree (`AST`) caching, persistent `libclang` workers, and parallel gates.
`vanguard.toml` enables `16` worker slots for formatting, coverage, sanitisers, unit tests, integration tests, and `libclang`, plus `12` proof workers and `4` `TLA+` workers.
`Doxyfile.in` sets `NUM_PROC_THREADS = 0` to enable parallel documentation generation.
The six existing `QEMU` test scripts isolate per-run disk images inside temporary directories and auto-enable `KVM` when `/dev/kvm` is accessible.

`CMakeLists.txt` removes `RESOURCE_LOCK qemu` from those six isolated tests and sets processor weights while retaining locks on untouched security suites.
`tools/ci_container.py` passes `--group-add keep-groups` alongside `--device /dev/kvm` so rootless Podman inherits `KVM` read-write access.
Model-first `SysML` v2 splits and branch reordering cut `boot_badram_bmc.cpp` to `0.95 s` and `kernel_ro_scrubber_bmc.cpp` to `54.48 s`.
Warm `doxygen_coverage_check` drops to `10.83 s`, warm `code_standards_check` drops to `3.39 s`, and `test_matrix_check` drops to `30.99 s`.
All `37/37` containerised Fedora 44 `CTest` gates passed with `KVM` in `91.84 s`.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["verification (7 files, +247/-107)"]
    Commit --> S0
    S1["tests (7 files, +117/-69)"]
    Commit --> S1
    S2["(root) (3 files, +20/-12)"]
    Commit --> S2
    S3["models (2 files, +5/-5)"]
    Commit --> S3
    S4["tools (2 files, +2/-2)"]
    Commit --> S4
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
    S4 --> Gate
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

Speedup ratios compare baseline elapsed time $T_{\text{base}}$ against optimised elapsed time $T_{\text{opt}}$:

$$
S = \frac{T_{\text{base}}}{T_{\text{opt}}}
$$

Measured warm and `BMC` speedups satisfy:

$$
S_{\text{dox}} = \frac{285.77\ \text{s}}{10.83\ \text{s}} \approx 26.4\times
$$

$$
S_{\text{cs}} = \frac{114.99\ \text{s}}{3.39\ \text{s}} \approx 33.9\times
$$

$$
S_{\text{matrix}} = \frac{231.41\ \text{s}}{30.99\ \text{s}} \approx 7.5\times
$$

$$
S_{\text{badram}} = \frac{163.02\ \text{s}}{0.95\ \text{s}} \approx 171.6\times
$$

$$
S_{\text{scrubber}} = \frac{120.77\ \text{s}}{54.48\ \text{s}} \approx 2.2\times
$$

Total `BMC` CPU time across the `95` proofs in Fedora 44 dropped from `1485.8 s` to `692.71 s`.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 391 - 195 = 196
$$

$$
\mu_L = 27.90\ \text{LOC/file}, \qquad \sigma_L = 24.04\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for verification-pipeline-speedup](figures/2027-01-01-verification-pipeline-speedup-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["verification", "tests", "(root)", "models", "tools"]
    y-axis "Changed Lines" 0 --> 360
    bar [354, 186, 32, 10, 4]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `verification` | 7 | +247 | -107 | 354 |
| `tests` | 7 | +117 | -69 | 186 |
| `(root)` | 3 | +20 | -12 | 32 |
| `models` | 2 | +5 | -5 | 10 |
| `tools` | 2 | +2 | -2 | 4 |

## 5. Verification Evidence

| Command / Gate | Result | Elapsed Time |
| :--- | :--- | ---: |
| `doxygen_coverage_check` (warm, `18314` decls) | PASS | `10.83 s` |
| `code_standards_check` (warm, `findings=0`) | PASS | `3.39 s` |
| `test_matrix_check` (`12/12` gates, `11/11` categories, `KVM`) | PASS | `30.99 s` |
| `integration_qemu_smp4` (container with `KVM`) | PASS | `14.40 s` |
| `smoke_qemu_boot` (container with `KVM`) | PASS | `5.30 s` |
| `system_qemu_xcu` (container with `KVM`) | PASS | `2.98 s` |
| Container `sysml-verify` (`--no-cache --kvm`, `95` BMC / `32` TLA+ / `42` SMT) | PASS | `235.77 s` |
| Container `sysml-verify` (warm, `--kvm`) | PASS | `43.54 s` |
| Container full `CTest` (`--kvm --jobs 16`, `37/37`) | PASS | `91.84 s` |
| Host `unittest tests/ci/test_ci_container.py` | PASS (`13/13`) | `0.064 s` |

## 6. Risks, Limitations, and Trade-Offs

- **Parallel `QEMU` locks:** The six newly added security `QEMU` tests keep `RESOURCE_LOCK qemu` until their disk images use temporary directories.
- **Host vs container tools:** Local Debian 13 checks used `.cache/verify-tools/`; full `sysml_verify` and `37/37` `CTest` ran inside the pinned Fedora 44 image.
- **Remaining `BMC` outliers:** `edac_config_bmc.cpp` (`101.35 s`) and `kernel_ro_scrubber_bmc.cpp` (`54.48 s`) remain the longest proofs under Fedora 44 ESBMC `8.9.0`.
- **Symbolic equivalence:** Branch reordering keeps identical universal quantification over symbolic inputs while leaving internal counters concrete per branch.
- **Rollback strategy:** Export `VANGUARD_NO_CACHE=1`, set `VICTORIOS_QEMU_KVM=0`, or revert this commit to restore prior sequential execution.
