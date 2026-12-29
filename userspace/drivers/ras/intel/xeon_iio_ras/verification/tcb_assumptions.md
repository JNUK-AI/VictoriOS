# Trusted Computing Base (TCB) Assumptions — `xeon_iio_ras`

This document records hardware and syscall boundary files for `userspace/drivers/ras/intel/xeon_iio_ras/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasRing3Adapter.hpp` | Ring-3 adapter forwarding the `ECAM` capability slot to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Intel Xeon E5 v4 `IIO` `RAS` (`8086:6f2a`, `00:05.2`, `rev 01`) exposes config-space global error registers (`GFERRST`, `GNERRST`, `GSYSST`).
- `PCI` Express `AER` correlation uses `PcieEcamSpace` and `PcieAerInspector` under `VICTORIOS-TCB-004`.
