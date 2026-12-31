# Architecture — `hda`

The `hda` driver shares one Ring-3 implementation across Intel `HDA` and `AMD` `HDMI` audio functions.

## Layers

1. `HdaTypes.hpp` and `HdaTypes.cpp` hold pure validators, verb/format encoders, and `BDL` structures.
2. `HdaDriver.hpp` holds multi-bus probing and the `MmioDevice`-parameterised ring and stream controller.
3. `HdaRing3Adapter.hpp` isolates kernel frame-capability mapping syscalls (`TCB` boundary).
4. `models/sysml/HdaModel.sysml` traces every symbol to the `HDA` Revision 1.0a specification.
