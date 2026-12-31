# Trusted Computing Base (TCB) Assumptions — `ehci`

This document records hardware and syscall boundary files for `userspace/drivers/usb/generic/ehci/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/usb/generic/ehci/include/usb/generic/ehci/EhciRing3Adapter.hpp` | Ring-3 adapter forwarding `MMIO` and `DMA` frame mapping to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Dual Intel C610/X99 `EHCI` (`8086:8d2d` `00:1a.0` `BAR0 = 0xfbf17000` `IRQ 18` and `8086:8d26` `00:1d.0` `BAR0 = 0xfbf16000` `IRQ 21`) follow root `VICTORIOS-TCB-004`.
- Intel `VT-d` confines controller `DMA` to the mapped `8 kB` schedule pool when `DMAR` is present.
- Pure `BAR0` decoding, `EECP` extraction, `PORTSC` sanitisation, and bounded polling remain outside this TCB boundary.
