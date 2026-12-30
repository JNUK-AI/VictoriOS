# Engineering Report: Vanguard `2118de5` Submodule Bump and `MISRA-M23-044` Enforcement

- **Date:** `2026-12-30`
- **Scope:** `8` non-report file(s), `+39` / `-33` lines (`Delta = +6` LOC)

## 1. Executive Summary

This commit advances `tools/vanguard` to `2118de5` and enables `forbid_maybe_unused_call_discard = true` (`MISRA-M23-044`) in `vanguard.toml`.
The preceding commit (`5604887`) added live Active-Standby `(1, 1, 1)` `drv.elf` failover, extracted `StandbyFailover.hpp`, fixed 12 correctness findings, updated handbook `v1.2.0`, and recorded `ESC-2026-001` through `ESC-2026-003`.
This commit closes `ESC-2026-001` as `validated` and `prevented`, updates `ESC-2026-002` to reference `CPP-TS-001`, and remediates all `25` `MISRA-M23-044` findings plus two extra checks (`configureGroup`, `beginOrExtend`).
Seven silent returns now fail closed or propagate directly into self-test verdicts, while `18` intentional best-effort cleanups carry explicit `MISRA-M23-044` exemptions.
`kernel/KernelEdac.cpp` shrank from `799` to `794` lines (`CC-009` compliant).
All `450/450` host tests, `qemu_fault_injection_test`, `doxygen_docs`, `code-standards` (`findings=0`), `escape-check`, `assurance-debt`, `ste100`, and `dag` passed.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["kernel (3 files, +30/-26)"]
    Commit --> S0
    S1["verification (2 files, +6/-6)"]
    Commit --> S1
    S2["tools (1 files, +1/-1)"]
    Commit --> S2
    S3["include (1 files, +1/-0)"]
    Commit --> S3
    S4["(root) (1 files, +1/-0)"]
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

Let $C$ denote the set of `[[maybe_unused]]` local declarations initialised directly from function or method calls across $N$ C++ files.
Previously, `MISRA-M23-039` (`forbid_void_cast_calls`) checked only explicit `(void)` and `static_cast<void>` casts, allowing $|C| = 25$ unchecked call results to pass.
With `forbid_maybe_unused_call_discard = true`, the total unexempted discarded-call count satisfies:

$$
U = \big|\{d \in C : \neg \text{checked}(d) \land \neg \text{exempt}(d)\}\big| = 0
$$

The remediation converts $k = 9$ silent returns into checked transitions.
It annotates $e = 18$ intentional best-effort cleanups (raising audited exemptions from `491` to `509`):

$$
|C_{\text{total}}| = k + e = 9 + 18 = 27
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 39 - 33 = 6
$$

$$
\mu_L = 9.00\ \text{LOC/file}, \qquad \sigma_L = 12.43\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for vanguard-2118de5-and-misra-m23-044](figures/2026-12-30-vanguard-2118de5-and-misra-m23-044-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["kernel", "verification", "tools", "include", "(root)"]
    y-axis "Changed Lines" 0 --> 60
    bar [56, 12, 2, 1, 1]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `kernel` | 3 | +30 | -26 | 56 |
| `verification` | 2 | +6 | -6 | 12 |
| `tools` | 1 | +1 | -1 | 2 |
| `include` | 1 | +1 | -0 | 1 |
| `(root)` | 1 | +1 | -0 | 1 |

## 5. Verification Evidence

| Command | Exit Code | Result | Metric / Timing |
| :--- | ---: | :--- | :--- |
| `cmake --build build && cmake --build build --target doxygen_docs` | 0 | `PASS` | `25/25` build targets + Doxygen XML |
| `./build/victorios_host_tests` | 0 | `PASS` | `450/450` tests (`0.183 s`) |
| `python3 tests/qemu/test_fault_injection.py build` | 0 | `PASS` | `-smp 4`, chronological marker order |
| `python3 tools/vanguard/vanguard.py code-standards . build` | 0 | `PASS` | `python=33, cpp=200, exemptions=509, findings=0` |
| `python3 tools/vanguard/vanguard.py escape-check .` | 0 | `PASS` | `3` records (`vanguard=2118de54f874`) |
| `python3 tools/vanguard/vanguard.py assurance-debt .` | 0 | `PASS` | `58` items, `blockers=0` |
| `python3 tools/vanguard/vanguard.py ste100 . build` | 0 | `PASS` | `410` files, `32675` sentences |
| `python3 tools/vanguard/vanguard.py dag .` | 0 | `PASS` | Acyclic `ModuleDagSpec` verified |

On commit `5604887`, `12/14` CTest gates passed.
`host_coverage_check` reached `93.1%` lines, `96.8%` functions, and `78.3%` branches.
`host_sanitisers_and_fuzz_check` passed `70/70` files and `2 x 5000` `libFuzzer` runs.
`test_matrix_check` passed `12/12` gates (`11/11` categories, `0` waivers).
The `ESBMC` harness `redundancy_group_bmc.cpp` passed normally and failed under `VANGUARD_VACUITY_PROBE`.
The `extreme_assurance` `kernel.elf` build passed (`30/30` targets).

## 6. Risks, Limitations, and Trade-Offs

- **Host toolchain mismatch:** This Debian host runs `Clang 19.1.7` and `clang-format 19.1.7`, while `toolchain.lock` pins Fedora 44 `Clang 22.1.8`. Run `webkit_format_check` and `sysml_verify` on the pinned host before release.
- **`CPP-TS-001` adoption:** Vanguard `2118de5` ships `enforce_clang_thread_safety`, but VictoriOS keeps it off until `SpinLock.hpp` and `KernelInternal.hpp` carry Clang capability annotations.
- **Line-count margin:** `kernel/KernelEdac.cpp` sits at `794/800` lines; future `EDAC` features need a separate file with `SysML` tracing first.
- **Rollback:** Setting `forbid_maybe_unused_call_discard = false` in `vanguard.toml` disables the new lexical gate without reverting code fixes.
