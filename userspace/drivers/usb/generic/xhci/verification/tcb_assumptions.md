# Trusted Computing Base (TCB) Assumptions — `xhci`

This document records hardware and syscall boundary files for `userspace/drivers/usb/generic/xhci/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/usb/generic/xhci/include/usb/generic/xhci/XhciRing3Adapter.hpp` | Ring-3 adapter forwarding `MMIO` and `DMA` frame mapping to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Intel C610/X99 `XHCI` (`8086:8d31`, `00:14.0`, `BAR0 = 0xfbf00000`, `64 kB`, `IRQ 42`) and `QEMU` `qemu-xhci` follow root `VICTORIOS-TCB-004`.
- Intel `VT-d` confines controller `DMA` to the mapped `4 kB` ring pool when `DMAR` is present.
- Pure `BAR0` decoding, `PORTSC` sanitisation, ring cycle toggling, and bounded reset polling remain outside this TCB boundary.
