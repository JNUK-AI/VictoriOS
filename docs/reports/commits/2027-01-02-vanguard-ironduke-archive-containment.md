# Engineering Report: Vanguard Ironduke Archive Containment

- **Date:** `2027-01-02`
- **Scope:** `15` non-report file(s), `+120` / `-25` lines (`Delta = +95` LOC)

## 1. Executive Summary

This change updates `tools/vanguard` to `cfc7e56` and `external/fs/ironduke` to `c81759c` across `15` non-report files (`+120` / `-25` lines).
The new Vanguard `PY_ARCHIVE_PATH_TRAVERSAL` rule reported `15` findings across `12` Python scripts that call `extractfile()` while writing tar archives.
Shared helpers in `tests/qemu/qemu_kvm.py`, `tools/bench_core_os_assurance.py`, and `tools/run_qemu.py` now normalise member paths and enforce `is_relative_to()` containment before reading archive bytes.
All local Vanguard `dag`, `format`, `ste100`, `code-standards`, and `commit-report` checks run cleanly with zero `clean-allow` suppressions.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["tests (8 files, +76/-17)"]
    Commit --> S0
    S1["tools (6 files, +43/-7)"]
    Commit --> S1
    S2["external (1 files, +1/-1)"]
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

For each tar member name $p$, let $R = \text{/ramdisk}$ denote the synthetic archive root and let $N(p) = \text{normpath}(R / p)$.
The containment helper enforces the following predicate before extraction:

$$
\text{safe}(p) \iff \text{is\_file}(p) \land \bigl(N(p) \subseteq R\bigr)
$$

Any traversal sequence such as `../` that escapes $R$ raises `ValueError` before `archive.extractfile()` runs.
Diff-scale statistics across the `15` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 120 - 25 = 95
$$

$$
\mu_L = 9.67\ \text{LOC/file}, \qquad \sigma_L = 7.59\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for vanguard-ironduke-archive-containment](figures/2027-01-02-vanguard-ironduke-archive-containment-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["tests", "tools", "external"]
    y-axis "Changed Lines" 0 --> 100
    bar [93, 50, 2]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tests` | 8 | +76 | -17 | 93 |
| `tools` | 6 | +43 | -7 | 50 |
| `external` | 1 | +1 | -1 | 2 |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| `python3 tools/vanguard/vanguard.py dag .` | `PASS` | Acyclic header graph and library isolation verified |
| `python3 tools/vanguard/vanguard.py format .` | `PASS` | WebKit formatting verified across C and C++ files |
| `python3 tools/vanguard/vanguard.py ste100 . build` | `PASS` | `ASD-STE100`, British English, and SI units verified |
| `python3 tools/vanguard/vanguard.py code-standards . build` | `PASS` | Zero findings after archive containment helpers |
| `python3 tools/vanguard/vanguard.py commit-report . --staged` | `PASS` | Report structure, visuals, and math verified |

## 6. Risks, Limitations, and Trade-Offs

- The helper performs lexical `PurePosixPath` containment against `/ramdisk` without writing extracted tar members directly to host disk paths.
- Iron Duke `c81759c` keeps all public header signatures consumed by `boot/uefi/`, `userspace/ironduke/`, `userspace/vfs/`, and `userspace/programs/irondukectl/`.
- Full containerised verification (`sysml_verify`, `sanitisers`, `test_matrix_check`, and `QEMU` tests) runs after the `native-prog` merge completes.
- Reverting this commit restores submodule pins (`6920aec`, `fd789d9`) and removes the shared tar containment helpers cleanly.
