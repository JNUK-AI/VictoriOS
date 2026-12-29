# Architecture — `ellesmere`

`userspace/drivers/gpu/amd/ellesmere/` implements the host `AMD` Ellesmere RX 480 driver across phases `5a` through `5e`.

## Modules

- `EllesmereTypes.hpp` / `EllesmereTypes.cpp`: `PCIe` identifiers, register offsets, status codes, and `BAR` decoding.
- `EllesmereVbios.hpp`: Bounds-checked `ATOM` `VBIOS` parser and `GOP` scanout reservation validator.
- `EllesmereMm.hpp` / `EllesmereMm.cpp`: `GPUVM` `PTE` encoder, disjoint `VRAM` carve-out allocator, and `SMC` indirect access.
- `EllesmereRings.hpp`: Bounded `PM4` Type-3 command rings with `NOP` wrapping and monotonic `EOP` fences.
- `EllesmereDisplay.hpp`: `DCE` 11.2 primary surface programming and `/dev/fb0` `FramebufferSurface` export.
- `EllesmereOpenClBridge.hpp`: 24-byte `AMD` topology descriptor, generation-tagged buffer table, and `MEC` dispatch lowering.
- `EllesmereDriver.hpp`: Reachable-bus `PCIe` probe, command enable, and bounded `SRBM_SOFT_RESET` orchestration.
- `EllesmereRing3Adapter.hpp`: Audited capability-confined Ring-3 `MMIO` and `VRAM` mapping adapter.
