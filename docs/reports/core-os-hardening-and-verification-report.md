# VictoriOS Core OS Hardening and Verification Engineering Report

**Date:** 2026-12-22
**Status:** Verified
**Target:** Core Operating System (`OS`) Hardening and Verification on Branch `beagle`

## 1. Executive Summary

This engineering report documents the Core `OS` security hardening, `SysML` v2 model updates, and Vanguard verification upgrades on branch `beagle` (above `9396f8d`).
The changes span boot, microkernel, Ring-3 servers, networking, `libc`, formal proofs, and automated quality gates.

The updated baseline resolves **48 distinct security and verification findings** documented in [core-os-security-audit.md](core-os-security-audit.md).
The initial audit found 32 issues (`12` Critical, `13` High, `7` Medium).
The follow-up re-audit found 16 additional items (`3` Critical, `9` High, `4` Medium).
All 48 items carry code fixes, model updates, and automated regression evidence.

### Summary Metrics

| Metric | Value | Baseline or Threshold | Source |
| :--- | :--- | :--- | :--- |
| Commit Delta | `163` files changed relative to `9396f8d` | Core `OS` and verification | `git diff --shortstat 9396f8d` |
| Remediated Audit Findings | `48 / 48` (`15` Crit, `22` High, `11` Med) | `32` initial + `16` re-audit | [core-os-security-audit.md](core-os-security-audit.md) |
| Host Unit Tests | `343` tests across `65` suites (`0.16 s`) | `100%` pass | `host_unit_tests` |
| `gcov` Core Header Coverage | `90.9%` lines, `98.0%` funcs, `74.3%` branches | `>= 90%`, `>= 95%`, `>= 70%` | `host_coverage_check` |
| Formal Proofs (`Z3`, `TLC`, `ESBMC`) | `8` `SMT`, `6` `TLA+`, `48` symbolic `BMC` | `100%` pass + vacuity probes | `sysml_verify` |
| Traced `SysML` v2 Requirements | `130` (`126` verified, `4` `TCB`, `0` planned) | `100%` `@NormativeRef` cited | `sysml_verify` |
| `CTest` Quality Gates | `11 / 11` passed (`0` failures) | `100%` required | `ctest --test-dir build` |
| Full-Spectrum Testing Matrix | `11 / 11` categories, `0` waivers | `profile = "full"` | `test_matrix_check` |

### Hardened Architecture Map

```mermaid
flowchart TB
    subgraph L5["SysML v2 and Vanguard Verification"]
        SysML["models/sysml/ (14 files, 130 reqs)"]
        Proofs["Z3 SMT (8), TLA+ TLC (6), Symbolic ESBMC (48)"]
        Matrix["11-Discipline Testing Matrix (0 waivers)"]
    end

    subgraph L4["ELF64 Loader and In-Tree libc"]
        Loader["ld-victorios.so (static-PIE, AT_SECURE, RELRO)"]
        Libc["libc.a / libm.a (canaries, futex stdio, ChaCha20)"]
    end

    subgraph L3["Ring-3 Servers, FS, and Networking"]
        Init["init.elf (Milestone-6 supervision)"]
        Posix["posix.elf (clientSlot auth, 4 MiB SHM, DAC)"]
        Vfs["vfs.elf (Ext2Fs/VfsCore chroot & inode checks)"]
        Net["net.elf (RFC 6528/5961 TCP, RFC 5452 DNS)"]
        DrvBlk["drv.elf / blk.elf (RX EOP & port clamps)"]
    end

    subgraph L2["Ring-0 Microkernel and SMP"]
        MM["SharedRegion caps, W^X, RELRO seal, RLIMIT"]
        IPC["72 B IpcMessage senderTid/senderTgid, waiter unlink"]
        SMP["IrqSpinLock, atomic TLB shootdown, g_execLock"]
    end

    subgraph L1["UEFI Bootloader and x86_64 TCB"]
        Boot["BOOTX64.EFI (BootInfo v4 entropy, RO HHDM)"]
        Asm["Syscall.S / Interrupts.S / UserEntry.S (FMASK, SMAP)"]
    end

    L5 -. verifies .-> L1
    L5 -. verifies .-> L2
    L5 -. verifies .-> L3
    L5 -. verifies .-> L4
    L4 --> L3
    L3 --> L2
    L2 --> L1
```

---

## 2. Change Scope and Added Core Artefacts

The commit updates Core `OS` code across `boot/uefi/`, `kernel/`, `include/victorios/`, `userspace/{init,drv,blk,vfs,net,posix,lib}/`, `libc/`, `models/sysml/`, `verification/`, and `tests/`.
Submodule `tools/vanguard` advances from `8656207` to `10e9fe9`, and [.gitmodules](../../.gitmodules) points to `https://github.com/JNUK-AI/Vanguard.git`.
[README.md](../../README.md) keeps the `beagle` naming line and lists exact test gate counts.

The table below lists the new Core `OS` source, verification, and audit files added in this revision.

| Added File | Verification and Architectural Role |
| :--- | :--- |
| [SharedRegion.hpp](../../include/victorios/mm/SharedRegion.hpp) | Tracks capability-backed `4 MiB` shared memory regions with bounded allocation (`kMaxSharedRegions = 64U`). |
| [DispatchGuards.hpp](../../include/victorios/sys/DispatchGuards.hpp) | Extracts pure, verifiable Ring-0 and Ring-3 security guard predicates traced to `VICTORIOS-SEC-DISP-001`. |
| [InitSupervision.hpp](../../include/victorios/sys/InitSupervision.hpp) | Implements Milestone-6 badge-authenticated server supervision with bounded exponential-backoff restarts. |
| [dispatch_guards_bmc.cpp](../../verification/bmc/dispatch_guards_bmc.cpp) | Provides symbolic `ESBMC` proofs and vacuity checks over [DispatchGuards.hpp](../../include/victorios/sys/DispatchGuards.hpp). |
| [FuzzCoreSubsystems.cpp](../../tests/fuzz/FuzzCoreSubsystems.cpp) | Fuzzes `printf`, `scanf`, `fnmatch`, and core parser boundaries under `libFuzzer`, `ASan`, and `UBSan`. |
| [core-os-security-audit.md](core-os-security-audit.md) | Records the 32 initial audit findings and 16 follow-up re-audit items with remediation notes. |

---

## 3. Technical Engineering Changes by Subsystem

Each subsection cites affected files, key constants, audit IDs from [core-os-security-audit.md](core-os-security-audit.md), `SysML` v2 requirements, and normative standards.

### 3.1 UEFI Bootloader and `x86_64` Architectural `TCB`

- **Audit Coverage:** `CRIT-04`, `CRIT-05`, `HIGH-01`, `HIGH-03`, `HIGH-05`, `MED-02`, `MED-03`, `MED-04`.
- **Requirements:** `VICTORIOS-SEC-MEM-001`, `VICTORIOS-SEC-MEM-002`, `VICTORIOS-ABI-001`, `VICTORIOS-SMP-003`, `VICTORIOS-SMP-006`, `VICTORIOS-TCB-001`, `VICTORIOS-TCB-003`.
- **Normative References:** Intel Software Developer's Manual (`SDM`) Vol. 3A Clauses 4.6, 4.13, 6.14, 13.5; UEFI 2.10 Clauses 7.2 and 7.4.

Low-level entry hardening eliminates Ring-3 to Ring-0 exception faults and `GS` inversions.
[Syscall.hpp](../../include/victorios/abi/Syscall.hpp) raises `kFmaskValue` to `0x0000000000047700ULL`, clearing Trap Flag (`TF`), Nested Task (`NT`), I/O Privilege Level (`IOPL`), and Alignment Check (`AC`) on `syscall`.
[KernelMain.cpp](../../kernel/KernelMain.cpp) masks `SigReturn` `RFLAGS` to `0x200CD5ULL` and maps all Ring-3 CPU exceptions to POSIX signals.
[Descriptors.hpp](../../include/victorios/arch/x86_64/Descriptors.hpp) assigns `IST` slot 4 (`istDebug`) to `#DB` and sets `DPL = 3` on `IDT[3]`.
[Syscall.S](../../kernel/arch/x86_64/Syscall.S) routes non-canonical `RCX` returns through `iretq` and adds `#PF`-fixup `copyFromUser` and `copyToUser` helpers guarded by `stac`/`clac`.

[Interrupts.S](../../kernel/arch/x86_64/Interrupts.S) executes conditional `swapgs`, `cld`, and `clac` strictly on Ring-3 transitions.
Every `MSR` write in [KernelMain.cpp](../../kernel/KernelMain.cpp) indexes `g_perCpu[currentCpuId()]` instead of `&g_perCpu`.
[UserEntry.S](../../kernel/arch/x86_64/UserEntry.S) writes `IA32_FS_BASE` after clearing segment selectors.
The kernel enables `CR4.SMAP` and `CR4.UMIP`, restricts `XCR0` to `0x3` (`x87` and `SSE`), switches to `fxsave64`/`fxrstor64`, and clears vector state on `execve`.

[EfiMain.cpp](../../boot/uefi/EfiMain.cpp) and [UefiTypes.hpp](../../boot/uefi/UefiTypes.hpp) extend [BootInfo.hpp](../../include/victorios/boot/BootInfo.hpp) to version 4.
The bootloader gathers `EFI_RNG_PROTOCOL` and `RDSEED`/`RDRAND` entropy, allocates page tables below `4 GiB`, and classifies `ptPoolBase` as `KernelAndModules`.
It maps full physical `RAM` in the Higher-Half Direct Map (`HHDM`) and remaps kernel `.text` and `.rodata` read-only.

### 3.2 Ring-0 Microkernel Memory Management, `IPC`, and `SMP`

- **Audit Coverage:** `CRIT-01`, `CRIT-02`, `CRIT-03`, `HIGH-02`, `HIGH-09`, `MED-05`, `REAUDIT-CRIT-01..03`, `REAUDIT-MED-01..04`.
- **Requirements:** `VICTORIOS-MM-001`, `VICTORIOS-MM-002`, `VICTORIOS-IPC-001`, `VICTORIOS-SEC-MEM-003`, `VICTORIOS-SMP-004`, `VICTORIOS-SMP-005`.
- **Normative References:** Intel `SDM` Vol. 3A Sec. 4.5 and 4.10.4; `IEEE` Std 1003.1-2024 Base Definitions.

Capability-tracked shared regions replace raw physical page arrays in `VmMapShared`.
[Syscall.hpp](../../include/victorios/abi/Syscall.hpp) adds `VmCreateSharedCap` (`56`) and `CapRevoke` (`57`).
[SharedRegion.hpp](../../include/victorios/mm/SharedRegion.hpp) caps allocation at `kMaxSharedRegions = 64U` and `kMaxSharedRegionPages = 1024U` (`4 MiB`).
[PageTable.hpp](../../include/victorios/mm/PageTable.hpp) introduces `kFlagSharedMaxWrite` (`1ULL << 11U`) and `kFlagRelroSealed` (`1ULL << 52U`).
[UserSpace.hpp](../../include/victorios/mm/UserSpace.hpp) blocks `RWX` permissions, blocks upgrading read-only shared pages, and seals `PT_GNU_RELRO` pages permanently.
Partial `VmUnmap` and `VmProtect` downgrades execute synchronous `broadcastTlbShootdown` calls, and `PROT_NONE` or `MAP_FIXED` paths reclaim displaced frames.

`IPC` authentication and `SMP` lifetime safety close cross-process races:

- [Endpoint.hpp](../../include/victorios/ipc/Endpoint.hpp) defines a machine-checked `72`-byte `IpcMessage` (`kIpcMessageBytes`) with kernel-stamped `senderTid` and `senderTgid`.
- [ObjectTable.hpp](../../include/victorios/ipc/ObjectTable.hpp) and [KernelMain.cpp](../../kernel/KernelMain.cpp) unlink exiting threads from all `Endpoint` queues before stack reuse.
- `isSystemServer` flags block unprivileged signals against core servers, and `g_execLock` serialises `ExecImage` hashing and sibling reaping.
- [TlbShootdown.hpp](../../include/victorios/smp/TlbShootdown.hpp) and [Scheduler.hpp](../../include/victorios/sched/Scheduler.hpp) use atomic acknowledgments, timeout recovery, and hierarchical `IrqSpinLock` discipline.
- [KernelHeap.hpp](../../include/victorios/mm/KernelHeap.hpp) zeroes freed payloads, and [CMakeLists.txt](../../CMakeLists.txt) builds `kernel.elf` with `-fstack-protector-strong` and `4 KiB` stack guard pages.
- Ring-0 enforces `RLIMIT_AS` (`kDefaultRlimitAs`) and `RLIMIT_MEMLOCK` hard ceilings synchronised from `posix.elf`.

### 3.3 Ring-3 Core Servers, Credentials, Filesystems, and Hardware Drivers

- **Audit Coverage:** `CRIT-06..10`, `HIGH-04`, `HIGH-06..08`, `MED-05`, `MED-06`, `REAUDIT-HIGH-01..05`, `REAUDIT-MED-02..03`.
- **Requirements:** `VICTORIOS-SRV-INIT-001`, `VICTORIOS-SRV-POSIX-001`, `VICTORIOS-SRV-VFS-001`, `VICTORIOS-SRV-BLK-001`, `VICTORIOS-SRV-DRV-001`.
- **Normative References:** `IEEE` Std 1003.1-2024 System Interfaces (`execve`, `setreuid`, `fcntl`, `rename`, `chroot`, `shm_open`).

Core servers link as static position-independent executables (`PIE`) with `-fstack-protector-strong`, `-z separate-code -z relro -z now`, and randomized load biases.
[InitSupervision.hpp](../../include/victorios/sys/InitSupervision.hpp) and [InitMain.cpp](../../userspace/init/InitMain.cpp) add Milestone-6 badge-authenticated supervision with bounded exponential-backoff restarts for `net.elf` and `drv.elf`.

In [PosixMain.cpp](../../userspace/posix/PosixMain.cpp), badged calls resolve strictly through `findByClientSlot(slot)` with all `kRootCreds` fallbacks removed.
The kernel allocates `ForkProcess` slots and removes `rdtsc` fork tokens.
[ProcessTable.hpp](../../include/victorios/sys/ProcessTable.hpp) and [ProcFs.hpp](../../include/victorios/sys/ProcFs.hpp) widen `/proc` Process Identifier (`PID`) packing to 24 bits and isolate `/proc/<pid>/fd`.
Atomic `execve` verifies `kAccessExec`, preserves real User Identifier (`UID`) and Group Identifier (`GID`), clears saved identifiers on non-setuid runs, and sets `AT_SECURE = 1`.
[Credentials.hpp](../../include/victorios/sys/Credentials.hpp) fixes `setreuid`/`setregid` privilege drops so unprivileged callers cannot regain `root`.

[SysvIpc.hpp](../../include/victorios/sys/SysvIpc.hpp), [PosixMqTable.hpp](../../include/victorios/sys/PosixMqTable.hpp), and [Pty.hpp](../../include/victorios/sys/Pty.hpp) add `DAC` checks, session validation, monotonic slot generations, and `fork` reference counts.
`PosixOp::Truncate`, `ShmInfo`, `FileMmap`, and `FcntlLock` check open modes and `VFS` `Fstat` bounds on `4 MiB` shared regions.
`SIGKILL` unifies resource teardown, and unused `SharedIpcBuffer::path` tails zeroize before replies.

[ServiceProtocol.hpp](../../include/victorios/ipc/ServiceProtocol.hpp) adds `VfsOp::SetChroot` (`549`) and `PosixOp::SetWallClock` (`890`).
[VfsCore.hpp](../../include/victorios/fs/VfsCore.hpp), [Ext2Fs.hpp](../../include/victorios/fs/Ext2Fs.hpp), and [VfsMain.cpp](../../userspace/vfs/VfsMain.cpp) enforce `/mnt` `chroot` confinement, subtree `rename` checks, `+x` traversal, and `/tmp` sticky bits.
`Ext2Fs` rejects non-regular inodes in file paths, defers unlinked reclamation until handle closure, and validates power-of-two `s_inode_size <= blockSize`.
[E1000Nic.hpp](../../include/victorios/hal/E1000Nic.hpp) checks receive errors and End-of-Packet (`EOP`) flags before frame delivery, and [AhciBlock.hpp](../../include/victorios/hal/AhciBlock.hpp) clamps `portIndex < 30`.

### 3.4 Cryptographic Entropy and Network Protocol Hardening

- **Audit Coverage:** `HIGH-10`, `HIGH-11`, `REAUDIT-HIGH-05`, `REAUDIT-MED-03`.
- **Requirements:** `POSIX-2024-SEC-001`, `VICTORIOS-SRV-NET-001`.
- **Normative References:** `RFC` 8439 (`ChaCha20`), `RFC` 6528 (`TCP` `ISN`), `RFC` 5961 (`TCP` `RST`), `RFC` 1035 and `RFC` 5452 (`DNS`).

[Entropy.hpp](../../include/victorios/sys/Entropy.hpp) replaces `SplitMix64` with a `ChaCha20` `CSPRNG` seeded from `BootInfo` v4 entropy, `RDSEED`/`RDRAND`, and `RTC` timing.
The same generator seeds kernel `__stack_chk_guard`, `AT_RANDOM`, userland `ASLR` load biases, and `libc` temporary filenames.
[NetProtocols.hpp](../../include/victorios/net/NetProtocols.hpp), [NetStack.hpp](../../include/victorios/net/NetStack.hpp), and [NetMain.cpp](../../userspace/net/NetMain.cpp) add cryptographic `TCP` Initial Sequence Numbers (`ISN`), `RFC` 5961 `RST` checks, and `SYN` limits.
[Resolver.cpp](../../libc/src/net/Resolver.cpp) randomizes `DNS` Transaction Identifiers (`TXID`) and ephemeral source ports with strict response matching.
`SocketPair` restricts pairs to non-raw `AF_UNIX` sockets, and `SO_REUSEADDR` rejects cross-`UID` port reuse.

### 3.5 `ELF64` Loader, Dynamic Linker, and In-Tree `libc`

- **Audit Coverage:** `CRIT-11`, `CRIT-12`, `HIGH-12`, `HIGH-13`, `MED-04`, `MED-07`, `REAUDIT-HIGH-06..09`, `REAUDIT-MED-04`.
- **Requirements:** `VICTORIOS-ELF-001`, `POSIX-2024-C17-001`, `POSIX-2024-C17-002`, `POSIX-2024-STR-001`, `POSIX-2024-SYNC-001`, `POSIX-2024-SH-001`.
- **Normative References:** System V (`SysV`) `AMD64` `ABI` Clauses 4 and 5; `ISO`/`IEC` 9899:2018 Clauses 7.15-7.28; `IEEE` Std 1003.1-2024.

[Elf64.hpp](../../include/victorios/elf/Elf64.hpp), [DynamicSection.hpp](../../include/victorios/elf/DynamicSection.hpp), [TlsOps.hpp](../../include/victorios/elf/TlsOps.hpp), and [UserStack.hpp](../../include/victorios/elf/UserStack.hpp) validate `vaddr + memsz`, page alignment, `PT_PHDR` and `DT_*` bounds, `filesz <= memsz`, and `symCount`.
[LoaderCore.cpp](../../libc/src/loader/LoaderCore.cpp) and [LoaderAdopt.cpp](../../libc/src/loader/LoaderAdopt.cpp) restrict relocations to writable targets, enforce `AT_SECURE`, and seal `PT_GNU_RELRO` segments via kernel calls.
Static-`PIE` `ld-victorios.so` and `/bin/xcu` build with `-fstack-protector-strong`, and [Entry.cpp](../../libc/src/crt/Entry.cpp) seeds `%fs:0x28` stack canaries before constructors run.

Hardened `libc` modules eliminate overflows, races, and weak randomness:

- [PrintfScanf.hpp](../../include/victorios/libc/PrintfScanf.hpp) streams `%a`/`%A` floats without stack arrays, fixes `%mc`/`%Lf` reads, handles `OOM` fail-closed, and guards signed overflows.
- [StdioCore.hpp](../../include/victorios/libc/StdioCore.hpp) and [Stdio.cpp](../../libc/src/stdio/Stdio.cpp) add `TID`-keyed futex `flockfile` locks, `fread`/`fwrite` overflow guards, and `%m` buffer cleanup.
- [Fs.cpp](../../libc/src/posix/Fs.cpp) generates `mkstemp`, `mkdtemp`, `mkostemp`, and `tmpfile` names using `getentropy()`.
- [Allocator.hpp](../../include/victorios/libc/Allocator.hpp) and [Malloc.cpp](../../libc/src/stdlib/Malloc.cpp) detect over-aligned and direct double-free corruption.
- [PatternOps.hpp](../../include/victorios/libc/PatternOps.hpp) bounds `RegexParser` recursion depth at `32`, and [WordexpOps.hpp](../../include/victorios/libc/WordexpOps.hpp) prevents flag aliasing.
- [Pthread.cpp](../../libc/src/thread/Pthread.cpp) maps `4 KiB` thread stack guard pages and synchronises stack reclamation on exit.

### 3.6 `SysML` v2 Models, Formal Verification, and Vanguard Pipeline

- **Audit Coverage:** `MED-01`, `REAUDIT-MED-04`.
- **Requirements:** `VICTORIOS-SEC-DISP-001`, `VICTORIOS-MM-002`, `VICTORIOS-SEC-RES-001`.
- **Normative References:** `OMG` `SysML` v2 Specification; `ASD-STE100` Issue 9.

Three extracted headers isolate critical policy checks for direct formal proof: [DispatchGuards.hpp](../../include/victorios/sys/DispatchGuards.hpp), [SharedRegion.hpp](../../include/victorios/mm/SharedRegion.hpp), and [InitSupervision.hpp](../../include/victorios/sys/InitSupervision.hpp).
[microkernel_reqs.sysml](../../models/sysml/requirements/microkernel_reqs.sysml) and [traceability.sysml](../../models/sysml/verification/traceability.sysml) bind `VICTORIOS-SEC-DISP-001` to [dispatch_guards_bmc.cpp](../../verification/bmc/dispatch_guards_bmc.cpp) and [PosixCoreTest.cpp](../../tests/host/PosixCoreTest.cpp).
[normative_ref.sysml](../../models/sysml/requirements/normative_ref.sysml) aligns `VerificationTrace` metadata with Vanguard's extended fields.
[ipc_protocol.sysml](../../models/sysml/abi/ipc_protocol.sysml), [syscalls.sysml](../../models/sysml/abi/syscalls.sysml), [smp.sysml](../../models/sysml/architecture/smp.sysml), and [assumptions.sysml](../../models/sysml/verification/assumptions.sysml) match the hardened C++ and assembly `ABI`.

[victorios_verify_hooks.py](../../tools/victorios_verify_hooks.py) adds three automated audits inside `sysml_verify`:

1. Confirm every `BMC` harness uses symbolic `nondet_` inputs (`48 / 48`).
2. Confirm critical headers (`Allocator.hpp`, `PrintfScanf.hpp`, `StdioCore.hpp`, `PatternOps.hpp`, `DispatchGuards.hpp`) have direct `#include` proofs.
3. Confirm all `@satisfies` header citations resolve to traced `SysML` v2 requirements (`19 / 19`).

[vanguard.toml](../../vanguard.toml) enables `strict_hygiene = true`, raises branch coverage floor to `70.0%`, adds solver memory and time caps, and registers the 11-discipline testing matrix.
[FuzzCoreSubsystems.cpp](../../tests/fuzz/FuzzCoreSubsystems.cpp) fuzzes `printf`, `scanf`, `fnmatch`, and core parsers, and [FuzzParsers.cpp](../../tests/fuzz/FuzzParsers.cpp) fixes the `FuzzAcpiMem` window size.

---

## 4. Verification Results and Quality Gate Evidence

All 11 `CTest` quality gates pass on `beagle` (`100%`, `0` failures, `863.84 s` total runtime).

| # | `CTest` Gate | Duration | Key Verified Result |
| ---: | :--- | ---: | :--- |
| 1 | `host_unit_tests` | `0.16 s` | `343` tests from `65` `GTest` suites passed. |
| 2 | `qemu_uefi_boot_test` | `11.13 s` | `BOOTX64.EFI`, `kernel.elf`, and Ring-3 servers boot in `QEMU`/`OVMF`. |
| 3 | `qemu_smp4_boot_test` | `11.23 s` | `-smp 4` `AP` startup and synchronous `TLB` shootdowns pass. |
| 4 | `qemu_xcu_utilities_test` | `7.82 s` | All `89` sovereign `XCU` utilities, `/bin/sh`, and `man` pass. |
| 5 | `webkit_format_check` | `1.70 s` | `289` C and C++ files pass WebKit `clang-format`. |
| 6 | `doxygen_coverage_check` | `53.25 s` | `949` `HTML` and `549` `XML` files; `7862` declarations `100%` documented. |
| 7 | `ste100_style_check` | `0.91 s` | `235` files and `21751` sentences pass `ASD-STE100`. |
| 8 | `host_coverage_check` | `130.07 s` | Lines `90.9%` (`17613/19381`), funcs `98.0%` (`1649/1682`), branches `74.3%` (`12570/16927`). |
| 9 | `sysml_verify` | `551.61 s` | `14` `SysML` files, `130` reqs, `53` syscalls, `184` opcodes, `17` constants, `268` files (`0` orphans), `89/89` man pages, `8` `SMT`, `6` `TLA+`, `48` `BMC` + vacuity probes, `19` `@satisfies` citations, `7` pinned tools. |
| 10 | `host_sanitisers_and_fuzz_check` | `63.73 s` | `sanitizer_host_tests` (`ASan`+`UBSan`), `fuzz_parsers` (`5000` runs), `fuzz_core_subsystems` (`5000` runs). |
| 11 | `test_matrix_check` | `32.33 s` | `11 / 11` categories passed (`unit`, `smoke`, `integration`, `system`, `coverage`, `fuzz`, `performance`, `security`, `resilience`, `usability`, `accessibility`); `0` waivers. |

---

## 5. Residual Risks and Trusted Computing Base Boundary

[tcb_assumptions.md](../../verification/tcb_assumptions.md) and [assumptions.sysml](../../models/sysml/verification/assumptions.sysml) bound the four explicit `TCB` assumptions (`VICTORIOS-TCB-001` through `VICTORIOS-TCB-004`).

- **Ring-3 Bus-Master `DMA` (`ring3DmaUnconfinedWithoutIommu`):** Without an Input-Output Memory Management Unit (`IOMMU`), `net.elf` (`e1000`) and `blk.elf` (`AHCI`) remain in the physical-memory `TCB`.
- **Assembly and Linker Scripts:** Low-level `x86_64` assembly in `kernel/arch/x86_64/*.S`, `libc/arch/x86_64/*.S`, and `userspace/user.ld` stay outside automated C++ proofs.
- **Boot Firmware Handoff:** `BOOTX64.EFI` captures the firmware map, loads `kernel.elf`, and seeds `BootInfo` v4 before Ring-0 invariants start.

---

## 6. Normative References and Citations

| Reference | Scope and Clause | Project Trace |
| :--- | :--- | :--- |
| `IEEE` Std 1003.1-2024 (`POSIX.1-2024` Issue 8) | Base Definitions, System Interfaces, Shell and Utilities (`XCU`) | [posix2024_reqs.sysml](../../models/sysml/requirements/posix2024_reqs.sysml), [server_reqs.sysml](../../models/sysml/requirements/server_reqs.sysml) |
| Intel 64 and Intel Architecture 32-bit (`IA-32`) `SDM` Vol. 3A | Sec. 4.5, 4.6, 4.10.4, 4.13, 6.14, 13.5 | [microkernel_reqs.sysml](../../models/sysml/requirements/microkernel_reqs.sysml), [smp_reqs.sysml](../../models/sysml/requirements/smp_reqs.sysml) |
| `UEFI` Specification 2.10 | Sec. 7.2, 7.4, and `EFI_RNG_PROTOCOL` | [EfiMain.cpp](../../boot/uefi/EfiMain.cpp), [tcb_assumptions.md](../../verification/tcb_assumptions.md) |
| `SysV` `AMD64` `ABI` | Sec. 4 and 5 (`ELF64`, `TLS`, `PT_GNU_RELRO`, relocations) | [Elf64.hpp](../../include/victorios/elf/Elf64.hpp), [LoaderCore.cpp](../../libc/src/loader/LoaderCore.cpp) |
| `ISO`/`IEC` 9899:2018 (`C17`) | Sec. 7.15, 7.17, 7.23, 7.26, 7.28 | [posix2024_reqs.sysml](../../models/sysml/requirements/posix2024_reqs.sysml) |
| `ISO`/`IEC` 14882:2024 (`C++23`) | Freestanding core subset and type safety | [AGENTS.md](../../AGENTS.md) |
| `RFC` 8439 | `ChaCha20` stream cipher construction | [Entropy.hpp](../../include/victorios/sys/Entropy.hpp) |
| `RFC` 6528 | Defending against `TCP` sequence number attacks (`ISN`) | [NetStack.hpp](../../include/victorios/net/NetStack.hpp) |
| `RFC` 5961 | Blind in-window `TCP` reset (`RST`) mitigation | [NetStack.hpp](../../include/victorios/net/NetStack.hpp) |
| `RFC` 1035 and `RFC` 5452 | `DNS` wire format and spoofing resilience | [Resolver.cpp](../../libc/src/net/Resolver.cpp) |
| `ASD-STE100` Issue 9 | Simplified Technical English rules | [vanguard.toml](../../vanguard.toml), [acronym-allowlist.json](../../docs/acronym-allowlist.json) |
| `OMG` `SysML` v2 Specification | Requirements, architecture, and `@NormativeRef` metadata | [models/sysml/](../../models/sysml/) |
| Core `OS` Security Audit Report | Initial 32 findings and 16 re-audit items | [core-os-security-audit.md](core-os-security-audit.md) |
