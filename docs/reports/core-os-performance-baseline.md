# VictoriOS Core OS Performance Baseline Report

**Date:** 2026-12-22
**Git Commit:** `9510e0b` (`posix-2024-sysml-verified`)
**Status:** Baseline Captured (`23/23` passed on `-smp 1` and `-smp 4`)
**Target:** Core Operating System (`OS`): `BOOTX64.EFI`, `kernel.elf`, Ring-3 servers, and in-tree `libc`
**Harness:** [core_os_bench.c](../../tests/bench/core_os_bench.c) and [bench_core_os.py](../../tools/bench_core_os.py)
**Raw Data:** `build/benchmarks/baseline_smp1.json`, `build/benchmarks/baseline_smp4.json`

---

## 1. Executive Summary

This report records the first performance baseline for the **VictoriOS** Core `OS`.
All `23` microbenchmarks passed on both single-core (`-smp 1`) and four-core (`-smp 4`) `QEMU` runs.
The current baseline prioritises formal verifiability and clarity over speed, with zero Core `OS` tuning applied.

### Headline Metrics

| Metric | `-smp 1` | `-smp 4` | Engineering Significance |
| :--- | ---: | ---: | :--- |
| Boot to userspace (`[BENCH] READY`) | `9,368.0 ms` | `9,644.3 ms` | Unoptimized (`-O0`) kernel and servers slow startup |
| Total benchmark wall time | `77,402.9 ms` | `77,913.1 ms` | `unix_sock_pingpong_64b` consumes `80.4%` (`62.3 s`) |
| Fastest Ring-0 syscall (`syscall_gettid`) | `2,454 cyc` (`0.70 us`) | `2,825 cyc` (`0.80 us`) | `syscall`/`sysret` entry path is healthy |
| Single-hop `IPC` (`ipc_posix_getuid`) | `244,139 cyc` (`65.17 us`) | `258,048 cyc` (`68.93 us`) | `99.5x` slower than a raw `GetTid` syscall |
| Worst defect (`unix_sock_pingpong_64b`) | `1.137B cyc` (`311.29 ms`) | `1.137B cyc` (`311.26 ms`) | `482x` slower than `udp_loopback_64b` |
| Worst `SMP` scaling (`mprotect_4k`) | `27,250 cyc` (`8.78 us`) | `151,417 cyc` (`41.87 us`) | `5.56x` slower from per-page `TLB` shootdown `IPI` |
| `libc` `memcpy` / `memset` (`64 KiB`) | `94.61` / `121.77 MiB/s` | `95.10` / `116.02 MiB/s` | Byte-by-byte `-O0` loops cap memory bandwidth |
| Largest core binaries (`kernel` / `vfs` / `posix`) | `2,645` / `2,610` / `2,398 KiB` | Identical | Unoptimized code inflates binary footprint |

### Top Five Findings

1. **Critical `AF_UNIX` stall (`311.3 ms/op`):** `net.elf` executes a `150 ms` `e1000` `IRQ` wait on empty `AF_UNIX` reads. This single bug accounts for `80.4%` of total suite runtime.
2. **Severe `SMP` `TLB` shootdown penalty (`5.56x`):** `VmProtect` and `VmUnmap` trigger one global `IPI` shootdown per page. Every shootdown hits all peer cores regardless of active `CR3`.
3. **Unoptimized Core `OS` builds (`-O0`):** `CMakeLists.txt` omits `-O2` for `kernel.elf`, core Ring-3 servers, and `libc`. Byte-wise `memCpy` and `memSet` limit throughput to `95`–`122 MiB/s`.
4. **High synchronous `IPC` overhead (`99.5x`–`255.3x`):** `getuid()` takes `65.2 us` and `stat("/etc/motd")` takes `169.7 us`. `kIpcPayloadMax` sits below `4096` bytes, splitting `4 KiB` reads and writes.
5. **Uncached storage and linear `PMM` scans:** `ext2_mnt_rw_4k` reaches only `0.56 MiB/s` (`0.44 MiB/s` on `-smp 4`). `PhysicalAllocator::allocateFrame()` scans one bitmap bit per iteration.

---

## 2. Test Methodology and Environment

All runs use an identical, reproducible `QEMU` configuration matching the project boot tests.
Because `/dev/kvm` is absent in this environment, `QEMU` runs under Tiny Code Generator (`TCG`) emulation.
The runner executes `-smp 1` and `-smp 4` sequentially to prevent contention on disk images or host cores.

### Execution Environment

| Parameter | Value |
| :--- | :--- |
| Emulator | `QEMU` `10.2.2` (`qemu-system-x86_64`, `TCG`, no `/dev/kvm`) |
| Machine & Devices | `-machine q35 -device intel-iommu,intremap=off -m 256M -nographic -no-reboot` |
| Firmware | `OVMF` (`OVMF_CODE.fd` read-only + fresh `OVMF_VARS.fd` copy per run) |
| Network & Storage | `e1000` (`user` netdev) + `ide-hd` (`4 MiB` `ext2` image) |
| Benchmark Binary | Static position-independent executable (`PIE`) compiled with `-O2 -fno-builtin` |
| Core `OS` Flags | Default unoptimized flags (`-O0`) in `kernel.elf`, servers, and `libc` |

### Dual-Metric Instrumentation

Each benchmark records two independent measurements over serial output:

- **Guest Read Time-Stamp Counter (`RDTSC`) cycles:** Serialised `lfence; rdtsc` brackets measure `cycles_per_op` inside Ring 3.
- **Host monotonic wall clock:** `bench_core_os.py` records `wall_ms`, `wall_us_per_op`, and `mib_per_s` between `[BENCH] START` and `[BENCH] RESULT`.

The core timing and syscall helpers from [core_os_bench.c](../../tests/bench/core_os_bench.c#L51-L89) prevent compiler reordering and libc overhead:

```c
static inline uint64_t readTscStart(void)
{
    uint32_t lo = 0U;
    uint32_t hi = 0U;
    asm volatile("lfence\n\trdtsc" : "=a"(lo), "=d"(hi) : : "memory");
    return ((uint64_t)hi << 32) | (uint64_t)lo;
}

static inline int64_t rawSyscall3(uint64_t number, uint64_t arg0, uint64_t arg1, uint64_t arg2)
{
    int64_t result = (int64_t)number;
    uint64_t rdiVal = arg0;
    uint64_t rsiVal = arg1;
    uint64_t rdxVal = arg2;
    asm volatile("syscall"
        : "+a"(result), "+D"(rdiVal), "+S"(rsiVal), "+d"(rdxVal)
        :
        : "rcx", "r8", "r9", "r10", "r11", "memory");
    return result;
}
```

### Reproducibility Commands

Run the commands below sequentially from the repository root to reproduce or compare results:

```bash
python3 tools/bench_core_os.py --smp 1 --save build/benchmarks/baseline_smp1.json
python3 tools/bench_core_os.py --smp 4 --save build/benchmarks/baseline_smp4.json
python3 tools/bench_core_os.py --smp 1 --compare build/benchmarks/baseline_smp1.json
python3 tools/bench_core_os.py --smp 4 --compare build/benchmarks/baseline_smp4.json
```

---

## 3. Complete Baseline Results (`-smp 1` vs `-smp 4`)

### Suite Timing Summary

| Run Metric | `-smp 1` | `-smp 4` | Ratio (`SMP-4 / SMP-1`) |
| :--- | ---: | ---: | ---: |
| Boot to userspace (`[BENCH] READY`) | `9,368.0 ms` | `9,644.3 ms` | `1.03x` |
| `unix_sock_pingpong_64b` only | `62,257.2 ms` | `62,251.3 ms` | `1.00x` |
| Remaining 22 benchmarks combined | `5,777.7 ms` | `6,017.5 ms` | `1.04x` |
| Total wall clock | `77,402.9 ms` | `77,913.1 ms` | `1.01x` |

### All 23 Microbenchmark Results

*Note: `MiB/s` uses `bytes_per_op * iters` divided by host wall time. For read-plus-write benchmarks, `bytes_per_op` counts one transfer side.*

| Benchmark | Subsystem | Iters | SMP-1 cyc/op | SMP-1 us/op | SMP-4 cyc/op | SMP-4 us/op | SMP-4 / SMP-1 | SMP-1 / SMP-4 MB/s |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `syscall_gettid` | Syscall | 20,000 | 2,454 | 0.70 | 2,825 | 0.80 | `1.15x` | — |
| `syscall_getticks` | Syscall | 20,000 | 2,563 | 0.70 | 2,633 | 0.72 | `1.03x` | — |
| `sched_yield` | Scheduler | 5,000 | 5,920 | 1.66 | 5,905 | 1.66 | `1.00x` | — |
| `ipc_posix_getuid` | `IPC` | 2,000 | 244,139 | 65.17 | 258,048 | 68.93 | `1.06x` | — |
| `ipc_vfs_stat` | `IPC` / `VFS` | 500 | 626,583 | 169.74 | 572,912 | 155.30 | `0.91x` | — |
| `pthread_mutex_uncontended` | Threads | 10,000 | 1,615 | 0.53 | 1,302 | 0.43 | `0.81x` | — |
| `pthread_cond_pingpong` | Futex | 200 | 86,416 | 62.30 | 77,888 | 54.27 | `0.90x` | — |
| `pthread_create_join` | Threads | 30 | 10,385,672 | 2,861.69 | 12,672,042 | 3,480.94 | `1.22x` | — |
| `mmap_munmap_4k` | Memory | 300 | 185,543 | 53.41 | 230,171 | 65.65 | `1.24x` | — |
| `mmap_munmap_64k` | Memory | 100 | 2,456,160 | 658.29 | 3,116,334 | 836.02 | `1.27x` | `94.94` / `74.76` |
| `mprotect_4k` | Memory | 500 | 27,250 | 8.78 | 151,417 | 41.87 | **`5.56x`** | — |
| `fork_wait_cow` | Process | 20 | 37,934,377 | 10,617.83 | 37,940,832 | 10,347.20 | `1.00x` | — |
| `fork_exec_true` | Process | 10 | 493,971,226 | 143,954.81 | 494,015,386 | 142,973.49 | `1.00x` | — |
| `pipe_pingpong_1b` | Pipes | 200 | 2,230,441 | 632.57 | 2,458,017 | 706.02 | `1.10x` | `0.00` / `0.00` |
| `pipe_rw_2k` | Pipes | 500 | 1,943,354 | 521.41 | 2,003,597 | 538.64 | `1.03x` | `3.75` / `3.63` |
| `vfs_tmp_rw_4k` | `VFS` | 200 | 4,486,756 | 1,219.67 | 4,695,145 | 1,275.24 | `1.05x` | `3.20` / `3.06` |
| `ext2_mnt_rw_4k` | `ext2` / `AHCI` | 64 | 23,175,735 | 6,910.55 | 30,146,869 | 8,796.87 | **`1.30x`** | `0.56` / `0.44` |
| `unix_sock_pingpong_64b` | Network | 200 | **1,137,161,748** | **311,285.92** | **1,137,161,724** | **311,256.54** | `1.00x` | `0.00` / `0.00` |
| `udp_loopback_64b` | Network | 200 | 2,267,264 | 646.04 | 2,297,539 | 657.24 | `1.01x` | `0.09` / `0.09` |
| `libc_malloc_free_64b` | `libc` | 10,000 | 27,836 | 7.43 | 28,827 | 7.70 | `1.04x` | `8.21` / `7.93` |
| `libc_memcpy_64k` | `libc` | 2,000 | 2,488,992 | 660.61 | 2,473,958 | 657.19 | `0.99x` | `94.61` / `95.10` |
| `libc_memset_64k` | `libc` | 2,000 | 1,931,618 | 513.27 | 2,029,174 | 538.70 | `1.05x` | `121.77` / `116.02` |
| `libc_snprintf` | `libc` | 2,000 | 19,390 | 5.88 | 18,932 | 5.74 | `0.98x` | — |

### Core Binary Footprint

| Binary | Size (bytes) | Size (`KiB`) | Build Optimisation |
| :--- | ---: | ---: | :--- |
| `kernel.elf` | 2,708,136 | 2,644.7 | None (`-O0`) |
| `vfs.elf` | 2,673,064 | 2,610.4 | None (`-O0`) |
| `posix.elf` | 2,455,832 | 2,398.3 | None (`-O0`) |
| `libc/libc.a` | 1,206,558 | 1,178.3 | None (`-O0`) |
| `libc.so` | 851,312 | 831.4 | None (`-O0`) |
| `xcu.elf` | 396,696 | 387.4 | `-O2` (links `-O0` `libc_pic.a`) |
| `net.elf` | 372,320 | 363.6 | None (`-O0`) |
| `ld-victorios.so` | 104,680 | 102.2 | None (`-O0`) |
| `BOOTX64.EFI` | 20,992 | 20.5 | None (`-O0`) |
| `blk.elf` | 16,584 | 16.2 | None (`-O0`) |
| `drv.elf` | 16,160 | 15.8 | None (`-O0`) |
| `init.elf` | 10,864 | 10.6 | None (`-O0`) |

---

## 4. Visual Analysis

### Sub-Millisecond Latency Profile (`us/op`)

```mermaid
xychart-beta
    title "Sub-Millisecond Latency Profile (us/op, lower is better)"
    x-axis ["gettid", "getticks", "yield", "mutex", "mprotect", "mmap4k", "condpp", "getuid", "stat", "pipe2k", "udploop", "pipepp"]
    y-axis "Latency (us/op)" 0 --> 750
    bar [0.70, 0.70, 1.66, 0.53, 8.78, 53.41, 62.30, 65.17, 169.74, 521.41, 646.04, 632.57]
    bar [0.80, 0.72, 1.66, 0.43, 41.87, 65.65, 54.27, 68.93, 155.30, 538.64, 657.24, 706.02]
```

*Series 1: `-smp 1`. Series 2: `-smp 4`.*

### `SMP` Cycle Scaling Ratio (`SMP-4 / SMP-1`)

Values above `1.00` indicate `-smp 4` overhead. Values below `1.00` indicate faster `-smp 4` execution.

```mermaid
xychart-beta
    title "SMP-4 Cycle Scaling Ratio (SMP-4 / SMP-1 cycles per op)"
    x-axis ["mutex", "condpp", "stat", "getuid", "pipepp", "gettid", "thrcr", "mmap4k", "mmap64k", "ext2", "mprotect"]
    y-axis "Ratio (x)" 0 --> 6
    bar [0.81, 0.90, 0.91, 1.06, 1.10, 1.15, 1.22, 1.24, 1.27, 1.30, 5.56]
```

### Data-Path Throughput (`MiB/s`)

```mermaid
xychart-beta
    title "Data-Path Throughput (MiB/s, higher is better)"
    x-axis ["memset64k", "memcpy64k", "mmap64k", "pipe2k", "vfs4k", "ext24k"]
    y-axis "Throughput (MiB/s)" 0 --> 130
    bar [121.77, 94.61, 94.94, 3.75, 3.20, 0.56]
    bar [116.02, 95.10, 74.76, 3.63, 3.06, 0.44]
```

*Series 1: `-smp 1`. Series 2: `-smp 4`.*

### Core Binary Footprint (`KiB`)

```mermaid
xychart-beta
    title "Unoptimized Core Binary Sizes (KiB)"
    x-axis ["kernel", "vfs", "posix", "libc.a", "libc.so", "xcu", "net", "ld.so"]
    y-axis "Size (KiB)" 0 --> 2800
    bar [2644.7, 2610.4, 2398.3, 1178.3, 831.4, 387.4, 363.6, 102.2]
```

### Core OS Latency and Bottleneck Architecture Map

```mermaid
flowchart TD
    App["Ring-3 Benchmark Client"] -->|"0.70 us: GetTid"| Kernel["kernel.elf (-O0, 2.64 MiB)"]
    App -->|"65.17 us: getuid() IPC"| Posix["posix.elf (-O0, 2.40 MiB)"]
    Kernel -->|"5.56x SMP-4 IPI cost"| Tlb["broadcastTlbShootdown() (per page)"]
    Posix -->|"169.74 us: stat() multi-hop"| Vfs["vfs.elf (-O0, 2.61 MiB)"]
    Vfs -->|"6,910 us (0.56 MiB/s)"| Blk["blk.elf (uncached AHCI DMA)"]
    Posix -->|"646 us UDP / 311,286 us AF_UNIX"| Net["net.elf (sysIrqWait 150 ms stall)"]
    Net --> Nic["e1000 NIC (IRQ 5)"]
    Blk --> Disk["ide-hd ext2 (4 MiB)"]
```

---

## 5. Root-Cause Engineering Analysis

### Finding 1 (Critical): `AF_UNIX` `311.3 ms/op` Stall in `net.elf`

`unix_sock_pingpong_64b` consumes `62.26 s` of the `77.40 s` suite (`80.4%`).
It runs `482x` slower than `udp_loopback_64b` (`646.04 us/op`) and `492x` slower than `pipe_pingpong_1b` (`632.57 us/op`).

In [NetMain.cpp](../../userspace/net/NetMain.cpp#L162-L193), `NetOp::RecvFrom` waits on the `e1000` `NIC` `IRQ` for every empty socket read:

```cpp
int64_t rc = g_netStack.recvFrom(
    static_cast<int32_t>(static_cast<int64_t>(req.regs[0])),
    victorios::types::Span<uint8_t>(netBuf->data, maxBytes), &src, peek);
if (rc == kErrAgain && irqEnabled && g_nic.isInitialized()) {
    if (sysIrqWait(5U, 15ULL, 0ULL) > 0LL) {
        (void)g_nic.readAndClearInterrupts();
        (void)sysIrqAck(5U);
```

Because `AF_UNIX` sockets never trigger an `e1000` hardware interrupt, `sysIrqWait(5U, 15ULL, 0ULL)` blocks for the full timeout.
At `100 Hz` (`10 ms/tick`), `15` ticks equals `150 ms` per stalled read direction:

```mermaid
sequenceDiagram
    participant T1 as Thread A (Main)
    participant T2 as Thread B (Worker)
    participant P as posix.elf
    participant N as net.elf

    T2->>P: read(sv[1], 64)
    P->>N: NetOp::RecvFrom
    Note over N: Buffer empty -> kErrAgain
    Note over N: sysIrqWait(5, 15 ticks) blocks 150 ms!
    T1->>P: write(sv[0], 64)
    P-->>N: Waits behind active NetOp::RecvFrom
    Note over N: 150 ms timeout expires
    N-->>P: Returns kErrAgain
    T2->>P: Retry read(sv[1], 64) succeeds
    T1->>P: read(sv[0], 64) hits same 150 ms stall!
```

Two half-round-trips produce `2 * 150 ms = 300 ms`, matching the measured `311.29 ms/op`.
`udp_loopback_64b` avoided this defect because one thread called `sendto()` before calling `recvfrom()`.

### Finding 2 (High): Per-Page `SMP` `TLB` Shootdown Amplification

`mprotect_4k` regresses from `27,250` cycles (`-smp 1`) to `151,417` cycles (`-smp 4`), a **`5.56x`** slowdown.
`mmap_munmap_64k` regresses `1.27x` (`2.46M` to `3.12M` cycles), and `mmap_munmap_4k` regresses `1.24x`.

In [KernelMain.cpp](../../kernel/KernelMain.cpp#L1176-L1219), `broadcastTlbShootdown()` invalidates one page per call:

```cpp
inline void broadcastTlbShootdown(uint64_t virtualAddress) noexcept
{
    ...
    victorios::smp::ScopedLockGuard shootGuard(g_tlbShootdownLock);
    if (!g_tlbShootdown.begin(selfCpu, onlineMask, g_kernelPml4Phys, alignedVa, 1ULL))
        return;

    for (uint32_t cpu = 0U; cpu < victorios::smp::kMaxSmpCpus; ++cpu) {
        if ((targetMask & (1U << cpu)) != 0U)
            g_lapic.sendFixedIpi(g_cpuLapicIds[cpu], victorios::arch::kVectorIpiTlbShootdown);
    }

    constexpr uint64_t kMaxWaitSpins = 5000000ULL;
    for (uint64_t spin = 0ULL; spin < kMaxWaitSpins; ++spin) {
        if (g_tlbShootdown.isComplete())
            break;
        asm volatile("pause");
    }
```

Both `VmUnmap` and `VmProtect` ([KernelMain.cpp](../../kernel/KernelMain.cpp#L3789-L3822)) call `broadcastTlbShootdown()` once per page.
Three costs compound on `-smp 4`:

- **No range batching:** Unmapping `64 KiB` (`16` pages) emits `16` serialised `IPI` rounds instead of one.
- **No `CR3` filtering:** Every shootdown interrupts all online cores, including idle cores or unrelated processes.
- **Global serialisation:** `g_tlbShootdownLock` serialises concurrent shootdowns system-wide.

### Finding 3 (High): Unoptimized `-O0` Core Builds and Byte-Wise `libc` Loops

In [CMakeLists.txt](../../CMakeLists.txt#L160-L173), `KERNEL_COMMON_FLAGS` omits optimisation flags (`-O2`):

```cmake
set(KERNEL_COMMON_FLAGS
    --target=x86_64-unknown-none-elf
    -ffreestanding
    -fno-exceptions
    -fno-rtti
    -fstack-protector-strong
    -mstack-protector-guard=global
    -mno-red-zone -mno-mmx -mno-sse -mno-sse2
    -mcmodel=kernel
    -Wall -Wextra -Werror -Wpedantic
    -I "${CMAKE_SOURCE_DIR}/include"
)
```

Ring-3 core servers (`USER_COMMON_FLAGS`) and `libc` (`LIBC_CXX_FLAGS`) also omit `-O2`.
Only `xcu.elf` and userland smoke tests pass `-O2`, yet `xcu.elf` still links unoptimized `libc_pic.a`.

In addition, [StringOps.hpp](../../include/victorios/libc/StringOps.hpp#L134-L176) implements byte-by-byte memory loops:

```cpp
inline void* memCpy(void* dst, const void* src, size_t count) noexcept
{
    auto* d = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
    for (size_t i = 0U; i < count; ++i)
        d[i] = s[i];
    return dst;
}
```

Together, `-O0` compilation and byte-wise loops explain:

- `libc_memcpy_64k` capping at `94.61 MiB/s` (`2.49M` cycles/op).
- `libc_memset_64k` capping at `121.77 MiB/s` (`1.93M` cycles/op).
- Inflated binaries: `kernel.elf` (`2.64 MiB`), `vfs.elf` (`2.61 MiB`), and `posix.elf` (`2.40 MiB`).
- Slow `9.37 s` boot time to userspace.

### Finding 4 (Medium-High): Synchronous Multi-Hop `IPC` Overhead and Buffer Chunking

`ipc_posix_getuid` takes `244,139` cycles (`65.17 us`), which is `99.5x` slower than `syscall_gettid` (`2,454` cycles).
`ipc_vfs_stat` takes `626,583` cycles (`169.74 us`), which is `255.3x` slower than `syscall_gettid`.

In [KernelMain.cpp](../../kernel/KernelMain.cpp#L3512-L3550), `IpcCall` acquires both `g_ipcLock` and `g_schedLock`, then yields via `switchAfterIpcBlock(cur)`:

```cpp
victorios::smp::ScopedLockGuard ipcGuard(g_ipcLock);
victorios::smp::ScopedLockGuard schedGuard(g_schedLock);
Endpoint* ep = g_objectTable.findEndpoint(cap->objectId);
...
res = ep->call(cur, reqCopy, kernelReply, cap->badge, cap->hasRights(kRightGrant), g_scheduler);
...
switchAfterIpcBlock(cur);
```

Also, [ServiceProtocol.hpp](../../include/victorios/ipc/ServiceProtocol.hpp#L48-L153) defines `kIpcDataMax = 3840U` and `kIpcPayloadMax = kIpcDataMax - kVfsCallerCredsBytes`.
Because `kIpcPayloadMax` is smaller than `4096`, every `4 KiB` `VFS` or `ext2` transfer splits into two synchronous `IPC` round-trips.

### Finding 5 (Medium): Uncached `ext2`/`AHCI` Block Path and Linear `PMM` Bitmap Scans

`ext2_mnt_rw_4k` averages `0.56 MiB/s` on `-smp 1` and drops `30%` to `0.44 MiB/s` on `-smp 4`.
In [BlkMain.cpp](../../userspace/blk/BlkMain.cpp#L58-L87), each `ReadSectors` or `WriteSectors` request executes synchronous `AHCI` `DMA` with no block cache.
Every `4 KiB` file operation traverses `client -> posix.elf -> vfs.elf -> blk.elf -> AHCI`.

In [PhysicalAllocator.hpp](../../include/victorios/mm/PhysicalAllocator.hpp#L141-L158), frame allocation checks one bit per loop iteration:

```cpp
for (size_t offset = 0U; offset < m_totalFrames; ++offset) {
    const size_t frame = (m_searchHint + offset) % m_totalFrames;
    if (!testBit(frame)) {
        setBit(frame);
        --m_freeFrames;
        ...
```

Modulo division and bit-by-bit testing under `-O0` inflate `fork_wait_cow` (`10.6 ms`), `fork_exec_true` (`144.0 ms`), and `mmap_munmap_64k` (`658 us`).

---

## 6. Prioritised Optimisation Roadmap

Every optimisation keeps `SysML` v2 traceability, formal verification proofs, and all 12 quality gates green.
Measure each change independently using `tools/bench_core_os.py --compare`.

| Priority | Change | Primary Files | Expected Impact | Verification Scope |
| :--- | :--- | :--- | :--- | :--- |
| **Priority 0** | Skip `sysIrqWait(5, ...)` on local `AF_UNIX` sockets in `net.elf` | `userspace/net/NetMain.cpp` | `400x`–`500x` faster `unix_sock_pingpong_64b` (`~62 s` -> `< 0.2 s`) | `QEMU` `-smp 1`/`-smp 4`, `socketpair`/`AF_UNIX` tests, `--compare` |
| **Priority 1** | Enable `-O2` for `kernel.elf`, core Ring-3 servers, and `libc` | `CMakeLists.txt` | `2x`–`5x` broad speedup; `40%`–`70%` smaller core binaries | All 12 `CTest` gates, `POSIX.1-2024` suite, `--compare` |
| **Priority 2** | Batch range `TLB` shootdowns and skip peers with inactive `CR3` | `kernel/KernelMain.cpp`, `include/victorios/mm/UserSpace.hpp`, `include/victorios/smp/TlbShootdown.hpp` | `3x`–`10x` faster `SMP-4` `mprotect_4k` and `mmap_munmap_64k` | `SysML`, `TLA+`, `ESBMC`, `qemu_smp4_boot_test`, `--compare` |
| **Priority 3** | Word-wise / `rep movsb` `memCpy`/`memSet`, `__builtin_ctzll` `PMM` scan, and `>= 4096 B` `IPC` payload | `StringOps.hpp`, `PhysicalAllocator.hpp`, `ServiceProtocol.hpp` | `5x`–`20x` `libc` memory throughput; `2x` fewer `4 KiB` `IPC` hops | `SysML` ABI checks, `Z3`/`ESBMC`, `host_unit_tests`, `--compare` |
| **Priority 4** | Direct `IPC` call/reply handoff, per-CPU scheduler queues, and `Ext2Fs` block cache | `kernel/KernelMain.cpp`, `Endpoint.hpp`, `Scheduler.hpp`, `Ext2Fs.hpp` | Lower `IPC` latency; stronger `-smp 4` scaling; higher `ext2` `MiB/s` | `SysML`, `TLA+`, `ESBMC`, full `POSIX.1-2024` matrix, `--compare` |

---

## Related Documents

- Project Overview: [README.md](../../README.md)
- System Architecture: [ARCHITECTURE.md](../../ARCHITECTURE.md)
- Core OS Security Audit: [core-os-security-audit.md](core-os-security-audit.md)
- Core OS Performance Optimisation: [Core OS Performance Optimisation](core-os-performance-optimization.md)
- Benchmark Binary: [core_os_bench.c](../../tests/bench/core_os_bench.c)
- Benchmark Runner: [bench_core_os.py](../../tools/bench_core_os.py)
