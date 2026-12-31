# Trusted Computing Base (TCB) Assumptions — `ellesmere`

This document records hardware and syscall boundary files for `userspace/drivers/gpu/amd/ellesmere/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/gpu/amd/ellesmere/include/gpu/amd/ellesmere/EllesmereRing3Adapter.hpp` | Ring-3 adapter forwarding `BAR5`, `BAR0`, and `BAR2` capability slots to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- `AMD` Ellesmere RX 480 (`1002:67df`, `01:00.0`, behind bridge `00:03.2`) exposes `BAR0` (`256 MB`), `BAR2` (`2 MB`), `BAR5` (`256 kB`), and `IRQ 49`.
- Intel `VT-d` confines `GPU` `DMA` to explicitly mapped pages when `DMAR` is present (`VICTORIOS-TCB-004`).
- `ATOM` `VBIOS` parsing, `GPUVM` `PTE` encoding, `PM4` framing, `DCE` 11.2 validation, and OpenCL dispatch checks remain outside this TCB boundary.
