# System Architecture

**Extreme reliability, when you need it.**

**VictoriOS** is a baseline reference microkernel OS with Symmetric Multiprocessing (`SMP`), a custom UEFI loader, isolated Ring-3 servers, and an in-tree C++23 `libc`. `SysML` v2 models drive formal verification and base `POSIX.1-2024` compliance. Configurable software `EDAC` scales from zero-cost disabled builds to `CRC32C`, Hamming `SECDED`, dual-frame replicas, permanent quarantine, and single-step page trapping. Configurable `(V, K, S)` redundancy groups support Active-Standby failover, Dual-Core Lockstep, `TMR` voting, Simplex fallback, and `EDAC` `UE` cutover via `/etc/redundancy.conf` and `/proc/redundancy`. See [AGENTS.md](AGENTS.md) for engineering rules.

## System and Verification Layering

```mermaid
flowchart TB
    subgraph Models["SysML v2 and Formal Verification"]
        SysML["models/sysml/ (.sysml)"]
        Syside["Syside / Syster + tools/vanguard"]
        TLA["Layer 1: TLA+ (TLC) & Z3 SMT"]
        BMC["Layer 2: ESBMC / CBMC + Z3 Code Proofs"]
        SysML --> Syside
        Syside --> TLA
        Syside --> BMC
    end

    subgraph Userspace["Ring-3 Userspace"]
        Xcu["Sovereign POSIX.1-2024 XCU (/bin/xcu + /bin/sh)"]
        Libc["libc/ (libc.a + libm.a)"]
        Servers["init.elf, drv.elf, blk.elf, vfs.elf, net.elf, posix.elf"]
        Xcu --> Libc
        Libc --> Servers
    end

    subgraph Kernel["Ring-0 Microkernel"]
        Core["kernel/KernelMain.cpp + include/victorios/"]
        Asm["kernel/arch/x86_64/*.S (TCB)"]
        Core --> Asm
    end

    subgraph Boot["Boot & Hardware (TCB)"]
        UEFI["boot/uefi/ (BOOTX64.EFI)"]
        HW["Multi-Core x86_64 Hardware (MMU, x86-TSO, LAPIC/IPI, IOAPIC, PCI, SATA, NIC, RTC)"]
        UEFI --> Core
        Asm --> HW
    end

    Servers --> Core
    Libc --> Core
    TLA -. verifies models .-> Core
    BMC -. verifies C++23 code .-> Core
    BMC -. verifies C++23 code .-> Servers
    BMC -. verifies C++23 code .-> Libc
```

## Component Breakdown

- **UEFI Bootloader (`boot/uefi/`):** Custom PE/COFF loader (`BOOTX64.EFI`) captures the firmware memory map and discovers the `GOP` framebuffer (`BootInfo` v5). It gathers `EFI_RNG_PROTOCOL` and `RDSEED`/`RDRAND` boot entropy, then starts `kernel.elf`.
- **Freestanding Core Headers (`include/victorios/`):** Host-compilable C++23 modules cover `types`, `abi`, `arch`, `boot`, `elf`, `fs`, `hal`, `ipc`, `libc`, `mm`, `net`, `sched`, `sys`, and `xcu`. `MachineCheck.hpp` and `PcieEcam.hpp` add `MCA` `#MC` decoding, `MCFG`/`ECAM`, extended-cap `AER`, and `MSI`/`MSI-X`. `IoApic.hpp`, `Pci.hpp`, and `AhciBlock.hpp` add `4`-unit `IoApicRouter` (`64` `IRQ` lines), Type-1 bridge traversal, and `64`-bit `AHCI` hardening. Extracted Ring-0 transition modules (`SyscallOps.hpp`, `VmSyscallOps.hpp`, `ExecOps.hpp`, and `SignalSyscallOps.hpp`) isolate syscall, virtual-memory, exec, and signal logic for formal proofs.
- **Microkernel Runtime (`kernel/`):** Ten modular `-O2 -flto` units (`KernelInternal.hpp`) separate `21` pure-zero buffers into `KernelBssStorage` (`15.41 MB` `NOBITS` `.bss`, `2.93 MB` `kernel.elf`) while keeping `MemoryOps.cpp` non-`LTO`. It adds inline `currentCpuId()`, `dispatchHotSyscall()`, `-fstack-protector-strong`, `CR0.WP`, `SMEP`, `SMAP`, `CR4.UMIP`, `W^X`, `copyFromUser`/`copyToUser`, `GDT`, `TSS`, `IDT`, `LAPIC`, `IOAPIC`, and `RTC` seeding. It adds `ChaCha20` canaries, `ASLR`, `AT_RANDOM`, Futex waits, Ring-3 signals, conditional secure-exec `SHA-256`, and cached `ELF64` relocations. It enforces `kFlagSharedMaxWrite`, `kFlagRelroSealed`, striped `g_vmLocks[16]`, epoch-gated reclaim, `g_execLock`, `g_consoleLock`, `RLIMIT` ceilings, and `256 MB` shared regions. It maps a read-only seqlock `vDSO` clock page (`Vdso.hpp`) into every user address space.
- **Microkernel `SMP` & Fast-Path `IPC` (`kernel/`):** SMP adds `AcpiMadt`, `ApTrampoline.S`, `GS` `PerCpuData` (`%gs:16` `cpuId`), `IST` stacks, `4 kB` guards, `FS_BASE`/`CR3` caches, and `IOMMU` `DMA` confinement. It adds `AP` Ring-3 scheduling with `onCpu` guards, adaptive `CPU 0` co-scheduling, blocking `WaitTid`, lazy `FPU` with same-CPU server deferral, and Dekker `PCID` shootdowns. It provides `IpcReplyRecv` (`58`), register-only `IpcCallFast` (`59`) and `IpcReplyRecvFast` (`60`), direct-switch handoff, `O(1)` `ObjectTable` lookup, `128`-slot queues, CPU-local dispatch, and split `isProtectedServer`/`pinToBsp` roles. It uses `CoW` cloning, lazy zero-page `.bss`, `ElfRoPageCache`, ramdisk `execve` probe, `8 kB` `SharedIpcBuffer` pools, and `etc/skip_selftests`.
- **Ring-3 Servers (`userspace/`):** Isolated servers run in Ring 3: `init.elf`, `drv.elf`, `blk.elf`, `vfs.elf`, `net.elf`, and `posix.elf` (`9` modular `-flto` units with `PosixInternal.hpp`). They compile with `-O2 -flto` and `rep movsq`/`stosq` as static position-independent executables (`PIE`) with `-fstack-protector-strong`, `-z now`, and sealed `PT_GNU_RELRO`. All servers fuse replies and receives with `sysIpcReplyRecv` over `8 kB` `SharedIpcBuffer` transfers (`kIpcPayloadMax = 7848`). `vfs.elf` and `posix.elf` run up to `4` pinned workers guarded by `ServerLock` (`UserRwLock`) with per-worker downstream `SharedIpcBuffer` arrays and badge demultiplexing.
- **Server Subsystems (`userspace/`):** `drv.elf` serves serial console, `GOP` framebuffer `VT100` `VTY`, `/dev/fb0` scanout handoff, UK `PS/2` keyboard and mouse `/dev/input0` events, and Copilot diagnostics. `vfs.elf` uses a `256`-sector write-back cache with `8`-sector read-ahead, `15`-sector `blk.elf` calls, and mount providers. `posix.elf` caches per-worker `VFS` credentials and `chroot`, hosts `32` pipes, and manages `16` `AF_UNIX` socketpairs with `SCM_RIGHTS`. It runs batched futex-sleeping `poll`, uses `SEEK_END`-only `lseek()`, and adds `O(1)` lock-free `close()`. `net.elf` returns `SO_RCVTIMEO` on `kErrAgain` and bypasses `NIC` polling for local sockets via `needsHardwareRx`, while `init.elf` supervises `net.elf` and `drv.elf`.
- **External Userspace Components (`userspace/drivers/`, `userspace/libs/`, `userspace/programs/`):** External components live in isolated folders with local `models/sysml/` models and `verification/` proofs. Seven Tier A drivers (`i801`, `c610_ahci`, `i210`, `xhci`, `ehci`, `hda`, `ellesmere`) and three Tier B-RAS drivers (`xeon_iio_ras`, `xeon_imc_edac`, `xeon_pcu_ras`) sit alongside `10` hosted C++23 libraries. Userspace programs install in `/usr/bin`, and shared userspace libraries install in `/usr/lib`.
- **External Ecosystem Submodules (`external/`):** Pinned non-recursive submodules (such as `external/fs/ironduke`) supply freestanding headers verified by their own `Vanguard` configuration. Target external executables install in `/usr/local/bin`, and external shared libraries install in `/usr/local/lib`.
- **In-Tree C Library (`libc/`):** Provides `-O2` freestanding `POSIX.1-2024` C headers, `libc.a`, `libm.a`, `-fstack-protector-strong`, `%fs:0x28` canaries, and kernel-sealed `PT_GNU_RELRO`. Includes read-only `vDSO` `clock_gettime`/`gettimeofday` reads, packed `SSE2` `memcpy`, fast `PrintfScanf` formatting, `O(1)` `HeapAllocator` lookup, `%fs:0` `fastSelfTid` caching, and a `wait4` yield fast-path. Skips ramdisk `execve()` probes, removes upfront `sendto`/`recvfrom` `IPC` queries, and excludes `SIGCANCEL` from `IpcLockGuard`. Static-PIE `/lib/ld-victorios.so.1` seeds `/lib/libc.so` stack canaries before `DT_INIT_ARRAY` constructors run. Provides `AT_SECURE` loading, `__cxa_thread_atexit_impl`, `dl_iterate_phdr`, batched sleeping `poll`, `madvise` validation, a bounded `2`-stack `pthread` recycling cache, `4 kB` guard pages, `TID`-keyed futex locks, and `getentropy` tempfiles.
- **Ports and Sovereign Userland (`ports/`):** Installs static-PIE sovereign `POSIX.1-2024` `XCU` utilities and `svcctl` in `/bin`. Optional self-test artefacts from `tests/userland/` install in `/usr/libexec/tests`.

## Three-Layer Verification Architecture

Every `SysML` v2 `requirement` cites its authoritative specification and clause via `@NormativeRef`. `tools/vanguard` traces each clause across core `models/sysml/` and component-local `userspace/**/models/sysml/` folders through formal proofs and runtime tests:

1. **Model-level verification (`verification/tla/`, `verification/smt/`):**
   - `TLA+` and `TLC` check concurrency, IPC rendezvous, lock order, `TLB` shootdown, futex liveness, and deadlock freedom.
   - `Z3` SMT checks capability non-escalation, memory-map disjointness, and POSIX invariants.
2. **Code-level verification (`verification/bmc/`, `verification/smt/`):**
   - `ESBMC` and `CBMC` verify C++23 memory safety (no OOB, UAF, null dereference, or UB) and `SysML` v2 contracts.
   - `Z3` proves bitvector and algebraic properties for page tables, allocators, math, and ELF relocation.
   - `tools/vanguard` enforces strict `SysML` v2 hygiene, `[granularity]`, `strict_tcb_paths`, kernel ABI invariants, solver limits, vacuity checks, and `verification/toolchain.lock`.
   - Modular handlers in `kernel/`, `userspace/`, and `libc/` keep proof runtimes bounded.
3. **Runtime conformance evidence (`tests/`, `tools/`):**
   - `tests/host/` runs `GTest` suites, `ASan`/`UBSan` checks, `7` `libFuzzer` targets, and `gcov` coverage (`>= 90%` lines, `>= 95%` functions, `>= 70%` branches).
   - `tests/qemu/` boots the full image in single-core and multi-core (`-smp 4`) QEMU with OVMF.
   - `tools/verify_posix_compliance.py` and `tools/verify_posix_conformance.py` measure `POSIX.1-2024` conformance.
   - `test_matrix_check` runs the 11-discipline full-spectrum testing matrix with zero waivers across unit, smoke, integration, system, coverage, fuzz, performance, security, resilience, usability, and accessibility gates.
   - `code_standards_check` enforces Clean Code, Object-Oriented Programming (`OOP`), directory-aligned namespaces, and `MISRA` C++:2023 rules via native `libclang`.
   - `tests/bench/core_os_bench.c` and `tools/bench_core_os.py` capture calibrated, host-fingerprinted `-smp 1` and `-smp 4` Core OS benchmarks with `--compare-rev` support.

## Trusted Computing Base (TCB)

Only the minimum low-level boundary sits outside automated C++ proofs. We document each assumption as an `assume constraint` block in `models/sysml/verification/assumptions.sysml` and `verification/tcb_assumptions.md`:

- Low-level `x86_64` assembly in `kernel/arch/x86_64/*.S` (including `ApTrampoline.S`)
- UEFI firmware boot handoff in `boot/uefi/`
- Hardware MMU, `x86-TSO` memory semantics, `LAPIC`, `IOAPIC`, PCI, and MMIO register behaviour

## Related Documents

- Agent and Contributor Rules: [AGENTS.md](AGENTS.md)
- Project Overview: [README.md](README.md)
- Acronym Allowlist: [docs/acronym-allowlist.json](docs/acronym-allowlist.json)
- Core OS Security Audit: [docs/reports/core-os-security-audit.md](docs/reports/core-os-security-audit.md)
- Core OS Hardening and Verification Report: [docs/reports/core-os-hardening-and-verification-report.md](docs/reports/core-os-hardening-and-verification-report.md)
- Core OS Performance Baseline: [docs/reports/core-os-performance-baseline.md](docs/reports/core-os-performance-baseline.md)
- Core OS Performance Optimisation: [Core OS Performance Optimisation](docs/reports/core-os-performance-optimization.md)
- Core OS Standards, Verification, and `LTO` Report: [core-os-standards-verification-and-lto-report.md](docs/reports/core-os-standards-verification-and-lto-report.md)
