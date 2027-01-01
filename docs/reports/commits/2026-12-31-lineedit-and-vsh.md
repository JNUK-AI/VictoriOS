# Engineering Report: Lineedit And Vsh

- **Date:** `2026-12-31`
- **Scope:** `59` non-report file(s), `+11574` / `-2` lines (`Delta = +11572` LOC)

## 1. Executive Summary

This change adds the `lineedit` interactive line-editing library and the `vsh` modern shell across `59` non-report files while keeping `/bin/sh` untouched. The `lineedit` library provides a 16-colour `VT100` renderer, history with fuzzy search, declarative completions, frecency ranking, environment guards, and bytecode plugin hosting. The `vsh` shell provides brace-delimited syntax, typed values, unified pipelines, foreground terminal handoff, and non-blocking `poll` pipe multiplexing. All unit tests, controlling-terminal checks, `Z3` proofs, `TLC` model checks, `Doxygen`, `ASD-STE100`, `code-standards`, and `SysML` v2 traceability checks pass for both components.

## 2. Architectural and Behavioural Analysis

The `lineedit` library lives under `userspace/libs/lineedit/` and depends only on `json`, `wsbc`, POSIX terminal interfaces, and C++23. The `vsh` executable lives under `userspace/programs/vsh/` and keeps zero back-dependencies into core operating system headers. Standalone boundary commands inherit the terminal directly with foreground process-group handoff, while mid-pipeline stages multiplex non-blocking pipes through `poll`.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (56 files, +11453/-0)"]
    Commit --> S0
    S1["(root) (2 files, +112/-2)"]
    Commit --> S1
    S2["models (1 files, +9/-0)"]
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

The implementation enforces bounded cursor, menu-window, and frecency ranking invariants.

For a line buffer $B$ with cursor offset $c$ and visible menu length $M$, the editor maintains:

$$
0 \le c \le |B|, \qquad 0 \le s < \min(8, |M|)
$$

For a fuzzy match score $S_{\text{fuzzy}}$, age multiplier $w(\Delta t)$, and visit count $V$, the frecency store computes:

$$
R = S_{\text{fuzzy}} \cdot w(\Delta t) + V, \qquad w(\Delta t) \in \{1, 2, 4\}
$$

Diff-scale statistics across the `59` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 11574 - 2 = 11572
$$

$$
\mu_L = 196.20\ \text{LOC/file}, \qquad \sigma_L = 215.13\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for lineedit-and-vsh](figures/2026-12-31-lineedit-and-vsh-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "(root)", "models"]
    y-axis "Changed Lines" 0 --> 11460
    bar [11453, 114, 9]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 56 | +11453 | -0 | 11453 |
| `(root)` | 2 | +112 | -2 | 114 |
| `models` | 1 | +9 | -0 | 9 |

## 5. Verification Evidence

| Verification Check | Result | Time (s) | Notes |
| :--- | :--- | ---: | :--- |
| `module_dag_check` | `PASS` | `0.18` | Acyclic header and library graph |
| `lineedit_tests` | `PASS` | `0.37` | `12/12` unit and regression tests |
| `vsh_tests` | `PASS` | `0.58` | `13/13` unit and regression tests |
| Controlling-terminal checks | `PASS` | `1.50` | `reset`, tab menu, pipeline, `exit 42` |
| `Z3` proofs (`lineedit`, `vsh`) | `PASS` | `0.20` | All safety proofs `unsat`, witnesses `sat` |
| `TLC` checks (`LineeditSafety`, `VshPipeline`) | `PASS` | `1.00` | `1080` and `10` distinct states, `0` errors |
| `doxygen build/Doxyfile` | `PASS` | `3.00` | `WARN_AS_ERROR=YES`, `0` warnings |
| `ste100` | `PASS` | `2.00` | `841` files, `50774` sentences |
| `code-standards` (`lineedit`, `vsh`) | `PASS` | `34.00` | `0` violations in both components |
| `syster` traceability | `PASS` | `4.00` | `52` files, `1576` requirements cited |

- `clang-format --dry-run --Werror` passed on all modified `lineedit` and `vsh` source files.
- `vsh -c "exit 42"` exited with status `42`, and `vsh -c` and missing `--config` exited with status `2`.
- Non-blocking `poll` multiplexing transferred `131072` bytes through `/bin/cat` without deadlock.

## 6. Risks, Limitations, and Trade-Offs

- `vsh` does not maintain a background `fg`/`bg` job table yet, so `SIGTSTP` stays ignored in child processes.
- `lineedit` targets 16-colour `VT100` output; 256-colour and 24-bit colour rendering are deferred.
- `/bin/sh` remains untouched for base `POSIX.1-2024` compliance.
- Environment manifests require an explicit `SHA-256` allowlist entry and re-verify on directory re-entry.
- Reverting this commit removes `userspace/libs/lineedit/`, `userspace/programs/vsh/`, and the four root registration edits cleanly.
