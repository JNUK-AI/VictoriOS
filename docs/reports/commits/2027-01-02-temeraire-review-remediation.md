# Engineering Report: Temeraire Review Remediation

- **Date:** `2027-01-02`
- **Scope:** `52` non-report file(s), `+3575` / `-639` lines (`Delta = +2936` LOC)

## 1. Executive Summary

This change resolves eleven review findings (`F-001` through `F-011`) in `Temeraire`.
It also enables six opt-in Vanguard rules from submodule commit `1042e51`.
`OpenClTileBackend.cpp` now owns seven OpenCL 1.2 handles and executes `temeraire_shade_tile2d` with deterministic rollback and CPU fallback.
Three-dimensional rendering now splits opaque and translucent passes and sorts translucent fragments back-to-front.
It blends without depth writes and computes the inverse-transpose normal matrix with vertex finiteness checks.

`Rgba16Float` surfaces use 64-bit pixel addressing and encoding across `Colour.hpp`, `ColourLut.cpp`, `MultiRegionSurface.hpp`, and `TargetBlit.cpp`.
`CommandList2D` implements Rule-of-Five pointer rebinding, `DreadnoughtBridge` validates pitch and damage bounds, and `GlyphTriangulator` flattens quadratic curves with hole-aware bridging.
`MISRA-M23-049` caught and fixed two additional unchecked loop bounds in `TileExecutor.hpp` and `UnveilTable.hpp`.
Defect escape records `ESC-2027-001` through `ESC-2027-011` document root causes, fixes, and prevention rules (`MISRA-M23-046` through `MISRA-M23-050` plus `SMT_INLINE_TAUTOLOGY`).

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (36 files, +3209/-637)"]
    Commit --> S0
    S1["verification (11 files, +334/-0)"]
    Commit --> S1
    S2["include (2 files, +19/-1)"]
    Commit --> S2
    S3["tests (1 files, +6/-0)"]
    Commit --> S3
    S4["(root) (1 files, +6/-0)"]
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

For a column-major linear transform $M \in \mathbb{R}^{3\times 3}$, surface normals transform by the inverse transpose to preserve orthogonality with tangent vectors:

$$
N = (M^{-1})^{T}
$$

Each `Rgba16Float` pixel occupies $8$ bytes rather than $4$ bytes.
For width $W$, valid row pitch satisfies $P \ge 8W$ with $8$-byte alignment.
Translucent compositing blends linear source colour $(c_s, \alpha_s)$ over opaque destination $c_d$ without modifying the depth buffer:

$$
c_{\text{out}} = \alpha_s c_s + (1 - \alpha_s) c_d
$$

Every fixed-capacity member array loop enforces $n \le K$ before indexing in $O(1)$ time.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 3575 - 639 = 2936
$$

$$
\mu_L = 81.04\ \text{LOC/file}, \qquad \sigma_L = 144.42\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for temeraire-review-remediation](figures/2027-01-02-temeraire-review-remediation-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "verification", "include", "tests", "(root)", "tools"]
    y-axis "Changed Lines" 0 --> 3850
    bar [3846, 334, 20, 6, 6, 2]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 36 | +3209 | -637 | 3846 |
| `verification` | 11 | +334 | -0 | 334 |
| `include` | 2 | +19 | -1 | 20 |
| `tests` | 1 | +6 | -0 | 6 |
| `(root)` | 1 | +6 | -0 | 6 |
| `tools` | 1 | +1 | -1 | 2 |

## 5. Verification Evidence

| Command | Exit Code | Result | Metric / Timing |
| :--- | ---: | :--- | :--- |
| `host_unit_tests` | 0 | `PASS` | `1.04 s` |
| `temeraire_tests` | 0 | `PASS` | `16/16` tests (`0.18 s`) |
| `temeraire_asan_tests` (`ASan`/`UBSan`) | 0 | `PASS` | `16/16` tests (`0.130 s`) |
| `doxygen_coverage_check` | 0 | `PASS` | `16.83 s` |
| `ste100_style_check` | 0 | `PASS` | `2.85 s` |
| `module_dag_check` | 0 | `PASS` | `0.30 s` |
| `code_standards_check` | 0 | `PASS` | `0` findings (`104.70 s`) |
| `ESBMC` (`tile_backend_bmc.cpp`) | 0 | `PASS` | `117/117` properties |
| `escape-check` / `assurance-debt` | 0 | `PASS` | `14` records, `69` items (`0` blockers) |

## 6. Risks, Limitations, and Trade-Offs

- **OpenCL test isolation:** Host tests use a mock OpenCL 1.2 ICD shared library (`libtemeraire_mock_opencl.so`); hardware GPU driver validation remains pending target bring-up.
- **SMT proof scope:** Rewritten SMT scripts verify bounded specification properties; executable C++ tests and `ESBMC` harnesses check implementation behaviour.
- **Rollback strategy:** Disabling the new opt-in toggles in `vanguard.toml` restores prior static gate behaviour without altering runtime code.
