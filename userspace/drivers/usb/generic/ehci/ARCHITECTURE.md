# Architecture — `ehci`

The `ehci` driver provides a freestanding Ring-3 `USB` 2.0 host controller interface.

## Layers

1. `EhciTypes.hpp` and `EhciTypes.cpp` hold pure validators, `QH`/`QTD` structures, and register constants.
2. `EhciDriver.hpp` holds dual-controller probing, `EECP` handoff, and the `MmioDevice`-parameterised engine.
3. `EhciRing3Adapter.hpp` isolates kernel frame-capability mapping syscalls (`TCB` boundary).
4. `models/sysml/EhciModel.sysml` traces every symbol to the `EHCI` Revision 1.0 specification.
