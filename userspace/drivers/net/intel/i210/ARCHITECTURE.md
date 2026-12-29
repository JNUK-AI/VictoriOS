# Architecture — `i210`

The `i210` driver supports dual Intel `I210` Gigabit Ethernet controllers behind `PCI` root ports.

## Layers

1. `I210Types.hpp` and `I210Types.cpp` hold pure validators, descriptor layouts, and register constants.
2. `I210Driver.hpp` holds multi-bus probing and the `MmioDevice`-parameterised ring controller.
3. `I210Ring3Adapter.hpp` isolates kernel frame-capability mapping syscalls (`TCB` boundary).
4. `models/sysml/I210Model.sysml` traces every symbol to the Intel `I210` Datasheet Rev. 3.7.
