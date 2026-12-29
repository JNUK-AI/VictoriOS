# Trusted Computing Base (TCB) Assumptions — `xeon_pcu_ras`

This document records hardware and syscall boundary files for `userspace/drivers/ras/intel/xeon_pcu_ras/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasRing3Adapter.hpp` | Ring-3 adapter forwarding the uncore `ECAM` capability slot to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Intel Xeon E5 v4 `PCU` functions on bus `0xFF` (`ff:1e.0`–`1e.4`, `ff:1f.0`, `ff:1f.2`) follow `VICTORIOS-TCB-004`.
- `MCA_ERR_SRC_LOG`, thermal, and power status decoding remain pure and outside this TCB boundary.
