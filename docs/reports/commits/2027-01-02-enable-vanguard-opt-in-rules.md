# Engineering Report: Enable Vanguard Opt In Rules

- **Date:** `2027-01-02`
- **Scope:** `16` non-report file(s), `+168` / `-29` lines (`Delta = +139` LOC)

## 1. Executive Summary

This change updates `tools/vanguard` from `cfc7e56` to `1042e51` and enables all twelve opt-in Vanguard verification rules in `vanguard.toml`.
An initial dry-run found `17` violations across four C++ headers, six Satisfiability Modulo Theories (`SMT`) proof scripts, and three fuzz harnesses.
Every finding now has a direct fix with zero `clean-allow` suppressions and zero new waivers.
All six local `CTest` gates, all six updated `Z3` proof scripts, and all Vanguard audits pass.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["tests (4 files, +58/-3)"]
    Commit --> S0
    S1["userspace (5 files, +29/-18)"]
    Commit --> S1
    S2["(root) (1 files, +42/-1)"]
    Commit --> S2
    S3["include (3 files, +25/-3)"]
    Commit --> S3
    S4["verification (1 files, +11/-3)"]
    Commit --> S4
    S5["tools (1 files, +1/-1)"]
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

For fixed-capacity table `UnveilTable` with capacity $K = 32$, access lookup enforces the bound before array indexing:

$$
0 \le n \le K \implies \forall i \in [0, n),\ i < K
$$

For `ironduke.elf` control frames, the `32 B` credential header plus payload $p$ stays inside the `8192 B` shared frame:

$$
0 \le p \le 7848 \implies 32 + p \le 8192
$$

Diff-scale statistics across the `16` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 168 - 29 = 139
$$

$$
\mu_L = 12.31\ \text{LOC/file}, \qquad \sigma_L = 10.34\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for enable-vanguard-opt-in-rules](figures/2027-01-02-enable-vanguard-opt-in-rules-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["tests", "userspace", "(root)", "include", "verification", "tools"]
    y-axis "Changed Lines" 0 --> 70
    bar [61, 47, 43, 28, 14, 2]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tests` | 4 | +58 | -3 | 61 |
| `userspace` | 5 | +29 | -18 | 47 |
| `(root)` | 1 | +42 | -1 | 43 |
| `include` | 3 | +25 | -3 | 28 |
| `verification` | 1 | +11 | -3 | 14 |
| `tools` | 1 | +1 | -1 | 2 |
| `kernel` | 1 | +2 | -0 | 2 |

## 5. Verification Evidence

| Verification Check | Result | Timing / Notes |
| :--- | :--- | :--- |
| `host_unit_tests` (`CTest`) | `PASS` | `0.25 s`, includes `UnveilTable` out-of-bounds rejection |
| `webkit_format_check` (`CTest`) | `PASS` | `1.63 s`, zero formatting deviations |
| `doxygen_coverage_check` (`CTest`) | `PASS` | `88.80 s`, all deleted/defaulted special members documented |
| `ste100_style_check` (`CTest`) | `PASS` | `3.75 s`, `ASD-STE100`, British English, and SI units verified |
| `module_dag_check` (`CTest`) | `PASS` | `0.50 s`, acyclic header graph verified |
| `code_standards_check` (`CTest`) | `PASS` | `72.05 s`, zero findings with all twelve opt-ins enabled |
| Six updated `Z3` `SMT` scripts | `PASS` | All obligations return `unsat`, witnesses return `sat` |
| Vanguard `proof_hygiene` audit | `PASS` | `74` `SMT`, `129` `BMC`, and `44` `TLA+` artefacts clean |
| Fuzz include and stateful policy | `PASS` | `sanitisers` and `fuzz_core_smoke` verified (`min_runs=5000`) |
| Vanguard `escape-check` & `assurance-debt` | `PASS` | `18` + `3` escape records valid; `61` debt items, `0` blockers |

## 6. Risks, Limitations, and Trade-Offs

- `ProcessTable` deletes copy and move operations because `m_byClientSlot` stores interior element addresses inside `m_procs`.
- `TlsOps.hpp` splits presence and zero-size guards to avoid false `MISRA-M23-047` hits without adding suppression debt.
- `FuzzCoreSubsystems.cpp` changes dispatch modulus from `9` to `11` and guards `payload[0]` when `len == 0` under `ASan`.
- Full containerised Fedora 44 `Clang 22` verification runs via `python3 tools/ci_container.py hook-run pre-push` after committing.
- Reverting this commit restores `tools/vanguard` to `cfc7e56` and disables the twelve opt-in rules cleanly.
