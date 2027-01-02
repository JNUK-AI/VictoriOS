# Engineering Report: Enable Vanguard Opt Ins

- **Date:** `2027-01-02`
- **Scope:** `25` non-report file(s), `+142` / `-60` lines (`Delta = +82` LOC)

## 1. Executive Summary

This change enables five previously unused Vanguard opt-ins in `vanguard.toml` and advances `tools/vanguard` to `cf7abe3`.
It activates `require_all_fuzz_globs`, `forbid_unused_fuzz_includes`, `strict_symbol_component_match`, `forbid_unbound_abi_parts`, `forbid_unused_dag_edges`, a Ring-0 `cpp_stack_budget` gate, and expanded `svg_roots`.
It binds all `49` `SyscallErrorNumbers` constants, removes obsolete `PlannedPhase4Syscalls`, and narrows `tlsDeps` in `ModuleDagSpec` to `crypto, types`.
It also removes dead fuzz includes, updates five `vtop` parent component lists, and rebinds `29` cross-component `@satisfies` tags.
Every verification gate passed with zero findings, zero component mismatches, and zero dynamic Ring-0 stack frames.

## 2. Architectural and Behavioural Analysis

- **Fuzz completeness and hygiene:** `sanitisers.require_all_fuzz_globs` enforces registration of all `16` fuzz harnesses. `forbid_unused_fuzz_includes` removes dead headers from four targets and replaces `XcuParsers.hpp` with direct `XcuArchiveMacroParsers.hpp` in `FuzzParsers.cpp`.
- **Strict symbol matching:** `traceability.strict_symbol_component_match` verifies multi-file `Doxygen` locations via `tools/vanguard` commit `cf7abe3`. Five `vtop` parent component lists and `29` cross-component `@satisfies` annotations now match their owning files.
- **ABI and Directed Acyclic Graph (`DAG`) closure:** `abi.forbid_unbound_abi_parts` binds all `49` `SyscallErrorNumbers` constants and retires `PlannedPhase4Syscalls`. `dag.forbid_unused_dag_edges` narrows `tlsDeps` in `ModuleDagSpec` to `crypto, types`.
- **Ring-0 stack and SVG accessibility:** `performance_ring0_stack_budget` checks all `44` `boot/` and `kernel/` source files with zero dynamic frames. `accessibility_svg_diagrams` expands `svg_roots` to cover `docs/reports/commits/figures` and `userspace/`.
- **Broadcast machine-check race fix:** `yieldBroadcastMcePeer` in `KernelPlatformIrqRas.cpp` yields boundedly on broadcast `#MC` peers lacking a primary `MCA` error code so the faulting core logs first.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["(root) (1 files, +95/-1)"]
    Commit --> S0
    S1["userspace (14 files, +34/-38)"]
    Commit --> S1
    S2["kernel (4 files, +10/-10)"]
    Commit --> S2
    S3["models (2 files, +1/-7)"]
    Commit --> S3
    S4["tests (3 files, +1/-3)"]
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

For every Ring-0 function $f$ compiled from `boot/` or `kernel/`, the stack-budget gate enforces static allocation and bounded frame size $S(f)$:

$$
\forall f \in F_{\text{Ring0}}:\ \text{qual}(f) = \text{static} \land S(f) \le B(f) \le 8192\ \text{B}
$$

Here $B(f) = 4096\ \text{B}$ by default, with explicit overrides solely for seven cryptographic and replica-initialisation functions.
All `1031` compiled functions satisfy the bound under Fedora 44 Clang 22, with maximum observed frame `7656 B`.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 142 - 60 = 82
$$

$$
\mu_L = 8.08\ \text{LOC/file}, \qquad \sigma_L = 18.40\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for enable-vanguard-opt-ins](figures/2027-01-02-enable-vanguard-opt-ins-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["(root)", "userspace", "kernel", "models", "tests", "tools"]
    y-axis "Changed Lines" 0 --> 100
    bar [96, 72, 20, 8, 4, 2]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `(root)` | 1 | +95 | -1 | 96 |
| `userspace` | 14 | +34 | -38 | 72 |
| `kernel` | 4 | +10 | -10 | 20 |
| `models` | 2 | +1 | -7 | 8 |
| `tests` | 3 | +1 | -3 | 4 |
| `tools` | 1 | +1 | -1 | 2 |

## 5. Verification Evidence

| Command | Exit Code | Result | Metric |
| :--- | ---: | :--- | :--- |
| `ci_container.py check format` | 0 | `PASS` | `930` files |
| `vanguard.py ste100 . build` | 0 | `PASS` | `1125` files, `60396` sentences (pre-report) |
| `vanguard.py dag .` | 0 | `PASS` | `forbid_unused_dag_edges = true` |
| `ci_container.py check code-standards` | 0 | `PASS` | `122` Python, `573` `C++`, `0` findings |
| `ci_container.py check doxygen` | 0 | `PASS` | `3435` HTML, `2365` XML, `22224` declarations |
| `syster` (container) | 0 | `PASS` | `83` `SysML` files, `28` component dirs |
| `verify_abi_refinement` | 0 | `PASS` | `60` syscalls, `221` opcodes, `78` constants |
| Strict traceability & proof hygiene | 0 | `PASS` | `796` files, `9628` symbols, `0` mismatches |
| `ci_container.py check sanitisers` | 0 | `PASS` | `107/107` suites, `16/16` fuzz targets |
| `performance_ring0_stack_budget` (container) | 0 | `PASS` | `1031` functions, max `7656 B` |
| `accessibility_svg_diagrams` | 0 | `PASS` | `38/38` `SVG` files (pre-report) |

## 6. Risks, Limitations, and Trade-Offs

- **Stack overrides:** Seven Ring-0 functions carry explicit caps between `4608 B` and `8192 B` to match current kernel stack allocations.
- **Vanguard submodule:** The superproject references local submodule commit `cf7abe3`; push `cf7abe3` before pushing `VictoriOS`.
- **Rollback:** Reverting this commit restores the prior `vanguard.toml` settings, submodule pointer `1042e51`, and previous annotations.
