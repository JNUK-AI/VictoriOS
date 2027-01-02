# Engineering Report: Capability-Routed Userspace Service Manager And Handbook v1.6.0

- **Date:** `2027-01-02`
- **Scope:** `56` non-report file(s), `+7319` / `-56` lines (`Delta = +7263` LOC)

## 1. Executive Summary

This commit adds a capability-routed Ring-3 userspace service manager (`svc.elf`) for `VictoriOS`.
It pairs the implementation with `SysML` v2 models, formal proofs, host tests, and Living Assurance Handbook `v1.6.0`.
The design separates core Ring-3 bootstrap supervision in `init.elf` from general-purpose userspace service orchestration in `svc.elf`.
Managed services declare confinement and supervision policies inside version-two `JSON` manifests validated against `service_manifest.schema.json`.
A static capability dependency graph, hierarchical supervision trees, warm standby cutover, and `BLAKE3`-hashed atomic generations provide deterministic recovery and `/proc/services` observability.

## 2. Architectural and Behavioural Analysis

The implementation introduces seven zero-allocation freestanding headers under `include/victorios/sys/` alongside `SvcProtocol.hpp` under `include/victorios/ipc/`.
`ServiceManifestParser.hpp` rejects unsupported keywords, out-of-range numeric budgets, duplicate `JSON` keys, and invalid binary digests before compiling monotonic `pledge`, `unveil`, and socket ceilings.
`ServiceGraph.hpp` resolves up to `32` services and `64` directed capability edges while enforcing unique exports, supervision depth `<= 4`, strict confinement attenuation, and acyclic topological schedules.
`ServiceSupervisor.hpp` tracks `OneForOne`, `OneForAll`, and `RestForOne` escalation, warm standby cutover, transitive dependent pausing, bounded exponential backoff, and strictly-older generation rollback.
On `SvcOp::Shutdown`, `svc.elf` drains active services in reverse topological order and returns a bounded `SvcDrainList` so `posix.elf` delivers signals directly without re-entrant `IPC` deadlocks.
Operators manage services through `libc` (`<sys/svc.h>`) and the static `PIE` utility `/bin/svcctl`, while `ServiceLogRing.hpp` isolates daemon logs inside `4 kB` zeroised circular buffers.

```mermaid
flowchart LR
    Cli["/bin/svcctl & <sys/svc.h>"]
    Posix["posix.elf Bridge (uid==0 / RO)"]
    Svc["svc.elf Supervisor (DAG + BLAKE3 Gen)"]
    Procs["Confined Services (Standby / Rollback)"]
    Obs["/proc/services, 4 kB Rings & Audit"]
    Cli --> Posix
    Posix --> Svc
    Svc --> Procs
    Svc --> Obs
```

```mermaid
sequenceDiagram
    autonumber
    participant Op as Operator (/bin/svcctl)
    participant Posix as posix.elf Bridge
    participant Svc as svc.elf Manager
    Op->>Posix: PosixOp::SvcCtl (CommitGeneration)
    Posix->>Posix: Verify root credentials and payload bounds
    Posix->>Svc: SvcOp::CommitGeneration (badge 0x7D)
    Svc->>Svc: Parse v2 manifests, verify DAG and BLAKE3 digest
    alt Validation succeeds
        Svc->>Svc: Commit atomic generation and reset log rings
        Svc-->>Posix: Status 0 and generation ID
    else Validation fails
        Svc-->>Posix: kErrInvalidArg (prior generation preserved)
    end
    Posix-->>Op: Return commit status
```

## 3. Mathematical and Scientific Formulation

The static service graph bounds service slots $N$, directed capability edges $E$, and supervision tree depth $D$:

$$
N \le 32, \qquad E \le 64, \qquad D \le 4
$$

Each abnormal restart applies a bounded exponential backoff shift $s = \min(r, 4)$ at clamped rate $f_{\text{Hz}} \le 10^9\ \text{Hz}$:

$$
T_{\text{backoff}}(r) = T_{\text{base}} \cdot 2^{\min(r, 4)}
$$

$$
T_{\text{base}} = \max(1, \lfloor (t_{\text{base}} f_{\text{Hz}} + 999) / 1000 \rfloor)
$$

Atomic generation history stores at most $G_{\max} = 4$ `BLAKE3`-hashed snapshots, and every rollback moves strictly to an older committed slot $g' < g_{\text{active}}$.
Every background daemon log ring reserves a fixed $4\ \text{kB}$ circular buffer, bounding total log memory across all services:

$$
B_{\text{logs}} = 32 \times 4096 = 131\,072\ \text{B}
$$

Diff-scale statistics across the `56` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 7319 - 56 = 7263
$$

## 4. Quantitative Summary

```mermaid
xychart-beta
    title "Lines Added by Top-Level Subsystem"
    x-axis ["include", "tests", "models", "userspace", "verification", "libc", "ports", "docs", "kernel"]
    y-axis "Lines Added" 0 --> 3200
    bar [2991, 1146, 968, 841, 382, 220, 204, 201, 200]
```

| Top-Level Area | Files | Added | Deleted | Net Delta |
| :--- | ---: | ---: | ---: | ---: |
| `include` (`SvcProtocol`, `Service*`, `ProcFs`, `Audit`) | 11 | +2991 | -8 | +2983 |
| `tests` (`6` new `GTest` suites, `FuzzParsers`, `QEMU`) | 9 | +1146 | -4 | +1142 |
| `models` (`SysML` v2 + `service_manifest.schema.json`) | 5 | +968 | -0 | +968 |
| `userspace` (`svc.elf`, `PosixSvcBridgeOps`, `init.elf`) | 6 | +841 | -6 | +835 |
| `verification` (`Z3` `SMT`, `ESBMC`, `TLA+`) | 4 | +382 | -0 | +382 |
| `libc` (`<sys/svc.h>`, `SvcCtl.cpp`) | 2 | +220 | -0 | +220 |
| `ports` (`/bin/svcctl`) | 1 | +204 | -0 | +204 |
| `docs` (Handbook `v1.6.0` + `Chapter 9` + `PDF`) | 8 | +201 | -35 | +166 |
| `kernel` (`KernelSvcLaunch`, `KernelM6Setup`, `Boot`) | 5 | +200 | -2 | +198 |
| `CMakeLists.txt`, `tools`, `vanguard.toml`, `boot` | 5 | +166 | -1 | +165 |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| Host build, `svcctl_cli`, `ramdisk.tar`, `doxygen_docs` | `PASS` | `176/176` targets built cleanly on `origin/jervis` (`e0bca62`) |
| `host_unit_tests` (`GTest`) | `PASS` | `579` tests across `131` suites including `19` new `Service*` tests |
| `host_coverage_check` (`gcov`) | `PASS` | `93.5%` lines, `97.1%` functions, `78.1%` branches |
| `code_standards_check` (`MISRA C++:2023` + Clean Code) | `PASS` | `118` Python + `546` C++23 files, `0` findings |
| `webkit_format_check`, `ste100_style_check`, `module_dag_check` | `PASS` | `901` formatted files, `0` `ASD-STE100` findings, acyclic `17`-module `DAG` |
| `Vanguard` `ABI`, traceability, zero-orphan, proof hygiene | `PASS` | `82` `.sysml`, `1,786` reqs, `772` files / `9,405` symbols, `72` `SMT`, `125` `BMC`, `43` `TLA+` |
| Handbook `v1.6.0` `PDF` (`make -C docs/handbook pdf`) | `PASS` | `38` pages (`840 kB`), `0` Chapter 9 overfull warnings |
