# Engineering Report: Enable `CPP-TS-001` Static Lock-Ownership Analysis

- **Date:** `2026-12-30`
- **Scope:** `13` non-report file(s), `+128` / `-52` lines (`Delta = +76` LOC)

## 1. Executive Summary

This change adds Clang thread-safety capability annotations to `include/victorios/smp/SpinLock.hpp` and annotates nine lock-owned fields inside `kernel/KernelInternal.hpp`.
It enables `-Wthread-safety` across all freestanding Clang targets in `CMakeLists.txt` and sets `enforce_clang_thread_safety = true` (`CPP-TS-001`) in `vanguard.toml`.
The compiler immediately surfaced two unlocked accesses (`edacKernelCanary` and `smpTestSharedCounter`) and two implicit lock-precondition helpers (`publishVdsoClockUnlocked` and `reclaimUnusedClientSlotsUnlocked`).
All four sites now enforce lock ownership statically, and `ESC-2026-002` transitions to `validated` and `prevented`.
All `451/451` host tests, all four `QEMU` suites, `ESBMC` (`spinlock_bmc.cpp`), `doxygen_docs`, GCC `gcov` coverage, and `code-standards` (`findings=0`) passed.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["kernel (7 files, +36/-23)"]
    Commit --> S0
    S1["include (1 files, +40/-18)"]
    Commit --> S1
    S2["tests (1 files, +33/-0)"]
    Commit --> S2
    S3["(root) (3 files, +11/-6)"]
    Commit --> S3
    S4["verification (1 files, +8/-5)"]
    Commit --> S4
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
    S4 --> Gate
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

Let $F$ denote the set of annotated shared fields in `KernelState` with owning lock mapping $\ell(f) \in L$.
Clang thread-safety analysis checks every access site $a$ to field $f \in F$ against the statically held capability set $H(a)$:

$$
\text{safe}(a) \iff \ell(f) \in H(a), \qquad \forall f \in F,\ \forall a \in \text{accesses}(f)
$$

Passing `KernelState& st` explicitly to `publishVdsoClockUnlocked` and `reclaimUnusedClientSlotsUnlocked` aligns exact capability identity under `-Wthread-safety-precise`.
This eliminates all unlocked and mismatched-expression accesses ($|\{a : \neg\text{safe}(a)\}| = 0$) while leaving `GCC`, `Doxygen`, and `ESBMC` builds unchanged via empty macro fallbacks.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 128 - 52 = 76
$$

$$
\mu_L = 13.85\ \text{LOC/file}, \qquad \sigma_L = 15.01\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for enable-cpp-ts-001-thread-safety](figures/2026-12-30-enable-cpp-ts-001-thread-safety-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["kernel", "include", "tests", "(root)", "verification"]
    y-axis "Changed Lines" 0 --> 60
    bar [59, 58, 33, 17, 13]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `kernel` | 7 | +36 | -23 | 59 |
| `include` | 1 | +40 | -18 | 58 |
| `tests` | 1 | +33 | -0 | 33 |
| `(root)` | 3 | +11 | -6 | 17 |
| `verification` | 1 | +8 | -5 | 13 |

## 5. Verification Evidence

| Command | Exit Code | Result | Metric / Timing |
| :--- | ---: | :--- | :--- |
| `cmake --build build && cmake --build build --target doxygen_docs` | 0 | `PASS` | `25/25` targets (`-Wthread-safety -Werror`) + Doxygen XML |
| `./build/victorios_host_tests` | 0 | `PASS` | `451/451` tests (`0.228 s`) |
| `esbmc --z3 --std c++23 -I include verification/bmc/spinlock_bmc.cpp` | 0 | `PASS` | `40/40` properties (`0.165 s` BMC) |
| `test_boot.py` / `test_smp_boot.py` / `test_fault_injection.py` / `test_xcu_utilities.py` | 0 | `PASS` | All `4/4` `QEMU` suites |
| `python3 tools/vanguard/vanguard.py code-standards . build` | 0 | `PASS` | `python=33, cpp=200, exemptions=519, findings=0` |
| `python3 tools/vanguard/vanguard.py escape-check .` | 0 | `PASS` | `3` records (`vanguard=2118de54f874`) |
| `python3 tools/vanguard/vanguard.py assurance-debt .` | 0 | `PASS` | `58` items, `blockers=0` |
| `python3 tools/vanguard/vanguard.py ste100 . build` | 0 | `PASS` | `411` files, `32706` sentences |
| `python3 tools/vanguard/vanguard.py dag .` | 0 | `PASS` | Acyclic `ModuleDagSpec` verified |
| `python3 tools/vanguard/vanguard.py coverage . build` | 0 | `PASS` | `93.1%` lines, `96.8%` functions, `78.3%` branches |

## 6. Risks, Limitations, and Trade-Offs

- **Scope of annotations:** Nine high-value `KernelState` fields carry `VICTORIOS_GUARDED_BY` today; broader coverage (`scheduler`, `objectTable`, `signalTables`) requires incremental follow-up annotations.
- **Conditional guard boundary:** `OptionalPreDisabledLockGuard` carries `VICTORIOS_NO_THREAD_SAFETY_ANALYSIS` because Clang cannot track runtime `bool acquire` branches statically.
- **Exemption margin:** Ten function-like attribute macros in `SpinLock.hpp` carry `MISRA-M23-007` exemptions (raising audited exemptions from `509` to `519`).
- **Rollback:** Setting `enforce_clang_thread_safety = false` disables `CPP-TS-001` without reverting lock fixes.
