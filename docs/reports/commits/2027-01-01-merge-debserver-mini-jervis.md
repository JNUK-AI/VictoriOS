# Engineering Report: Merge Debserver Mini Jervis

- **Date:** `2027-01-01`
- **Scope:** `43` non-report file(s), `+4488` / `-2380` lines (`Delta = +2108` LOC)

## 1. Executive Summary

This merge integrates `debserver-mini/jervis` (`be39250`) into `jervis` (`b2a9675`) after both branches diverged at `8407077`.
It combines the ten-phase security architecture and parallel verification pipeline from `origin/jervis` with three commits from `debserver-mini/jervis`.
Those three commits split six `800`-line kernel units, activate the Tier `T8` exact-rational `CTMC` reliability verifier, and add `KVM` `#MC` injection.
Both `verifyProtExecMapping` guards from `KernelMm.cpp` were ported cleanly into the split `kernel/KernelMmSyscalls.cpp`.
`kernel/KernelDeclarations.hpp` was trimmed from `801` to `800` lines, and `CMakeLists.txt` retains both parallel and locked `QEMU` test properties.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["kernel (17 files, +2389/-2287)"]
    Commit --> S0
    S1["tools (4 files, +1212/-1)"]
    Commit --> S1
    S2["tests (4 files, +462/-3)"]
    Commit --> S2
    S3["verification (2 files, +163/-1)"]
    Commit --> S3
    S4["models (5 files, +124/-29)"]
    Commit --> S4
    S5["docs (7 files, +89/-45)"]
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

The merge preserves all security invariants, Tier `T8` exact-rational `CTMC` identities, and `SysML` v2 traceability closures from both parent commits.

Let $F_{\text{head}}$ and $F_{\text{mini}}$ be the changed file sets since `8407077`:

$$
|F_{\text{head}} \cap F_{\text{mini}}| = 11
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 4488 - 2380 = 2108
$$

$$
\mu_L = 159.72\ \text{LOC/file}, \qquad \sigma_L = 183.81\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for merge-debserver-mini-jervis](figures/2027-01-01-merge-debserver-mini-jervis-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["kernel", "tools", "tests", "verification", "models", "docs"]
    y-axis "Changed Lines" 0 --> 4680
    bar [4676, 1213, 465, 164, 153, 134]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `kernel` | 17 | +2389 | -2287 | 4676 |
| `tools` | 4 | +1212 | -1 | 1213 |
| `tests` | 4 | +462 | -3 | 465 |
| `verification` | 2 | +163 | -1 | 164 |
| `models` | 5 | +124 | -29 | 153 |
| `docs` | 7 | +89 | -45 | 134 |
| `(root)` | 1 | +24 | -0 | 24 |
| `ports` | 1 | +14 | -6 | 20 |
| `include` | 1 | +7 | -8 | 15 |
| `libc` | 1 | +4 | -0 | 4 |

## 5. Verification Evidence

| Command / Gate | Result | Notes |
| :--- | :--- | :--- |
| `vanguard.py dag .` | PASS | Acyclic module graph verified |
| `tools/verify_tier8_ctmc.py --check` | PASS | `55` checks verified |
| `vanguard.py ste100 . build` | PASS | `915` files, `52681` sentences checked |
| Podman `pre-commit` & `commit-msg` | Pending commit | Full format, style, `MISRA`, `DAG`, and report gates |
| Podman `pre-push` (`origin` & `debserver-mini`) | Pending push | Full build, sanitisers, coverage, `Doxygen`, and `sysml-verify` |

## 6. Risks, Limitations, and Trade-Offs

- **Handbook PDF:** `docs/handbook/victorios-handbook.pdf` kept the `HEAD` binary during merge resolution; regenerate with `pdflatex` when updating release artefacts.
- **Parallel `QEMU` locks:** `qemu_mce_injection_test` and the six security `QEMU` suites keep `RESOURCE_LOCK qemu` until their disk images are isolated.
- **Security port:** Both `handleVmMap` and `handleVmProtect` in `kernel/KernelMmSyscalls.cpp` enforce `verifyProtExecMapping`.
- **Rollback strategy:** Reverting the merge commit restores `b2a9675` without modifying either parent commit history.
