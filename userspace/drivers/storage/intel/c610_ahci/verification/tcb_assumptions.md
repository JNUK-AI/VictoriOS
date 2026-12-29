# Trusted Computing Base (TCB) Assumptions — `c610_ahci`

This document records hardware and syscall boundary files for `userspace/drivers/storage/intel/c610_ahci/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/storage/intel/c610_ahci/include/storage/intel/c610_ahci/C610AhciRing3Adapter.hpp` | Ring-3 adapter forwarding `MMIO` and `DMA` frame mapping to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Intel C610/X99 sSATA (`8086:8d62`, `00:11.4`, `BAR5 = 0xfbf1b000`, `2 kB`, `IRQ 43`), SATA (`8086:8d02`), and ICH9 (`8086:2922`) follow root `VICTORIOS-TCB-004`.
- Intel `VT-d` confines controller `DMA` to the mapped two-page buffer when `DMAR` is present.
- Pure validation, aperture sizing, command masking, `BIOS`/OS handoff, and rollback zeroisation remain outside this TCB boundary.
