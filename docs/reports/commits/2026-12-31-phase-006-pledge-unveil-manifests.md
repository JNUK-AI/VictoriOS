# Phase 006: Capability Sandboxing and Manifest Confinement

## Executive Summary

Phase 006 adds irrevocable `pledge` promise bitmasks, bounded `unveil` subtree capability tables, attenuated socket ceilings, and manifest-driven spawn confinement. The kernel registers `SyscallNumber::Pledge` (`64`) and blocks disallowed syscalls monotonically across process transitions. The `VFS` server registers `VfsOp::Unveil` (`0x234`) to isolate callers within canonical path prefixes and bounded symlink hops. `SocketCapPolicy.hpp` enforces protocol, direction, port, and loopback-only restrictions. `init.elf` and `posix.elf` compile signed application manifests before entering user code.

## Confinement Architecture

The diagram shows how signed manifests compile into monotonic kernel, filesystem, and network capability ceilings.

```mermaid
flowchart LR
    Manifest["AppManifest.hpp (Phase 001)"] --> Compile["ManifestConfine.hpp"]
    Compile --> Pledge["PledgePolicy.hpp / KernelPledge.cpp"]
    Compile --> Unveil["UnveilTable.hpp / VfsUnveilOps.cpp"]
    Compile --> Socket["SocketCapPolicy.hpp"]
    Init["InitMain.cpp & PosixSandboxSpawnOps.cpp"] --> Compile
```

## Mathematical Formulation

Let $P_t$ denote the active promise bitmask and $C_t$ the capability-rights ceiling at step $t$. Every transition satisfies monotonic attenuation across `fork`, `execve`, and `IPC`.

$$
P_{t+1}=P_t\cap R_t\subseteq P_t,\qquad C_{t+1}=C_t\cap K_t\subseteq C_t
$$

Once locked, any request $r$ with $r\not\subseteq P_t$ or unmatched canonical `unveil` prefix fails closed.

## Quantitative Footprint

The chart compares line counts for the four new Phase 006 policy headers. Every file remains well below the `800`-line Clean Code ceiling.

```mermaid
xychart-beta
    title "Phase 006 Policy Header Line Counts (max 800)"
    x-axis ["PledgePolicy", "UnveilTable", "SocketCap", "ManifestConfine"]
    y-axis "Lines" 0 --> 250
    bar [139, 244, 144, 72]
```

## Verification Summary

Four `Z3` scripts prove monotonic narrowing, locked `unveil` default-deny semantics, loopback socket isolation, and parent-to-child attenuation. Four `ESBMC` harnesses execute with vacuity probes and zero new waivers. Four `GTest` suites verify boundary rejections and traversal escapes. `qemu_sandbox_confinement_test` confirms supervised Ring-3 servers boot cleanly under compiled manifest ceilings.
