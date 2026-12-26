![VictoriOS](docs/assets/victorios-banner.webp)

# VictoriOS

**VictoriOS** is a formally verified `x86_64` Symmetric Multiprocessing (`SMP`) reference microkernel operating system (`OS`) written in C++23.
It runs a sovereign, self-assessed base `POSIX.1-2024` (Issue 8) userland with zero third-party runtime dependencies.
Every kernel module, server, and library function traces back to `SysML` v2 models and automated proofs.
Branch `beagle` always contains the Core OS of VictoriOS, without external `userspace/libs/` packages.

---

## At a Glance

| Dimension | What VictoriOS Provides |
| :--- | :--- |
| **Architecture** | `64`-bit `x86_64` microkernel (`Ring 0`) with `6` isolated `Ring-3` servers (`init`, `drv`, `blk`, `vfs`, `net`, `posix`) |
| **Multi-Core (`SMP`)** | Up to `16` cores, register-only fast `IPC`, zero-syscall `vDSO` clock reads, and multi-worker `posix.elf` and `vfs.elf` |
| **C Library & Linker** | Freestanding C++23 `libc.a`, `libm.a`, `libc.so`, and static position-independent executable (`PIE`) `ld-victorios.so` |
| **Interactive Userland** | Sovereign `/bin/sh` shell, `89` base `POSIX.1-2024` `XCU` utilities, and `89` `mdoc(7)` manual pages |
| **Boot, Storage & Net** | Custom `UEFI` loader, Intel VT-d `IOMMU`, `TAR` ramdisk, cached `ext2` on `AHCI`/`SATA`, and `IPv4` on `e1000` `NIC` |
| **Formal Verification** | `888` concrete `SysML` v2 reqs, `8` `TLA+`, `17` `Z3` `SMT`, `69` `ESBMC`, `78` `GTest` suites, `0` orphans |

*Acronyms introduced here: virtual Dynamic Shared Object (`vDSO`), Satisfiability Modulo Theories (`SMT`).*

---

## Architecture at a Glance

VictoriOS separates low-level hardware control from user-facing OS services across four clear layers.

```mermaid
flowchart TB
    subgraph L4["Interactive POSIX.1-2024 Userland (Ring 3)"]
        Sh["/bin/sh + 89 XCU Utilities + man"]
        Apps["Native Static & Dynamic ELF64 Apps"]
        Libc["In-Tree libc + ld-victorios.so"]
        Vdso["Read-Only vDSO Clock Page"]
    end

    subgraph L3["Capability-Isolated System Servers (Ring 3)"]
        Posix["posix.elf (<= 4 Workers)"]
        Vfs["vfs.elf (<= 4 Workers, ext2 Cache)"]
        Net["net.elf (IPv4 / e1000)"]
        Blk["blk.elf (AHCI / SATA)"]
        Drv["drv.elf (UART / RTC / Ramdisk)"]
        Init["init.elf (Supervisor)"]
    end

    subgraph L2["Hardened SMP Microkernel (Ring 0)"]
        Ipc["Fast-Path IPC & Direct Handoff"]
        Sched["Per-CPU Scheduler (<= 16 Cores)"]
        Mm["W^X, SMEP, SMAP, CoW, PCID TLB"]
        Iommu["Intel VT-d IOMMU"]
    end

    subgraph L1["UEFI Boot & x86_64 Hardware (TCB)"]
        Boot["BOOTX64.EFI (ChaCha20 Entropy)"]
        Hw["Multi-Core x86_64 (QEMU / OVMF / KVM)"]
    end

    Sh --> Libc
    Apps --> Libc
    Libc -. "0 syscalls" .-> Vdso
    Libc --> Posix
    Posix --> Vfs
    Posix --> Net
    Vfs --> Blk
    Vfs --> Drv
    Init -. "restart backoff" .-> Net
    Init -. "restart backoff" .-> Drv
    Posix --> Ipc
    Vfs --> Ipc
    Net --> Ipc
    Blk --> Ipc
    Drv --> Ipc
    Ipc --> Sched
    Sched --> Mm
    Mm --> Iommu
    Boot --> Ipc
    Iommu --> Hw
```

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
- Check models and C++23 code with `8` `TLA+` models, `17` `Z3` `SMT` proofs, and `69` `ESBMC` vacuity probes.
- Run `78` host `GTest` suites (`435` tests), `gcov` coverage, sanitisers, fuzzing, and `code_standards_check` via native `libclang`.

---

## Request and Verification Flows

### Fast-Path `IPC` and Zero-Syscall `vDSO` Reads

Routine clock calls stay inside `Ring 3`, while system requests hand off directly to a local worker thread.

```mermaid
sequenceDiagram
    autonumber
    participant App as Ring-3 App
    participant Vdso as vDSO Page (RO)
    participant Kernel as Microkernel (CPU k)
    participant Posix as posix Worker k
    participant Vfs as vfs Worker k

    App->>Vdso: clock_gettime() seqlock read
    Vdso-->>App: Timestamp (0 syscalls)
    App->>Kernel: IpcCallFast in registers (RDI..R9)
    Kernel->>Posix: CPU-local direct handoff
    Posix->>Vfs: IpcCallFast over per-worker buffer
    Vfs-->>Posix: Cached metadata reply
    Posix-->>App: IpcReplyRecvFast on CPU k
```

### Model-Driven Verification Pipeline

Every change passes from normative specifications through formal proofs down to booted `QEMU` multi-core tests.

```mermaid
flowchart LR
    Spec["SysML v2 Models (@NormativeRef)"] --> Trace["Vanguard Trace & ABI Checks (0 Orphans)"]
    Trace --> Proofs["TLA+, Z3 SMT & Symbolic ESBMC"]
    Proofs --> Host["GTest, ASan/UBSan, libFuzzer & gcov"]
    Host --> Qemu["QEMU OVMF (-smp 1 & -smp 4)"]
```

---

## Performance Highlights

All numbers compare baseline `fcb2ff9` against the optimised tree on the exact same host.
Tests ran on `AMD` Ryzen 7 5800X with `QEMU` `10.2.2` Tiny Code Generator (`TCG`), `--runs 3` medians.
See the full report: [Core OS Performance Optimisation](docs/reports/core-os-performance-optimization.md).

```mermaid
xychart-beta
    title "Same-Host Optimised Speedups (x, Higher is Better)"
    x-axis ["gettid", "vDSO clk", "getuid-4", "4p getuid", "4p stat", "mprot-4", "memcpy", "memset"]
    y-axis "Speedup (x)" 0 --> 60
    bar [2.78, 9.59, 3.40, 12.53, 10.08, 14.19, 23.23, 56.28]
```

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

VictoriOS is a verified reference OS, not a general-purpose desktop distribution.

| Domain | Included in Reference Baseline | Out of Scope |
| :--- | :--- | :--- |
| **Performance** | `-O2`, fast `IPC`, `vDSO` clock, `PCID`, `ext2` cache, multi-worker servers | Lock-free run queues, zero-copy `IPC`/`IO`, `NUMA` scheduling |
| **Hardware Drivers** | `AHCI`/`SATA`, `e1000`, `PCI`, `COM1` `UART`, `CMOS` `RTC`, `LAPIC`/`IOAPIC` | `NVMe`, `VirtIO`, `USB`, `Wi-Fi`, `GPU`, audio, `PS/2`, `ACPI` `AML` |
| **Filesystems** | `ext2`, in-memory `VFS`, `TAR` ramdisk, `procfs` | `ext4`, runtime `FAT32`, `ZFS`, `Btrfs`, `NTFS`, `NFS`, journaling |
| **Net & Security** | `IPv4`, `W^X`, `SMEP`/`SMAP`, `IOMMU`, `ChaCha20`, sealed `RELRO` | `IPv6`, `TLS`, firewall, `DHCP` daemon, `SSH`, `KASLR`, `MAC` |
| **User Interface** | Serial console, `PTY`, optional `UEFI` `GOP` framebuffer `VT100` `VTY`, `/dev/fb0`, and `/dev/input0` (`PS/2`) | Display server, window manager, `PAM`, login or package manager |
| **Standards & Add-Ons** | Self-assessed base `POSIX.1-2024`; external `userspace/{drivers,libs,programs}/` | Formal certification; `CD`/`SD`/`UP` groups, `libcrypt` ([exclusions](docs/posix-exclusions.md)) |

---

## Quick Start

Install host tools: `clang`, `clang++`, `lld-link`, `ld.lld`, `g++`, `gcov`, `cmake`, `ninja`, `gtest`, `clang-format`, `doxygen`, `qemu-system-x86_64`, `edk2-ovmf`, `dosfstools`, `mtools`, `python3`, and `curl`.

Configure, build, and run all `13` CMake Test (`CTest`) quality gates:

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

Run the calibrated Core OS benchmark suite (supports `--skip-selftests`, `--kvm`, and `--compare-rev <git-ref>`):

```bash
python3 tools/bench_core_os.py --smp 1 --runs 3 --save build/benchmarks/baseline_smp1.json
python3 tools/bench_core_os.py --smp 4 --runs 3 --save build/benchmarks/baseline_smp4.json
```

---

## Automated Quality Gates

| CTest Target | Verification Scope | Tooling |
| :--- | :--- | :--- |
| `host_unit_tests` | Core headers, memory, `IPC`, `VFS`, networking, `vDSO`, locks, and `libc` | `GTest` (`victorios_host_tests`) |
| `qemu_uefi_boot_test` | Headless `UEFI` boot, higher-half kernel, `Ring-3` servers, and init script | `QEMU` + `OVMF` (`tests/qemu/test_boot.py`) |
| `qemu_xcu_utilities_test` | Functional checks across all `89` sovereign `XCU` utilities, `sh`, and `man` | `QEMU` + `OVMF` (`tests/qemu/test_xcu_utilities.py`) |
| `webkit_format_check` | WebKit style across all C and C++ files | `clang-format` (`tools/vanguard`) |
| `doxygen_coverage_check` | Doxygen generation and AST comment coverage | `doxygen` (`tools/vanguard`) |
| `ste100_style_check` | `ASD-STE100`, British English, metric SI units, and [docs/acronym-allowlist.json](docs/acronym-allowlist.json) | Python (`tools/vanguard`) |
| `host_coverage_check` | Line (`>= 90%`), function (`>= 95%`), branch (`>= 70%`), and per-file coverage | `g++` + `gcov` (`tools/vanguard`) |
| `sysml_verify` | Core `SysML` v2 models, hygiene, granularity, zero-orphan-code, `ABI`, proofs, and matrix | `syster`, `TLC`, `Z3`, `ESBMC` |
| `qemu_smp4_boot_test` | Multi-core (`-smp 4`) boot, `AP` startup, and `TLB` shootdown checks | `QEMU` + `OVMF` (`tests/qemu/test_smp_boot.py`) |
| `host_sanitisers_and_fuzz_check` | `ASan`/`UBSan` core suites plus `2` `libFuzzer` targets | Clang (`tools/vanguard`) |
| `test_matrix_check` | `11`-discipline full-spectrum testing matrix with zero waivers | Python (`tools/vanguard`) |
| `code_standards_check` | Clean Code, Object-Oriented Programming (`OOP`), namespaces, and `MISRA` C++:2023 rules | `libclang` + Python (`tools/vanguard`) |
| `module_dag_check` | Acyclic header dependency graph matching `ModuleDagSpec` | Python (`tools/vanguard`) |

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

## Core OS Branch (`beagle`) and Naming

![HMS Beagle](docs/assets/hms-beagle.webp)

Branch `beagle` is the branch that always contains the Core OS of VictoriOS.
External libraries under `userspace/libs/` stay outside this branch.
The OS honours `HMS` Victory, flagship at the Battle of Trafalgar (1805).
Branch `beagle` honours `HMS` Beagle, a Royal Navy survey brig-sloop (1820).
