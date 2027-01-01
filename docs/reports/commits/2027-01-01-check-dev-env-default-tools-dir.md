# Engineering Report: Expand Default VANGUARD_TOOLS_DIR And Document Host Setup

- **Date:** `2027-01-01`
- **Scope:** `6` non-report file(s), `+170` / `-9` lines (`Delta = +161` LOC)

## 1. Executive Summary

This commit updates `tools/check_dev_env.py` so `${VANGUARD_TOOLS_DIR}` expands to `<repo>/.cache/verify-tools` when `VANGUARD_TOOLS_DIR` is unset.
It adds actionable remediation hints for pinned container verification, local provisioning, and the `-DVICTORIOS_SKIP_ENV_CHECK=ON` local build option.
It adds unit test coverage in `tests/ci/test_check_dev_env.py` and runs that suite in `.github/workflows/ci.yml`.
It also documents the pinned Fedora 44 container workflow and `--tools-dir .cache/verify-tools` in `AGENTS.md`, `README.md`, and `docs/quality-gates.md`.

## 2. Architectural and Behavioural Analysis

The helper `_resolve_lock_path` now mirrors `tools/vanguard/vanguard/toolchain.py` by replacing `${VANGUARD_TOOLS_DIR}` with the default `.cache/verify-tools` directory.
Failure messages now display resolved filesystem paths instead of raw placeholder strings, and no lockfile or toolchain policy changes occur.
Documentation guides contributors on non-pinned hosts to use `tools/ci_container.py` for authoritative verification or `-DVICTORIOS_SKIP_ENV_CHECK=ON` for local builds.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0[".github/workflows (1 file, +4/-2)"]
    S1["docs & guides (3 files, +25/-0)"]
    S2["tools/check_dev_env.py (1 file, +20/-7)"]
    S3["tests/ci/test_check_dev_env.py (1 file, +121/-0)"]
    Gate["Verification Gates"]
    Commit --> S0
    Commit --> S1
    Commit --> S2
    Commit --> S3
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
```

```mermaid
sequenceDiagram
    autonumber
    participant Dev as Developer or Agent
    participant CMake as CMake Preflight
    participant Env as check_dev_env.py
    participant Out as Preflight Verdict
    Dev->>CMake: Configure VictoriOS build
    CMake->>Env: Check verification/toolchain.lock
    Env->>Env: Expand default VANGUARD_TOOLS_DIR
    Env-->>Out: Report resolved path and hints
    Out-->>Dev: Pass or show remediation steps
```

## 3. Mathematical and Scientific Formulation

Diff-scale statistics across the `6` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 170 - 9 = 161
$$

$$
\mu_L = \frac{170 + 9}{6} = 29.83\ \text{churn/file}
$$

## 4. Quantitative Findings and Visualisations

```mermaid
xychart-beta
    title "Total Line Churn by Area (LOC)"
    x-axis ["tests/ci", "tools", "docs", "ci"]
    y-axis "Changed Lines" 0 --> 140
    bar [121, 27, 25, 6]
```

| Area | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tests/ci` | 1 | +121 | -0 | 121 |
| `tools` | 1 | +20 | -7 | 27 |
| `docs` (`AGENTS.md`, `README.md`, `docs/quality-gates.md`) | 3 | +25 | -0 | 25 |
| `ci` (`.github/workflows/ci.yml`) | 1 | +4 | -2 | 6 |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| `test_check_dev_env.py` | `PASS` | Covers default placeholder expansion and remediation output |
| `test_ci_container.py` | `PASS` | Full `tests/ci` suite (`39/39`) green |
| `ste100` | `PASS` | Simplified Technical English, British English, and SI checks green |

- The `pre-commit` and `pre-push` hooks verify formatting, `code-standards`, `dag`, and full containerised gates inside Podman.

## 6. Risks, Limitations, and Trade-Offs

- Hosts without Fedora 44 pinned binaries still fail `toolchain.lock` preflight unless `-DVICTORIOS_SKIP_ENV_CHECK=ON` is set.
- `provision_tools.py` does not bundle `esbmc`; local hosts must install `esbmc` separately.
- Reverting this commit removes default `${VANGUARD_TOOLS_DIR}` expansion hints and the companion `tests/ci/test_check_dev_env.py` unit test.
