![VictoriOS](docs/assets/victorios-banner.webp)

# VictoriOS

**Extreme reliability, when you need it.**

**VictoriOS** is a model-driven, mechanically checked `x86_64` Symmetric Multiprocessing (`SMP`) reference microkernel operating system (`OS`) written in C++23.
It runs a sovereign, self-assessed base `POSIX.1-2024` (Issue 8) userland with zero third-party runtime dependencies.
Every kernel module, server, and library function traces back to `SysML` v2 models and automated proofs.
Optional software `EDAC` protects aging `DRAM` with configurable `CRC32C`, Hamming `SECDED`, replica failover, frame quarantine, and `/proc/edac` telemetry.
Configurable `(V, K, S)` redundancy groups add Active-Standby failover, Dual-Core Lockstep, `TMR` voting, Simplex fallback, and `/proc/redundancy` telemetry.

See [docs/handbook/README.md](docs/handbook/README.md) for the living LaTeX manifesto and assurance handbook (`docs/handbook/victorios-handbook.tex`).
Branch `jervis` develops configurable software `EDAC`, `(V, K, S)` redundancy groups, unified reliability profiles, and live fault injection on top of the Core OS.
Branch `bulldog` extends the Core OS with external userspace libraries (`userspace/libs/`) and programs (`userspace/programs/`).

---

## At a Glance

| Dimension | What VictoriOS Provides |
| :--- | :--- |
| **Architecture** | `64`-bit `x86_64` microkernel (`Ring 0`) with `6` isolated `Ring-3` servers (`init`, `drv`, `blk`, `vfs`, `net`, `posix`) |
| **Multi-Core (`SMP`)** | Up to `16` cores, register-only fast `IPC`, zero-syscall `vDSO` clock reads, and multi-worker `posix.elf` and `vfs.elf` |
| **`IPC` Latency (`QEMU` `TCG`)** | `18.37 µs` single-hop `posix.elf`, `6.18 µs/op` (`3.78x` `4`-core scale, `94.5%` efficiency), `0.10 µs` `vDSO` |
| **C Library & Linker** | Freestanding C++23 `libc.a`, `libm.a`, `libc.so`, and static position-independent executable (`PIE`) `ld-victorios.so` |
| **Interactive Userland** | Sovereign `/bin/sh` shell, `89` base `POSIX.1-2024` `XCU` utilities, and `89` `mdoc(7)` manual pages |
| **Boot, Storage & Net** | Custom `UEFI` loader, Intel VT-d `IOMMU`, `TAR` ramdisk, cached `ext2` on `AHCI`/`SATA`, and `IPv4` on `e1000` `NIC` |
| **Formal Assurance** | `1,451` concrete `SysML` v2 reqs, `32` `TLA+`, `41` `Z3` `SMT`, `87` `ESBMC`, `22` `unit` suites, `0` orphans |

*Acronyms introduced here: virtual Dynamic Shared Object (`vDSO`), Satisfiability Modulo Theories (`SMT`).*

---

## Architecture at a Glance

VictoriOS separates low-level hardware control from user-facing OS services across four clear layers.

![VictoriOS Architecture](docs/assets/architecture.svg)

*Acronyms introduced here: Process-Context Identifier (`PCID`), Kernel-based Virtual Machine (`KVM`), Trusted Computing Base (`TCB`).*

---

## What VictoriOS Can Do

For low-level internal symbols and lock ordering, see [ARCHITECTURE.md](ARCHITECTURE.md).

### 1. Run an Interactive `POSIX.1-2024` Shell and Userland

- Boot straight into a sovereign `/bin/sh` session with pipelines, job control, and `PTY` terminals.
- Run modern shell features: `$'...'` quoting, `set -o pipefail`, and `read -d`.
- Execute `89` built-in utilities including `awk`, `sed`, `grep`, `find`, `bc`, `m4`, `pax`, `ed`, and `sort`.
- Browse `89` built-in `mdoc(7)` manual pages directly inside the OS with `man`.

### 2. Execute Native Static and Dynamic Applications

- Load static and dynamic `ELF64` binaries with `ld-victorios.so`, shared libraries (`libc.so`), and `dlopen`.
- Run multi-threaded workloads with `POSIX` threads, mutexes, condition variables, signals, `AIO`, and `mmap`.
- Exchange data over pipes, `POSIX`/`SysV` `IPC`, batched futex-sleeping `poll`, `256 MB` shared regions, and `AF_UNIX` `SCM_RIGHTS`.
- Support loopback and `e1000` `IPv4` sockets (`UDP`/`TCP`), mount providers, and a hosted-`ABI` landing pad (`dl_iterate_phdr`, `__cxa_thread_atexit_impl`).

### 3. Contain Faults Behind Capability-Checked Servers

- Isolate filesystems, block drivers, network protocols, and `POSIX` process state inside separate `Ring-3` processes.
- Enforce `W^X`, `SMEP`, `SMAP`, stack protectors, sealed `PT_GNU_RELRO`, and Intel VT-d `IOMMU` `DMA` confinement.
- Restart crashed `net.elf` and `drv.elf` servers automatically from `init.elf` with bounded backoff.

### 4. Scale Workloads Across Multiple Cores

- Read monotonic and wall-clock timestamps from the read-only `vDSO` page with zero syscalls.
- Dispatch `posix.elf` and `vfs.elf` requests to CPU-local pinned workers (`<= 4` workers) with zero extra `IPI`s.
- Switch directly between caller and server threads over register-only fast `IPC` syscalls.

### 5. Prove Code Against Formal Models

- Tag every `SysML` v2 requirement with an authoritative `@NormativeRef` standard and clause.
- Check models and C++23 code with `32` `TLA+` models, `41` `Z3` `SMT` proofs, and `87` `ESBMC` vacuity probes.
- Run `90` host `GTest` suites (`475` tests), `21` driver/library suites, `gcov`, sanitisers, fuzzing, and `code_standards_check` via native `libclang`.

---

## Live Console & Bosun Diagnostics

Boot the native `UEFI` `GOP` framebuffer `VTY` with `python3 tools/run_qemu.py --window`.
Press `F23` (or `Ctrl+Shift+Alt+Super`) to open Bosun's Instant Diagnostics without modifying the shell buffer.

| Native `GOP` `VT100` `VTY` | Bosun's Instant Diagnostics |
| :---: | :---: |
| ![VictoriOS GOP Framebuffer VTY](docs/assets/vty-shell.webp) | ![Bosun's Instant Diagnostics Overlay](docs/assets/vty-bosun.webp) |
| Live `/bin/sh` (`128x48`, `COM1` mirrored, UK `PS/2`) | Live `RTC`, geometry, and input counters (`ESC` returns) |

---

## Request and Verification Flows

Clock reads stay inside `Ring 3`, system calls hand off directly on CPU `k`, and changes pass five verification stages.

![VictoriOS Request and Verification Flows](docs/assets/request-and-verification-flows.svg)

---

## Performance Highlights

All numbers compare baseline `fcb2ff9` against the optimised tree on the exact same host.
Tests ran on `AMD` Ryzen 7 5800X with `QEMU` `10.2.2` Tiny Code Generator (`TCG`), `--runs 3` medians.
Single-hop `posix.elf` `IPC` completes in `18.37 µs` (`68,151 cyc`), while `4`-core parallel `IPC` scales `3.78x` (`6.18 µs/op`, `94.5%` efficiency).
Two-hop parallel `vfs.elf` `stat` scales `3.20x` (`16.95 µs/op`), and software `TCG` figures are conservative compared with `--kvm`.
See the full report: [Core OS Performance Optimisation](docs/reports/core-os-performance-optimization.md).

![VictoriOS Performance Highlights](docs/assets/performance-highlights.svg)

| Metric (`-smp 4` unless noted) | Baseline (`fcb2ff9`) | Optimised (`HEAD`) | Speedup / Change |
| :--- | ---: | ---: | ---: |
| Total `28`-benchmark wall time | `77,611.1 ms` | `8,452.8 ms` | **`9.18x`** |
| Fast boot (`etc/skip_selftests`) | `8,864.8 ms` (full) | `6,599.2 ms` | **`-25.6%`** |
| `vdso_clock_gettime` (`-smp 1`) | `2,826 cyc` | `289 cyc` (`0.10 µs`) | **`9.78x`** (`2.88x` vs syscall) |
| `ipc_posix_getuid` | `231,611 cyc` | `68,151 cyc` (`18.37 µs`) | **`3.40x`** |
| `ipc_parallel_4proc_getuid` | `253,697 cyc` | `20,251 cyc` (`6.18 µs`) | **`12.53x`** (`3.78x` `4`-core scale) |
| `ipc_parallel_4proc_vfs_stat` | `613,653 cyc` | `60,854 cyc` (`16.95 µs`) | **`10.08x`** (`3.20x` `4`-core scale) |
| `mprotect_4k` (`SMP-4 / SMP-1`) | `135,987 cyc` (`5.83x`) | `9,581 cyc` (`1.15x`) | **`14.19x`** |
| `unix_sock_pingpong_64b` | `1.14B cyc` | `716,379 cyc` (`199.93 µs`) | **`1,587.37x`** |
| `ext2_mnt_rw_4k` throughput | `0.63 MB/s` | `13.56 MB/s` | **`31.79x`** (cycles) |
| `libc_memset_64k` throughput | `122.56 MB/s` | `6,752.25 MB/s` | **`56.28x`** |

---

## Scope and Non-Goals

VictoriOS is an assurance-focused reference OS, not a general-purpose desktop distribution.

| Domain | Included in Reference Baseline | Out of Scope |
| :--- | :--- | :--- |
| **Performance** | `-O2`, fast `IPC`, `vDSO` clock, `PCID`, `ext2` cache, multi-worker servers | Lock-free run queues, zero-copy `IPC`/`IO`, `NUMA` scheduling |
| **Hardware Drivers** | Core `AHCI`/`SATA`, `e1000`, `PCI`/`ECAM`/`AER`, `MCA`, `COM1`, `RTC`, `LAPIC`/`IOAPIC`; `userspace/drivers/` (`7` Tier A + `3` Tier B-RAS) | `NVMe`, `VirtIO`, `Wi-Fi`, `PS/2`, `ACPI` `AML`, bare-metal GPU bring-up |
| **Filesystems** | `ext2`, in-memory `VFS`, `TAR` ramdisk, `procfs` | `ext4`, runtime `FAT32`, `ZFS`, `Btrfs`, `NTFS`, `NFS`, journaling |
| **Net & Security** | `IPv4`, `W^X`, `SMEP`/`SMAP`, `IOMMU`, `ChaCha20`, sealed `RELRO` | `IPv6`, `TLS`, firewall, `DHCP` daemon, `SSH`, `KASLR`, `MAC` |
| **User Interface** | Serial console, `PTY`, optional `UEFI` `GOP` framebuffer `VT100` `VTY`, `/dev/fb0`, and `/dev/input0` (`PS/2`) | Display server, window manager, `PAM`, login or package manager |
| **Standards & Add-Ons** | Self-assessed base `POSIX.1-2024`; external `userspace/{drivers,libs,programs}/` | Formal certification; `CD`/`SD`/`UP` groups, `libcrypt` ([exclusions](docs/posix-exclusions.md)) |

---

## Quick Start

Install host tools: `clang`, `clang++`, `lld-link`, `ld.lld`, `g++`, `gcov`, `cmake`, `ninja`, `gtest`, `clang-format`, `doxygen`, `qemu-system-x86_64`, `edk2-ovmf`, `dosfstools`, `mtools`, `python3`, and `curl`.

The [toolchain.lock](verification/toolchain.lock) file pins the Fedora 44 container toolchain (`Clang` 22, `Python` 3.14, `syster`, `Z3`, `TLC`, and `ESBMC`).
Its `${VANGUARD_TOOLS_DIR}` placeholder defaults to `.cache/verify-tools`.
Run authoritative full gates inside the pinned `Podman` container with `python3 tools/ci_container.py ctest --build-dir /tmp/victorios-build-ci` (see [docs/quality-gates.md](docs/quality-gates.md)).
On non-pinned hosts (such as Debian), pass `-DVICTORIOS_SKIP_ENV_CHECK=ON` to configure local builds.
To provision local formal tools into VictoriOS instead of the submodule, run:

```bash
python3 tools/vanguard/scripts/provision_tools.py --tools-dir .cache/verify-tools
```

Configure, build, and run all `13` CMake Test (`CTest`) quality gates (see [docs/quality-gates.md](docs/quality-gates.md)):

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build
ctest --test-dir build --output-on-failure -V
```

Boot the interactive `/bin/sh` shell in `QEMU`.
Pass `--window` for the framebuffer `VTY` window, `--with-selftests` for boot checks, or `--kvm` for acceleration:

```bash
python3 tools/run_qemu.py
python3 tools/run_qemu.py --window
```

Run the calibrated Core OS benchmark suite (supports `--skip-selftests`, `--kvm`, `--reliability-profile`, and `--compare-rev <git-ref>`):

```bash
python3 tools/bench_core_os.py --smp 1 --runs 3 --save build/benchmarks/baseline_smp1.json
python3 tools/bench_core_os.py --smp 4 --runs 3 --save build/benchmarks/baseline_smp4.json
```

Run the three-profile reliability overhead sweep (`performance`, `aging_ram`, and `extreme_assurance` across `-smp 1` and `-smp 4`):

```bash
cmake --build build --target bench_reliability_sweep
python3 tools/bench_reliability_sweep.py --smp-list 1,4 --runs 3 --skip-selftests --kvm
python3 tools/bench_reliability_sweep.py --report-only
```

Individual preset targets (`bench_performance`, `bench_aging_ram`, and `bench_extreme_assurance`) build and save per-profile reports under `build/benchmarks/`.

---

## `POSIX.1-2024` Verification Summary (`-smp 4`)

| Suite | Passed | Total | Notes |
| :--- | ---: | ---: | :--- |
| `posix-2024-issue8` | 3 | 3 | Strict `-D_POSIX_C_SOURCE=202405L` runtime checks |
| `libc-test-api` | 79 | 79 | Zero compile failures |
| `libc-test-functional` | 71 | 71 | [1 excluded](docs/posix-exclusions.md#libc-test-functional-exclusions-1-test) (`crypt.c`) |
| `libc-test-math` | 199 | 199 | Zero failures |
| `libc-test-regression` | 68 | 68 | Zero failures, timeouts, or compile failures |
| `open-posix` (`LTP`) | 1537 | 1559 | [22 documented exclusions](docs/posix-exclusions.md#open-posix-test-suite-exclusions-22-tests); zero crashes or timeouts |
| In-tree `posix/ansi` + `posix/posix` | 192 | 192 | `65/65` `ansi` and `127/127` `POSIX` under sovereign `/bin/sh` |
| `posix2024_shell` | 3 | 3 | `$'...'`, `set -o pipefail`, and `read -d` in sovereign `/bin/sh` |
| `posix2024_xcu` | 15 | 15 | Verified `getconf`, `gettext`, `iconv`, `locale`, `pax`, `m4`, `man`, and peers |
| `qemu_xcu_utilities_test` | 89 | 89 | All `88` base `XCU` utilities, `[`, and `89/89` `mdoc(7)` manual pages |

---

## Documentation

- System Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Automated Quality Gates: [docs/quality-gates.md](docs/quality-gates.md)
- Agent Engineering Rules: [AGENTS.md](AGENTS.md)
- Acronym Allowlist: [docs/acronym-allowlist.json](docs/acronym-allowlist.json)
- Conformance Exclusions: [docs/posix-exclusions.md](docs/posix-exclusions.md)
- Core OS Security Audit: [docs/reports/core-os-security-audit.md](docs/reports/core-os-security-audit.md)
- Core OS Hardening and Verification Report: [docs/reports/core-os-hardening-and-verification-report.md](docs/reports/core-os-hardening-and-verification-report.md)
- Core OS Performance Baseline: [docs/reports/core-os-performance-baseline.md](docs/reports/core-os-performance-baseline.md)
- Core OS Performance Optimisation: [Core OS Performance Optimisation](docs/reports/core-os-performance-optimization.md)
- Core OS Standards, Verification, and `LTO` Report: [core-os-standards-verification-and-lto-report.md](docs/reports/core-os-standards-verification-and-lto-report.md)
- Manual Page Glossary: [docs/man/GLOSSARY.md](docs/man/GLOSSARY.md)
- Utility Manual Pages (`mdoc(7)`): `docs/man/man1/` (`89` sovereign `XCU` utilities)

---

## Branch Structure (`beagle`, `jervis`, and `bulldog`) and Naming

| Core OS (`beagle`) | Assurance (`jervis`) | Userspace (`bulldog`) |
| :---: | :---: | :---: |
| ![HMS Beagle](docs/assets/hms-beagle.webp) | ![HMS Jervis](docs/assets/hms-jervis.webp) | ![HMS Bulldog](docs/assets/hms-bulldog.webp) |
| Microkernel, `6` `Ring-3` servers, `libc`, and `XCU` userland | Software `EDAC`, `(V, K, S)` redundancy groups, and fault injection | `userspace/libs/` and `userspace/programs/` |

Branch `jervis` extends the Core OS of VictoriOS with configurable software `EDAC`, `(V, K, S)` redundancy groups, unified reliability profiles, and live fault-injection verification.
Branch `bulldog` adds isolated external userspace libraries (`compute`, `gguf`, `http`, `json`, `opencl`, `speculative`, `sse`, and `tokenizer`) under `userspace/libs/`.
Each library keeps its own `SysML` v2 models, formal proofs, and unit tests, with zero dependencies on Core OS internals.

**`HMS` Victory (`1765`):** Chatham Dockyard launched `HMS` Victory in `1765` as a `104`-gun first-rate Royal Navy ship of the line.
She served as Admiral Horatio Nelson's flagship at the Battle of Trafalgar (`1805`), securing British naval supremacy.
Still in commission at Portsmouth as the world's oldest commissioned warship, she stands for endurance and disciplined engineering.

**`HMS` Beagle (`1820`):** Woolwich Dockyard launched `HMS` Beagle in `1820` as a Cherokee-class brig-sloop, later refitted as a survey barque.
Under Captain Robert FitzRoy, her second voyage (`1831`–`1836`) circumnavigated the globe and charted South American coasts with precision chronometers.
Carrying naturalist Charles Darwin, that expedition inspired *On the Origin of Species* and reshaped modern science.

**`HMS` Bulldog (`1930`):** Swan Hunter built `HMS` Bulldog (`H91`) as a Royal Navy B-class destroyer, launched in `1930`.
On `1941-05-09`, her boarding party captured an intact German Enigma machine and naval codebooks from submarine `U-110`.
That capture gave Bletchley Park vital naval cipher keys during the Battle of the Atlantic.

**`HMS` Jervis (`1938`):** Hawthorn Leslie launched `HMS` Jervis (`G00`) in `1938` as the J-class destroyer flotilla leader.
She earned `13` Second World War battle honours across the Mediterranean, Crete, Malta, Sicily, Anzio, and Normandy.
Across five years of intense combat, not one crew member died from enemy action, earning her the name "Lucky Jervis" for zero-loss resilience.
