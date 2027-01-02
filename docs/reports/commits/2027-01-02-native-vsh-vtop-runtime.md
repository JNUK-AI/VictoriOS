# Engineering Report: Native Vsh Vtop Runtime

- **Date:** `2027-01-02`
- **Scope:** `27` non-report file(s), `+2618` / `-36` lines (`Delta = +2582` LOC)

## 1. Executive Summary

This change enables the native `vsh` shell and `vtop` monitor inside VictoriOS under QEMU across `27` non-report files. It adds hosted C++23 runtime adapters under `libc/cxx/` and extends `libc` character and conversion interfaces. It wires both binaries into the ramdisk and `QEMU` integration suite. It updates `Vt100Terminal` and fixes portability gaps in `json`, `lineedit`, `wsbc`, and `vtop`. It also updates `vsh` so missing commands report `command not found` with exit status `127`. All targeted host tests, `QEMU` checks, and static Vanguard quality gates pass.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["libc (7 files, +1609/-0)"]
    Commit --> S0
    S1["userspace (10 files, +293/-30)"]
    Commit --> S1
    S2["tests (2 files, +271/-0)"]
    Commit --> S2
    S3["(root) (2 files, +206/-2)"]
    Commit --> S3
    S4["models (2 files, +144/-0)"]
    Commit --> S4
    S5["include (1 files, +75/-1)"]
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

Before forking a standalone external command, `vsh` probes the target path and maps the result to a `POSIX` exit status. Let $e \in \{\text{ok}, \text{not\_found}, \text{permission}, \text{directory}\}$ denote the probe outcome. The exit status mapping is:

$$
s(\text{ok}) = 0, \qquad s(\text{not\_found}) = 127, \qquad s(\text{permission}) = s(\text{directory}) = 126
$$

The `Vt100Terminal` helper preserves screen-dimension bounds $1 \le \text{cols} \le C_{\max}$ and $1 \le \text{rows} \le R_{\max}$ across control sequences. Diff-scale statistics across the `27` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 2618 - 36 = 2582
$$

$$
\mu_L = 98.30\ \text{LOC/file}, \qquad \sigma_L = 155.27\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for native-vsh-vtop-runtime](figures/2027-01-02-native-vsh-vtop-runtime-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["libc", "userspace", "tests", "(root)", "models", "include"]
    y-axis "Changed Lines" 0 --> 1610
    bar [1609, 323, 271, 208, 144, 76]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `libc` | 7 | +1609 | -0 | 1609 |
| `userspace` | 10 | +293 | -30 | 323 |
| `tests` | 2 | +271 | -0 | 271 |
| `(root)` | 2 | +206 | -2 | 208 |
| `models` | 2 | +144 | -0 | 144 |
| `include` | 1 | +75 | -1 | 76 |
| `tools` | 2 | +17 | -3 | 20 |
| `verification` | 1 | +3 | -0 | 3 |

## 5. Verification Evidence

| Verification Check | Result | Time (s) | Notes |
| :--- | :--- | ---: | :--- |
| `cmake --build build -j 8` | `PASS` | — | Clean build of OS, `vsh`, and `vtop` |
| `host_unit_tests` | `PASS` | `1.19` | Host `GTest` suite including `Vt100TerminalTest` |
| `host_coverage_check` | `PASS` | `7.61` | Aggregate and per-file `gcov` thresholds met |
| `vsh_tests` | `PASS` | — | Includes `MissingAndNonExecutableCommandErrors` |
| `qemu_vsh_vtop_test` | `PASS` | — | Checks `vsh` and `vtop`, including `tree` returning `127` |
| `webkit_format_check` | `PASS` | — | WebKit formatting across all C and C++ files |
| `doxygen_coverage_check` | `PASS` | `137.50` | `WARN_AS_ERROR=YES`, `0` warnings |
| `ste100_style_check` | `PASS` | — | `ASD-STE100`, British English, and SI units |
| `module_dag_check` | `PASS` | — | Acyclic header and library graph |
| `code_standards_check` | `PASS` | — | Clean Code, `OOP`, and `MISRA` C++:2023 rules |

- `vsh -c 'tree'` now prints `vsh: tree: command not found` and exits with status `127`.
- `libc/cxx/CxxRuntime.cpp`, `libc/cxx/CxxStreams.cpp`, and `libc/cxx/CxxFilesystem.cpp` are recorded under `VICTORIOS-TCB-005` in `verification/tcb_assumptions.md`.
- Rebased onto `jervis`, `describeConstraintError` and `makeJsonObjectConstraint` move to `userspace/libs/json/src/ConstraintMask.cpp` (`JSON-005-08`) so `ConstraintSchema.cpp` stays within `800` lines and `JSON-005-09` stays unique.
- Full `pre-push` verification runs `sanitisers`, `coverage`, `doxygen`, and `sysml-verify` in the pinned Podman CI container.

## 6. Risks, Limitations, and Trade-Offs

- `libc/cxx/` units sit in the `audited_tcb` integration boundary under `VICTORIOS-TCB-005`; formal refinement proofs remain future work.
- The `vsh` pre-fork probe narrows common `ENOENT`, `ENOTDIR`, `EACCES`, and `EISDIR` races, while `execChildProcess` still maps fallback errors to `127` or `126`.
- Local `vanguard.py` toolchain-lock checks target the pinned Fedora 44 container toolchain; host `clang` SHA-256 differs from the container lock.
- `cmake/NativePrograms.cmake` skips `libvictorios_cxx.a`, `vsh.elf`, `vtop.elf`, and `qemu_vsh_vtop_test` when `libc++` headers (`__config`) are absent, as in the Fedora 44 CI container.
- `cmake/ImagesAndSpecs.cmake` and `cmake/TestingAndGates.cmake` wire the optional binaries and `QEMU` test target into the modular CMake build.
- Reverting this commit removes `libc/cxx/`, `tests/qemu/test_vsh_vtop.py`, and the corresponding ramdisk, `SysML` v2, and `vsh` diagnostic edits cleanly.
