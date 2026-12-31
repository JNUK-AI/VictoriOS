# Trusted Computing Base (TCB) Assumptions — `i210`

This document records hardware and syscall boundary files for `userspace/drivers/net/intel/i210/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/net/intel/i210/include/net/intel/i210/I210Ring3Adapter.hpp` | Ring-3 adapter forwarding `MMIO` and `DMA` frame mapping to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Dual Intel `I210` controllers (`8086:1533`, `05:00.0` `BAR0 = 0xfbd00000` `IRQ 18` and `06:00.0` `BAR0 = 0xfbc00000` `IRQ 19`) follow root `VICTORIOS-TCB-004`.
- Intel `VT-d` confines controller `DMA` to the mapped `68 kB` ring and packet buffer pool when `DMAR` is present.
- Pure validation, reset bounding, ring wraparound, and error zeroing remain outside this TCB boundary.
