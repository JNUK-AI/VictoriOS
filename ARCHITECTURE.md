# System Architecture

**VictoriOS** is a baseline reference microkernel OS with Symmetric Multiprocessing (`SMP`), a custom UEFI loader, isolated Ring-3 servers, and an in-tree C++23 `libc`. `SysML` v2 models drive formal verification and base `POSIX.1-2024` compliance. See [AGENTS.md](AGENTS.md) for engineering rules.

## System and Verification Layering

```mermaid
flowchart TB
    subgraph Models["SysML v2 and Formal Verification"]
        SysML["models/sysml/ (.sysml)"]
        Syside["Syside Validator + tools/sysml_verify.py"]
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

- **UEFI Bootloader (`boot/uefi/`):** Custom PE/COFF loader (`BOOTX64.EFI`) captures the firmware memory map and hands control to `kernel.elf`.
- **Freestanding Core Headers (`include/victorios/`):** Host-compilable C++23 modules cover `types`, `abi`, `arch`, `boot`, `elf`, `fs`, `hal`, `ipc`, `libc`, `mm`, `net`, `sched`, `sys`, and `xcu`.
- **Microkernel Runtime (`kernel/`):** `KernelMain.cpp` manages `CR0.WP`, `SMEP`, `SMAP`, `W^X`, `copyFromUser`/`copyToUser`, `KernelHeap`, `GDT`, `TSS`, `IDT`, `LAPIC`, `IOAPIC`, `RTC` seeding, Futex waits, signals, and `PortIo`. SMP support adds `AcpiMadt` CPU discovery, `INIT`/`SIPI` AP bring-up via `ApTrampoline.S`, and per-CPU `PerCpuData` via `GS`. It also adds `IST` stacks, guard pages, eager `FXSAVE`/`XSAVE`, typed `IrqSpinLock`/`SpinLock`, `IPI` `TLB` shootdowns, and a load-balanced scheduler. Assembly files in `kernel/arch/x86_64/` handle entry, AP startup, context switching, interrupts, and `syscall`/`sysret`.
- **Ring-3 Servers (`userspace/`):** Isolated servers run in Ring 3: `init.elf`, `drv.elf`, `blk.elf`, `vfs.elf`, `net.elf`, and `posix.elf`. They communicate via capability-checked synchronous IPC endpoints. `init.elf` supervises non-critical servers (`net.elf`, `drv.elf`) and restarts them on fault.
- **External Userspace Components (`userspace/drivers/`, `userspace/libs/`, `userspace/programs/`):** Drivers, libraries, and programs outside the core OS live in component folders under `userspace/`. Each component holds its own `models/sysml/` model and `verification/` proofs and follows the same formal verification process as the base OS.
- **In-Tree C Library (`libc/`):** Provides freestanding `POSIX.1-2024` C headers, `libc.a`, `libm.a`, and runtime dynamic linking.
- **Ports and Sovereign Userland (`ports/`):** Holds the sovereign multi-call `POSIX.1-2024` `XCU` utilities (`ports/xcu/`). Userland smoke programs live in `tests/userland/`.

## Three-Layer Verification Architecture

Every `SysML` v2 `requirement` cites its authoritative specification and clause via `@NormativeRef`. `tools/sysml_verify.py` traces each clause across core `models/sysml/` and component-local `userspace/**/models/sysml/` folders through formal proofs and runtime tests:

1. **Model-level verification (`verification/tla/`, `verification/smt/`):**
   - `TLA+` and `TLC` check concurrency, IPC rendezvous, lock order, `TLB` shootdown, futex liveness, and deadlock freedom under `x86-TSO`.
   - `Z3` SMT checks capability non-escalation, memory-map disjointness, and POSIX invariants.
2. **Code-level verification (`verification/bmc/`, `verification/smt/`):**
   - `ESBMC` and `CBMC` verify C++23 memory safety (no OOB, UAF, null dereference, or UB) and `SysML` v2 contracts.
   - `Z3` proves bitvector and algebraic properties for page tables, allocators, math, and ELF relocation.
   - `tools/sysml_verify.py` cross-checks ABI constants against `models/sysml/`, rejects vacuous harnesses, and verifies `verification/toolchain.lock`.
   - Modular handlers in `kernel/`, `userspace/`, and `libc/` keep proof runtimes bounded.
3. **Runtime conformance evidence (`tests/`, `tools/`):**
   - `tests/host/` runs `GTest` unit tests, `ASan`/`UBSan`/`TSan` checks, `libFuzzer` parser fuzzing, and `gcov` coverage (`>= 90%` lines, `>= 95%` functions).
   - `tests/qemu/` boots the full image in single-core and multi-core (`-smp 4`) QEMU with OVMF.
   - `tools/verify_posix_compliance.py` and `tools/verify_posix_conformance.py` measure `POSIX.1-2024` conformance.

## Trusted Computing Base (TCB)

Only the minimum low-level boundary sits outside automated C++ proofs. We document each assumption as an `assume constraint` block in `models/sysml/verification/assumptions.sysml` and `verification/tcb_assumptions.md`:

- Low-level `x86_64` assembly in `kernel/arch/x86_64/*.S` (including `ApTrampoline.S`)
- UEFI firmware boot handoff in `boot/uefi/`
- Hardware MMU, `x86-TSO` memory semantics, `LAPIC`, `IOAPIC`, PCI, and MMIO register behavior

## Related Documents

- Agent and Contributor Rules: [AGENTS.md](AGENTS.md)
- Project Overview: [README.md](README.md)
- Acronym Allowlist: [docs/acronym-allowlist.json](docs/acronym-allowlist.json)
