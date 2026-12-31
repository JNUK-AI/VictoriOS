# Architecture — `gk107gl`

`userspace/drivers/gpu/nvidia/gk107gl/` implements the `NVIDIA` `GK107GL` `GRID` `K1` (`10de:0ff2`) driver across four board `GPU` functions.

## Modules

- `Gk107glTypes.hpp` / `Gk107glTypes.cpp`: `PCI` identifiers, Kepler `BAR0` register offsets, status codes, and `BAR` decoding.
- `Gk107glVbios.hpp`: Bounds-checked `NVIDIA` `BIT` `VBIOS` parser and `GOP` scanout reservation validator.
- `Gk107glMm.hpp` / `Gk107glMm.cpp`: Kepler 40-bit `PTE` encoder, disjoint `VRAM` carve-out allocator, `PRAMIN` window, and `TLB` flush.
- `Gk107glChannels.hpp`: Bounded pushbuffer and `GPFIFO` rings with `NOP` wrapping and semaphore writebacks.
- `Gk107glFifo.hpp`: Kepler `RAMIN`, `RAMFC`, `NV_PFIFO_CHAN_CTRL`, and 8-byte runlist setup with bounded polling.
- `Gk107glDisplay.hpp`: `PDISP` head 0 primary surface programming and `/dev/fb0` `FramebufferSurface` export.
- `Gk107glOpenClBridge.hpp`: 16-byte `NVIDIA` `SM` 3.0 topology descriptor, generation-tagged buffer table, and `QMD` launch lowering.
- `Gk107glDriver.hpp`: Multi-bus `PCI` probe across `PLX` switches, `NV_PMC_BOOT_0` verification, temperature telemetry, and bounded `PMC` reset.
- `Gk107glRing3Adapter.hpp`: Audited capability-confined Ring-3 `BAR0`, `BAR1`, and `BAR3` mapping adapter.
