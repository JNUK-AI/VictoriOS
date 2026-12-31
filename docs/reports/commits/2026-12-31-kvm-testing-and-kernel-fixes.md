# Engineering Report: Kvm Testing And Kernel Fixes

- **Date:** `2026-12-31`
- **Scope:** `17` non-report file(s), `+347` / `-216` lines (`Delta = +131` LOC)

## 1. Executive Summary

This change adds opt-in Kernel-based Virtual Machine (`KVM`) support across all six `QEMU` integration suites and both `POSIX` compliance runners.
It also fixes three real kernel bugs that `KVM` testing exposed under symmetric multiprocessing (`SMP`) and high memory.
First, adding `hlt` backoff prevents fast-CPU spin exhaustion in voted Inter-Process Communication (`IPC`) waits before `vfs.elf` finishes startup.
Second, locking six runtime serial banners via `writeKernelConsole()` stops byte-level `COM1` interleaving under `-smp 4`.
Third, allocating dynamic quarantine bitmaps directly from the Physical Memory Manager (`PMM`) removes aliasing above `2 GB`.
All `18/18` fault-injection scenarios, all `4/4` driver benchmark cells, `-smp 8`/`-smp 16` boots, and `3 GB`/`4 GB` boots passed under `KVM`.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["tests (7 files, +293/-201)"]
    Commit --> S0
    S1["kernel (8 files, +28/-14)"]
    Commit --> S1
    S2["tools (2 files, +26/-1)"]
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

Three state invariants govern the kernel fixes under hardware-accelerated `x86_64` `SMP` and split physical memory maps.

1. **Voted-`IPC` wait invariant:** When no peer thread is runnable under `IF=1`, waits execute `hlt` after `spin >= 256` (readiness) or `spin >= 4096` (lock). Fast CPUs wait up to $5\ \text{s}$ ($500$ ticks) instead of exhausting spins in `15 ms`.
2. **Serial console invariant:** Every runtime `SMP` banner acquires `consoleLock` (`L7_HardwareIo`) before writing bytes to `COM1`. Concurrent user `sysWriteDebug` and kernel logs never interleave.
3. **Quarantine bitmap invariant:** When `needBytes > 65536`, `attachEdacQuarantine()` allocates `needPages` directly from `PMM`. Thus the bitmap ranges satisfy $B_{\text{pmm}} \cap B_{\text{q}} = \emptyset$.

For dynamic quarantine sizing without overflow-prone ceiling division:

$$
P_{\text{q}} = \left\lfloor \frac{N_{\text{bytes}}}{4096} \right\rfloor + \mathbb{I}(N_{\text{bytes}} \bmod 4096 \neq 0)
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 347 - 216 = 131
$$

$$
\mu_L = 33.12\ \text{LOC/file}, \qquad \sigma_L = 36.57\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for kvm-testing-and-kernel-fixes](figures/2026-12-31-kvm-testing-and-kernel-fixes-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["tests", "kernel", "tools"]
    y-axis "Changed Lines" 0 --> 500
    bar [494, 42, 27]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tests` | 7 | +293 | -201 | 494 |
| `kernel` | 8 | +28 | -14 | 42 |
| `tools` | 2 | +26 | -1 | 27 |

## 5. Verification Evidence

- `cmake --build build`: exit `0` (`kernel.elf` and `victorios-esp.img`).
- `bench_drivers.py --kvm`: `platform` (`-smp 1`: `13/13`, `3983.2 ms`; `-smp 4`: `13/13`, `3517.2 ms`) and `i210` (`-smp 1`: `10/10`, `2169.0 ms`; `-smp 4`: `10/10`, `2211.4 ms`).
- `tests/qemu/` under `--kvm`: `test_boot.py`, `test_smp_boot.py` (`-smp 4`, `-smp 8`, `-smp 16`), `test_xcu_utilities.py --smp 4`, `test_i210_net.py` (`-smp 1`, `-smp 4`), and `test_platform_drivers.py` all passed.
- `test_fault_injection.py build --kvm --jobs 2`: exit `0` (`37 s`, all `18` live `-smp 4` scenarios passed).
- `verify_posix_compliance.py --smp 4 --kvm`: `ansi` `65/65`, `posix` `126/127`, `posix2024_shell` `3/3`, `posix2024_xcu` `15/15`; `posix/042_uid_gid` is a pre-existing test ordering defect.
- `verify_posix_conformance.py --issue8 --smp 4 --kvm`: `3/3` passed.
- `run_qemu.py --self-test --kvm --smp 4`: `--memory 3G` and `4G` passed (`12 s`); `--cpu host,-pcid` and `--cpu host,-smap,-smep,-umip` passed (`12 s`).
- Tiny Code Generator (`TCG`) regressions: `test_smp_boot.py build` and `test_platform_drivers.py build` passed.
- Host `CTest` subset: `host_unit_tests` (`0.19 s`), `ste100_style_check` (`4.29 s`), `module_dag_check` (`0.25 s`), and `code_standards_check` (`77.05 s`) passed (`4/4`).

## 6. Risks, Limitations, and Trade-Offs

- **Pre-existing `POSIX` test defect:** `tests/posix/posix/042_uid_gid.c` calls `setuid(1000)` before `setgid(1000)`. Returning `EPERM` matches `POSIX.1-2024`, so this change leaves that test intact.
- **File-size ceilings:** `KernelVotedVfs.cpp` (`797` lines), `KernelVotedPosix.cpp` (`798` lines), and `KernelEdac.cpp` (`798` lines) remain within the `800`-line limit.
- **Untested `KVM` regions:** Network-fetched external suites (`libc-test` and Open `POSIX`), physical `VFIO` passthrough, `#MC` injection, and multi-minute soak runs remain pending.
- **Rollback strategy:** Reverting this commit restores prior spin loops, unlocked banners, quarantine lookup, and `TCG`-only test scripts without changing on-disk formats.
