# Trusted Computing Base (TCB) Assumptions — `hda`

This document records hardware and syscall boundary files for `userspace/drivers/audio/generic/hda/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaRing3Adapter.hpp` | Ring-3 adapter forwarding `MMIO` and `DMA` frame mapping to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Intel C610/X99 `HDA` (`8086:8d20`, `00:1b.0`, `BAR0 = 0xfbf10000`, `IRQ 45`) and `AMD` Ellesmere `HDMI` audio (`1002:aaf0`, `01:00.1`, `BAR0 = 0xfbe60000`, `IRQ 47`) follow root `VICTORIOS-TCB-004`.
- Intel `VT-d` confines controller `DMA` to the mapped `8 kB` `CORB`/`RIRB` pool when `DMAR` is present.
- Pure verb encoding, stream format encoding, and `DMA` bounds checks remain outside this TCB boundary.
