# Architecture — `xeon_pcu_ras`

`userspace/drivers/ras/intel/xeon_pcu_ras/` attributes thermal, power-limit, and reset faults on Intel Xeon E5 v4 platforms.

## Modules

- `XeonPcuRasTypes.hpp` / `XeonPcuRasTypes.cpp`: `PCU` identifiers, register offsets, fault structs, and pure status decoders.
- `XeonPcuRasDriver.hpp`: Bounded uncore `PCI` probe, combined fault capture, and sticky `MCA_ERR_SRC_LOG` clear.
- `XeonPcuRasRing3Adapter.hpp`: Audited Ring-3 capability-confined `ECAM` frame mapper.
