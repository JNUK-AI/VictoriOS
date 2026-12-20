# VictoriOS

**VictoriOS** is a baseline reference `x86_64` C++23 microkernel OS with Symmetric Multiprocessing (`SMP`) and a self-assessed base `POSIX.1-2024` (Issue 8) userland. `SysML` v2 models drive formal verification and strict zero-orphan-code traceability across the kernel, servers, and `libc`.

## Capabilities and Features

- **UEFI Boot and Hardened Microkernel:** Custom PE/COFF UEFI bootloader (`BOOTX64.EFI`) and higher-half `x86_64` microkernel (`kernel.elf`). The kernel enforces `CR0.WP`, `SMEP`, `SMAP`, `W^X`, `copyFromUser`/`copyToUser`, `IST` stacks, guard pages, eager `FXSAVE`, and memory zeroization.
- **Symmetric Multiprocessing (`SMP`):** Supports up to 16 cores via `ACPI` `MADT`, `LAPIC` `INIT`/`SIPI` Application Processor (`AP`) boot, and per-CPU `GS` state. Shared state uses typed `IrqSpinLock`/`SpinLock` ordering, synchronous `IPI` `TLB` shootdowns, and a load-balanced multi-core scheduler.
- **Capability-Isolated Ring-3 Servers:** Runs `init`, `drv`, `blk`, `vfs`, `net`, and `posix` in Ring 3 over synchronous capability-checked `IPC` endpoints. The `init` server supervises non-critical servers and restarts them on fault.
- **In-Tree C Library and Dynamic Linker:** Includes freestanding C++23 `libc.a`, `libm.a`, and a runtime dynamic linker. Provides `POSIX.1-2024` threads, `Futex` waits, signals, `AIO`, `PTY`, `POSIX` message queues, System V `IPC`, sockets, `CSPRNG` `getentropy`, and `UTF`-8 locales.
- **Sovereign Userland and Manual Pages:** Ships multi-call `/bin/xcu`, sovereign `/bin/sh` (`$'...'`, `set -o pipefail`, `read -d`), and 89 base `XCU` utilities. Includes 89 FreeBSD `mdoc(7)` manual pages rendered by `man`.
- **Reference Storage, Filesystems, and Networking:** Provides an in-memory `VFS`, `TAR` initramfs, `ext2`, `procfs`, pipes, `AHCI`/`SATA`, `PCI`, `CMOS` `RTC`, and `COM1` `UART`. Networking covers loopback and the `e1000` `NIC` with `IPv4`, `ARP`, `ICMP`, `UDP`, and `TCP`.
- **Formal Verification and Quality Gates:** Combines `SysML` v2 models (`models/sysml/`) with `@NormativeRef` citations, `TLA+`/`TLC`, `Z3` `SMT`, and `ESBMC` code proofs. Host gates run 65 `GTest` suites (310 tests), `gcov` coverage, `ASan`/`UBSan`, and `libFuzzer` checks.
- **Extensible Component Layout:** Supports external drivers, libraries, and programs under `userspace/` (`drivers/`, `libs/`, `programs/`) with local `SysML` v2 models and formal proofs.

## Not Implemented and Out of Scope

VictoriOS serves as a formally verified baseline and reference OS rather than a general-purpose desktop or production distribution. The following areas remain outside this baseline:

- **Performance Optimization:** No micro-architectural tuning, lock-free fast paths, zero-copy `IPC`/`IO`, page-cache tuning, or `NUMA` scheduling. Clarity and formal verifiability take priority over throughput.
- **Broad Hardware Driver Support:** Only reference `QEMU`-friendly devices exist (`AHCI`/`SATA`, `e1000`, `PCI`, `COM1` `UART`, `CMOS` `RTC`, `LAPIC`/`IOAPIC`). There are no `NVMe`, `VirtIO`, `USB`, `Wi-Fi`, `GPU`, audio, `PS/2`, or `ACPI` `AML` power-management drivers.
- **Modern Filesystems and Storage Features:** Supports `ext2`, in-memory `VFS`, `TAR` ramdisk, and `procfs` only. There is no `ext4`, `FAT32` runtime mount, `ZFS`, `Btrfs`, `NTFS`, `NFS`, journaling, or disk encryption.
- **Advanced Networking and Security Hardening:** Provides a reference `IPv4` stack only. There is no `IPv6`, `TLS` transport, packet filtering, `DHCP` daemon, `SSH`, `ASLR`, `KASLR`, or `MAC` policy framework.
- **Graphical Stack and Multi-User Administration:** Provides serial console and `PTY` sessions only. There is no display server, window manager, `PAM`, login manager, or package manager.
- **Formal Certification and Optional POSIX Groups:** Compliance is self-assessed and not formally certified. The userland omits optional `CD`, `SD`, and `UP` utility groups, `libcrypt`, and documented exclusions in [docs/posix-exclusions.md](docs/posix-exclusions.md).

## Quick Start

Install host dependencies: `clang`, `clang++`, `lld-link`, `ld.lld`, `g++`, `gcov`, `cmake`, `ninja`, `gtest`, `clang-format`, `doxygen`, `qemu-system-x86_64`, `edk2-ovmf`, `dosfstools`, `mtools`, `python3`, and `curl`.

Configure the build:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
```

Build all targets and run CMake Test (`CTest`) gates:

```bash
cmake --build build
ctest --test-dir build --output-on-failure -V
```

Boot the sovereign interactive `/bin/sh` shell in QEMU:

```bash
python3 tools/run_qemu.py
```

## Automated Quality Gates

| CTest Target | Verification Scope | Tooling |
| :--- | :--- | :--- |
| `host_unit_tests` | Core headers, memory, IPC, VFS, networking, and `libc` | `GTest` (`victorios_host_tests`) |
| `qemu_uefi_boot_test` | Headless UEFI boot, higher-half kernel, Ring-3 servers, and init script | QEMU + OVMF (`tests/qemu/test_boot.py`) |
| `qemu_xcu_utilities_test` | Functional checks across all 89 sovereign `XCU` utilities, `sh`, and `man` | QEMU + OVMF (`tests/qemu/test_xcu_utilities.py`) |
| `webkit_format_check` | WebKit style across all C and C++ files | `clang-format` (`tools/check_format.py`) |
| `doxygen_coverage_check` | Doxygen generation and AST comment coverage | `doxygen` (`tools/check_doxygen.py`) |
| `ste100_style_check` | `ASD-STE100` rules and [docs/acronym-allowlist.json](docs/acronym-allowlist.json) | Python (`tools/check_ste100.py`) |
| `host_coverage_check` | Line (`>= 90%`), function (`>= 95%`), and branch coverage | `g++` + `gcov` (`tools/check_coverage.py`) |
| `sysml_verify` | `SysML` v2 validation, zero-orphan-code, man-page coverage, vacuity checks, and formal proofs | `syster`, `TLC`, `Z3`, `ESBMC` |
| `qemu_smp4_boot_test` | Multi-core (`-smp 4`) boot, AP startup, and `TLB` shootdown checks | QEMU + OVMF (`tests/qemu/test_smp_boot.py`) |
| `host_sanitizers_and_fuzz_check` | `ASan`/`UBSan` host tests and bounded `libFuzzer` smoke runs | Clang (`tools/run_sanitizers_and_fuzz.py`) |

## POSIX.1-2024 Verification Summary (`-smp 4`)

| Suite | Passed | Total | Notes |
| :--- | ---: | ---: | :--- |
| `posix-2024-issue8` | 3 | 3 | Strict `-D_POSIX_C_SOURCE=202405L` runtime checks |
| `libc-test-api` | 79 | 79 | Zero compile failures |
| `libc-test-functional` | 71 | 71 | [1 excluded](docs/posix-exclusions.md#libc-test-functional-exclusions-1-test) (`crypt.c`) |
| `libc-test-math` | 199 | 199 | Zero failures |
| `libc-test-regression` | 68 | 68 | Zero failures, timeouts, or compile failures |
| `open-posix` (LTP) | 1537 | 1559 | [22 documented exclusions](docs/posix-exclusions.md#open-posix-test-suite-exclusions-22-tests); 2 transient `-smp 4` batch cases passed on retry; 0 crashes or timeouts |
| In-tree `posix/ansi` + `posix/posix` | 192 | 192 | 65/65 `ansi` and 127/127 POSIX under sovereign `/bin/sh` |
| `posix2024_shell` | 3 | 3 | `$'...'`, `set -o pipefail`, and `read -d` in sovereign `/bin/sh` |
| `posix2024_xcu` | 15 | 15 | Formally verified sovereign `getconf`, `gettext`, `ngettext`, `iconv`, `locale`, `localedef`, `gencat`, `join`, `pathchk`, `pr`, `logger`, `lp`, `m4`, `pax`, and `nroff`/`man` |
| `qemu_xcu_utilities_test` | 89 | 89 | All 88 base `XCU` utilities, `[`, and 89/89 FreeBSD `mdoc(7)` manual pages in QEMU |

## Documentation

- System Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Agent Rules: [AGENTS.md](AGENTS.md)
- Acronym Allowlist: [docs/acronym-allowlist.json](docs/acronym-allowlist.json)
- Conformance Exclusions: [docs/posix-exclusions.md](docs/posix-exclusions.md)
- Manual Page Glossary: [docs/man/GLOSSARY.md](docs/man/GLOSSARY.md)
- Utility Manual Pages (`mdoc(7)`): `docs/man/man1/` (89 sovereign `XCU` utilities)


## Naming

The OS honors `HMS` Victory, flagship at the Battle of Trafalgar (1805). Branch `beagle` honors `HMS` Beagle, a Royal Navy survey brig-sloop (1820).