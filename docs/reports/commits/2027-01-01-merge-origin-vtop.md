# Engineering Report: Merge Origin Vtop

- **Date:** `2027-01-01`
- **Scope:** `90` non-report file(s), `+10450` / `-2` lines (`Delta = +10448` LOC)

## 1. Executive Summary

This merge integrates `origin/vtop` (`81ed396`) into `jervis` (`a449e23`) from common ancestor `8407077`.
It adds the reusable `tui` library under `userspace/libs/tui/` and the `vtop` monitor under `userspace/programs/vtop/`.
It preserves all `lineedit`, `vsh`, `herald`, `bosun`, security, Tier `T8`, `KVM`, and parallel verification work on `jervis`.
All three conflicts in `userspace/libs/CMakeLists.txt`, `userspace/programs/CMakeLists.txt`, and `models/sysml/architecture/system.sysml` were resolved without losing definitions.
`CMakeLists.txt` and `vanguard.toml` auto-merged cleanly, registering `tui` and `vtop` across `SysML`, `Doxygen`, `STE100`, sanitisers, and code standards.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (88 files, +10422/-1)"]
    Commit --> S0
    S1["(root) (1 files, +24/-1)"]
    Commit --> S1
    S2["models (1 files, +4/-0)"]
    Commit --> S2
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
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

The merge keeps the module dependency graph acyclic (`ModuleDagSpec`) and preserves zero-orphan `SysML` v2 traceability across all libraries and programs.
Let $F_{\text{head}}$ and $F_{\text{vtop}}$ be the changed file sets relative to `8407077`:

$$
|F_{\text{head}} \cap F_{\text{vtop}}| = 5
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 10450 - 2 = 10448
$$

$$
\mu_L = 116.13\ \text{LOC/file}, \qquad \sigma_L = 104.27\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for merge-origin-vtop](figures/2027-01-01-merge-origin-vtop-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "(root)", "models"]
    y-axis "Changed Lines" 0 --> 10430
    bar [10423, 25, 4]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 88 | +10422 | -1 | 10423 |
| `(root)` | 1 | +24 | -1 | 25 |
| `models` | 1 | +4 | -0 | 4 |

## 5. Verification Evidence

| Command / Gate | Result | Notes |
| :--- | :--- | :--- |
| `vanguard.toml` TOML parse | PASS | Valid schema and preserved worker caches |
| `vanguard.py dag .` | PASS | Acyclic graph and library isolation verified |
| `vanguard.py ste100 . build` | PASS | `1049` files, `55941` sentences checked |
| `git diff --check --cached` | PASS | Zero conflict markers or whitespace errors |
| Podman `pre-commit` & `commit-msg` | Pending commit | Full format, style, `MISRA`, `DAG`, and report gates |
| Podman `pre-push` (`origin` & `debserver-mini`) | Pending push | Full build, sanitisers, coverage, `Doxygen`, and `sysml-verify` |

## 6. Risks, Limitations, and Trade-Offs

- **Single `ExternalUserspacePrograms`:** Combined `herald`, `bosun`, `vsh`, and `vtop` inside one `part def ExternalUserspacePrograms` block in `models/sysml/architecture/system.sysml`.
- **Single `programs` registration:** Kept exactly one `add_subdirectory(userspace/programs)` entry in `CMakeLists.txt` alongside `tui` and `vtop` subdirectories.
- **Compatibility shim:** `userspace/libs/tui/tests/gtest_compat/gtest/gtest.h` provides a fallback only when system `GTest` is absent.
- **Rollback strategy:** Reverting the merge commit restores `a449e23` without rewriting either parent branch history.
