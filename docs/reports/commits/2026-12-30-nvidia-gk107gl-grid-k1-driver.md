# NVIDIA GK107GL GRID `K1` driver

## Executive Summary

This change adds a freestanding Ring-3 C++23 driver for the quad-`GPU` `NVIDIA` `GK107GL` `GRID` `K1` (`10de:0ff2`, subsystem `10de:1012`) under `userspace/drivers/gpu/nvidia/gk107gl/`. The driver discovers all four `PCI` functions across `PLX` switch buses and parses `BIT` `VBIOS` headers with bounds checks. It encodes 40-bit Kepler `PTE` entries and manages disjoint `BAR1` `VRAM` carve-outs. It frames `GPFIFO` pushbuffers, writes `PDISP` head 0 primary surfaces, and reads `PTHERM` die temperature. It also exposes an OpenCL `SM` 3.0 dispatch bridge with formal `Z3`, `TLA+`, and `ESBMC` proofs.

## Architecture and behaviour

Each `GRID` `K1` board exposes four independent `GK107GL` `GPU` functions (`05:00.0` through `08:00.0`) behind an onboard `PLX` switch. The driver isolates register and bus access behind `MmioDevice` and `PortIo32Device` concepts so host tests and bounded model checking run cleanly.

```mermaid
flowchart LR
    PLX["PLX PCIe switch (05..08:00.0)"] --> D["Gk107glDriver.hpp"]
    D --> T["Gk107glTypes (IDs, BARs, PMC)"]
    D --> V["Gk107glVbios (BIT, GOP)"]
    D --> M["Gk107glMm (PTE, PRAMIN, TLB)"]
    D --> C["Gk107glChannels (GPFIFO)"]
    D --> P["Gk107glDisplay (PDISP)"]
    D --> O["Gk107glOpenClBridge (QMD)"]
    D --> R["Gk107glRing3Adapter (TCB)"]
```

## Mathematical analysis

Let $N = 4$ denote the `GK107GL` functions per board and $B_{\text{BAR1}} = 128\text{ MB}$ denote each `BAR1` aperture. The total mapped `VRAM` aperture across one `GRID` `K1` board is:

$$
B_{\text{total}} = N \times B_{\text{BAR1}} = 4 \times 128\text{ MB} = 512\text{ MB}
$$

Inside each `BAR1` aperture, the allocator reserves aligned `GOP` ($G$) and channel ($C$) regions before exposing general space ($A$):

$$
G + C + A \le B_{\text{BAR1}} = 0\text{x}08000000\text{ B}
$$

Every Kepler `NV_MMU_PTE` shifts a 40-bit page-aligned physical address $p$ right by `8` bits into bits `[31:4]`:

$$
\text{decode}(\text{encode}(p, f)) = ((p \gg 8) \mathbin{\&} \text{0xFFFFFFF0}) \ll 8 = p
$$

## Quantitative findings

Each `GK107GL` function exposes three memory `BAR` apertures plus `128 B` of I/O ports and a `512 kB` expansion `ROM`.

```mermaid
xychart-beta
    title "Per-GPU MMIO and VRAM BAR sizes (MB)"
    x-axis ["BAR0 MMIO", "BAR1 VRAM", "BAR3 Inst"]
    y-axis "Size (MB)" 0 --> 140
    bar [16, 128, 32]
```

## Verification and limits

Driver-only verification passed all targeted checks. `gk107gl_tests` passed `6/6` tests in `0.01 s`, `check_driver_scaffold.py --strict-wiring` passed, and `parse_lspci.py` matched all four `05:00.0`–`08:00.0` functions as `present`. `Z3` (`0.313 s`), `TLA+` (`0.958 s`), and `ESBMC` (`10.622 s` with `VANGUARD_VACUITY_PROBE`) passed alongside `SysML` v2 (`1,392` requirements, `0` orphans). `ASan`/`UBSan` tests (`6/6`) and `fuzz_gk107gl_vbios` (`5,000` runs) passed. Bare-metal testing on physical `GRID` `K1` hardware and Ring-3 server wiring remain pending.
