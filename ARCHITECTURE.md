# System Architecture

**VictoriOS** is a baseline reference microkernel OS with Symmetric Multiprocessing (`SMP`), a custom UEFI loader, isolated Ring-3 servers, and an in-tree C++23 `libc`. `SysML` v2 models drive formal verification and base `POSIX.1-2024` compliance. See [AGENTS.md](AGENTS.md) for engineering rules.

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

- **UEFI Bootloader (`boot/uefi/`):** Custom PE/COFF loader (`BOOTX64.EFI`) captures the firmware memory map, gathers `EFI_RNG_PROTOCOL` and `RDSEED`/`RDRAND` boot entropy into `BootInfo` v4, and starts `kernel.elf`.
- **Freestanding Core Headers (`include/victorios/`):** Host-compilable C++23 modules cover `types`, `abi`, `arch`, `boot`, `elf`, `fs`, `hal`, `ipc`, `libc`, `mm`, `net`, `sched`, `sys`, and `xcu`.
- **Microkernel Runtime (`kernel/`):** `KernelMain.cpp` manages `CR0.WP`, `SMEP`, `SMAP`, `CR4.UMIP`, `W^X`, `copyFromUser`/`copyToUser`, `KernelHeap` zeroization, `GDT`, `TSS`, `IDT`, `LAPIC`, `IOAPIC`, and `RTC` seeding. It compiles with `-fstack-protector-strong`, seeds `__stack_chk_guard` from `ChaCha20`, and drives userland `ASLR`, `AT_RANDOM`, Futex waits, Ring-3 exception signals, and full-RAM `CoW` tracking. `kFlagSharedMaxWrite` seals shared-page write rights, `kFlagRelroSealed` seals `PT_GNU_RELRO` pages permanently, and `g_execLock` serializes `ExecImage` loading. The kernel enforces `RLIMIT_AS` and `RLIMIT_MEMLOCK` hard ceilings synced from `posix.elf` and caps shared regions at `4 MiB`. SMP adds `AcpiMadt` discovery, `RX` `AP` trampoline bring-up via `ApTrampoline.S`, per-CPU `PerCpuData` via `GS`, `IST` stacks, and `4 KiB` stack guard pages. It also adds Intel VT-d `IOMMU` `DMA` confinement, `XCR0 = 0x3` eager `fxsave64`/`fxrstor64`, typed `IrqSpinLock`/`SpinLock`, `IPI` `TLB` shootdowns, and a load-balanced scheduler alongside `kernel/arch/x86_64/` assembly.
- **Ring-3 Servers (`userspace/`):** Isolated servers run in Ring 3: `init.elf`, `drv.elf`, `blk.elf`, `vfs.elf`, `net.elf`, and `posix.elf`. They compile as static position-independent executables (PIE) with `-fstack-protector-strong`, `-z separate-code -z relro -z now`, randomized load bias, and kernel-sealed `PT_GNU_RELRO`. Capability-checked synchronous IPC endpoints isolate server calls. The kernel stamps `senderTid` and `senderTgid` into every `IpcMessage` for authenticated server calls. Milestone-6 `init.elf` supervises non-critical servers (`net.elf`, `drv.elf`) using badge-authenticated IPC and restarts them with bounded exponential backoff.
- **External Userspace Components (`userspace/drivers/`, `userspace/libs/`, `userspace/programs/`):** Drivers, libraries, and programs outside the core OS live in component folders under `userspace/`. Each component holds its own `models/sysml/` model and `verification/` proofs and follows the same formal verification process as the base OS.
- **In-Tree C Library (`libc/`):** Provides freestanding `POSIX.1-2024` C headers, `libc.a`, `libm.a`, `-fstack-protector-strong`, `%fs:0x28` canaries, and kernel-sealed `PT_GNU_RELRO`. Static-PIE `ld-victorios.so` seeds `libc.so` stack canaries before `DT_INIT_ARRAY` constructors run. It also provides `AT_SECURE` library loading, `4 KiB` `pthread` stack guard pages, `TID`-keyed futex `stdio`/`mmap` locks, `getentropy` tempfiles, and dynamic linking.
- **Ports and Sovereign Userland (`ports/`):** Holds the static-PIE sovereign multi-call `POSIX.1-2024` `XCU` utilities (`ports/xcu/`). Userland smoke programs live in `tests/userland/`.

## Three-Layer Verification Architecture

Every `SysML` v2 `requirement` cites its authoritative specification and clause via `@NormativeRef`. `tools/vanguard` traces each clause across core `models/sysml/` and component-local `userspace/**/models/sysml/` folders through formal proofs and runtime tests:

1. **Model-level verification (`verification/tla/`, `verification/smt/`):**
   - `TLA+` and `TLC` check concurrency, IPC rendezvous, lock order, `TLB` shootdown, futex liveness, and deadlock freedom.
   - `Z3` SMT checks capability non-escalation, memory-map disjointness, and POSIX invariants.
2. **Code-level verification (`verification/bmc/`, `verification/smt/`):**
   - `ESBMC` and `CBMC` verify C++23 memory safety (no OOB, UAF, null dereference, or UB) and `SysML` v2 contracts.
   - `Z3` proves bitvector and algebraic properties for page tables, allocators, math, and ELF relocation.
   - `tools/vanguard` enforces strict `SysML` v2 hygiene, checks kernel ABI invariants, applies default solver limits, rejects vacuous harnesses, and verifies `verification/toolchain.lock`.
   - Modular handlers in `kernel/`, `userspace/`, and `libc/` keep proof runtimes bounded.
3. **Runtime conformance evidence (`tests/`, `tools/`):**
   - `tests/host/` runs `GTest` suites, `ASan`/`UBSan` checks, 2 `libFuzzer` targets, and `gcov` coverage (`>= 90%` lines, `>= 95%` functions, `>= 70%` branches).
   - `tests/qemu/` boots the full image in single-core and multi-core (`-smp 4`) QEMU with OVMF.
   - `tools/verify_posix_compliance.py` and `tools/verify_posix_conformance.py` measure `POSIX.1-2024` conformance.
   - `test_matrix_check` runs the 11-discipline full-spectrum testing matrix with zero waivers across unit, smoke, integration, system, coverage, fuzz, performance, security, resilience, usability, and accessibility gates.
   - `tests/bench/core_os_bench.c` and `tools/bench_core_os.py` capture repeatable `-smp 1` and `-smp 4` Core OS performance baselines in QEMU.

## Trusted Computing Base (TCB)

Only the minimum low-level boundary sits outside automated C++ proofs. We document each assumption as an `assume constraint` block in `models/sysml/verification/assumptions.sysml` and `verification/tcb_assumptions.md`:

- Low-level `x86_64` assembly in `kernel/arch/x86_64/*.S` (including `ApTrampoline.S`)
- UEFI firmware boot handoff in `boot/uefi/`
- Hardware MMU, `x86-TSO` memory semantics, `LAPIC`, `IOAPIC`, PCI, and MMIO register behavior

## Related Documents

- Agent and Contributor Rules: [AGENTS.md](AGENTS.md)
- Project Overview: [README.md](README.md)
- Acronym Allowlist: [docs/acronym-allowlist.json](docs/acronym-allowlist.json)
- Core OS Security Audit: [docs/reports/core-os-security-audit.md](docs/reports/core-os-security-audit.md)
- Core OS Hardening and Verification Report: [docs/reports/core-os-hardening-and-verification-report.md](docs/reports/core-os-hardening-and-verification-report.md)
- Core OS Performance Baseline: [docs/reports/core-os-performance-baseline.md](docs/reports/core-os-performance-baseline.md)
