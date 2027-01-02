# Trusted Computing Base (TCB) Assumptions

This document records the explicit Trusted Computing Base (`TCB`) boundary for **VictoriOS**. Each section maps to a requirement in [assumptions.sysml](../models/sysml/verification/assumptions.sysml).

## Audited Boundaries

### `VICTORIOS-TCB-001` — Kernel Assembly and Linker Script

| File | Assumption ID | Scope |
| :--- | :--- | :--- |
| `kernel/arch/x86_64/Start.S` | `startEntryCorrectness` | Higher-half kernel entry, initial stack setup, and BSS clearing. |
| `kernel/arch/x86_64/ApTrampoline.S` | `apTrampolineRealToLongMode` | Real-mode to long-mode Application Processor (`AP`) trampoline at physical `0x8000` with mailbox at `0x8F00`. |
| `kernel/arch/x86_64/ContextSwitch.S` | `contextSwitchPreservesCalleeRegs` | Saves and restores callee-saved registers and switches kernel stacks. |
| `kernel/arch/x86_64/Interrupts.S` | `interruptStubsSaveFullFrame` | Runs conditional Ring-3 `swapgs`, `cld`, and `SMAP` `clac`, saves full frame, clears buffers with `VERW` when `MD_CLEAR` is present, and restores via `iretq`. |
| `kernel/arch/x86_64/Syscall.S` | `syscallEntrySwapgsAndStackSwitch` | Runs `swapgs`, switches stack, falls back to `iretq` for non-canonical returns, clears buffers with `VERW` when `MD_CLEAR` is present, and performs word-wise `rep movsq` plus tail `rep movsb` inside `[userCopyFaultBegin, userCopyFaultEnd)` with `clac` cleanup. |
| `kernel/arch/x86_64/UserEntry.S` | `userEntryDropsToRing3` | Clears segment selectors, writes `IA32_FS_BASE`, sanitizes registers, and enters Ring 3. |
| `kernel/arch/x86_64/UserSmokeTest.S` | `userSmokeTestIsolation` | Static Ring-3 smoke test stub for kernel bring-up checks. |
| `kernel/arch/x86_64/linker.ld` | `kernelLinkerScriptLayout` | Places kernel text, read-only data, data, and BSS at higher-half addresses. |
| `kernel/MemoryOps.cpp` | `kernelMemoryOpsInlineAsm` | Wraps `rep movsq`/`rep stosq` inline assembly while pure logic is verified in `MemoryPrimitives.hpp`. |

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
| `userspace/lib/MemoryOps.cpp` | `userMemoryOpsInlineAsm` | Wraps `rep movsq`/`rep stosq` inline assembly for Ring-3 freestanding binaries. |

### `VICTORIOS-TCB-003` — UEFI Bootloader

| File | Assumption ID | Scope |
| :--- | :--- | :--- |
| `boot/uefi/EfiMain.cpp` | `uefiMemoryMapCaptureIntegrity` | Captures firmware memory map and exits UEFI boot services. |
| `boot/uefi/EfiMain.cpp` | `uefiElfLoadAndHandoff` | Loads `kernel.elf`, allocates page tables below `4 GiB`, maps full RAM in `HHDM` with read-only kernel code, gathers entropy, and enters Ring 0. |
| `boot/uefi/UefiTypes.hpp` | `uefiTypesMatchSpecAbi` | Matches UEFI 2.10 structure layouts and calling conventions. |
| `boot/uefi/EfiPaging.cpp` | `uefiPagingAndEntropySetup` | Builds page tables, maps RAM in `HHDM`, gathers entropy, and populates boot metadata. |
| `boot/uefi/EfiMain.cpp` | `uefiGopFramebufferDiscovery` | Queries `UEFI` `GOP` modes, selects `1024x768` linear 32-bit mode when present, and falls back to serial-only headless boot. |
| `boot/uefi/EfiVerifiedBoot.cpp` | `uefiVerifiedBootAndBusMasterClear` | Clears `PCI` bus-master bits, verifies dual boot signatures when present, and records `TPM 2.0` measurements via `TCG2`. |
| `boot/uefi/EfiIronDukeBoot.cpp` | `uefiIronDukeReadOnlyBoot` | Reads `GPT` partitions via read-only `EFI_BLOCK_IO_PROTOCOL`, Merkle-verifies Boot Environments fail-closed, and encodes `4096 B` `ironduke.boot`. |

### `VICTORIOS-TCB-004` — Hardware Semantics

| Hardware Domain | Assumption ID | Scope |
| :--- | :--- | :--- |
| `x86_64` CPU and MMU | `x86MmuAndPrivilegeRings` | Enforces Ring-0/Ring-3 isolation, `NX`, `SMEP`, `SMAP`, `CR0.WP`, `CR0.TS`/`#NM`, `CR4.UMIP`, `CR4.PCIDE`/`PCID`, read-only `vDSO` clock page mapping (`kFlagUser | kFlagNoExecute`, no `kFlagWritable`), and `RDSEED`/`RDRAND`. |
| Memory model | `x86TsoMemoryOrdering` | Implements Total Store Order (`TSO`) visibility and fence behavior. |
| Interrupt controllers | `lapicIpiAndIoApicDelivery` | Delivers `LAPIC` timers, `IPI` vectors, and `IOAPIC` interrupts. |
| Storage and network | `pciAhciE1000DmaSemantics` | Honors PCI BAR decoding and `DMA` bounds for `AHCI` and `e1000`. |
| Ring-3 bus-master `DMA` | `iommuVtdDmaEnforcement` | Assumes Intel VT-d hardware enforces per-device `DMA` isolation when `ACPI` `DMAR` is present; hosts without `DMAR` leave `DMA` unconfined. |
| Legacy peripherals | `rtcAndCom1PortIoSemantics` | Honors `CMOS` `RTC` and `COM1` `UART` `IO` port semantics. |
| Display and keyboard | `ps2AndFramebufferMmioSemantics` | Honors linear 32-bit `GOP` framebuffer `MMIO` writes and `i8042` `PS/2` keyboard and auxiliary mouse ports `0x60` and `0x64`. |
| PCIe ECAM and MSI/MSI-X | `pcieEcamAndMsiDeliverySemantics` | Honors `MCFG` enhanced configuration space windows and `MSI`/`MSI-X` write-cycle delivery to Local `APIC` addresses. |
| CPU `MCA` and uncore `RAS` | `mcaAndRasRegisterSemantics` | Honors x86_64 `IA32_MC*` `MSR` semantics and Xeon E5 v4 config-space `IIO`/`IMC`/`PCU` error registers. |
| Port `IO` isolation | `include/victorios/hal/PortIo.hpp` | Isolates raw `x86` `in`/`out` port instructions behind typed wrappers. |
| Hardware `AES`-`NI` and `PCLMULQDQ` | `include/victorios/arch/AesNiHw.hpp` | Isolates `CPUID` feature detection and inline `aesenc`/`aesenclast` hardware `AES`-256 block encryption behind verified bit-sliced software fallback. |
| `TPM 2.0` `PCR` banks | `tpm2PcrHardwareSemantics` | Assumes firmware `TCG2` extends `PCR` banks faithfully and unseals sealed volume keys only under matching measurements. |
| `CET`, `SPEC_CTRL`, `MD_CLEAR`, and `PKU` | `cetSpecCtrlPkruHardwareSemantics` | Assumes `CR4.CET`, `IA32_SPEC_CTRL`, `VERW` buffer clearing, and `PKRU` obey Intel `SDM` semantics when `CPUID` advertises support. |

### `VICTORIOS-TCB-005` — Integration Orchestration and OS Wrapper Boundary

| File | Scope |
| :--- | :--- |
| `kernel/KernelInternal.hpp` | Shared Ring-0 kernel state, lock-hierarchy declarations, and per-CPU helpers. |
| `kernel/KernelDeclarations.hpp` | Cross-unit Ring-0 syscall, scheduler, memory, and interrupt declarations. |
| `kernel/KernelBootServers.cpp` | Initial Ring-3 server bring-up and root endpoint capability provisioning. |
| `kernel/KernelPlatformDevices.cpp` | Ring-0 `PCI` probing, Intel VT-d isolation, and capability minting for optional platform devices. |
| `kernel/KernelThreadLifecycle.cpp` | Thread entry trampolines, signal-table allocation, and group exit teardown. |
| `kernel/KernelFork.cpp` | Process fork cloning, capability duplication, and thread spawn helpers. |
| `kernel/KernelFutex.cpp` | Capability revocation and physical-address futex wait and wake orchestration. |
| `kernel/KernelSharedMm.cpp` | Frame reclamation, shared-memory capabilities, and address-space teardown. |
| `kernel/KernelDeviceSyscall.cpp` | Console, port-I/O, wall-clock, interrupt, entropy, and policy syscalls. |
| `kernel/KernelTimerSignal.cpp` | Interval timer updates, `sigtimedwait`, `sigqueue`, and `sigsuspend` handlers. |
| `userspace/vfs/VfsIpcHandlers.cpp` | Ring-3 `VFS` query, namespace, metadata, pipe, and `ext2` flush handlers. |
| `userspace/vfs/VfsDevFbInput.cpp` | Ring-3 `VFS` forwarding handlers for `/dev/fb0` and `/dev/input0` driver operations. |
| `userspace/vfs/VfsMountProvider.cpp` | Ring-3 `VFS` external mount-prefix registration, handle routing, and disconnect cleanup handlers. |
| `userspace/vfs/VfsIronDukeMount.cpp` | Ring-3 `VFS` Iron Duke mount delegation, rootfs handoff, `/dev/ironduke` forwarding, and disconnect cleanup. |
| `userspace/ironduke/IronDukeBlkTransport.hpp` | Declarations for the Iron Duke `blk.elf` `IPC` sector adapter with bounded retry. |
| `userspace/ironduke/IronDukeBlkTransport.cpp` | Ring-3 Iron Duke `blk.elf` `IPC` eight-sector adapter with explicit `AHCI` port routing. |
| `userspace/ironduke/IronDukeDispatch.hpp` | Declarations for the Iron Duke Ring-3 `IPC` frame dispatcher and static runtime container. |
| `userspace/ironduke/IronDukeDispatch.cpp` | Ring-3 Iron Duke `SharedIpcFrame` authentication, opcode dispatch, and read-only `4 MB` tensor window export. |
| `userspace/ironduke/IronDukeMain.cpp` | Ring-3 Iron Duke server entrypoint, `SMP` worker spawning, and `sysIpcReplyRecvFast` loop. |
| `userspace/posix/PosixPollLockOps.cpp` | Ring-3 `POSIX` descriptor close, duplication, `fcntl` lock, and seek handlers. |
| `userspace/posix/PosixPollBatchOps.cpp` | Ring-3 `POSIX` batched descriptor poll and shared futex wake-epoch handlers. |
| `userspace/posix/PosixScmOps.cpp` | Ring-3 `POSIX` `AF_UNIX` `SCM_RIGHTS` ancillary descriptor passing and teardown handlers. |
| `userspace/posix/PosixDevFbInput.cpp` | Ring-3 `POSIX` `/dev/fb0` and `/dev/input0` access control, `ioctl`, capability `mmap`, and crash-safe release handlers. |
| `userspace/posix/PosixMountOps.cpp` | Ring-3 `POSIX` pollable mount-provider descriptors, `64 kB` shared transfer windows, client wake-ups, and exit unmount handlers. |
| `userspace/posix/PosixPathStatOps.cpp` | Ring-3 `POSIX` pathname stat, truncate, permission, and `chroot` handlers. |
| `userspace/posix/PosixWaitSignalOps.cpp` | Ring-3 `POSIX` child reaping, process-group, session, and signal handlers. |
| `kernel/KernelMain.cpp` | Boot initialisation, descriptor setup, timer bring-up, and `getentropy` seeding. |
| `kernel/KernelExec.cpp` | `execve` ELF64 and interpreter orchestration across user address spaces. |
| `kernel/KernelSecureExec.cpp` | Hardened `execve`, `PROT_EXEC`, and writable-mount execution enforcement. |
| `kernel/KernelPledge.cpp` | Irrevocable per-thread `pledge` syscall bitmask and capability-ceiling enforcement. |
| `kernel/KernelSecurityAudit.cpp` | Ring-0 `/proc/security` forward-secure `BLAKE3` audit telemetry wrapper. |
| `userspace/vfs/VfsUnveilOps.cpp` | Ring-3 `VFS` `unveil` subtree capability table and handler integration. |
| `userspace/posix/PosixSandboxSpawnOps.cpp` | Spawn-time `pledge`, `unveil`, and socket ceiling locking before user `main`. |
| `libc/src/loader/LdsoVerity.cpp` | Runtime linker Merkle verification and writable-mount `dlopen` rejection. |
| `kernel/KernelIpc.cpp` | Endpoint rendezvous, futex wait/wake, and `L3`/`L4` lock orchestration. |
| `kernel/KernelIrq.cpp` | `APIC`, `IPI`, and device interrupt routing handlers. |
| `kernel/KernelM6.cpp` | Early Ring-3 bring-up and integration self-test orchestration. |
| `kernel/KernelMm.cpp` | Address-space lifecycle, `CoW` page faults, `mmap`/`munmap`, and `TLB` hooks. |
| `boot/uefi/EfiPreScan.cpp` | `UEFI` pre-boot `badram.conf` import, `UnusableMemory` pinning, and `CLFLUSH` `RAM` screening. |
| `kernel/KernelEdac.cpp` | Ring-0 software `EDAC` orchestration, boot `CLFLUSH` screening, fault healing, bounded scrubbing, and live frame migration. |
| `kernel/KernelEdacBootRo.cpp` | Ring-0 bad-RAM import/export, `DRAM` screening, kernel `.text`/`.rodata` `CRC32C` scrubbing, live `CE` fault injection, two-phase idle `ColdSeal` re-sealing, kernel-write unsealing, and `fork()` unsealing (`VICTORIOS-EDAC-003-08`). |
| `kernel/KernelRedundancy.cpp` | Ring-0 `(V, K, S)` redundancy group orchestration, heartbeat monitoring, `EDAC` `UE` cutover bridge, and `/proc/redundancy` syscall. |
| `kernel/KernelReliability.hpp` | Cross-unit declarations for software `EDAC`, redundancy groups, fault injection, and live standby failover. |
| `kernel/KernelBss.hpp` | Static `.bss` buffers, guarded stacks, and `CLFLUSH` policy for the microkernel. |
| `kernel/KernelStandby.cpp` | Live output-gated Hot-Standby `drv.elf` replica management and revoke-before-promote failover. |
| `kernel/KernelBlkStandby.cpp` | Live output-gated Hot-Standby `blk.elf` replica management, respawn, and revoke-before-promote failover. |
| `kernel/KernelVotedIpc.cpp` | Synchronous Lockstep and `TMR` round execution for replicated `net.elf` servers. |
| `kernel/KernelVotedIpcLifecycle.cpp` | Provisioning, quarantine, shutdown, fault injection, and reclamation for replicated `net.elf` servers. |
| `kernel/KernelVotedVfs.cpp` | Synchronous `TMR` round execution and outbound replay for replicated `vfs.elf` servers. |
| `kernel/KernelVotedVfsLifecycle.cpp` | Provisioning, quarantine, shutdown, fault injection, and reclamation for replicated `vfs.elf` servers. |
| `kernel/KernelVotedPosix.cpp` | Synchronous Active-Standby round execution and syscall replay for replicated `posix.elf` servers. |
| `kernel/KernelVotedPosixLifecycle.cpp` | Provisioning, quarantine, shutdown, fault injection, and reclamation for replicated `posix.elf` servers. |
| `kernel/KernelFaultInject.cpp` | Gated live fault-injection runner checking `EDAC` healing, `-smp 4` migration, quarantine, and redundancy cutover under `etc/edac_fault_inject`. |
| `kernel/KernelSched.cpp` | Per-CPU run-queue scheduling, work stealing, and context switching. |
| `kernel/KernelSignal.cpp` | Signal delivery, masking, and trampoline frame restoration. |
| `kernel/KernelSmp.cpp` | Secondary `AP` bring-up and synchronous `TLB` shootdown coordination. |
| `kernel/KernelSyscall.cpp` | System-call dispatch table and frame validation orchestration. |
| `userspace/init/InitMain.cpp` | Ring-3 `init` server IPC loop and capability minting orchestration. |
| `userspace/drv/DriverMain.cpp` | Ring-3 driver server IPC dispatch and console/RTC/ramdisk wrappers. |
| `userspace/drv/DriverInternal.hpp` | Shared driver server context, Ring-3 port-I/O adapters, and framebuffer/input handler declarations. |
| `userspace/drv/DriverFbInput.cpp` | Ring-3 driver server framebuffer capability handoff, mode control, and multiplexed keyboard/mouse input handlers. |
| `userspace/drv/DriverBosunOverlay.cpp` | Plain-text Bosun posture, `EDAC`, redundancy, and security denial console overlay helper. |
| `userspace/drv/DriverPlatformDevices.cpp` | Ring-3 `drv.elf` initialisation for `i801`, `xHCI`, `EHCI`, `HDA`, `GK107GL`, and `Ellesmere` hardware drivers. |
| `userspace/blk/BlkMain.cpp` | Ring-3 block server IPC dispatch and `AHCI` device orchestration. |
| `userspace/vfs/VfsMain.cpp` | Ring-3 virtual filesystem server IPC dispatch loop. |
| `userspace/vfs/VfsIpcBlockDevice.hpp` | Declarations for the `blk.elf` `IPC` sector adapter with failover retry. |
| `userspace/vfs/VfsIpcBlockDevice.cpp` | Ring-3 `blk.elf` `IPC` sector read, write, and flush adapter with `kErrPipe` retry. |
| `userspace/net/NetMain.cpp` | Ring-3 network server IPC dispatch and `e1000` polling loop. |
| `userspace/nicdrv/NicDrvMain.cpp` | Minimal parser-free `e1000` `MMIO` and `VT-d` `DMA` ring driver server. |
| `userspace/net/NetSocketCapOps.cpp` | Ring-3 manifest pinhole binding into stateful `NetFilter`. |
| `userspace/tlsd/TlsKeyBrokerMain.cpp` | Manifest-confined Ring-3 `TLS 1.3` private-key broker daemon (`PKU`-isolated keys). |
| `userspace/sshd/SshdMain.cpp` | Manifest-confined Ring-3 privilege-separated `SSH` daemon with pledged pre-auth child. |
| `userspace/wg/WgMain.cpp` | Manifest-confined Ring-3 `WireGuard` `Noise_IKpsk2` daemon with silent `MAC1` drops. |
| `userspace/posix/PosixMain.cpp` | Ring-3 `POSIX` server IPC entry loop and worker pool dispatch. |
| `userspace/posix/PosixInternal.hpp` | Shared `POSIX` server state and `S1`/`S2`/`S3` lock declarations. |
| `userspace/posix/PosixFdOps.cpp` | `POSIX` server file descriptor IPC dispatch handlers. |
| `userspace/posix/PosixFsOps.cpp` | `POSIX` server filesystem forwarding IPC handlers. |
| `userspace/posix/PosixHelpers.cpp` | `POSIX` server credential and request validation helpers. |
| `userspace/posix/PosixIpcOps.cpp` | `POSIX` server message queue and System V IPC handlers. |
| `userspace/posix/PosixNetOps.cpp` | `POSIX` server socket and loopback IPC handlers. |
| `userspace/posix/PosixPipePtyOps.cpp` | `POSIX` server pipe and pseudoterminal IPC handlers. |
| `userspace/posix/PosixProcFsOps.cpp` | `POSIX` server `procfs` query IPC handlers. |
| `userspace/posix/PosixProcOps.cpp` | `POSIX` server process lifecycle and signal IPC handlers. |
| `userspace/lib/SyscallStubs.hpp` | Inline `syscall` instruction wrappers for Ring-3 system servers. |
| `libc/src/crt/Entry.cpp` | `libc` process startup and `main()` invocation wrapper. |
| `libc/src/crt/Runtime.cpp` | `libc` runtime teardown and `errno` TLS wrapper. |
| `libc/src/ipc/IpcClient.hpp` | `libc` server IPC client declaration wrapper. |
| `libc/src/ipc/IpcClient.cpp` | `libc` server IPC call marshalling wrapper. |
| `libc/src/loader/LoaderCore.hpp` | Dynamic linker orchestration interface declarations. |
| `libc/src/loader/LoaderCore.cpp` | Dynamic linker ELF loading and relocation orchestration. |
| `libc/src/loader/LoaderPhdr.cpp` | Program-header `dl_iterate_phdr` dynamic and static `PIE` traversal wrapper. |
| `libc/src/loader/LoaderAdopt.cpp` | Dynamic linker initial image adoption wrapper. |
| `libc/src/math/Fenv.cpp` | Floating-point environment register access wrappers. |
| `libc/src/math/Math.cpp` | `libm` public entry-point wrappers. |
| `libc/src/stdio/Stdio.cpp` | Buffered `stdio` syscall-backed stream wrappers. |
| `libc/src/stdlib/Malloc.cpp` | `malloc`/`free` arena syscall wrapper. |
| `libc/src/stdlib/Stdlib.cpp` | `stdlib` environment, process, and conversion wrappers. |
| `libc/src/locale/Iconv.cpp` | `iconv` public API wrapper. |
| `libc/src/locale/Locale.cpp` | `locale` global state wrapper. |
| `libc/src/posix/Search.cpp` | `hsearch`/`lsearch`/`tsearch` public wrappers. |
| `libc/src/posix/Syslog.cpp` | `syslog` IPC logging wrapper. |
| `libc/src/posix/Wordexp.cpp` | `wordexp` public wrapper. |
| `libc/src/string/String.cpp` | `string.h` and `strings.h` public C entry wrappers. |
| `libc/src/posix/Fs.cpp` | `POSIX` filesystem syscall and IPC wrappers. |
| `libc/src/posix/Mount.cpp` | `mount_provider` and `umount2` path validation, shared window mapping, and `IPC` wrappers. |
| `libc/src/posix/Mntent.cpp` | `mntent` table parser file-stream wrappers. |
| `libc/src/posix/Process.cpp` | `fork`/`exec`/`wait` IPC wrappers. |
| `libc/src/posix/TtyPty.cpp` | Terminal and `pty` `ioctl`/IPC wrappers. |
| `libc/src/posix/Spawn.cpp` | `posix_spawn` orchestration wrapper. |
| `libc/src/posix/Ftw.cpp` | `ftw`/`nftw` directory-stream traversal wrapper. |
| `libc/src/posix/Misc.cpp` | Miscellaneous `POSIX` IPC wrappers. |
| `libc/src/posix/Mq.cpp` | `POSIX` message queue IPC wrappers. |
| `libc/src/posix/TimeSysv.cpp` | Clocks, timers, and System V IPC wrappers. |
| `libc/src/posix/Utils.cpp` | `POSIX` user, group, and configuration wrappers. |
| `libc/src/thread/Aio.cpp` | Asynchronous I/O thread-backed wrappers. |
| `libc/src/thread/Pthread.cpp` | `pthread` creation, futex, and cancellation wrappers. |
| `libc/src/posix/Signal.cpp` | Signal mask, action, and `sig2str` wrappers. |
| `libc/src/net/Resolver.cpp` | DNS and host database lookup wrappers. |
| `libc/src/net/Socket.cpp` | Socket syscall and network-server IPC wrappers. |
| `ports/xcu/xcu_prog.c` | `awk`, `bc`, `find`, and `printf` CLI frontends. |
| `ports/xcu/gencat.c` | `gencat` CLI frontend. |
| `ports/xcu/getconf.c` | `getconf` CLI frontend. |
| `ports/xcu/gettext.c` | `gettext` CLI frontend. |
| `ports/xcu/xcu_search.c` | `grep`, `sed`, `diff`, and `ed` CLI frontends. |
| `ports/xcu/iconv.c` | `iconv` CLI frontend. |
| `ports/xcu/join.c` | `join` CLI frontend. |
| `ports/xcu/locale.c` | `locale` CLI frontend. |
| `ports/xcu/localedef.c` | `localedef` CLI frontend. |
| `ports/xcu/logger.c` | `logger` CLI frontend. |
| `ports/xcu/lp.c` | `lp` CLI frontend. |
| `ports/xcu/xcu_fs.c` | Filesystem `XCU` utility CLI frontends. |
| `ports/xcu/m4.c` | `m4` CLI frontend. |
| `ports/xcu/ngettext.c` | `ngettext` CLI frontend. |
| `ports/xcu/nroff.c` | `nroff` CLI frontend. |
| `ports/xcu/pathchk.c` | `pathchk` CLI frontend. |
| `ports/xcu/pax.c` | `pax` CLI frontend. |
| `ports/xcu/pr.c` | `pr` CLI frontend. |
| `ports/xcu/xcu_main.c` | `xcu.elf` multi-call dispatcher entrypoint. |
| `ports/xcu/xcu_sh.c` | `sh` execution and job-control frontend. |
| `ports/xcu/xcu_sys.c` | System `XCU` utility CLI frontends. |
| `ports/xcu/xcu_text.c` | Text-processing `XCU` utility CLI frontends. |
| `libc/src/loader/LoaderDlopen.cpp` | Dynamic handle `dlopen`/`dlsym`/`dlclose`/`dlerror` wrappers. |
| `libc/src/locale/LocaleCatalog.cpp` | Locale catalogue `catopen`/`catgets`/`gettext`/`nl_langinfo` wrappers. |
| `libc/src/locale/LocaleWchar.cpp` | Wide-character classification, case conversion, and collation wrappers. |
| `libc/src/stdio/StdioFormatMem.cpp` | Formatted memory stream `stdio` wrappers. |
| `libc/src/math/MathExpLog.cpp` | Exponential, logarithmic, power, and root `libm` entrypoints. |
| `libc/src/math/MathTrig.cpp` | Trigonometric and inverse-trigonometric `libm` entrypoints. |
| `libc/src/math/MathHypSpec.cpp` | Hyperbolic, error-function, and gamma `libm` entrypoints. |
| `libc/src/math/MathFloat.cpp` | Single-precision float `libm` entrypoints. |
| `libc/src/math/MathLongDouble.cpp` | Extended-precision long-double `libm` entrypoints. |
| `libc/src/math/MathComplex.cpp` | Complex `C17` arithmetic and transcendental `libm` entrypoints. |
| `libc/src/net/HostDb.cpp` | Static host, service, and interface database wrappers. |
| `libc/src/net/SocketIo.cpp` | Socket scatter-gather I/O, `SCM_RIGHTS` control payloads, and byte-order conversion wrappers. |
| `libc/src/posix/FsStatPerm.cpp` | File metadata, permission, ownership, and timestamp wrappers. |
| `libc/src/posix/FsDirLink.cpp` | Directory stream, rename, and symbolic-link wrappers. |
| `libc/src/posix/FsPollMmap.cpp` | Descriptor polling, `select`, `mmap`, and `mprotect` wrappers. |
| `libc/src/posix/FsGlobTemp.cpp` | Pathname `glob`, temporary-file, and canonical path wrappers. |
| `libc/src/posix/PollSelect.cpp` | Batched futex-sleeping `poll`, `ppoll`, `select`, and `pselect` wrappers. |
| `libc/src/posix/ProcessIds.cpp` | Process-group, session, credential, and resource-limit wrappers. |
| `libc/src/posix/ProcessSystem.cpp` | Command execution `system`, `popen`, and `PATH`-resolved `exec` wrappers. |
| `libc/src/posix/MqTimedIo.cpp` | Timed and untimed `POSIX` message-queue transfer wrappers. |
| `libc/src/posix/CalendarTime.cpp` | Thread-safe calendar time, `strftime`, and `strptime` wrappers. |
| `libc/src/posix/SysvIpcLibc.cpp` | System V shared-memory, semaphore, and message-queue wrappers. |
| `libc/src/posix/PasswdUtmp.cpp` | Re-entrant `passwd`, `group`, and `utmpx` database wrappers. |
| `libc/src/posix/SignalSetWait.cpp` | Signal-set bitmask, `sigtimedwait`, `sigqueue`, and `sig2str` wrappers. |
| `libc/src/thread/PthreadMutexCond.cpp` | Futex-backed mutex, condition variable, and `pthread_once` wrappers. |
| `libc/src/thread/PthreadRwBarrier.cpp` | Reader-writer lock, barrier, and spinlock wrappers. |
| `libc/src/thread/PosixSemC11Thrd.cpp` | `POSIX` semaphore and `ISO` `C17` thread wrappers. |
| `libc/src/HostedCxxShim.cpp` | Hosted C++23 runtime adapter for `pthread`, `mmap`, `dl_iterate_phdr`, and thread-local destructors. |
| `libc/cxx/CxxRuntime.cpp` | Core C++23 runtime allocation operators, initialisation guards, formatting helpers, and error categories over in-tree `libc`. |
| `libc/cxx/CxxStreams.cpp` | Hosted C++23 C-locale facets, stream base methods, and standard stream objects over `POSIX` descriptors. |
| `libc/cxx/CxxFilesystem.cpp` | Hosted C++23 filesystem path normalisation, directory creation, canonical resolution, and status queries over `POSIX` calls. |
| `userspace/programs/herald/src/HeraldMain.cpp` | Loopback-only `CPU` Herald inference server entry confined by read-only manifest. |
| `userspace/programs/bosun/src/BosunAskClient.cpp` | Grounded prompt assembler and loopback `SSE` streaming client for `bosun ask`. |
| `userspace/programs/bosun/src/BosunMain.cpp` | Manifest-confined `bosun` CLI dispatching `status`, `explain`, `ask`, and `configure`. |
| `ports/xcu/xcu_fs_meta.c` | `chmod`, `chown`, `ln`, `mkdir`, `df`, `du`, and `touch` CLI frontends. |
| `ports/xcu/xcu_sh_builtins.c` | Shell special built-ins, regular built-ins, and `getopts` frontend. |
| `ports/xcu/xcu_sh_jobs.c` | Shell job-control, process-group, and trap frontend. |
| `ports/xcu/xcu_sys_time.c` | `date`, `sleep`, `timeout`, `time`, `uname`, `nohup`, and `xargs` frontends. |
| `ports/xcu/xcu_text_sort.c` | `sort`, `uniq`, `comm`, `fold`, `expand`, `unexpand`, `nl`, and `od` frontends. |

## Three-Tier Assurance Boundary

VictoriOS separates verification claims into three explicit assurance tiers:

1. **Explicitly Trusted Components (`TCB`):** Assembly stubs, linker scripts, `UEFI` firmware handoff, and hardware/MMIO semantics documented below.
2. **Symbolically Verified Shared Production Headers:** Pure freestanding C++23 modules under `include/victorios/` checked with `ESBMC`, `Z3`, and host `GTest` within documented loop and input bounds.
3. **Integration Orchestration Boundary:** Ring-0 kernel orchestration units and Ring-3 server dispatch units verified through lock-hierarchy checks, sanitiser/fuzzer suites, and `SMP` `QEMU` integration tests. End-to-end refinement proofs between orchestration code and abstract `TLA+` models remain an explicit future obligation.

## Maintenance Rules

1. Add every new unverified assembly stub or hardware assumption to [assumptions.sysml](../models/sysml/verification/assumptions.sysml) and this document.
2. Keep hardware access separate from verifiable pure state-transition logic.
3. Review this document whenever assembly, boot, or hardware boundaries change.

## Platform `MCFG` `ECAM` and `LAPIC` `MSI` Assumptions

1. Firmware-supplied `ACPI` `MCFG` segments describe valid uncached `ECAM` `MMIO` windows for bus `00` and optional uncore bus `0xFF`; `drv.elf` maps them read-only via slots `29` and `30`.
2. x86_64 Local `APIC` message address `0xFEE00000` delivers physical-mode `MSI` edge interrupts to the programmed `BSP` vector; kernel handlers never issue `IOAPIC` mask/unmask writes on `MSI`-owned slots.
