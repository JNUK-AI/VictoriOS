# Engineering Report: Lineedit And Vsh Security Hardening

- **Date:** `2026-12-31`
- **Scope:** `27` non-report file(s), `+1404` / `-220` lines (`Delta = +1184` LOC)

## 1. Executive Summary

This commit remediates all twelve security audit findings (**F-01** through **F-12**) across `userspace/libs/lineedit/` and `userspace/programs/vsh/`.
It adds the `SafeIo` module for non-blocking regular-file reads, mode `0600` atomic writes, constant-time digest checks, and terminal sanitisation.
The `vsh` evaluator flattens `&&`/`||` and field-access chains iteratively and shares one cumulative step budget across nested loops.
Pipeline handling retries interrupted calls, sets close-on-exec flags, rejects unsupported builtin stderr redirections, and inherits non-interactive stage-0 input.
Thirteen targeted regression tests, expanded `libFuzzer` harnesses, and `tcb_assumptions.md` documents accompany the fixes.

## 2. Architectural and Behavioural Analysis

All changes remain strictly within `userspace/libs/lineedit/` and `userspace/programs/vsh/` with zero core operating system back-dependencies.
`SysML` v2 requirements `VICTORIOS-LINEEDIT-023` through `026`, `VICTORIOS-VSH-032`, and `VICTORIOS-VSH-033` trace every new helper and guard.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace/libs/lineedit (17 files, +884/-152)"]
    S1["userspace/programs/vsh (10 files, +520/-68)"]
    Commit --> S0
    Commit --> S1
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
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

For an untrusted file read with maximum bound $B_{\max}$ and observed regular size $S_{\text{file}}$, `SafeIo` permits reading only when:

$$
0 \le S_{\text{file}} \le B_{\max}, \qquad \sum_{i} n_i \le B_{\max}
$$

For an evaluation step budget $K_{\max} = 200000$, total statement and loop-iteration steps satisfy:

$$
S_{\text{eval}} \le K_{\max}
$$

Diff-scale statistics across the `27` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 1404 - 220 = 1184
$$

$$
\mu_L = 60.15\ \text{churn/file}
$$

## 4. Quantitative Findings and Visualisations

```mermaid
xychart-beta
    title "Total Line Churn by Component (LOC)"
    x-axis ["lineedit", "vsh"]
    y-axis "Changed Lines" 0 --> 1100
    bar [1036, 588]
```

| Component | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace/libs/lineedit` | 17 | +884 | -152 | 1036 |
| `userspace/programs/vsh` | 10 | +520 | -68 | 588 |

| Audit ID | Remediation Summary |
| :--- | :--- |
| **F-01** | Iterative `evalAndOr` and `evalFieldAccess` remove unbounded stack recursion. |
| **F-02** | `sanitiseTerminalText` strips `C0`, `DEL`, and `UTF-8` `C1` control sequences on terminals. |
| **F-03** | Non-blocking `O_NONBLOCK` + `S_ISREG` + bounded reads eliminate named-pipe (`FIFO`) hangs and unbounded loads. |
| **F-04** | `defaultConfig` leaves persistence paths empty when `HOME` is unset or empty. |
| **F-05** | `writeFileAtomicPrivate` persists state files with mode `0600` via `fsync` and atomic `rename`. |
| **F-06** | `EnvGuard` validates environment variable names and rolls back on partial failure. |
| **F-07** | `PluginHost` catches `std::exception` in both `loadPlugin` and `invokeHook`. |
| **F-08** | `Pipeline` retries `EINTR`, fixes `dup2` descriptor equality, and rejects builtin stderr redirections. |
| **F-09** | `Evaluator` enforces cumulative `kMaxEvalSteps` and shares `std::shared_ptr<const AstProgram>`. |
| **F-10** | `constantTimeEquals` replaces short-circuiting digest equality comparisons. |
| **F-11** | Stage `0` inherits parent standard input even in non-interactive `-c` mode. |
| **F-12** | `isSafeRcFile`, `FD_CLOEXEC`, `O_CLOEXEC`, and `historyLimit <= 100000` harden startup and descriptors. |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| `lineedit_tests` | `PASS` | `19/19` unit and security regression tests |
| `vsh_tests` | `PASS` | `21/21` unit and security regression tests |
| Sanitiser suite (`ASan`/`UBSan`/overflow) | `PASS` | `2/2` (`lineedit_tests` `0.07 s`, `vsh_tests` `0.47 s`) |
| `fuzz_lineedit` (`5,000` runs) | `PASS` | `cov: 86`, `ft: 148`, `corp: 32/302b`, `0` crashes |
| `fuzz_vsh` (`5,000` runs) | `PASS` | `cov: 196`, `ft: 472`, `corp: 56/307b`, `0` crashes |
| Live adversarial checks | `PASS` | `SIGINT`, `reset`, `256 kB` stdin pipe, `FIFO` `cd` |
| `static_security` | `PASS` | `75` files scanned (`0.043 s`), `0` findings |
| `Z3` SMT and `TLC` TLA+ | `PASS` | All safety proofs `unsat`; `0` model errors |
| `doxygen` / `ste100` / `dag` | `PASS` | `0` warnings, `849` files, acyclic graph |
| `code-standards` (`lineedit`, `vsh`) | `PASS` | `0` findings in both components |
| `syster` traceability (`lineedit`, `vsh`) | `PASS` | `0` orphans, `0` fan-out violations |

- `clang-format --dry-run --Werror` passed on all modified and added C++ files.
- Full operating system verification did not run during host-scoped checks; `pre-push` enforces full verification inside Podman.

## 6. Risks, Limitations, and Trade-Offs

- Builtin stderr redirections (`2>`, `2>&1`) fail closed with status `2` instead of running silently.
- `~/.vshrc` files that are group-writable, world-writable, non-regular, or foreign-owned are skipped with a warning.
- Reverting this commit removes `SafeIo` and the **F-01** through **F-12** hardenings without affecting `/bin/sh`.
