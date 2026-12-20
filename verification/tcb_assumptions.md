# Trusted Computing Base (TCB) Assumptions

This document records the explicit Trusted Computing Base (`TCB`) boundary for **VictoriOS**. Each section maps to a requirement in [assumptions.sysml](../models/sysml/verification/assumptions.sysml).

## Audited Boundaries

### `VICTORIOS-TCB-001` — Kernel Assembly and Linker Script

| File | Assumption ID | Scope |
| :--- | :--- | :--- |
| `kernel/arch/x86_64/Start.S` | `startEntryCorrectness` | Higher-half kernel entry, initial stack setup, and BSS clearing. |
| `kernel/arch/x86_64/ApTrampoline.S` | `apTrampolineRealToLongMode` | Real-mode to long-mode Application Processor (`AP`) trampoline at physical `0x8000` with mailbox at `0x8F00`. |
| `kernel/arch/x86_64/ContextSwitch.S` | `contextSwitchPreservesCalleeRegs` | Saves and restores callee-saved registers and switches kernel stacks. |
| `kernel/arch/x86_64/Interrupts.S` | `interruptStubsSaveFullFrame` | Saves full interrupt frame, aligns stack, and restores via `iretq`. |
| `kernel/arch/x86_64/Syscall.S` | `syscallEntrySwapgsAndStackSwitch` | Runs `swapgs`, switches to per-CPU kernel stack, and returns via `sysretq`. |
| `kernel/arch/x86_64/UserEntry.S` | `userEntryDropsToRing3` | Enters Ring-3 user code with sanitized registers and user stack. |
| `kernel/arch/x86_64/UserSmokeTest.S` | `userSmokeTestIsolation` | Static Ring-3 smoke test stub for kernel bring-up checks. |
| `kernel/arch/x86_64/linker.ld` | `kernelLinkerScriptLayout` | Places kernel text, read-only data, data, and BSS at higher-half addresses. |

### `VICTORIOS-TCB-002` — Userspace Assembly and Linker Script

| File | Assumption ID | Scope |
| :--- | :--- | :--- |
| `libc/arch/x86_64/crt0.S` | `crtStartupAndFinisCorrectness` | Static program entry shim forwarding `argc`, `argv`, and `envp`. |
| `libc/arch/x86_64/crt0_pic.S` | `crtStartupAndFinisCorrectness` | Position-independent entry shim for dynamic binaries. |
| `libc/arch/x86_64/crti.S` | `crtStartupAndFinisCorrectness` | Init and fini section prologue hooks. |
| `libc/arch/x86_64/crtn.S` | `crtStartupAndFinisCorrectness` | Init and fini section epilogue hooks. |
| `libc/arch/x86_64/loader_entry.S` | `loaderEntryHandoff` | Transfers control from the kernel to the runtime linker. |
| `libc/arch/x86_64/setjmp.S` | `setjmpLongjmpCalleeState` | Saves and restores non-local jump register state. |
| `libc/arch/x86_64/sigrestorer.S` | `sigrestorerInvokesSigReturn` | Signal trampoline invoking `SigReturn` after handler return. |
| `libc/arch/x86_64/thread_entry.S` | `threadEntryStackAlignment` | Aligns new `pthread` stacks and invokes start routine. |
| `userspace/user.ld` | `userLinkerScriptLayout` | Places Ring-3 server segments with page-aligned permissions. |

### `VICTORIOS-TCB-003` — UEFI Bootloader

| File | Assumption ID | Scope |
| :--- | :--- | :--- |
| `boot/uefi/EfiMain.cpp` | `uefiMemoryMapCaptureIntegrity` | Captures firmware memory map and exits UEFI boot services. |
| `boot/uefi/EfiMain.cpp` | `uefiElfLoadAndHandoff` | Loads `kernel.elf` and transfers control with valid `BootInfo`. |
| `boot/uefi/UefiTypes.hpp` | `uefiTypesMatchSpecAbi` | Matches UEFI 2.10 structure layouts and calling conventions. |

### `VICTORIOS-TCB-004` — Hardware Semantics

| Hardware Domain | Assumption ID | Scope |
| :--- | :--- | :--- |
| `x86_64` CPU and MMU | `x86MmuAndPrivilegeRings` | Enforces Ring-0/Ring-3 isolation, `NX`, `SMEP`, `SMAP`, and `CR0.WP`. |
| Memory model | `x86TsoMemoryOrdering` | Implements Total Store Order (`TSO`) visibility and fence behavior. |
| Interrupt controllers | `lapicIpiAndIoApicDelivery` | Delivers `LAPIC` timers, `IPI` vectors, and `IOAPIC` interrupts. |
| Storage and network | `pciAhciE1000DmaSemantics` | Honors PCI BAR decoding and `DMA` bounds for `AHCI` and `e1000`. |
| Legacy peripherals | `rtcAndCom1PortIoSemantics` | Honors `CMOS` `RTC` and `COM1` `UART` `IO` port semantics. |

## Maintenance Rules

1. Add every new unverified assembly stub or hardware assumption to [assumptions.sysml](../models/sysml/verification/assumptions.sysml) and this document.
2. Keep hardware access separate from verifiable pure state-transition logic.
3. Review this document whenever assembly, boot, or hardware boundaries change.
