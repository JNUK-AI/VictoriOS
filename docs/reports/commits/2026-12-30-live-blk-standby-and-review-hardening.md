# Engineering Report: Live Blk Standby and Review Hardening

- **Date:** `2026-12-30`
- **Scope:** `27` non-report file(s), `+1822` / `-137` lines (`Delta = +1685` LOC)

## 1. Executive Summary

This change adds live Active-Standby `(1, 1, 1)` failover for `blk.elf` (`service_id = 2`) under `-smp 4`.
`KernelBlkStandby.cpp` provisions an output-gated standby replica without `AHCI` capabilities, performs atomic revoke-before-promote cutover, and respawns a clean standby.
Hybrid heartbeat refresh and in-flight watchdog checks detect idle stalls, in-flight stalls, and uncorrectable `EDAC` scrub errors.
Three live `QEMU` scenarios (`blk_scrub`, `blk_idle_stall`, and `blk_inflight_stall`) verify end-to-end cutover and persistent writes.

Eight adversarial review fixes close a `wakeTimedOut` promotion race, fail fast on `AHCI` init errors, and restore primary capabilities before exhausted cold restart.
They also unmap all `19` `GuardedStack` guard pages with an automated audit hook, restrict `ramdiskFrameId` exposure, and strengthen `QEMU` and `AHCI` dirty-port checks.
The `TLA+` model now verifies hardware ownership and stale-timeout invariants across promotion and replenishment.
All `14/14` `CTest` gates pass offline inside the pinned `Fedora 44` `Podman` container in `728.16 s` with zero findings.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["kernel (10 files, +1023/-86)"]
    Commit --> S0
    S1["userspace (3 files, +224/-42)"]
    Commit --> S1
    S2["models (2 files, +231/-0)"]
    Commit --> S2
    S3["tests (4 files, +188/-1)"]
    Commit --> S3
    S4["tools (2 files, +97/-1)"]
    Commit --> S4
    S5["verification (3 files, +47/-5)"]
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
    participant Vfs as vfs.elf
    participant Kernel as KernelBlkStandby
    participant Primary as blk.elf Primary
    participant Standby as blk.elf Standby
    participant Ahci as AHCI Port 1
    Primary->>Kernel: Refresh hybrid heartbeat
    Kernel->>Primary: Detect EDAC UE or watchdog stall
    Kernel->>Primary: Revoke endpoint and AHCI caps
    Kernel->>Primary: Drain off-CPU and tear down address space
    Kernel->>Standby: Grant live endpoint and AHCI caps
    Kernel->>Standby: Clear wakeTimedOut and wake thread
    Standby->>Ahci: Stop dirty port, clear errors, and re-initialise
    Vfs->>Standby: Retry kErrPipe call up to 3 attempts
    Standby-->>Vfs: Commit block read, write, or flush
    Kernel->>Kernel: Respawn clean output-gated standby
```

Key architectural decisions:

- **SysML v2 traceability:** `VICTORIOS-REDUND-006` (`01..07`) specifies live `blk.elf` Active-Standby failover with `@NormativeRef` citations and at most `10` symbols per leaf.
- **Promotion wake safety:** Both `promoteStandbyBlkReplica()` and `promoteStandbyDrvReplica()` clear `tcb.wakeTimedOut` under `schedLock` before waking the promoted thread.
- **Fail-fast `AHCI` takeover:** `BlkMain.cpp` exits with code `3` when hardware capabilities exist and `AHCI` initialisation fails at startup or promotion.
- **Cold-restart capability restoration:** Exhausted respawn handlers restore `m6CNodes[1]` and `m6CNodes[0]` under `schedLock -> cnodeLock` before releasing control to `InitSupervisor`.
- **Complete guard-page protection:** `unmapKernelStackGuards()` unmaps standby and voted `GuardedStack` guard pages; `_audit_guarded_stacks()` enforces all `19` declarations in `sysml_verify`.
- **Least-privilege ramdisk access:** `KernelM6.cpp` grants read-only `ramdiskFrameId` to `blk.elf` only for stall fault-injection modes, and `parseBlkStallMode()` revokes slot `5`.
- **Retry symmetry:** `KernelVotedVfs.cpp` resets `kernelReply` before each retry, and `VfsMain.cpp` retries `kErrPipe` up to `3` attempts.
- **Formal wake invariants:** `RedundancyGroup.tla` tracks `hwReady` and `wakeTimedOut`, proving `NoStaleTimeoutOnPromotion`, `StandbyNeverHoldsHw`, and `QuarantinedNeverHoldsHw`.

## 3. Mathematical and Scientific Formulation

The verification suite enforces complete gate closure, bounded leaf fan-out, and aggregate coverage under `include/victorios/`:

$$
P_{\text{gates}} = \frac{14}{14} = 100\%, \qquad \forall r \in \mathcal{L}_{\text{SysML}} : |\text{symbols}(r)| \le 10
$$

$$
C_{\text{line}} = \frac{23603}{25315} = 93.2\% \ge 90\%, \qquad C_{\text{fn}} = \frac{3033}{3132} = 96.8\% \ge 95\%
$$

$$
C_{\text{branch}} = \frac{16151}{20626} = 78.3\% \ge 70\%
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 1822 - 137 = 1685
$$

$$
\mu_L = 72.56\ \text{LOC/file}, \qquad \sigma_L = 130.21\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for live-blk-standby-and-review-hardening](figures/2026-12-30-live-blk-standby-and-review-hardening-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["kernel", "userspace", "models", "tests", "tools", "verification"]
    y-axis "Changed Lines" 0 --> 1110
    bar [1109, 266, 231, 189, 98, 52]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `kernel` | 10 | +1023 | -86 | 1109 |
| `userspace` | 3 | +224 | -42 | 266 |
| `models` | 2 | +231 | -0 | 231 |
| `tests` | 4 | +188 | -1 | 189 |
| `tools` | 2 | +97 | -1 | 98 |
| `verification` | 3 | +47 | -5 | 52 |
| `include` | 1 | +10 | -1 | 11 |
| `(root)` | 2 | +2 | -1 | 3 |

## 5. Verification Evidence

Command executed offline inside the pinned `Fedora 44` `Podman` container (`--build-dir /tmp/victorios-build-ci -j 8`):

```text
python3 tools/ci_container.py ctest --image localhost/victorios-ci@sha256:85e3b150858bbfb02a56bde008f69db98e0bdbdc0f27a639f4522d40f2c4192a --build-dir /tmp/victorios-build-ci -j 8
```

- **Exit code:** `0` (`14/14` tests passed in `728.16 s`).
- **`host_unit_tests`:** `469` tests from `88` suites passed in `0.25 s`, including `ReinitializesDirtyPortAfterActivePrimaryFailover`.
- **`host_coverage_check`:** `93.2%` lines, `96.8%` functions, and `78.3%` branches in `48.46 s`.
- **`doxygen_coverage_check`:** `13692` declarations `100%` documented (`1600` HTML, `1003` XML) in `144.73 s`.
- **`webkit_format_check`:** `451` files passed.
- **`ste100_style_check`:** `426` files and `34090` sentences passed.
- **`code_standards_check`:** `python=36`, `cpp=207`, `cpp23_exemptions=526`, and `0` findings.
- **`sysml_verify`:** passed in `299.26 s`, including `19` `GuardedStack` unmaps and `RedundancyGroup.tla` (`1.273 s`).
- **`qemu_fault_injection_test`:** all `15/15` `-smp 4` scenarios passed in `128.41 s`, with `[VICTORIOS] Blk AHCI: OK` at least twice per `blk_*` scenario.
- **`qemu_smp4_boot_test`, `qemu_uefi_boot_test`, and `qemu_xcu_utilities_test`:** passed in `9.22 s`, `8.69 s`, and `4.72 s`.

## 6. Risks, Limitations, and Trade-Offs

- **Single `AHCI` controller:** Active-Standby `blk.elf` protects the server process and memory space; it does not mask physical `SATA` disk failure.
- **Bounded respawn budget:** After `kMaxStandbyRespawns` exhausts, `InitSupervisor` performs a cold restart with restored `m6CNodes[1]` capabilities rather than infinite hot respawns.
- **Transient retry window:** Callers outside `vfs.elf` can still observe `kErrPipe` during cutover; `VfsMain.cpp` and `KernelVotedVfs.cpp` mask this across `3` retries.
- **File-size headroom:** `userspace/vfs/VfsMain.cpp` stands at `800` lines; future changes must split a helper or stay strictly neutral.
- **Rollback strategy:** Reverting the single commit restores the prior `vfs.elf` and `drv.elf` redundancy baseline with zero persistent schema changes.
