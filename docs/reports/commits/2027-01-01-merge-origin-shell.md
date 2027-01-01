# Engineering Report: Merge Origin Shell

- **Date:** `2027-01-01`
- **Scope:** `89` non-report file(s), `+13465` / `-176` lines (`Delta = +13289` LOC)

## 1. Executive Summary

This merge integrates `origin/shell` (`32d71f3`) into `jervis` (`0bca583`) from common ancestor `472c3f0`.
It adds the `lineedit` interactive library, the `vsh` modern shell, macOS `arm64` host build support, and associated `SysML` models, proofs, fuzzers, and tests.
It keeps every security, Bosun, Herald, Tier `T8`, `KVM`, and parallel verification change already on `jervis`.
All `OVMF` local and Homebrew fallbacks were centralised inside `tests/qemu/qemu_kvm.py` to remove duplicate helpers across six `QEMU` test scripts.
`userspace/programs/CMakeLists.txt`, `models/sysml/architecture/system.sysml`, and `vanguard.toml` register `herald`, `bosun`, `lineedit`, and `vsh` together.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (66 files, +12897/-120)"]
    Commit --> S0
    S1["(root) (3 files, +206/-13)"]
    Commit --> S1
    S2[".agents (2 files, +199/-0)"]
    Commit --> S2
    S3["tools (7 files, +121/-26)"]
    Commit --> S3
    S4["tests (9 files, +29/-11)"]
    Commit --> S4
    S5["include (1 files, +8/-5)"]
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

The merge preserves acyclic module boundaries (`ModuleDagSpec`), `SysML` v2 traceability, and cross-platform `OVMF` resolution without duplicating definitions.

Let $F_{\text{head}}$ and $F_{\text{shell}}$ be the changed file sets since `472c3f0`:

$$
|F_{\text{head}} \cap F_{\text{shell}}| = 15
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 13465 - 176 = 13289
$$

$$
\mu_L = 153.27\ \text{LOC/file}, \qquad \sigma_L = 217.43\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for merge-origin-shell](figures/2027-01-01-merge-origin-shell-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "(root)", ".agents", "tools", "tests", "include"]
    y-axis "Changed Lines" 0 --> 13020
    bar [13017, 219, 199, 147, 40, 13]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 66 | +12897 | -120 | 13017 |
| `(root)` | 3 | +206 | -13 | 219 |
| `.agents` | 2 | +199 | -0 | 199 |
| `tools` | 7 | +121 | -26 | 147 |
| `tests` | 9 | +29 | -11 | 40 |
| `include` | 1 | +8 | -5 | 13 |
| `models` | 1 | +5 | -1 | 6 |

## 5. Verification Evidence

| Command / Gate | Result | Notes |
| :--- | :--- | :--- |
| `unittest tests/ci/test_ci_container.py` | PASS (`13/13`) | `0.069 s` |
| `vanguard.py dag .` | PASS | Acyclic graph verified |
| `tools/verify_tier8_ctmc.py --check` | PASS | `55` checks verified |
| `vanguard.py ste100 . build` | PASS | `974` files, `54435` sentences checked |
| Podman `pre-commit` & `commit-msg` | Pending commit | Full format, style, `MISRA`, `DAG`, and report gates |
| Podman `pre-push` (`origin` & `debserver-mini`) | Pending push | Full build, sanitisers, coverage, `Doxygen`, and `sysml-verify` |

## 6. Risks, Limitations, and Trade-Offs

- **Duplicate `SysML` cleanup:** Collapsed the auto-merged duplicate `ExternalUserspacePrograms` definition in `models/sysml/architecture/system.sysml` into one unified block.
- **Compiler portability:** Preserved `clang++`, `doxygen`, and Homebrew hints from `origin/shell` alongside the pinned Fedora 44 `toolchain.lock`.
- **Parallel verification:** Retained all `vanguard.toml` worker counts, caches, and `CMakeLists.txt` `PROCESSORS` weights alongside new `lineedit` and `vsh` targets.
- **Rollback strategy:** Reverting the merge commit restores `0bca583` without rewriting either parent branch history.
- **Fuzzer and `ASan` linkage:** Added direct `.cpp` includes to `fuzz_lineedit.cpp` and `fuzz_vsh.cpp`, and added `SafeIo.cpp` to `lineedit_asan_tests` and `vsh_asan_tests`.
