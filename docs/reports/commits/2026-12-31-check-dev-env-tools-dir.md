# Engineering Report: Expand VANGUARD_TOOLS_DIR In Check Dev Env

- **Date:** `2026-12-31`
- **Scope:** `1` non-report file(s), `+14` / `-3` lines (`Delta = +11` LOC)

## 1. Executive Summary

This change fixes `${VANGUARD_TOOLS_DIR}` expansion in `tools/check_dev_env.py` so `CMake` environment preflight matches `tools/vanguard/vanguard/toolchain.py`.
It allows the pinned Fedora 44 `Podman` `pre-push` hook to locate `syster`, `Z3`, `ESBMC`, `TLC`, and `clang-format` under `/opt/vanguard-tools`.

## 2. Architectural and Behavioural Analysis

A new helper `_resolve_tools_dir` reads `VANGUARD_TOOLS_DIR` when set and falls back to `.cache/verify-tools`.
Both `_check_toolchain_lock` and `_find_any_binary` reuse `_resolve_tools_dir` without modifying `verification/toolchain.lock` or `vanguard.toml`.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["tools (1 file, +14/-3)"]
    Commit --> S0
    Gate["Verification Gates"]
    S0 --> Gate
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

Diff-scale statistics across the `1` non-report file are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 14 - 3 = 11
$$

$$
\mu_L = 17.00\ \text{churn/file}
$$

## 4. Quantitative Findings and Visualisations

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["tools"]
    y-axis "Changed Lines" 0 --> 20
    bar [17]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tools` | 1 | +14 | -3 | 17 |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| `check_dev_env.py --cmake` (Fedora 44 container) | `PASS` | Hooks, `toolchain.lock`, and host binaries ready |
| `ste100` | `PASS` | `850` files, `51,141` sentences |

- Full operating system verification runs in the subsequent `pre-push` hook inside Podman.

## 6. Risks, Limitations, and Trade-Offs

- When `VANGUARD_TOOLS_DIR` is unset, resolution preserves the existing `.cache/verify-tools` fallback.
- Reverting this commit restores literal path checking in `tools/check_dev_env.py`.
