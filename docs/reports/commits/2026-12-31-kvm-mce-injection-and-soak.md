# Engineering Report: Kvm Mce Injection And Soak

- **Date:** `2026-12-31`
- **Scope:** `14` non-report file(s), `+922` / `-33` lines (`Delta = +889` LOC)

## 1. Executive Summary

This change closes the remaining Kernel-based Virtual Machine (`KVM`) fault-injection, soak, and external conformance gaps.
It adds live `#MC` machine-check injection tests via `QEMU` Machine Protocol (`QMP`) and a `180 s` symmetric multiprocessing (`SMP`) `extreme_assurance` soak harness.

Testing exposed and fixed five real defects across the kernel, `libc`, and shell.
First, Application Processors (`AP`) never enabled `CR4.MCE`, causing silent resets on injected `#MC` faults.
Second, Ring-3 dispatch converted `#NMI`, `#DF`, and `#MC` into `SIGSEGV`.
Third, broadcast `#MC` logging lacked atomic serialisation.
Fourth, voted-proxy spin caps exhausted prematurely under fast `KVM` CPUs.
Fifth, `xcu_sh` discarded `waitpid()` return values and left children unreaped.

All `3/3` `#MC` scenarios passed under both `KVM` and Tiny Code Generator (`TCG`).
The `180 s` `-smp 4` `extreme_assurance` soak completed `563/563` waves (`2,875,578` voted commits, zero leaks or errors).
The full `--smp 4 --kvm` external `POSIX.1-2024` conformance run passed `1,936/1,957` non-skipped tests (`98.9%`) and recorded `21` follow-up items.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["tools (1 files, +534/-0)"]
    Commit --> S0
    S1["tests (2 files, +320/-0)"]
    Commit --> S1
    S2["kernel (5 files, +33/-17)"]
    Commit --> S2
    S3["ports (1 files, +14/-6)"]
    Commit --> S3
    S4["include (1 files, +7/-8)"]
    Commit --> S4
    S5["(root) (1 files, +6/-0)"]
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

Three invariants govern the `#MC` hardening and voted-proxy concurrency fixes.

1. **Fatal-exception rejection invariant:** `mapUserExceptionToSignal()` rejects non-user hardware vectors `{2, 8, 18}` with `false` and zeroed outputs. Thus Ring-3 execution never converts `#NMI`, `#DF`, or `#MC` into `SIGSEGV`.
2. **Broadcast `#MC` serialisation invariant:** `g_mcePanicClaimed` enforces atomic single-winner claim via `__atomic_exchange_n`. Only one CPU prints the `[VICTORIOS] #MC` record and invokes `shutdownWithExitCode()`.
3. **Voted-proxy spin bound invariant:** Raising the three lock spin caps to `4,000,000` keeps static bounds and the `2.0 s` wall guard. Fast `KVM` CPUs no longer exhaust spins in `15 ms` before waiting threads finish.

The fatal-vector mask used inside `DispatchGuards.hpp` is:

$$
M_{\text{fatal}} = 2^{2} + 2^{8} + 2^{18} = 262404
$$

For the two-level soak script layout (`N = 563` waves with batch size `B = 10`), each script file stays well below `xcu_sh`'s `16,384`-byte buffer:

$$
N_{\text{batches}} = \left\lfloor \frac{N}{B} \right\rfloor = 56, \qquad N_{\text{rem}} = N \bmod B = 3
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 922 - 33 = 889
$$

$$
\mu_L = 68.21\ \text{LOC/file}, \qquad \sigma_L = 151.27\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for kvm-mce-injection-and-soak](figures/2026-12-31-kvm-mce-injection-and-soak-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["tools", "tests", "kernel", "ports", "include", "(root)"]
    y-axis "Changed Lines" 0 --> 540
    bar [534, 320, 50, 20, 15, 6]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tools` | 1 | +534 | -0 | 534 |
| `tests` | 2 | +320 | -0 | 320 |
| `kernel` | 5 | +33 | -17 | 50 |
| `ports` | 1 | +14 | -6 | 20 |
| `include` | 1 | +7 | -8 | 15 |
| `(root)` | 1 | +6 | -0 | 6 |
| `verification` | 1 | +3 | -1 | 4 |
| `libc` | 1 | +4 | -0 | 4 |
| `models` | 1 | +1 | -1 | 2 |

## 5. Verification Evidence

- `cmake --build build`: exit `0` (`19/19` targets rebuilt cleanly after the voted-proxy and `waitpid` fixes).
- `tests/qemu/test_mce_injection.py build --kvm`: exit `0` (`3/3`: `bsp_timer_uc`, `ap_mem_uc`, `broadcast_cache_uc`).
- `tests/qemu/test_mce_injection.py build` (`TCG`, `-cpu Haswell`): exit `0` (`3/3`).
- `tools/soak_kvm_extreme.py build --smp 4 --kvm --duration-s 180`: exit `0` (`563/563` waves, `188 s` guest uptime, `median_wave_s = 0.329 s`, `max_wave_s = 1.453 s`).
- Soak telemetry: `TrackedPages` `340..352`, `active_procs` `3..4`, `MemFree` `483,328..485,376 kB`, `ScrubbedPages = 571,645`, `VotedCommits = 2,875,578`, zero errors or failovers.
- `tools/verify_posix_conformance.py --all --smp 4 --kvm`: `posix-2024-issue8` `3/3`, `libc-test-api` `77/79`, `libc-test-functional` `69/71`, `libc-test-math` `196/199`, `libc-test-regression` `64/68`, `open-posix` `1,527` passed (`22` skipped, `1` build-only, `5` failed, `5` timed out).
- `CTest` subset: `host_unit_tests` (`0.19 s`), `qemu_mce_injection_test` (`7.46 s`), `doxygen_coverage_check` (`221.30 s`), `ste100_style_check` (`4.29 s`), `module_dag_check` (`0.25 s`), and `code_standards_check` (`89.59 s`) passed (`6/6`).
- `KVM` regressions: `test_smp_boot.py build --kvm` and `test_fault_injection.py build --kvm --jobs 2` passed (`49 s` combined with `test_mce_injection.py`).
- Pinned Fedora 44 container: `clang-format --dry-run --Werror` passed on all `9` modified C/C++ source and test files.
- Container formal audits: `syster` validated `52` files, traceability passed `1,528` requirements with zero orphans, and `ESBMC` proved `verification/bmc/dispatch_guards_bmc.cpp` (`3.708 s`).

## 6. Risks, Limitations, and Trade-Offs

- **External `POSIX.1-2024` follow-ups (`21` items):** Eleven `libc-test` and ten `open-posix` tests failed or timed out under `--smp 4 --kvm`.
  - `libc-test-api` (`2`): `stdlib` (`WEXITSTATUS`) and `string` (`strcoll_l`).
  - `libc-test-functional` (`2`): `ipc_msg` (`msgrcv` `msgsize==0`) and `setjmp` (stack protector).
  - `libc-test-math` (`3`): `fdim`, `fdimf`, and `fdiml` (`INEXACT` flag).
  - `libc-test-regression` (`4`): `malloc-brk-fail`, `malloc-oom`, `pthread_create-oom`, and `setenv-oom` (`vmfill`).
  - `open-posix` `FAIL` (`5`): `mq_timedsend/12-1`, `pthread_attr_setschedpolicy/2-1`, `pthread_create/1-6`, `pthread_rwlock_unlock/3-1`, and `aio_write/2-1`.
  - `open-posix` `TIMEOUT` (`5`): `mq_timedsend/5-2`, `pthread_cond_wait/2-3`, `pthread_create/14-1`, `pthread_detach/4-3`, and `sched_setparam/2-1`.
- **Pre-existing formatting outside edited lines:** `verification/bmc/dispatch_guards_bmc.cpp` keeps pre-existing assignment alignment outside lines `96..106`.
- **Hardware scope:** Physical `VFIO` passthrough remains out of scope for virtualised `KVM` testing.
- **Rollback strategy:** Reverting this commit restores prior `CR4.MCE`, exception mapping, spin bounds, `waitpid` handling, and test scripts without changing on-disk formats.
