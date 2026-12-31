# Engineering Report: Add Driver Microbenchmark Suite

- **Date:** `2026-12-31`
- **Scope:** `4` non-report file(s), `+1001` / `-1` lines (`Delta = +1000` LOC)

## 1. Executive Summary

This change adds a dedicated driver microbenchmark suite and repairs detached worktree comparison builds in the core operating system benchmark runner.

The suite covers 13 baseline operations across Advanced Host Controller Interface (`AHCI`) storage, networking, and input polling. It also benchmarks Reliability, Availability, and Serviceability (`RAS`) telemetry and High Definition Audio (`HDA`). It auto-detects NVIDIA `GK107GL` and AMD Ellesmere graphics processing unit (`GPU`) nodes for hardware runs.

All 4 static Vanguard gates passed with zero findings, and all Quick Emulator (`QEMU`) benchmark profiles passed cleanly.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["tests (1 files, +623/-0)"]
    Commit --> S0
    S1["tools (2 files, +377/-1)"]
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

The runner collects $N$ independent QEMU executions per profile and reports the median cycles per operation and wall duration.

$$
\text{cycles/op} = \frac{T_{\text{end}} - T_{\text{start}}}{I}, \qquad \text{throughput} = \frac{B \cdot I}{t_{\text{wall}}}
$$

Here $I$ denotes iteration count, $B$ denotes payload bytes per operation, and $t_{\text{wall}}$ denotes elapsed wall time in seconds.

Each benchmark bounds its iteration loop statically and keeps total `ext2` file size within 256 kB. This limit prevents single-indirect block overflow on 1024 B block images.

The benchmark harness links `tools/vanguard` inside detached worktrees and unlinks it in a `finally` block before worktree removal. This preserves clean worktree teardown with $O(1)$ setup cost.

### Baseline Benchmark Results

| Benchmark | `platform` SMP-1 | `i210` SMP-1 | `platform` SMP-4 |
| :--- | ---: | ---: | ---: |
| `ahci_ext2_write_4k` | 5,140,097 cyc (1.74 MB/s) | 7,546,791 cyc (1.21 MB/s) | 8,157,576 cyc (1.09 MB/s) |
| `ahci_ext2_read_4k` | 862,203 cyc (10.16 MB/s) | 931,852 cyc (9.43 MB/s) | 926,985 cyc (9.24 MB/s) |
| `net_udp_tx_64b` | 405,583 cyc | 379,306 cyc | 462,133 cyc |
| `net_udp_tx_1024b` | 424,411 cyc (4.82 MB/s) | 493,044 cyc (4.17 MB/s) | 469,294 cyc (4.24 MB/s) |
| `ras_proc_read` | 640,276 cyc (293.1 µs) | 652,733 cyc (301.4 µs) | 686,847 cyc (314.7 µs) |
| `input_poll_nonblock` | 400,533 cyc (185.7 µs) | 294,971 cyc (136.2 µs) | 509,903 cyc (235.0 µs) |
| `hda_pcm_write_1k` | 331,062 cyc (6.71 MB/s) | skipped | 731,978 cyc (3.04 MB/s) |
| `hda_pcm_write_4k` | 502,370 cyc (17.63 MB/s) | skipped | 1,386,718 cyc (6.38 MB/s) |
| `hda_status_read` | 372,736 cyc (171.4 µs) | skipped | 1,509,426 cyc (692.8 µs) |

The core operating system regression checks passed 28/28 tests at both SMP-1 (2.79 s boot) and SMP-4 (3.25 s boot).

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 1001 - 1 = 1000
$$

$$
\mu_L = 250.50\ \text{LOC/file}, \qquad \sigma_L = 251.48\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for add-driver-microbenchmark-suite](figures/2026-12-31-add-driver-microbenchmark-suite-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["tests", "tools", "(root)"]
    y-axis "Changed Lines" 0 --> 630
    bar [623, 378, 1]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tests` | 1 | +623 | -0 | 623 |
| `tools` | 2 | +377 | -1 | 378 |
| `(root)` | 1 | +1 | -0 | 1 |

## 5. Verification Evidence

| Check or Suite | Result | Duration (s) |
| :--- | :--- | ---: |
| `webkit_format_check` | PASS | 6.10 |
| `module_dag_check` | PASS | 0.42 |
| `ste100_style_check` | PASS | 5.36 |
| `code_standards_check` (`findings=0`) | PASS | 57.70 |
| `bench_drivers.py --profile platform --smp 1 --runs 2` | 13/13 PASS | 3.89 boot |
| `bench_drivers.py --profile i210 --smp 1 --runs 2` | 10/10 PASS | 3.02 boot |
| `bench_drivers.py --profile platform --smp 4 --runs 1` | 13/13 PASS | 4.38 boot |
| `bench_core_os.py --smp 1 --runs 1 --skip-selftests` | 28/28 PASS | 2.79 boot |
| `bench_core_os.py --smp 4 --runs 3 --skip-selftests` | 28/28 PASS | 3.25 boot |

The worktree changes in `tools/bench_core_os.py` also enable `--compare-rev 2d901e7` across detached worktrees. The runner rewrites legacy `/usr/bin/ld.lld` and `/usr/bin/lld-link` entries only inside the temporary worktree and appends `/usr/sbin` to `PATH` for `mkfs.ext2`.

`vanguard.toml` registers `tools/bench_drivers.py` under `[ste100]` `python_roots` so style checks cover the new script.

## 6. Risks, Limitations, and Trade-Offs

- **QEMU Tiny Code Generator (`TCG`) jitter:** Write workloads such as `ahci_ext2_write_4k` fluctuate under software emulation. Use Kernel-based Virtual Machine (`KVM`) hardware runs for final latency sign-off.
- **Single-run SMP-4 sample:** The initial SMP-4 `platform` baseline used `--runs 1`. Follow-up multi-run investigation separates deterministic contention from host jitter.
- **Read-only baseline impact:** This commit modifies only benchmark tooling and `vanguard.toml`. It introduces zero runtime changes to the kernel, servers, or drivers.
- **Rollback strategy:** Revert the commit to restore the previous `tools/bench_core_os.py` and `vanguard.toml` state and remove the new benchmark files.
