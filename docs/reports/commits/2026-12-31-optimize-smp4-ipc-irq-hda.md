# Engineering Report: Optimise Smp4 Ipc Irq Hda

- **Date:** `2026-12-31`
- **Scope:** `19` non-report file(s), `+275` / `-61` lines (`Delta = +214` LOC)

## 1. Executive Summary

This change resolves Symmetric Multiprocessing (`SMP`) latency regressions across device input, audio, storage, and Inter-Process Communication (`IPC`) paths. It implements 4 targeted optimisations and fixes an intermittent voted-replica shutdown race.

First, non-blocking `IrqWait` uses a lock-free atomic pending-count fast path and per-`CNode` seqlock lookup. In `drv.elf`, `readDriverTicksFast()` reads the shared `vDSO` clock page without syscalls. Input polling skips High Definition Audio (`HDA`) and graphics processing unit (`GPU`) slots and tick-gates active Universal Serial Bus (`USB`) Interrupt Request (`IRQ`) polling.

Second, `HdaDriver` caches output stream run state to skip redundant `SD0CTL` Memory-Mapped Input/Output (`MMIO`) writes. `HdaPcmEngine` replaces byte-by-byte modulo loops with two-slice power-of-two ring-wrap memory copies.

Third, `IpcReplyRecvFast` packs an optional timeout in the upper 32 bits of `arg0`. `drv.elf` now uses one fused syscall for non-grant replies.

Fourth, `KernelM6.cpp` unpins `drv.elf` and `blk.elf` so Application Processor (`AP`) workers perform direct handoff. `fanOutVotedShutdown()` also skips quarantined voted replicas across two non-nested lock scopes.

On `SMP`-4 `platform`, `hda_pcm_write_4k` improves `8.41x`, `input_poll_nonblock` improves `4.76x`, and `ras_proc_read` improves `3.44x`. All `37/37` CTest gates and `10/10` shutdown stress trials passed.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (12 files, +201/-32)"]
    Commit --> S0
    S1["kernel (5 files, +70/-27)"]
    Commit --> S1
    S2["models (2 files, +4/-2)"]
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

The ring-wrap copy splits aligned Pulse-Code Modulation (`PCM`) submissions of length $n \le R$ (with $R = 4096\ \text{B}$) at write offset $w < R$:

$$
s = R - w, \qquad f = \min(n, s), \qquad g = n - f
$$

$$
w' = (w + n) \bmod R = (w + n)\ \land\ (R - 1)
$$

This guarantees $w + f \le R$ and $g \le w$ in $O(1)$ slice count without modulo division. `hda_proof.py` proves these bounds with `Z3`, and `hda_bmc.cpp` checks them symbolically.

### `platform` `SMP`-4 Before and After (`runs=3`)

| Benchmark | Before (cyc/op) | After (cyc/op) | Speedup | Notes |
| :--- | ---: | ---: | ---: | :--- |
| `hda_pcm_write_4k` | 2,312,855 | 275,016 | 8.41x | 31.72 MB/s (129.1 µs) |
| `hda_pcm_write_1k` | 1,571,124 | 260,395 | 6.03x | 8.51 MB/s (120.4 µs) |
| `hda_status_read` | 1,959,413 | 357,988 | 5.47x | 898.1 µs to 165.2 µs |
| `input_poll_nonblock` | 1,409,631 | 295,901 | 4.76x | 648.7 µs to 137.7 µs |
| `ras_proc_read` | 3,008,750 | 875,103 | 3.44x | 1389.5 µs to 400.2 µs |
| `ahci_ext2_read_4k` | 2,304,736 | 1,182,025 | 1.95x | 7.33 MB/s |
| `dev_stat_char_nodes` | 1,133,154 | 696,204 | 1.63x | 518.1 µs to 317.4 µs |
| `ahci_ext2_read_32k` | 12,656,061 | 8,035,296 | 1.58x | 8.79 MB/s |
| `net_udp_tx_64b` | 869,004 | 697,925 | 1.25x | 529.9 µs to 391.2 µs |
| `ahci_ext2_write_4k` | 7,407,642 | 6,710,039 | 1.10x | 1.33 MB/s |

### `i210` `SMP`-4 Before and After (`runs=2`)

| Benchmark | Before (cyc/op) | After (cyc/op) | Speedup |
| :--- | ---: | ---: | ---: |
| `input_poll_nonblock` | 793,942 | 278,747 | 2.85x |
| `ahci_ext2_read_4k` | 2,407,761 | 924,047 | 2.61x |
| `ras_proc_read` | 2,057,799 | 952,711 | 2.16x |
| `ahci_ext2_read_32k` | 10,839,339 | 6,048,663 | 1.79x |
| `net_udp_tx_64b` | 853,336 | 524,754 | 1.63x |
| `ahci_ext2_write_32k` | 38,478,803 | 27,678,140 | 1.39x |

### Core OS `SMP`-4 (`runs=2`) and `SMP`-1 Highlights

- `ext2_mnt_rw_4k` (`SMP`-4): 2,066,723 to 991,926 cyc (`2.08x`, 5.76 MB/s).
- `fork_exec_true` (`SMP`-4): `1.26x`; `ipc_posix_getuid` (`SMP`-4): `1.16x`; `unix_sock_pingpong_64b` (`SMP`-4): `1.11x`.
- `platform` `SMP`-1: `hda_pcm_write_4k` `1.44x`, `input_poll_nonblock` `1.40x`, `hda_pcm_write_1k` `1.24x`.
- `i210` `SMP`-1: `net_udp_tx_1024b` `1.56x`, `ahci_ext2_write_4k` `1.41x`, `net_udp_tx_64b` `1.30x`.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 275 - 61 = 214
$$

$$
\mu_L = 17.68\ \text{LOC/file}, \qquad \sigma_L = 16.64\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for optimise-smp4-ipc-irq-hda](figures/2026-12-31-optimize-smp4-ipc-irq-hda-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "kernel", "models"]
    y-axis "Changed Lines" 0 --> 240
    bar [233, 97, 6]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 12 | +201 | -32 | 233 |
| `kernel` | 5 | +70 | -27 | 97 |
| `models` | 2 | +4 | -2 | 6 |

## 5. Verification Evidence

| Verification Gate or Suite | Result | Duration (s) |
| :--- | :--- | ---: |
| `host_coverage_check` (93.1% lines, 96.9% fn, 78.1% br) | PASS | 24.98 |
| `test_matrix_check` (12/12 gates, 11/11 categories) | PASS | 112.83 |
| `host_sanitisers_and_fuzz_check` | PASS | 255.51 |
| `doxygen_coverage_check` | PASS | 263.21 |
| `sysml_verify` | PASS | 415.31 |
| `host_unit_tests` (post-fix) | PASS | 0.33 |
| `hda_tests` (post-fix) | PASS | 0.00 |
| `module_dag_check` (post-fix) | PASS | 0.42 |
| `ste100_style_check` (post-fix) | PASS | 5.80 |
| `webkit_format_check` (post-fix) | PASS | 6.55 |
| `code_standards_check` (post-fix) | PASS | 58.94 |
| `qemu_uefi_boot_test` (post-fix) | PASS | 5.52 |
| `qemu_smp4_boot_test` (post-fix) | PASS | 6.14 |
| `qemu_xcu_utilities_test` (post-fix) | PASS | 5.49 |
| `qemu_i210_net_test` (post-fix) | PASS | 8.15 |
| `qemu_platform_drivers_test` (post-fix) | PASS | 13.20 |
| `SMP`-4 shutdown stress (10 consecutive trials, `rc=33`) | 10/10 PASS | 7.68 to 8.03 each |

The initial `sysml_verify` run flagged two leaf fan-out counts (`11 > 10`). Moving `@satisfies` on `finalizeBlockedReplyRecv` to `VICTORIOS-IPC-001-09` and `readDriverTicksFast` to `VICTORIOS-SRV-DRV-001-16` resolved both findings.

## 6. Risks, Limitations, and Trade-Offs

- **Post-fix scope:** `sysml_verify`, `doxygen_coverage_check`, `host_coverage_check`, `test_matrix_check`, and `host_sanitisers_and_fuzz_check` ran before the 7-line `fanOutVotedShutdown()` lock-scope edit. Static, unit, QEMU, and 10/10 stress checks ran after that edit.
- **Emulation jitter:** Quick Emulator (`QEMU`) Tiny Code Generator (`TCG`) runs show write and loopback variance. Use Kernel-based Virtual Machine (`KVM`) hardware runs for final latency sign-off.
- **Timeout packing:** `IpcReplyRecvFast` clamps optional `timeoutTicks` to 32 bits (`0xFFFFFFFF`). `IpcReplyRecv` remains unchanged and never reads `arg3`.
- **Rollback strategy:** Revert this commit to restore `pinToBsp = true`, unconditional `MMIO` writes, byte-wise `PCM` copies, and un-gated `IRQ` polling.
