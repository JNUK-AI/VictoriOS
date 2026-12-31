---
name: performance-profiling
description: >-
  Guides repeatable performance profiling and microbenchmarking for VictoriOS.
  Covers Core OS QEMU benchmarks, reliability and software EDAC profile sweeps,
  Ring-0 and Ring-3 hotspot attribution, host codec profiling, and Vanguard
  Python gate profiling while explicitly excluding gprof.
---

# Performance Profiling

## Trigger

Use this skill when measuring latency, throughput, memory overhead, or regression deltas in VictoriOS.
Also use it when sweeping `VICTORIOS_RELIABILITY_PROFILE` presets, isolating software `EDAC` costs, or profiling Vanguard Python gates.

## Exclusions

- **Do not use `gprof` or `-pg`.** Compiler `-pg` instrumentation injects `_mcount` calls and depends on host `libc` routines (`profil(2)`, `SIGPROF`, `atexit()`).
  Those routines do not exist in `kernel.elf`, `BOOTX64.EFI`, or freestanding Ring-3 servers.
  Function-entry hooks distort microkernel hot paths, risk `GuardedStack` and interrupt frames, and miss `SMP` contention and hardware Performance Monitoring Unit (`PMU`) events.
  Even on host GoogleTest (`GTest`) builds, `gprof` misattributes multi-threaded workloads and assumes uniform callee costs.
- **Do not run two QEMU instances concurrently** against the same build directory.
  Kill stale `qemu-system-x86_64` processes before starting another run.
- **Do not compare results across different hosts or accelerators** without marking them explicitly.
  Never mix Tiny Code Generator (`TCG`) runs with Kernel-based Virtual Machine (`KVM`) runs.
- **Do not extrapolate `TCG` timings directly to bare-metal `x86_64` hardware.**
  Use `TCG` strictly for same-host relative comparisons when `KVM` is unavailable.

## Tool Selection Matrix

| Target | Recommended Tooling | Rationale |
| :--- | :--- | :--- |
| End-to-end Operating System (`OS`) latency and throughput | `tools/bench_core_os.py` and `tests/bench/core_os_bench.c` (`--runs 3`, `--kvm` when available) | Serialised Read Time-Stamp Counter (`RDTSC`) timing with host fingerprinting and regression diffs. |
| Ring-0 and Ring-3 hotspot sampling under QEMU | Linux `perf kvm` or `perf record` against `QEMU --kvm` with `kernel.elf` and server `ELF` symbols | Zero guest instrumentation, real hardware `PMU` events, and accurate `SMP` attribution. |
| Exact Ring-0, `EDAC`, and voting breakdowns | Compile-time gated per-Central Processing Unit (`CPU`) (`GS`) `RDTSC` counters or a bounded trace ring buffer | Measures `IPC` voting, failover, migration, and scrubbing without changing function prologues. |
| Pure `include/victorios/` codecs and state machines (host) | `perf record -g` flamegraphs or `valgrind --tool=callgrind` on host `GTest` targets | Deterministic instruction or cycle counts for `SECDED`, `CRC32C`, and quorum logic. |
| Vanguard Python gates | `python3 -m cProfile` or `py-spy` | Isolates Python bottlenecks without altering C++ build toolchains. |

When `/dev/kvm` is unavailable, use QEMU `TCG` instruction-count plugins rather than `gprof` for relative hotspot ranking.

## Stages

### 1. Pre-Flight and Environment Hygiene

1. Check for stale QEMU processes:

```bash
pgrep -f "qemu-system-x86_64 -machine"
```

   Stop and remove stale processes before running benchmarks.
2. Check whether hardware virtualisation is accessible:

```bash
ls -l /dev/kvm
```

3. Use a clean, isolated build directory such as `/tmp/victorios-bench` when sweeping profiles or options.
4. Record the commit identifier, active `VICTORIOS_RELIABILITY_PROFILE`, and any extra `CMake` overrides.

### 2. Baseline and Regression Benchmarking

1. Configure and build the target configuration:

```bash
cmake -B /tmp/victorios-bench -G Ninja \
  -DCMAKE_CXX_COMPILER=/usr/bin/clang++ \
  -DCMAKE_C_COMPILER=/usr/bin/clang \
  -DVICTORIOS_RELIABILITY_PROFILE=performance
cmake --build /tmp/victorios-bench
```

2. Run `-smp 1` and `-smp 4` sequentially with `--runs 3 --skip-selftests` so the harness reports medians.
   Append `--kvm` when `/dev/kvm` is read/write accessible:

```bash
python3 tools/bench_core_os.py --build-dir /tmp/victorios-bench --smp 1 --runs 3 --skip-selftests \
  --save /tmp/victorios-bench/benchmarks/smp1.json
python3 tools/bench_core_os.py --build-dir /tmp/victorios-bench --smp 4 --runs 3 --skip-selftests \
  --save /tmp/victorios-bench/benchmarks/smp4.json
```

3. Compare against a baseline JavaScript Object Notation (`JSON`) report or a git revision on the same host:

```bash
python3 tools/bench_core_os.py --build-dir /tmp/victorios-bench --smp 1 --runs 3 --skip-selftests \
  --compare /tmp/victorios-bench/benchmarks/baseline_smp1.json
python3 tools/bench_core_os.py --build-dir /tmp/victorios-bench --smp 4 --runs 3 --skip-selftests \
  --compare-rev HEAD~1
```

4. For reliability studies, sweep `performance`, `aging_ram`, and `extreme_assurance` on the same host.
   Isolate server `EDAC` codec costs (`off`, `crc32c`, `secded64`, `replica_crc`) with `-DVICTORIOS_REDUNDANCY_ENABLE=OFF`.
   Compare measured slowdowns against the `3,000x` operational budget documented in `docs/handbook/`.
   Treat `strict_trap` separately because its per-instruction trap cost exceeds standard microbenchmark budgets.

### 3. Hotspot Attribution

1. **QEMU with `KVM`:** Sample the QEMU process using `perf record -F 999 -g` or `perf kvm record`.
   Map guest `RIP` addresses back to `kernel.elf` and Ring-3 server `ELF` symbols with `llvm-objdump -d -S`.
2. **Ring-0 and `EDAC` sub-phases:** Add temporary compile-time gated per-CPU (`GS`) `RDTSC` counters or a bounded ring buffer.
   Expose samples through `/proc` or a debug syscall.
   Remove temporary probes before committing, or model permanent instrumentation in `models/sysml/` first.
3. **Host `include/victorios/` modules:** Compile a focused `GTest` target with `-O2 -g -fno-omit-frame-pointer`.
   Profile with `perf record -g` for cycle flamegraphs or `valgrind --tool=callgrind` for deterministic instruction counts.
4. **Vanguard Python gates:** Run slow subcommands under `python3 -m cProfile -s cumtime` or attach `py-spy` to the running process.

### 4. Optimise, Re-Verify, and Report

1. Keep every optimisation compliant with `AGENTS.md` invariants, lock hierarchy, zeroization, and bounded loops.
2. Re-run `--runs 3` sequentially on `-smp 1` and `-smp 4` and require `28/28` benchmark passes.
3. Verify no regressions across CMake Test (`CTest`) and Vanguard governance gates:

```bash
ctest --test-dir build --output-on-failure -V -j 8
python3 tools/vanguard/vanguard.py dag .
python3 tools/vanguard/vanguard.py ste100 . build
python3 tools/vanguard/vanguard.py code-standards . build
```

4. Keep Continuous Integration (`CI`) runs uncached when verifying build-time improvements (`--no-cache` or `VANGUARD_NO_CACHE=1`).

## Stop Conditions

- Any benchmark reports a non-zero `rc` or fewer than `28/28` benchmarks pass.
- `bench_core_os.py` refuses a comparison because of a host-fingerprint, `-smp`, or accelerator mismatch.
- Any `CTest`, sanitiser, or Vanguard governance gate fails after an optimisation.
- A profiling request proposes `gprof` or `-pg` instrumentation on VictoriOS or host targets.

## Output Checklist

Include these fields in every profiling report:

- Commit hash and `VICTORIOS_RELIABILITY_PROFILE` (plus any overridden `CMake` flags).
- Host fingerprint, `CPU` model, QEMU version, and accelerator (`KVM` or `TCG`).
- `-smp` setting, `--runs` count, and pass count (`28/28` expected).
- Median values and baseline deltas in metric SI units (`µs`, `ms`, `s`, `kB`, `MB`, `GHz`).
- Hotspot evidence (symbol names, `perf`/`callgrind`/`cProfile` output, or `RDTSC` phase breakdown).
- Explicit note if measurements used `TCG` or single-run sweeps rather than `KVM` multi-run medians.
