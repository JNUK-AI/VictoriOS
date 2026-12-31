# Engineering Report: Kvm Smp4 Fixes And Sweep

- **Date:** `2026-12-31`
- **Scope:** `11` non-report file(s), `+148` / `-49` lines (`Delta = +99` LOC)

## 1. Executive Summary

This change fixes two `KVM` `-smp 4` bugs and publishes the hardware-accelerated three-profile reliability sweep in Handbook `v1.4.1`.
First, pre-setting Accessed bits in `apGdt` resolves a `W^X` triple-fault under `CR0.WP=1` during Application Processor (`AP`) bring-up.
Second, synchronising thread/fork slot state transitions under `signalLock` prevents `reclaimPendingAddressSpaces()` from stealing newly reserved slots.
All `10/10` `extreme_assurance` `-smp 4` stress runs and all `6/6` `KVM` sweep cells (`34/34` benchmarks each) passed cleanly.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["kernel (5 files, +94/-47)"]
    Commit --> S0
    S1["docs (5 files, +53/-2)"]
    Commit --> S1
    S2["(root) (1 files, +1/-0)"]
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

Two state invariants govern the fixes under concurrent `x86_64` symmetric multiprocessing (`SMP`).

1. **Read-only `GDT` descriptor invariant:** Every active descriptor in `apGdt` has Accessed bit `A = 1` before `CR0.PG = 1` and `CR0.WP = 1`. Hardware therefore performs zero writes to the read-only trampoline page `0x8000`, preserving `W^X`.
2. **Slot reservation invariant:** Reserved slots never keep `state == Exited` outside `signalLock`. Reclamation clears `used[i]` only after removing the scheduler entry.

For benchmark comparisons, each ratio reports $R = M_{\text{profile}} / M_{\text{performance}}$ from `runs=3` medians under `QEMU 10.0.13` `KVM`.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 148 - 49 = 99
$$

$$
\mu_L = 17.91\ \text{LOC/file}, \qquad \sigma_L = 27.70\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for kvm-smp4-fixes-and-sweep](figures/2026-12-31-kvm-smp4-fixes-and-sweep-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["kernel", "docs", "(root)"]
    y-axis "Changed Lines" 0 --> 150
    bar [141, 55, 1]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `kernel` | 5 | +94 | -47 | 141 |
| `docs` | 5 | +53 | -2 | 55 |
| `(root)` | 1 | +1 | -0 | 1 |

## 5. Verification Evidence

- `cmake --build build`: exit `0` (`kernel.elf` and `victorios-esp.img`).
- `KVM` `-smp 4` boot self-tests: `SMP CPUs online: 4/4`, `SMP TLB shootdown: OK`, and `SMP IPI + SpinLock: OK`.
- `KVM` `-smp 4` `extreme_assurance` stress test: `10/10` runs passed (`rc=33`, `passed=34 failed=0`, zero timeout warnings).
- `python3 tools/bench_reliability_sweep.py --smp-list 1,4 --runs 3 --skip-selftests --kvm`: exit `0` (`56 s`, all `6/6` cells `34/34` passed).
- `make -C docs/handbook`: exit `0` (`27` pages, `704.68 kB`, zero LaTeX errors or undefined references).
- Host `CTest` subset: `6/7` passed (`host_unit_tests` `0.40 s`, `qemu_smp4_boot_test` `7.49 s`, `doxygen_coverage_check` `211.48 s`, `ste100_style_check` `4.28 s`, `module_dag_check` `0.25 s`, `code_standards_check` `77.28 s`).
- Host `webkit_format_check` uses Debian `clang-format` 19; files were formatted via the pinned Fedora 44 container `clang-format`.
- Full verification gates (`sysml-verify`, formal proofs, coverage, and sanitisers) run via the Fedora 44 container `pre-commit` and `pre-push` hooks.

## 6. Risks, Limitations, and Trade-Offs

- **Host vs container toolchain:** Debian host `clang-format` 19 rejects `SpaceInEmptyBraces`, and host `clang` differs from the Fedora 44 `toolchain.lock` digest. Container hooks remain the authoritative gate.
- **Serial framing overhead:** Short `KVM` benchmarks include roughly `2 ms` of serial framing, so `cycles/op` ratios measure hardware overhead more accurately than wall ratios.
- **Rollback strategy:** Reverting this commit restores prior `apGdt`, slot reclamation, and Handbook `v1.4.0` behaviour without altering on-disk formats.
