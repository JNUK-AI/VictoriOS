# Engineering Report: Hybrid Watchdog Redundancy

- **Date:** `2026-12-30`
- **Scope:** `18` non-report file(s), `+484` / `-93` lines (`Delta = +391` lines of code (`LOC`))

## 1. Executive Summary

This change implements a configurable hybrid watchdog for `(V, K, S)` redundancy groups in VictoriOS.
It combines slow periodic idle heartbeats (`500` ticks, `5.0 s` default) with tight mid-`IPC` in-flight deadlines (`50` ticks, `0.5 s` default).
Idle servers wake through timed `IpcReceive` timeouts and refresh health using kernel-authenticated `SyscallNumber::RedundancyHeartbeat` (`63`).
The kernel samples Primary `drv.elf` in-flight progress lock-free at `100 Hz` via `inflightSeq` and `replyTargetTid` with acquire-release ordering.
Expired replicas now wire directly from `redundancyHeartbeatTick()` into `StandbyFailover::notifyHeartbeatTimeout()` and `drvFailoverPending = 1`.
All `14/14` `CTest` quality gates pass offline inside the pinned `Fedora 44` `Podman` container with zero findings and zero waivers.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["include (6 files, +203/-39)"]
    Commit --> S0
    S1["tests (2 files, +102/-7)"]
    Commit --> S1
    S2["userspace (2 files, +67/-23)"]
    Commit --> S2
    S3["kernel (4 files, +78/-7)"]
    Commit --> S3
    S4["verification (1 files, +22/-10)"]
    Commit --> S4
    S5["tools (1 files, +8/-4)"]
    Commit --> S5
    S6["models (2 files, +4/-3)"]
    Commit --> S6
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
    S4 --> Gate
    S5 --> Gate
    S6 --> Gate
```

```mermaid
sequenceDiagram
    autonumber
    participant Drv as Primary drv.elf
    participant Ipc as KernelIpc / Endpoint
    participant Tick as redundancyHeartbeatTick
    participant Fail as StandbyFailover
    Drv->>Ipc: sysIpcReceiveTimeout(wakeTicks)
    Note over Ipc: Release inflightSeq then replyTargetTid on delivery
    Ipc-->>Drv: Return kErrTimedOut when idle
    Drv->>Tick: SyscallNumber::RedundancyHeartbeat (63)
    Tick->>Ipc: Acquire replyTargetTid then inflightSeq
    Tick->>Fail: notifyHeartbeatTimeout(pml4) on expiry
    Fail-->>Tick: Set drvFailoverPending = 1
```

Key architectural decisions:

- **Configurable dual deadlines:** `RedundancyConfig` accepts global and per-group `heartbeat_ticks` and `inflight_ticks` (`0` disables in-flight enforcement).
- **Lock-free in-flight sampling:** `Endpoint` writes `inflightSeq` before `replyTargetTid` with release ordering, while `samplePrimaryDrvInflight()` reads them with acquire ordering.
- **No lost messages on timeout:** `performLockedIpcReceive()` returns `kErrTimedOut` only when a timed sleep expires without a delivered message.
- **Unified failover wiring:** `checkHeartbeats()` returns expired `PML4` roots so `redundancyHeartbeatTick()` invokes `st.drvFailover.notifyHeartbeatTimeout()` directly.
- **Clean driver loop:** `DriverMain.cpp` extracts `refreshDriverHeartbeat()` and `runDriverLoop()`, keeping complexity bounded and handling `-ETIMEDOUT` and `-EINTR`.
- **Tighter live fault-injection test:** `tests/qemu/test_fault_injection.py` lowers `heartbeat_ticks` to `50` (`0.5 s`) during `sleep 1` (`1.0 s`) to prove live periodic heartbeats.

## 3. Mathematical and Scientific Formulation

The hybrid watchdog enforces a wake interval strictly shorter than the idle deadline and separates idle tolerance from mid-`IPC` stalls:

$$
T_{\text{wake}} = \max\!\left(1,\ \left\lfloor \frac{T_{\text{idle}}}{2} \right\rfloor\right)
$$

$$
T_{\text{inflight}} \in \{0\} \cup [1, T_{\text{idle}})
$$

The verification suite enforces complete gate closure, bounded leaf fan-out, and aggregate header coverage under `include/victorios/`:

$$
P_{\text{gates}} = \frac{14}{14} = 100\%, \qquad \forall r \in \mathcal{L}_{\text{SysML}} : |\text{symbols}(r)| \le 10
$$

$$
C_{\text{line}} = \frac{23001}{24705} = 93.1\% \ge 90\%, \qquad C_{\text{fn}} = \frac{2959}{3059} = 96.7\% \ge 95\%
$$

$$
C_{\text{branch}} = \frac{15784}{20152} = 78.3\% \ge 70\%
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 484 - 93 = 391
$$

$$
\mu_L = 32.06\ \text{LOC/file}, \qquad \sigma_L = 39.62\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for hybrid-watchdog-redundancy](figures/2026-12-30-hybrid-watchdog-redundancy-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["include", "tests", "userspace", "kernel", "verification", "tools"]
    y-axis "Changed Lines" 0 --> 250
    bar [242, 109, 90, 85, 32, 12]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `include` | 6 | +203 | -39 | 242 |
| `tests` | 2 | +102 | -7 | 109 |
| `userspace` | 2 | +67 | -23 | 90 |
| `kernel` | 4 | +78 | -7 | 85 |
| `verification` | 1 | +22 | -10 | 32 |
| `tools` | 1 | +8 | -4 | 12 |
| `models` | 2 | +4 | -3 | 7 |

## 5. Verification Evidence

All `14/14` `CTest` quality gates passed offline in the pinned `Fedora 44` `Podman` container (`localhost/victorios-ci@sha256:85e3b150858bbfb02a56bde008f69db98e0bdbdc0f27a639f4522d40f2c4192a`):

| Command / Gate | Exit | Status | Duration | Key Result |
| :--- | ---: | :--- | ---: | :--- |
| `host_unit_tests` | `0` | `PASS` | `0.16 s` | `454/454` tests passed |
| `qemu_uefi_boot_test` | `0` | `PASS` | `8.22 s` | `QEMU` + `OVMF` boot passed |
| `qemu_smp4_boot_test` | `0` | `PASS` | `n/a` | `-smp 4` `AP` and `TLB` checks passed |
| `qemu_xcu_utilities_test` | `0` | `PASS` | `n/a` | `89` `XCU` utilities passed |
| `qemu_fault_injection_test` | `0` | `PASS` | `16.19 s` | `heartbeat_ticks=50`, zero timeouts |
| `webkit_format_check` | `0` | `PASS` | `2.57 s` | `442` files (`clang-format 22`) |
| `doxygen_coverage_check` | `0` | `PASS` | `137.56 s` | `13176` declarations `100%` documented |
| `ste100_style_check` | `0` | `PASS` | `3.00 s` | `414` files, `32888` sentences |
| `host_coverage_check` | `0` | `PASS` | `129.53 s` | `93.1%` lines, `96.7%` fn, `78.3%` br |
| `sysml_verify` | `0` | `PASS` | `933.63 s` | `923` reqs, `74` `BMC` (`2.632 s` probe) |
| `host_sanitisers_and_fuzz_check` | `0` | `PASS` | `253.77 s` | `70/70` suites, `ASan`/`UBSan` + fuzz |
| `module_dag_check` | `0` | `PASS` | `0.33 s` | Acyclic `ModuleDagSpec` |
| `test_matrix_check` | `0` | `PASS` | `179.16 s` | `12` gates, `11/11` categories, `0` waivers |
| `code_standards_check` | `0` | `PASS` | `39.60 s` | `python=34, cpp=200, findings=0` |

## 6. Risks, Limitations, and Trade-Offs

- **Default wake interval:** Idle `drv.elf` replicas wake every `250` ticks (`2.5 s`) by default, balancing low CPU wakeup overhead against timely liveness detection.
- **Line-limit headroom:** `kernel/KernelMm.cpp` sits at `789` lines (`<= 800` limit), so future syscall dispatches must extract helpers first.
- **Profile defaults:** Default, `performance`, and `aging_ram` profiles use `500/50` ticks; `extreme_assurance` uses `100/25` ticks for tighter fault detection.
- **Container ownership quirk:** Host formatting inside rootless `Podman` without `--userns=keep-id` left four files owned by `nobody:nogroup`; `podman unshare chown 0:0` restored them.
- **Rollback strategy:** Revert this commit to restore the previous polling-less `IpcReceive` loop and manual heartbeat timeout wiring.
