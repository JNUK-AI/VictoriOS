# Architecture — `xeon_imc_edac`

`userspace/drivers/ras/intel/xeon_imc_edac/` monitors `DRAM` `ECC` errors and `DIMM` temperatures across Xeon E5 v4 `MC0` and `MC1`.

## Modules

- `XeonImcEdacTypes.hpp` / `XeonImcEdacTypes.cpp`: `MC0`/`MC1` identifiers, register offsets, `TAD` channel decoding, `ECC` counter decoding, and thermal decoders.
- `XeonImcEdacDriver.hpp`: Bounded uncore `PCI` probe, channel report capture, and latched counter clear.
- `XeonImcEdacRing3Adapter.hpp`: Audited Ring-3 capability-confined `ECAM` frame mapper.
