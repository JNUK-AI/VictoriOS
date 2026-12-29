# Trusted Computing Base (TCB) Assumptions — `xeon_imc_edac`

This document records hardware and syscall boundary files for `userspace/drivers/ras/intel/xeon_imc_edac/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacRing3Adapter.hpp` | Ring-3 adapter forwarding the uncore `ECAM` capability slot to `sysMapFrame` and `sysQueryFramePhys`. |

## Hardware Semantics

- Intel Xeon E5 v4 `IMC` functions on bus `0xFF` (`MC0` `ff:13.*`/`14.*`, `MC1` `ff:16.*`/`17.*`) follow `VICTORIOS-TCB-004`.
- `TAD`, `ECC`, and `DIMM` temperature decoding remain pure and outside this TCB boundary.
