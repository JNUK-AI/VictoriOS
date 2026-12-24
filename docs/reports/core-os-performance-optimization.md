# VictoriOS Core OS Performance Optimisation Report

- **Date:** 2026-12-23
- **Baseline Commit:** `fcb2ff9` (`beagle`, tag `v1.0.1`)
- **Source Range Consolidated:** `3cbc404..0ae9108` (`posix-2024-sysml-verified`)
- **Host Fingerprint:** `2f2cc32ae5d1` (`AMD` Ryzen 7 5800X, `QEMU 10.2.2` `TCG`, `clang 22.1.8`)
- **Harness:** [core_os_bench.c](../../tests/bench/core_os_bench.c) and [bench_core_os.py](../../tools/bench_core_os.py)
- **Baseline Report:** [core-os-performance-baseline.md](core-os-performance-baseline.md)
- **Raw Data:** `build/benchmarks/baseline_smp{1,4}.json`, `build/benchmarks/optimized_smp{1,4}.json`, `build/benchmarks/optimized_fastboot_smp{1,4}.json`

---

## 1. Executive Summary

This report consolidates all **VictoriOS** Core Operating System (`OS`) performance optimisations into one cohesive reference document.
It replaces earlier cross-host round snapshots with fresh, apples-to-apples `--runs 3` median benchmarks on identical hardware (`fp=2f2cc32ae5d1`).
Every one of the `28` microbenchmarks passed on both single-core (`-smp 1`) and four-core (`-smp 4`) `QEMU` runs.

On this host, total suite wall time dropped **`9.28x`** on `-smp 1` and **`9.18x`** on `-smp 4`.
Excluding the baseline `AF_UNIX` stall, the remaining `27` benchmarks ran **`9.59x`** faster on `-smp 1` and **`11.74x`** faster on `-smp 4`.
Read-only virtual Dynamic Shared Object (`vDSO`) time reads bypass Ring 0 completely, beating `syscall_getticks` by **`2.88x`** (`-smp 1`) and **`2.82x`** (`-smp 4`).
Multi-worker `posix.elf` and `vfs.elf` servers scale four-process parallel `IPC` by **`3.78x`** (`getuid`) and **`3.20x`** (`stat`) on `-smp 4`.

### Headline Same-Host Metrics (`--runs 3` Medians)

| Metric | `-smp 1` Base → Opt | `-smp 1` Gain | `-smp 4` Base → Opt | `-smp 4` Gain |
| :--- | ---: | ---: | ---: | ---: |
| Boot to userspace (standard) | `8,839.2 → 7,655.1 ms` | `-13.4%` | `8,864.8 → 7,859.4 ms` | `-11.3%` |
| Boot to userspace (`etc/skip_selftests`) | `8,839.2 → 6,351.4 ms` | `-28.1%` | `8,864.8 → 6,599.2 ms` | `-25.6%` |
| Total `28`-benchmark wall time | `77,298.7 → 8,332.3 ms` | **`9.28x`** | `77,611.1 → 8,452.8 ms` | **`9.18x`** |
| Remaining `27` benchmarks wall time | `6,207.6 → 647.6 ms` | **`9.59x`** | `6,494.9 → 553.3 ms` | **`11.74x`** |
| `syscall_gettid` | `2,200 → 798 cyc` | `2.76x` | `2,233 → 804 cyc` | `2.78x` |
| `vdso_clock_gettime` | `2,826 → 289 cyc` | **`9.78x`** | `2,877 → 300 cyc` | **`9.59x`** |
| `ipc_posix_getuid` | `218,049 → 70,830 cyc` | `3.08x` | `231,611 → 68,151 cyc` | `3.40x` |
| `ipc_parallel_4proc_getuid` | `236,397 → 76,551 cyc` | `3.09x` | `253,697 → 20,251 cyc` | **`12.53x`** |
| `ipc_vfs_stat` | `557,055 → 185,655 cyc` | `3.00x` | `599,531 → 187,533 cyc` | `3.20x` |
| `ipc_parallel_4proc_vfs_stat` | `587,811 → 194,841 cyc` | `3.02x` | `613,653 → 60,854 cyc` | **`10.08x`** |
| `mprotect_4k` (`SMP-4 / SMP-1`) | `23,344 → 8,307 cyc` | `2.81x` | `135,987 → 9,581 cyc` | **`14.19x`** |
| `pthread_create_join` | `9.46M → 100,304 cyc` | **`94.28x`** | `13.30M → 126,198 cyc` | **`105.37x`** |
| `fork_wait_cow` | `38.01M → 2.36M cyc` | **`16.12x`** | `38.04M → 2.45M cyc` | **`15.50x`** |
| `fork_exec_true` | `471.20M → 14.44M cyc` | **`32.62x`** | `456.01M → 19.64M cyc` | **`23.22x`** |
| `unix_sock_pingpong_64b` | `1.14B → 518,794 cyc` | **`2,191.94x`** | `1.14B → 716,379 cyc` | **`1,587.37x`** |
| `ext2_mnt_rw_4k` | `20.78M → 775,414 cyc` | **`26.80x`** | `21.64M → 680,833 cyc` | **`31.79x`** |
| `libc_memcpy_64k` (`MB/s` SI) | `107.87 → 2,450.12 MB/s` | **`22.88x`** | `106.64 → 2,460.74 MB/s` | **`23.23x`** |
| `libc_memset_64k` (`MB/s` SI) | `130.29 → 6,736.29 MB/s` | **`52.62x`** | `122.56 → 6,752.25 MB/s` | **`56.28x`** |

---

## 2. Measurement Methodology, Host Fingerprinting, and Calibration

Earlier optimisation rounds ran on two different host machines and `QEMU` versions without a shared baseline.
Tiny Code Generator (`TCG`) emulation speed shifts sharply with host CPU frequency, cache hierarchy, and `QEMU` build version.
To eliminate cross-host drift, [bench_core_os.py](../../tools/bench_core_os.py) and [core_os_bench.c](../../tests/bench/core_os_bench.c) now enforce reproducible comparisons.

### Reproducibility Safeguards

- **Host fingerprinting (`collect_host_env`):** Every JSON report records `cpu_model`, `cpu_count`, `cpu_flags_subset`, `qemu_version`, `clang_version`, `kernel_release`, `arch`, `accel`, and a `12`-hex `SHA-256` `fingerprint`.
- **Pre-boot comparison guard (`check_compare_env`):** `--compare` rejects mismatched `smp`, `kvm`, `cpu_model`, `qemu_version`, `accel`, or legacy reports with exit code `3`.
  Passing `--allow-cross-host` prints a warning banner and adds an anchor-normalised `Norm x` column.
- **Same-host worktree A/B (`--compare-rev`):** Builds and runs a baseline git revision in a detached temporary worktree on the same machine.
- **Calibration anchors:** `calib_alu_loop` (`20,000` iterations, zero syscalls) tracks register arithmetic speed.
  `calib_mem_sweep_64k` (`2,000` iterations, zero syscalls) tracks sequential `64 kB` memory read bandwidth.
- **Portable derived ratios:** Every saved JSON computes `vdso_vs_syscall_x`, `ipc_posix_per_syscall`, `ipc_vfs_per_syscall`, `ipc_posix_per_alu`, `ipc_vfs_per_alu`, `parallel_4proc_getuid_ratio`, and `parallel_4proc_vfs_stat_ratio`.
- **Non-blocking serial timeouts:** `run_once()` uses `selectors.DefaultSelector()` and non-blocking `os.read()` so `--timeout` catches silent hangs reliably.

### Execution Environment

| Parameter | Baseline (`fcb2ff9`) | Optimised (`HEAD`) |
| :--- | :--- | :--- |
| Host CPU | `AMD` Ryzen 7 5800X 8-Core Processor | Identical |
| Emulator | `QEMU 10.2.2` (`qemu-10.2.2-1.fc44`, `TCG`, no `/dev/kvm`) | Identical |
| Compiler | `clang version 22.1.8` (Fedora 22.1.8-4.fc44) | Identical |
| Fingerprint | `2f2cc32ae5d1` | `2f2cc32ae5d1` |
| Machine & Devices | `-machine q35 -device intel-iommu,intremap=off -m 256M` | Identical |
| Passes & Metric | `--runs 3` sequential medians (`28` benchmarks) | Identical |

### Reproducibility Commands

```bash
python3 tools/bench_core_os.py --smp 1 --runs 3 --timeout 120 --compare build/benchmarks/baseline_smp1.json --save build/benchmarks/optimized_smp1.json
python3 tools/bench_core_os.py --smp 4 --runs 3 --timeout 120 --compare build/benchmarks/baseline_smp4.json --save build/benchmarks/optimized_smp4.json
python3 tools/bench_core_os.py --smp 1 --runs 3 --skip-selftests --timeout 120 --save build/benchmarks/optimized_fastboot_smp1.json
python3 tools/bench_core_os.py --smp 4 --runs 3 --skip-selftests --timeout 120 --save build/benchmarks/optimized_fastboot_smp4.json
```

---

## 3. Architectural and Subsystem Optimisations

The changes consolidated from `3cbc404..0ae9108` span five engineering layers.
Each stage preserved zero-orphan traceability, fail-closed rollback, and formal verification guarantees.

### Evolution Summary Across Consolidated Stages

| Stage | Primary Engineering Contribution |
| :--- | :--- |
| **Round 1** | `-O2` core builds, `AF_UNIX` `NIC` poll bypass, `StringOps`, `PMM` word scan, `%gs:16` `cpuId`, batched `CR3`-filtered `TLB` shootdowns, `256`-sector `ext2` cache, `wait4` yield fast-path |
| **Round 2** | Fused `IpcReplyRecv` (`58`), `8 kB` `SharedIpcBuffer` pools (`kIpcPayloadMax = 7848`), `O(1)` `HeapAllocator` lookup, `2`-stack `pthread` recycling, cached `VFS` credentials |
| **Fast Boot** | `etc/skip_selftests` marker skipping boot self-tests for fast interactive and benchmark startup |
| **Round 3** | Lazy `FPU` ownership (`CR0.TS`/`#NM`), `PCID` `NOFLUSH`, lockstep `CoW` cloning, `8`-sector read-ahead, contiguous-slice `PipeBuffer`, in-process pipes, per-endpoint `L3` locks, `--kvm` |
| **Round 4** | In-process `AF_UNIX` socketpairs, `O(1)` lock-free `close()`, ramdisk `execve` probe, `ElfRoPageCache`, packed `SSE2` `movups` `memcpy`, live `PerCpuRunQueue` work stealing |
| **Round 5** | Active `AP` Ring-3 scheduling with `onCpu` handoff guards, `IF=1` `g_execLock`, `g_consoleLock`, lazy zero-page `.bss`, eager `FPU` migration flush |
| **Plan A** | Lock-free signal exit check, register-only `IpcCallFast` (`59`) and `IpcReplyRecvFast` (`60`), `directHandoff()`, `O(1)` `ObjectTable` slot encoding, `128`-slot queues, blocking `WaitTid`, striped `g_vmLocks[16]` |
| **Plan B (Stages 1–4)** | Read-only seqlock `vDSO` clock page (`Vdso.hpp`), `isProtectedServer`/`pinToBsp` split, `popMatchingCpu()`, `ServerLock.hpp`, multi-worker `posix.elf` and `vfs.elf` (`<= 4` workers) |
| **Build & Bench** | Complete explicit CMake header `DEPENDS` (`167` entries), Vanguard `[granularity]` and `strict_tcb_paths`, host fingerprinting, calibration anchors, `--compare-rev` |

### 3.1 Build Pipeline, `-O2` Code Generation, and Memory Primitives

- **Core `-O2` compilation:** [CMakeLists.txt](../../CMakeLists.txt) enables `-O2` for `BOOTX64.EFI`, `kernel.elf`, all Ring-3 servers, and `libc`.
  Freestanding memory translation units (`MemoryOps.cpp`, `String.cpp`) add `-fno-builtin` to prevent recursive self-lowering.
- **Sound incremental builds:** All five explicit header `DEPENDS` lists in [CMakeLists.txt](../../CMakeLists.txt) now track transitive headers (`167` total entries, up from `77`).
- **Word and vector memory loops:** [StringOps.hpp](../../include/victorios/libc/StringOps.hpp) adds unaligned `64`-bit copies and packed `16`-byte `SSE2` `movups` transfers with zero `movaps` faults.
  `MemoryOps.cpp` and `zeroizePage4K()` use `rep movsq` and `rep stosq`.
  `userCopyBytesAsm` in [Syscall.S](../../kernel/arch/x86_64/Syscall.S) uses word-wise `rep movsq` inside `#PF`-fixup bounds.
- **Formatting and allocation:** [PrintfScanf.hpp](../../include/victorios/libc/PrintfScanf.hpp) formats base-10 integers with a pair table and power-of-two bases with masks.
  [Allocator.hpp](../../include/victorios/libc/Allocator.hpp) adds `O(1)` direct header lookup for `malloc`/`free`.
  [Pthread.cpp](../../libc/src/thread/Pthread.cpp) keeps a bounded `2`-stack recycling cache to cut `pthread_create`/`join` `mmap` churn.

### 3.2 Fast-Path Microkernel `IPC`, Syscall Exit, and Read-Only `vDSO`

```mermaid
sequenceDiagram
    autonumber
    participant C as Client (CPU k)
    participant P as vDSO Page (RO)
    participant K as Kernel (syscallDispatch)
    participant S as Server Worker k

    C->>P: Read seq0 (even), copy ticks & wall base, read seq1
    P-->>C: Accept iff seq0 == seq1 (0 syscalls)
    C->>K: IpcCallFast (59) in RDI..R9 (0 stac/clac copies)
    K->>K: O(1) ObjectTable lookup + Endpoint::call(deferWake=true)
    K->>S: popMatchingCpu(k) + directHandoff() (defer FPU flush)
    S->>K: IpcReplyRecvFast (60) in RDI..R9
    K->>C: directHandoff() back to caller + lock-free signal check
```

- **Lock-free syscall exit:** `processPendingMaskAtomic()` skips `g_signalLock` whenever zero deliverable signals are pending.
  [Entry.cpp](../../libc/src/crt/Entry.cpp) caches the caller `TID` at `%fs:0`, and `IpcLockGuard` stays lock-free before `pthread_create()` while excluding `SIGCANCEL`.
- **Register-only and fused `IPC`:** [Syscall.hpp](../../include/victorios/abi/Syscall.hpp) defines fused `IpcReplyRecv` (`58`), register-only `IpcCallFast` (`59`), and `IpcReplyRecvFast` (`60`).
  Requests carrying capability grants fall back automatically to the buffer path.
- **Direct handoff and `O(1)` dispatch:** [ObjectTable.hpp](../../include/victorios/ipc/ObjectTable.hpp) encodes the endpoint slot in the low `8` bits of `objectId`.
  [Endpoint.hpp](../../include/victorios/ipc/Endpoint.hpp) expands queues to `128` slots, caches `replyTargetPtr`, and supports `deferWake`.
  [Scheduler.hpp](../../include/victorios/sched/Scheduler.hpp) switches straight to the peer via `directHandoff()`, deferring `fxsave64`/`fxrstor64` on same-core server switches.
- **Read-only `vDSO` clock page:** [Vdso.hpp](../../include/victorios/abi/Vdso.hpp) maps one `4 kB` read-only, no-execute page at `0x000070000FFFF000` into every user address space.
  `CPU 0` updates ticks, wall-clock base, and `onlineCpus` under an odd/even seqlock, and `libc` falls back to syscalls after `64` contended retries.

### 3.3 `SMP` Scheduling, `PCID`/`TLB` Shootdowns, and Multi-Worker Servers

```mermaid
flowchart TD
    C0["Client (CPU 0)"] --> PEP["POSIX Endpoint"]
    C1["Clients (CPU 1..3)"] --> PEP
    PEP -->|"popMatchingCpu(k)"| PW0["posix Worker 0 (CPU 0)"]
    PEP -->|"popMatchingCpu(k)"| PWk["posix Workers 1..3 (CPU 1..3)"]
    PW0 -->|"g_procsLock (Read/Write)"| VEP["VFS Endpoint (Badge-Keyed 8 kB Buffers)"]
    PWk -->|"g_procsLock (Read/Write)"| VEP
    VEP --> VW0["vfs Worker 0 (CPU 0)"]
    VEP --> VWk["vfs Workers 1..3 (CPU 1..3)"]
    VW0 -->|"g_vfsLock Write (ext2/RTC/mutations)"| Down["blk.elf / drv.elf / net.elf (pinToBsp=true)"]
```

- **Per-CPU caches and `TLB`/`PCID`:** `%gs:16` caches `currentCpuId()`, and per-CPU slots cache `FS_BASE` and `CR3`.
  `broadcastTlbShootdownRange()` batches page ranges and skips peer cores with inactive `CR3`.
  Hardware Process-Context Identifier (`PCID`) tracking expands to `136` entries with Dekker ordering and `CR4.PCIDE` `NOFLUSH` switching.
- **Multi-core user scheduling:** `PerCpuRunQueue` and work stealing run live across `AP 1..3` with `onCpu` handoff guards and eager `FPU` migration flushes.
  `kMaxPendingDestroyPml4s` rises to `128`, `g_vmLocks[16]` stripes virtual-memory locking, `g_reclaimEpoch` skips idle reclaim sweeps, and `WaitTid` blocks instead of polling.
- **Server role split and CPU-local dispatch:** [Thread.hpp](../../include/victorios/sched/Thread.hpp) splits `isProtectedServer` from `pinToBsp`.
  Hardware servers (`init`, `drv`, `blk`, `net`) stay pinned to `CPU 0`.
  `ThreadQueue::popMatchingCpu()` prefers idle workers whose `affinityCpu` matches the caller core, avoiding cross-core `IPI` bounces.
- **Multi-worker `posix.elf` and `vfs.elf`:** [ServerLock.hpp](../../include/victorios/sys/ServerLock.hpp) supplies `UserSpinMutex` and `UserRwLock` with bounded `64`-spin loops and futex fallback.
  Both servers spawn up to `4` pinned workers using `onlineCpus` from the `vDSO` page, dynamic stacks, and badge-keyed per-worker `8 kB` `SharedIpcBuffer` pools.
  Read-only `GetCreds`, `GetPid`, `GetPpid`, unchrooted `Stat`, and in-memory `VFS` reads execute concurrently under shared read locks.
  A failed compare-and-swap inside `UserRwLock::lockRead()` now executes `continue;` so `kRwWaiterBit` cannot stall with zero holders.

### 3.4 Memory, `ELF64` Lifecycle, Filesystems, Pipes, and Networking

- **Allocator and paging:** [PhysicalAllocator.hpp](../../include/victorios/mm/PhysicalAllocator.hpp) scans `64`-bit bitmap words using `__builtin_ctzll`.
  [PageTable.hpp](../../include/victorios/mm/PageTable.hpp) caches leaf page-table mappings, and [UserSpace.hpp](../../include/victorios/mm/UserSpace.hpp) adds lockstep `CoW` fork cloning and lazy `CoW` zero-page `.bss`.
- **`ELF64` and `execve`:** [UserSpace.hpp](../../include/victorios/mm/UserSpace.hpp) maps raw full-page `ELF64` frames and shares immutable ramdisk `ET_DYN` pages via `ElfRoPageCache`.
  [Process.cpp](../../libc/src/posix/Process.cpp) probes ramdisk images directly to skip `open`/`read`/`close` during `execve()`.
- **Storage and `VFS`:** [ServiceProtocol.hpp](../../include/victorios/ipc/ServiceProtocol.hpp) enlarges `SharedIpcBuffer` to `8 kB` (`kIpcPayloadMax = 7848`) so `4 kB` transfers fit in one `IPC` call.
  [Ext2Fs.hpp](../../include/victorios/fs/Ext2Fs.hpp) layers a `256`-sector (`128 kB`) write-back cache with `8`-sector read-ahead and `15`-sector `blk.elf` transfers.
- **Process server fast paths:** [ProcessTable.hpp](../../include/victorios/sys/ProcessTable.hpp) adds `O(1)` `m_byClientSlot[]` lookup, and [FileLockTable.hpp](../../include/victorios/sys/FileLockTable.hpp) adds `O(1)` lock-free `close()` bypass.
  [PosixMain.cpp](../../userspace/posix/PosixMain.cpp) caches per-worker `VFS` credentials, latches `g_vfsChrootEverUsed`, and hosts `32` in-process pipes plus `16` `AF_UNIX` stream socketpairs using contiguous-slice [Pipe.hpp](../../include/victorios/fs/Pipe.hpp).
- **Networking stall fix:** [NetMain.cpp](../../userspace/net/NetMain.cpp) skips `sysIrqWait(5U, ...)` for local and `AF_UNIX` sockets using `needsHardwareRx`, eliminating the `300 ms` round-trip stall.
  [Socket.cpp](../../libc/src/net/Socket.cpp) removes upfront metadata `IPC` queries and forwards flags and `SO_RCVTIMEO` on `kErrAgain`.

### 3.5 Formal Verification and Strict `SysML` v2 Granularity

- **Strict requirement granularity:** [vanguard.toml](../../vanguard.toml) enables `[granularity]`, `strict_tcb_paths = true`, British English, and metric SI unit enforcement.
  Multi-file requirements decompose into single-file leaf requirements traced directly to code symbols and test suites.
- **New proofs and tests:** [vdso_time_bmc.cpp](../../verification/bmc/vdso_time_bmc.cpp) and [server_lock_bmc.cpp](../../verification/bmc/server_lock_bmc.cpp) add symbolic `ESBMC` harnesses with vacuity probes.
  [IpcRendezvous.tla](../../verification/tla/IpcRendezvous.tla) expands to a `2`-client, `2`-server `TLC` model.
  [VdsoTest.cpp](../../tests/host/VdsoTest.cpp) and [ServerLockTest.cpp](../../tests/host/ServerLockTest.cpp) add host `GTest` and `ASan`/`UBSan` coverage.

---

## 4. Mathematical Formulation and Complete Same-Host Results

### Analytical Models

For synchronous `IPC`, baseline cost $T_{\text{base}}$ sums four buffer copies, two signal locks, two queue scans, and two `FPU` flushes:

$$
T_{\text{base}} = 4T_c + 2T_s + 2T_q + 2T_f + T_m + T_b
$$

Fast-path registers remove $4T_c$, atomic exit checks remove $2T_s$, `directHandoff()` removes $2T_q$, and same-CPU deferral removes $2T_f$:

$$
T_{\text{fast}} = 2T_h + T_m + T_b, \qquad S_{\text{getuid}} = \frac{231611}{68151} \approx 3.40\times \quad (\text{-smp 4})
$$

For `vDSO` time reads, a snapshot is linearisable when the even pre-read sequence equals the post-read sequence:

$$
\text{valid}(s_0, s_1) \iff (s_0 \bmod 2 = 0) \;\land\; (s_0 = s_1)
$$

For four-core parallel scaling, speedup $S_4$ and efficiency $E_4$ across `getuid` and `stat` satisfy:

$$
S_4^{\text{getuid}} = \frac{76551}{20251} \approx 3.78\times \quad (E_4 \approx 94.5\%)
$$

$$
S_4^{\text{stat}} = \frac{194841}{60854} \approx 3.20\times \quad (E_4 \approx 80.0\%)
$$

Cross-host anchor-normalised speedup divides raw cycles $c$ by matching calibration anchor cycles $a$:

$$
\text{Norm}_x = \frac{c_{\text{old}} / a_{\text{old}}}{c_{\text{new}} / a_{\text{new}}}
$$

### Visual Performance Charts

```mermaid
xychart-beta
    title "Boot to Userspace Time (ms, Lower is Better)"
    x-axis ["Base SMP-1", "Opt SMP-1", "Fast SMP-1", "Base SMP-4", "Opt SMP-4", "Fast SMP-4"]
    y-axis "Boot Time (ms)" 0 --> 10000
    bar [8839.2, 7655.1, 6351.4, 8864.8, 7859.4, 6599.2]
```

```mermaid
xychart-beta
    title "Parallel 4-Process IPC Latency (Cycles/op, Lower is Better)"
    x-axis ["getuid B-4", "getuid O-1", "getuid O-4", "stat B-4", "stat O-1", "stat O-4"]
    y-axis "Cycles/op" 0 --> 650000
    bar [253697, 76551, 20251, 613653, 194841, 60854]
```

```mermaid
xychart-beta
    title "SMP-4 Cycle Speedup Over Baseline (x, Selected Subsystems)"
    x-axis ["vDSO", "4p getuid", "4p stat", "mprot-4k", "fork-cow", "fork-exec", "ext2-4k", "memcpy", "memset"]
    y-axis "Speedup (x)" 0 --> 60
    bar [9.59, 12.53, 10.08, 14.19, 15.50, 23.22, 31.79, 23.23, 56.28]
```

### Suite Timing Summary (`fp=2f2cc32ae5d1`, `--runs 3` Medians)

| Run Metric | `-smp 1` Base | `-smp 1` Opt | `-smp 1` Fast Boot | `-smp 4` Base | `-smp 4` Opt | `-smp 4` Fast Boot |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| Boot to userspace (`ms`) | `8,839.2` | `7,655.1` | `6,351.4` | `8,864.8` | `7,859.4` | `6,599.2` |
| `unix_sock_pingpong_64b` (`ms`) | `62,251.9` | `29.6` | `30.0` | `62,251.4` | `40.0` | `40.5` |
| Remaining `27` benchmarks (`ms`) | `6,207.6` | `647.6` | `655.8` | `6,494.9` | `553.3` | `538.4` |
| Total wall clock (`ms`) | `77,298.7` | `8,332.3` | `7,037.2` | `77,611.1` | `8,452.8` | `7,178.0` |

### Complete `28`-Benchmark Results: `-smp 1` (Base `fcb2ff9` vs Optimised)

*Note: Decimal SI `MB/s` multiplies binary `mib_per_s` from JSON by `1.048576`.*

| Benchmark | Iters | Base cyc/op | Opt cyc/op | Cyc x | Base µs/op | Opt µs/op | Wall x | Opt MB/s |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `calib_alu_loop` | 20,000 | 594 | 621 | `0.96x` | 0.21 | 0.20 | `1.07x` | — |
| `calib_mem_sweep_64k` | 2,000 | 89,012 | 87,852 | `1.01x` | 23.90 | 23.52 | `1.02x` | 2,785.79 |
| `syscall_gettid` | 20,000 | 2,200 | 798 | `2.76x` | 0.60 | 0.23 | `2.64x` | — |
| `syscall_getticks` | 20,000 | 2,258 | 833 | `2.71x` | 0.62 | 0.23 | `2.65x` | — |
| `vdso_clock_gettime` | 20,000 | 2,826 | 289 | **`9.78x`** | 0.77 | 0.10 | **`8.14x`** | — |
| `sched_yield` | 5,000 | 5,164 | 1,879 | `2.75x` | 1.45 | 0.69 | `2.11x` | — |
| `ipc_posix_getuid` | 2,000 | 218,049 | 70,830 | `3.08x` | 58.21 | 19.04 | `3.06x` | — |
| `ipc_parallel_4proc_getuid` | 4,000 | 236,397 | 76,551 | `3.09x` | 69.06 | 21.27 | `3.25x` | — |
| `ipc_vfs_stat` | 500 | 557,055 | 185,655 | `3.00x` | 150.70 | 51.00 | `2.96x` | — |
| `ipc_parallel_4proc_vfs_stat` | 2,000 | 587,811 | 194,841 | `3.02x` | 167.02 | 52.54 | `3.18x` | — |
| `pthread_mutex_uncontended` | 10,000 | 1,702 | 437 | `3.89x` | 0.53 | 0.16 | `3.29x` | — |
| `pthread_cond_pingpong` | 200 | 69,385 | 23,668 | `2.93x` | 54.00 | 20.59 | `2.62x` | — |
| `pthread_create_join` | 30 | 9,456,460 | 100,304 | **`94.28x`** | 2,615.17 | 51.19 | **`51.09x`** | — |
| `mmap_munmap_4k` | 300 | 166,750 | 17,311 | **`9.63x`** | 47.73 | 6.76 | `7.06x` | — |
| `mmap_munmap_64k` | 100 | 2,197,124 | 108,397 | **`20.27x`** | 588.39 | 31.91 | **`18.44x`** | 2,053.70 |
| `mprotect_4k` | 500 | 23,344 | 8,307 | `2.81x` | 7.53 | 3.11 | `2.42x` | — |
| `fork_wait_cow` | 20 | 38,013,005 | 2,358,302 | **`16.12x`** | 10,256.15 | 672.25 | **`15.26x`** | — |
| `fork_exec_true` | 10 | 471,199,255 | 14,443,393 | **`32.62x`** | 138,967.74 | 4,404.32 | **`31.55x`** | — |
| `pipe_pingpong_1b` | 200 | 2,173,387 | 513,003 | `4.24x` | 610.98 | 143.76 | `4.25x` | 0.01 |
| `pipe_rw_2k` | 500 | 1,864,012 | 201,985 | `9.23x` | 499.61 | 55.17 | `9.06x` | 37.12 |
| `vfs_tmp_rw_4k` | 200 | 4,283,894 | 708,848 | `6.04x` | 1,162.23 | 200.37 | `5.80x` | 20.44 |
| `ext2_mnt_rw_4k` | 64 | 20,780,066 | 775,414 | **`26.80x`** | 6,201.87 | 321.25 | **`19.31x`** | 12.75 |
| `unix_sock_pingpong_64b` | 200 | 1,137,164,196 | 518,794 | **`2,191.94x`** | 311,259.43 | 147.88 | **`2,104.88x`** | 0.43 |
| `udp_loopback_64b` | 200 | 1,948,501 | 317,823 | `6.13x` | 558.32 | 105.43 | `5.30x` | 0.61 |
| `libc_malloc_free_64b` | 10,000 | 24,000 | 1,661 | **`14.45x`** | 6.42 | 0.47 | **`13.51x`** | 134.80 |
| `libc_memcpy_64k` | 2,000 | 2,289,072 | 100,034 | **`22.88x`** | 607.59 | 26.75 | **`22.72x`** | 2,450.12 |
| `libc_memset_64k` | 2,000 | 1,894,084 | 35,997 | **`52.62x`** | 503.03 | 9.73 | **`51.70x`** | 6,736.29 |
| `libc_snprintf` | 2,000 | 18,807 | 4,679 | `4.02x` | 5.72 | 1.74 | `3.30x` | — |

### Complete `28`-Benchmark Results: `-smp 4` (Base `fcb2ff9` vs Optimised)

| Benchmark | Iters | Base cyc/op | Opt cyc/op | Cyc x | Opt µs/op | Wall x | Opt `4/1` | Opt MB/s |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `calib_alu_loop` | 20,000 | 593 | 595 | `1.00x` | 0.20 | `1.03x` | `0.96x` | — |
| `calib_mem_sweep_64k` | 2,000 | 89,132 | 87,589 | `1.02x` | 23.51 | `1.02x` | `1.00x` | 2,787.49 |
| `syscall_gettid` | 20,000 | 2,233 | 804 | `2.78x` | 0.23 | `2.65x` | `1.01x` | — |
| `syscall_getticks` | 20,000 | 2,264 | 845 | `2.68x` | 0.24 | `2.57x` | `1.01x` | — |
| `vdso_clock_gettime` | 20,000 | 2,877 | 300 | **`9.59x`** | 0.10 | `7.65x` | `1.04x` | — |
| `sched_yield` | 5,000 | 5,401 | 1,844 | `2.93x` | 0.57 | `2.66x` | `0.98x` | — |
| `ipc_posix_getuid` | 2,000 | 231,611 | 68,151 | `3.40x` | 18.37 | `3.37x` | `0.96x` | — |
| `ipc_parallel_4proc_getuid` | 4,000 | 253,697 | 20,251 | **`12.53x`** | 6.18 | **`12.04x`** | **`0.26x`** | — |
| `ipc_vfs_stat` | 500 | 599,531 | 187,533 | `3.20x` | 51.44 | `3.15x` | `1.01x` | — |
| `ipc_parallel_4proc_vfs_stat` | 2,000 | 613,653 | 60,854 | **`10.08x`** | 16.95 | **`10.31x`** | **`0.31x`** | — |
| `pthread_mutex_uncontended` | 10,000 | 1,728 | 450 | `3.84x` | 0.18 | `3.05x` | `1.03x` | — |
| `pthread_cond_pingpong` | 200 | 75,167 | 87,047 | `0.86x` | 39.66 | `1.42x` | `3.68x` | — |
| `pthread_create_join` | 30 | 13,297,645 | 126,198 | **`105.37x`** | 58.96 | **`62.17x`** | `1.26x` | — |
| `mmap_munmap_4k` | 300 | 216,684 | 18,038 | **`12.01x`** | 7.04 | `8.81x` | `1.04x` | — |
| `mmap_munmap_64k` | 100 | 2,913,246 | 110,648 | **`26.33x`** | 32.38 | **`24.05x`** | `1.02x` | 2,024.13 |
| `mprotect_4k` | 500 | 135,987 | 9,581 | **`14.19x`** | 3.45 | **`10.92x`** | **`1.15x`** | — |
| `fork_wait_cow` | 20 | 38,037,616 | 2,453,627 | **`15.50x`** | 691.30 | **`15.03x`** | `1.04x` | — |
| `fork_exec_true` | 10 | 456,005,392 | 19,639,023 | **`23.22x`** | 5,790.10 | **`22.79x`** | `1.36x` | — |
| `pipe_pingpong_1b` | 200 | 2,320,466 | 708,674 | `3.27x` | 198.53 | `3.31x` | `1.38x` | 0.01 |
| `pipe_rw_2k` | 500 | 2,018,595 | 206,449 | `9.78x` | 56.54 | `9.57x` | `1.02x` | 36.22 |
| `vfs_tmp_rw_4k` | 200 | 4,656,307 | 615,467 | `7.57x` | 175.44 | `7.20x` | `0.87x` | 23.35 |
| `ext2_mnt_rw_4k` | 64 | 21,640,686 | 680,833 | **`31.79x`** | 302.04 | **`21.36x`** | `0.88x` | 13.56 |
| `unix_sock_pingpong_64b` | 200 | 1,137,158,458 | 716,379 | **`1,587.37x`** | 199.93 | **`1,556.85x`** | `1.38x` | 0.32 |
| `udp_loopback_64b` | 200 | 2,061,928 | 310,326 | `6.64x` | 103.33 | `5.70x` | `0.98x` | 0.62 |
| `libc_malloc_free_64b` | 10,000 | 24,777 | 1,674 | **`14.80x`** | 0.48 | **`13.81x`** | `1.01x` | 133.69 |
| `libc_memcpy_64k` | 2,000 | 2,314,312 | 99,605 | **`23.23x`** | 26.63 | **`23.08x`** | `1.00x` | 2,460.74 |
| `libc_memset_64k` | 2,000 | 2,014,762 | 35,800 | **`56.28x`** | 9.71 | **`55.09x`** | `0.99x` | 6,752.25 |
| `libc_snprintf` | 2,000 | 19,198 | 4,688 | `4.10x` | 1.76 | `3.27x` | `1.00x` | — |

### Portable Derived Ratios

| Ratio | Base `-smp 1` | Opt `-smp 1` | Base `-smp 4` | Opt `-smp 4` | Fast `-smp 4` |
| :--- | ---: | ---: | ---: | ---: | ---: |
| `vdso_vs_syscall_x` | `0.80` | **`2.88`** | `0.79` | **`2.82`** | **`2.94`** |
| `ipc_posix_per_syscall` | `99.11` | `88.76` | `103.72` | `84.77` | `82.46` |
| `ipc_vfs_per_syscall` | `253.21` | `232.65` | `268.49` | `233.25` | `229.88` |
| `ipc_posix_per_alu` | `367.09` | `114.06` | `390.57` | `114.54` | `115.55` |
| `ipc_vfs_per_alu` | `937.80` | `298.96` | `1,011.01` | `315.18` | `322.14` |
| `parallel_4proc_getuid_ratio` | `0.92` | `0.93` | `0.91` | **`3.37`** | **`2.90`** |
| `parallel_4proc_vfs_stat_ratio` | `0.95` | `0.95` | `0.98` | **`3.08`** | **`2.42`** |

### Core Binary Footprint (`-O0` vs `-O2`)

| Binary | Baseline (bytes) | Optimised (bytes) | Delta |
| :--- | ---: | ---: | ---: |
| `BOOTX64.EFI` | 20,992 | 14,336 | `-31.7%` |
| `kernel.elf` | 2,708,136 | 2,819,520 | `+4.1%` |
| `init.elf` | 10,864 | 9,896 | `-8.9%` |
| `drv.elf` | 16,160 | 14,376 | `-11.0%` |
| `blk.elf` | 16,584 | 10,120 | `-39.0%` |
| `vfs.elf` | 2,673,064 | 2,652,000 | `-0.8%` |
| `net.elf` | 372,320 | 350,040 | `-6.0%` |
| `posix.elf` | 2,455,832 | 2,416,120 | `-1.6%` |
| `libc/libc.a` | 1,206,558 | 988,346 | `-18.1%` |
| `libc.so` | 851,312 | 675,704 | `-20.6%` |
| `ld-victorios.so` | 104,680 | 67,592 | `-35.4%` |
| `xcu.elf` | 396,696 | 359,880 | `-9.3%` |

*Note: `kernel.elf`, `vfs.elf`, and `posix.elf` contain static BSS caches and `128`-slot queues alongside `-O2` text reductions.*

---

## 5. Quality Gate Verification Evidence and Trade-Offs

### Full `CTest` Quality Gate Results (`11/11` Passed, `589.73 s` Total)

| # | `CTest` Gate | Duration | Verified Result |
| ---: | :--- | ---: | :--- |
| 1 | `host_unit_tests` | `0.12 s` | `377/377` tests across `68` suites passed |
| 2 | `qemu_uefi_boot_test` | `7.65 s` | `-smp 1` `OVMF` boot and self-tests passed |
| 3 | `qemu_smp4_boot_test` | `8.01 s` | `-smp 4` `AP` scheduling and `TLB` shootdowns passed |
| 4 | `qemu_xcu_utilities_test` | `2.35 s` | `89/89` sovereign `XCU` utilities verified |
| 5 | `webkit_format_check` | `1.33 s` | `295` C and C++ files passed WebKit `clang-format` |
| 6 | `doxygen_coverage_check` | `43.35 s` | `1,001` HTML, `577` XML, `8,226` declarations `100%` documented |
| 7 | `ste100_style_check` | `1.46 s` | `240` files, `22,669` sentences passed `ASD-STE100` |
| 8 | `host_coverage_check` | `106.89 s` | `91.8%` lines (`19,041/20,743`), `97.7%` funcs, `75.3%` branches |
| 9 | `sysml_verify` | `225.93 s` | `14` `SysML` files, `500` reqs, `51` `ESBMC`, `9` `SMT`, `6` `TLA+`, `0` orphans |
| 10 | `host_sanitisers_and_fuzz_check` | `168.70 s` | `58/58` `ASan`/`UBSan` host files and `2` `libFuzzer` targets passed |
| 11 | `test_matrix_check` | `23.93 s` | `11/11` categories passed, `0` waivers |

*New header coverage:* [Vdso.hpp](../../include/victorios/abi/Vdso.hpp) reached `100.0%` lines, `100.0%` functions, and `88.1%` branches.
[ServerLock.hpp](../../include/victorios/sys/ServerLock.hpp) reached `98.1%` lines, `100.0%` functions, and `90.9%` branches.

### Documented Engineering Trade-Offs

- **Default `qemu64` lacks `CPUID.PCID`:** Under default `QEMU` `TCG`, `g_hasPcid` stays `false`, so address-space switches flush the `TLB`.
  Real `x86_64` hardware and `--kvm` activate the `136`-entry `PCID` `NOFLUSH` pool automatically.
- **Cross-core ping-pong vs parallel throughput:** On `-smp 4`, `pthread_cond_pingpong` rises in raw cycles (`75,167 → 87,047`, `0.86x`) while improving wall time (`56.50 → 39.66 µs/op`, `1.42x`).
  Unpinned multi-worker `posix.elf` and `vfs.elf` also push `fork_exec_true` to `19.64M` cycles (`1.36x` of `-smp 1`) in exchange for `3.78x` and `3.20x` four-core parallel scaling.
- **Single-writer slow path in `vfs.elf`:** `ext2`, `RTC`, console, and mutating calls still acquire exclusive `g_vfsLock`, and `blk.elf`/`drv.elf`/`net.elf` stay single-threaded on `CPU 0`.
- **Sub-tick `vDSO` resolution:** `tscFreqHz` stays `0` until invariant `TSC` calibration lands, so `vDSO` timestamps step at the `10 ms` (`100 Hz`) kernel tick.
- **Same-host authority:** Always prefer `--compare-rev <git-ref>` on identical hardware when citing performance deltas; `calib_alu_loop` and `calib_mem_sweep_64k` catch drift across hosts.

---

## 6. Related Documents

- Project Overview: [README.md](../../README.md)
- System Architecture: [ARCHITECTURE.md](../../ARCHITECTURE.md)
- Baseline Report: [core-os-performance-baseline.md](core-os-performance-baseline.md)
- Hardening and Verification Report: [core-os-hardening-and-verification-report.md](core-os-hardening-and-verification-report.md)
- Benchmark Harness: [core_os_bench.c](../../tests/bench/core_os_bench.c) and [bench_core_os.py](../../tools/bench_core_os.py)
