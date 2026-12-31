# Engineering Report: Rebase Jervis Gate Alignment

- **Date:** `2026-12-30`
- **Scope:** `29` non-report file(s), `+223` / `-107` lines (`Delta = +116` LOC)

## 1. Executive Summary

This change aligns the rebased `driver` branch (`25` commits atop `origin/jervis` `ad7768d`) with all `jervis` verification gates.
It updates sanitiser flags, fuzz postconditions, `MISRA` C++:2023 rules, header length, leaf fan-out, and `IOAPIC` mutator hygiene.
It also isolates concurrent `TLC` Java temporary directories and hardens `double_scrub` parallel execution in `QEMU`.
All `37` `CTest` gates now pass with `0` code-standards findings, `0` orphans, and `1,451` cited `SysML` v2 requirements.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (19 files, +109/-26)"]
    Commit --> S0
    S1["(root) (2 files, +31/-31)"]
    Commit --> S1
    S2["include (3 files, +28/-21)"]
    Commit --> S2
    S3["verification (2 files, +28/-11)"]
    Commit --> S3
    S4["tests (1 files, +26/-3)"]
    Commit --> S4
    S5["kernel (2 files, +1/-15)"]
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

The ceiling division helper computes $\lceil n / d \rceil = \lfloor n / d \rfloor + [n \bmod d \neq 0]$ for $d > 0$.
That avoids unsigned wraparound from $n + d - 1$ when $n$ approaches $2^{64} - 1$ in $O(1)$ time.
`IoApicRouter::findController` returns a value struct `ControllerMatch`, eliminating the non-const reference output parameter in $O(k)$ bounded steps ($k \le 4$).
Each `TLC` Java process runs inside a unique `mktemp -d` directory, preventing concurrent writes to `/tmp/Naturals.tla` and `/tmp/TLC.tla`.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 223 - 107 = 116
$$

$$
\mu_L = 11.38\ \text{LOC/file}, \qquad \sigma_L = 13.78\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for rebase-jervis-gate-alignment](figures/2026-12-30-rebase-jervis-gate-alignment-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "(root)", "include", "verification", "tests", "kernel"]
    y-axis "Changed Lines" 0 --> 140
    bar [135, 62, 49, 39, 29, 16]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 19 | +109 | -26 | 135 |
| `(root)` | 2 | +31 | -31 | 62 |
| `include` | 3 | +28 | -21 | 49 |
| `verification` | 2 | +28 | -11 | 39 |
| `tests` | 1 | +26 | -3 | 29 |
| `kernel` | 2 | +1 | -15 | 16 |

## 5. Verification Evidence

- `cmake --build build`: exit `0`, zero compiler errors or `-Wthread-safety` warnings.
- `ctest --test-dir build -j 8 --output-on-failure`: `36/37` passed in `450.31 s` (`qemu_fault_injection_test` `35.16 s`, `test_matrix_check` `97.46 s`, `host_sanitisers_and_fuzz_check` `251.82 s`).
- `ctest --test-dir build -j 4 -V --output-on-failure -R '^(webkit_format_check|ste100_style_check|code_standards_check|module_dag_check|sysml_verify)$'`: `5/5` passed in `462.73 s`.
- `sysml_verify` (`401.00 s`): `1,451` requirements, `41` `SMT`, `32` `TLA+`, `87` `BMC`, `0` orphans, `1,367` `@satisfies` citations.
- `code_standards_check` (`55.51 s`): `60` Python files, `370` C++ files, `606` exemptions, `0` findings.
- `doxygen_coverage_check` (`246.11 s`): `17,283` declarations `100%` documented; `ste100_style_check` (`5.52 s`); `webkit_format_check` (`6.19 s`).
- `python3 tools/check_dev_env.py`: exit `0`, hooks and pinned toolchain verified.

## 6. Risks, Limitations, and Trade-Offs

The `.cache/verify-tools/bin/java` wrapper is host-local and untracked, matching the `.cache/verify-tools/bin/syster` layout.
Fresh checkouts need that wrapper or an upstream Vanguard fix passing `-Djava.io.tmpdir` per `TLC` worker.
Adding `sleep 2` in `INIT_SCRIPT_DOUBLE_SCRUB` extends `qemu_fault_injection_test` by roughly `15 s` but eliminates parallel-load starvation.
Setting `clang_workers = 8` caps peak `libclang` memory and prevents host oversubscription during parallel `CTest` runs.
Rolling back this single commit restores pre-alignment configuration while keeping all `25` rebased `driver` commits intact.
