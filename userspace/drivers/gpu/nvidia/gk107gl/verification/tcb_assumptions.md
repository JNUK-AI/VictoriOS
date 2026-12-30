# Trusted Computing Base (TCB) Assumptions — `gk107gl`

This document records hardware and syscall boundary files for `userspace/drivers/gpu/nvidia/gk107gl/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/gpu/nvidia/gk107gl/include/gpu/nvidia/gk107gl/Gk107glRing3Adapter.hpp` | Ring-3 adapter forwarding `BAR0`, `BAR1`, and `BAR3` capability slots to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Each `NVIDIA` `GK107GL` `GRID` `K1` function (`10de:0ff2`, subsys `10de:1012`, `05:00.0` through `08:00.0`) exposes `BAR0` (`16 MB`), `BAR1` (`128 MB`), `BAR3` (`32 MB`), and `IRQ 55` on `05:00.0`.
- Intel `VT-d` confines `GPU` `DMA` to explicitly mapped pages when `DMAR` is present (`VICTORIOS-TCB-004`).
- `BIT` `VBIOS` parsing, Kepler `PTE` encoding, `PRAMIN` bounds, `GPFIFO` framing, `PDISP` validation, and OpenCL checks remain outside this TCB boundary.
