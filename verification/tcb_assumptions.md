# Trusted Computing Base (TCB) Assumptions

This document records the explicit Trusted Computing Base (`TCB`) boundary for **VictoriOS**. Each section maps to a requirement in [assumptions.sysml](../models/sysml/verification/assumptions.sysml).

## Audited Boundaries

### `VICTORIOS-TCB-001` — Kernel Assembly and Linker Script

| File | Assumption ID | Scope |
| :--- | :--- | :--- |
| `kernel/arch/x86_64/Start.S` | `startEntryCorrectness` | Higher-half kernel entry, initial stack setup, and BSS clearing. |
| `kernel/arch/x86_64/ApTrampoline.S` | `apTrampolineRealToLongMode` | Real-mode to long-mode Application Processor (`AP`) trampoline at physical `0x8000` with mailbox at `0x8F00`. |
| `kernel/arch/x86_64/ContextSwitch.S` | `contextSwitchPreservesCalleeRegs` | Saves and restores callee-saved registers and switches kernel stacks. |
| `kernel/arch/x86_64/Interrupts.S` | `interruptStubsSaveFullFrame` | Runs conditional Ring-3 `swapgs`, `cld`, and `SMAP` `clac`, saves full frame, and restores via `iretq`. |
| `kernel/arch/x86_64/Syscall.S` | `syscallEntrySwapgsAndStackSwitch` | Runs `swapgs`, switches stack, falls back to `iretq` for non-canonical returns, and performs word-wise `rep movsq` plus tail `rep movsb` inside `[userCopyFaultBegin, userCopyFaultEnd)` with `clac` cleanup. |
| `kernel/arch/x86_64/UserEntry.S` | `userEntryDropsToRing3` | Clears segment selectors, writes `IA32_FS_BASE`, sanitizes registers, and enters Ring 3. |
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
| `userspace/user.ld` | `userLinkerScriptLayout` | Places static `ET_EXEC` compliance segments in three page-disjoint `PT_LOAD` mappings; servers, `xcu.elf`, and `ld-victorios.so` use static position-independent executable (PIE) linking with `-z separate-code -z relro -z now` and kernel-sealed `PT_GNU_RELRO`. |

### `VICTORIOS-TCB-003` — UEFI Bootloader

| File | Assumption ID | Scope |
| :--- | :--- | :--- |
| `boot/uefi/EfiMain.cpp` | `uefiMemoryMapCaptureIntegrity` | Captures firmware memory map and exits UEFI boot services. |
| `boot/uefi/EfiMain.cpp` | `uefiElfLoadAndHandoff` | Loads `kernel.elf`, allocates page tables below `4 GiB`, maps full RAM in `HHDM` with read-only kernel code, gathers entropy, and enters Ring 0. |
| `boot/uefi/UefiTypes.hpp` | `uefiTypesMatchSpecAbi` | Matches UEFI 2.10 structure layouts and calling conventions. |

### `VICTORIOS-TCB-004` — Hardware Semantics

| Hardware Domain | Assumption ID | Scope |
| :--- | :--- | :--- |
| `x86_64` CPU and MMU | `x86MmuAndPrivilegeRings` | Enforces Ring-0/Ring-3 isolation, `NX`, `SMEP`, `SMAP`, `CR0.WP`, `CR0.TS`/`#NM`, `CR4.UMIP`, `CR4.PCIDE`/`PCID`, read-only `vDSO` clock page mapping (`kFlagUser | kFlagNoExecute`, no `kFlagWritable`), and `RDSEED`/`RDRAND`. |
| Memory model | `x86TsoMemoryOrdering` | Implements Total Store Order (`TSO`) visibility and fence behavior. |
| Interrupt controllers | `lapicIpiAndIoApicDelivery` | Delivers `LAPIC` timers, `IPI` vectors, and `IOAPIC` interrupts. |
| Storage and network | `pciAhciE1000DmaSemantics` | Honors PCI BAR decoding and `DMA` bounds for `AHCI` and `e1000`. |
| Ring-3 bus-master `DMA` | `iommuVtdDmaEnforcement` | Assumes Intel VT-d hardware enforces per-device `DMA` isolation when `ACPI` `DMAR` is present; hosts without `DMAR` leave `DMA` unconfined. |
| Legacy peripherals | `rtcAndCom1PortIoSemantics` | Honors `CMOS` `RTC` and `COM1` `UART` `IO` port semantics. |

## Maintenance Rules

1. Add every new unverified assembly stub or hardware assumption to [assumptions.sysml](../models/sysml/verification/assumptions.sysml) and this document.
2. Keep hardware access separate from verifiable pure state-transition logic.
3. Review this document whenever assembly, boot, or hardware boundaries change.
