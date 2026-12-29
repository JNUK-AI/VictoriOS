# Architecture — `c610_ahci`

The `c610_ahci` driver wraps `victorios::hal::AhciBlock` with Intel C610/X99 sSATA discovery, `ABAR` sizing, `BIOS`/OS handoff, and `DMA` validation.

## Layers

1. `C610AhciTypes.hpp` and `C610AhciTypes.cpp` hold pure validation helpers and register constants.
2. `C610AhciDriver.hpp` holds the `MmioDevice`-parameterised controller state machine and `PCI` probe helpers.
3. `C610AhciRing3Adapter.hpp` isolates kernel frame-capability mapping syscalls (`TCB` boundary).
4. `models/sysml/C610AhciModel.sysml` traces every symbol to `Serial ATA AHCI 1.3.1` and Intel C610/X99 requirements.
