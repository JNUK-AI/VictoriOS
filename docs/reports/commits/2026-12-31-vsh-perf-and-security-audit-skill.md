# Engineering Report: Vsh Performance Optimisations And Security Audit Skill

- **Date:** `2026-12-31`
- **Scope:** `16` non-report file(s), `+573` / `-116` lines (`Delta = +457` LOC)

## 1. Executive Summary

This commit optimises hot paths in `vsh` and `lineedit`, fixes seven review findings, and adds the `security-audit` skill.
Table sorting and filtering pre-parse numeric keys once per command, and `ScopeStack` reuses its inner map across loop iterations.
Fuzzy history search uses `std::partial_sort` with deterministic recency tie-breaking, and `Shell` caches `PATH` executables with invalidation.
Startup latency fell from `28.44 ms` to `4.76 ms` (`5.98x`) and pipeline latency fell from `30.29 ms` to `4.80 ms` (`6.31x`).
The new `security-audit` skill defines a six-phase audit workflow for hosted programs and libraries under `userspace/`.

## 2. Architectural and Behavioural Analysis

Changes span `userspace/programs/vsh/`, `userspace/libs/lineedit/`, `.agents/skills/security-audit/`, and `AGENTS.md`.
All optimisations preserve `SysML` v2 traceability, Clean Code limits, `MISRA` C++:2023 rules, and zero back-dependencies into the core OS.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (13 files, +373/-116)"]
    S1[".agents (2 files, +199/-0)"]
    S2["(root) (1 file, +1/-0)"]
    Commit --> S0
    Commit --> S1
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

Let $T_{\text{base}}$ and $T_{\text{opt}}$ denote median benchmark latency across identical inputs on `Apple M1 Max` (`RelWithDebInfo`).
The relative speedup factor is:

$$
S = \frac{T_{\text{base}}}{T_{\text{opt}}}
$$

Diff-scale statistics across the `16` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 573 - 116 = 457
$$

$$
\mu_L = 43.06\ \text{churn/file}
$$

## 4. Quantitative Findings and Visualisations

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", ".agents", "(root)"]
    y-axis "Changed Lines" 0 --> 500
    bar [489, 199, 1]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 13 | +373 | -116 | 489 |
| `.agents` | 2 | +199 | -0 | 199 |
| `(root)` | 1 | +1 | -0 | 1 |

| Benchmark | Baseline | Optimised | Speedup |
| :--- | ---: | ---: | ---: |
| `cli_startup_noop` | `28.44 ms` | `4.76 ms` | `5.98x` |
| `cli_pipeline_json` | `30.29 ms` | `4.80 ms` | `6.31x` |
| `history_fuzzy_4k` | `261.41 us` | `53.38 us` | `4.90x` |
| `table_where_sort_select_2k` | `1070.54 us` | `239.37 us` | `4.47x` |
| `completion_cmd_3k` | `156.17 us` | `39.71 us` | `3.93x` |
| `parser_parse_script` | `34.99 us` | `24.81 us` | `1.41x` |
| `lexer_tokenize_2k` | `49.68 us` | `39.58 us` | `1.26x` |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| `module_dag_check` | `PASS` | Acyclic header and library graph |
| `lineedit_tests` | `PASS` | `13/13` unit and regression tests |
| `vsh_tests` | `PASS` | `14/14` unit and regression tests |
| `doxygen` | `PASS` | `WARN_AS_ERROR=YES`, `0` warnings |
| `ste100` | `PASS` | `844` files, `50,956` sentences |
| `code-standards` (`lineedit`, `vsh`) | `PASS` | `0` violations |
| `syster` traceability | `PASS` | `52` files, `1,577` requirements, `0` orphans |

- `clang-format --dry-run --Werror` passed on all modified C++ files.
- Sanitiser tests (`ASan`/`UBSan`/`unsigned-integer-overflow`) and `5,000`-run `libFuzzer` smoke checks passed.
- Full operating system verification did not run for this scoped change.

## 6. Risks, Limitations, and Trade-Offs

- Benchmark medians reflect macOS arm64 host builds; VictoriOS guest timings require separate QEMU measurement.
- The `security-audit` skill documents findings that subsequent security remediation commits will resolve.
- Reverting this commit removes the optimisations and the `security-audit` skill cleanly without affecting `/bin/sh`.
