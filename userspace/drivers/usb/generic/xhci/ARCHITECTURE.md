# Architecture — `xhci`

The `xhci` driver provides a freestanding Ring-3 `USB` 3.0 host controller interface.

## Layers

1. `XhciTypes.hpp` and `XhciTypes.cpp` hold pure validators, `TRB`/`ERST` structures, and register constants.
2. `XhciDriver.hpp` holds probing and the `MmioDevice`-parameterised ring controller.
3. `XhciRing3Adapter.hpp` isolates kernel frame-capability mapping syscalls (`TCB` boundary).
4. `models/sysml/XhciModel.sysml` traces every symbol to the `XHCI` Revision 1.2 specification.
