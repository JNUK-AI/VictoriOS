# QEMU platform drivers integration

## Executive Summary

This change wires the `i801_smbus`, `xhci`, `ehci`, and `hda` drivers into the microkernel and Ring-3 `drv.elf`. The kernel probes each `PCI` device in `kernel/KernelPlatformDevices.cpp`, attaches dedicated Intel `VT-d` domains, and mints attenuated capabilities. Ring-3 `userspace/drv/DriverPlatformDevices.cpp` initialises all four hardware drivers and validates live transfers under `QEMU` `Q35`. The change also fixes `EHCI` frame-timer polling and `HDA` native-width `MMIO` accesses exposed during live emulation.

## Architecture and behaviour

Ring-0 probing isolates each `DMA`-capable controller behind its own Intel `VT-d` domain before exposing frames to userspace. Read-only platform metadata flows through the 16-byte `PlatformDeviceInfo` record in `include/victorios/ipc/ServiceProtocol.hpp` on capability slot `17`.

```mermaid
flowchart LR
    K["KernelPlatformDevices.cpp (Ring-0)"] --> V1["VT-d Domain 3 (xHCI)"]
    K --> V2["VT-d Domain 4 (EHCI)"]
    K --> V3["VT-d Domain 5 (HDA)"]
    K --> IO["IoPort Slot 9 (I801)"]
    V1 --> C["drv.elf CNode Slots 10..17"]
    V2 --> C
    V3 --> C
    IO --> C
    C --> D["DriverPlatformDevices.cpp (Ring-3)"]
```

During live `QEMU` testing, two hardware-level issues surfaced and received targeted fixes:

- `EhciDriver::submitAsyncQtd()` spun tight `RAM` reads faster than the `1 ms` `QEMU` frame timer. Adding a guarded `pause` instruction and raising `PollLimit` to `20000000U` fixes completion polling.
- `ich9-intel-hda` dispatches `MMIO` by exact register offset and width rather than 32-bit aligned reads. `HdaDriver` now prefers native 8-bit and 16-bit `MMIO` operations when provided via `Ring3HdaMmio`.

## Mathematical analysis

Let $P(d)$, $V(d)$, and $C(d)$ denote Boolean predicates for successful `PCI` probing, `VT-d` domain attachment, and capability insertion for device $d$. A `DMA`-capable device reaches Ring-3 only when all three hold:

$$
I(d) = P(d) \land V(d) \land C(d)
$$

The contiguous `DMA` pool footprint across `xHCI` (`18` pages), `EHCI` (`3` pages), and `HDA` (`4` pages) plus one `RO` metadata page equals:

$$
S_{\text{DMA}} = (18 + 3 + 4) \times 4\text{ kB} = 100\text{ kB}
$$

With the `4 kB` metadata page, total allocation is:

$$
S_{\text{total}} = S_{\text{DMA}} + 4\text{ kB} = 104\text{ kB}
$$

## Quantitative findings

All four newly wired drivers pass live `QEMU` `Q35` checks alongside `c610_ahci` and `i210`, bringing `QEMU`-verified server-wired drivers to `6` of `10`.

```mermaid
xychart-beta
    title "Contiguous DMA and metadata allocation (kB)"
    x-axis ["xHCI", "HDA", "EHCI", "Info page"]
    y-axis "Size (kB)" 0 --> 80
    bar [72, 16, 12, 4]
```

## Verification and limits

All `35` `CTest` suites passed across `13` quality gates. `qemu_platform_drivers_test` passed in `5.29 s` with `[VICTORIOS] Drv i801_smbus: OK`, `Drv xhci: OK`, `Drv ehci: OK`, `Drv hda: OK`, and clean `e2fsck`/`debugfs` checks. `sysml_verify` passed in `1026.28 s` across `1,361` requirements, `41` `SysML` files, `20` component model directories, and zero orphans. The `HdaTest` suite now tests both native 8/16-bit and aligned 32-bit `MMIO` paths. Bare-metal validation on physical target hardware remains outside this `QEMU`-based integration step.
