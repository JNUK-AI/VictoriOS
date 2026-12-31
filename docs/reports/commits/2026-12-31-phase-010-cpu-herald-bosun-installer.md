# Phase 010: CPU-Only Herald, Bosun Advisor, and Airgapped Offline Installer

## Executive Summary

Phase 010 completes the ten-phase security and advisor roadmap with zero `opencl` and zero `userspace/drivers/` dependencies. `herald_app` links solely the seven in-tree `CPU`-only libraries (`gguf`, `tokenizer`, `compute`, `speculative`, `json`, `http`, `sse`) and binds loopback `127.0.0.1` read-only. RAM-tiered selection picks `Qwen3.5-2B` (`3072..4095 MB`), `Qwen3.5-4B` (`>= 4096 MB`), or deterministic `0 MB` `bosun status` and `bosun explain` below `3072 MB`. `BosunConfigureGate.hpp` enforces invariant checks and explicit console `y/N` confirmation before any `/etc` update.

## Airgapped Advisor Architecture

The diagram shows the zero-trust loopback boundary between `bosun`, `herald_app`, and the diagnostics overlay.

```mermaid
flowchart LR
    Op["Operator Console (y/N)"] <--> Bosun["bosun (status/explain/ask/configure)"]
    Bosun <--> Gate["BosunConfigureGate.hpp"]
    Bosun <-->|"127.0.0.1 SSE"| Herald["herald_app (CPU-Only, Read-Only)"]
    Herald --> Libs["7 CPU Libs (No opencl, No drivers)"]
    Bosun --> Spec["os_spec.json + /proc (Read-Only)"]
    Drv["DriverBosunOverlay.cpp"] --> Console["Diagnostics Console"]
```

## Mathematical Formulation

`selectModelForRamMb` maps physical host RAM $R$ in `MB` onto a bounded tier preventing out-of-memory thrashing.

$$
T(R)=\begin{cases}\text{Qwen3.5-4B} & R\ge 4096\\\text{Qwen3.5-2B} & 3072\le R<4096\\\text{None} & R<3072\end{cases}
$$

`herald_sandbox_proof.py` proves manifest isolation denies external `NIC`, `/etc` write, and `execve` authority.

## Quantitative Footprint

The chart compares line counts for the three new Phase 010 program headers. Every header stays well under the `800`-line Clean Code ceiling.

```mermaid
xychart-beta
    title "Phase 010 New Header Line Counts (max 800)"
    x-axis ["CpuHerald", "Briefing", "ConfigGate"]
    y-axis "Lines" 0 --> 150
    bar [119, 114, 79]
```

## Verification Summary

`herald_sandbox_proof.py` proves zero transitive authority in `Z3` with a satisfiable loopback witness. `BosunConfigureProtocol.tla` proves confirm-before-write invariants in `TLC`. `bosun_briefing_bmc.cpp` passes `ESBMC` with vacuity probing and zero new waivers. `herald_tests`, `bosun_tests`, and `offline_installer_test` verify RAM tiers, schema locking, `SSE` framing, and dual-partition installer manifests. `qemu_airgapped_bosun_test` boots cleanly with `-net none` and exercises both advisor binaries.
