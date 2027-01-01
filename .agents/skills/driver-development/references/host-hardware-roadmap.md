# VictoriOS Host Hardware Bring-Up Roadmap (`~/lspci.log`)

This roadmap tracks all **101 PCI functions** captured in `~/lspci.log`.
Buses `00`, `01`, `05`, and `06` hold 20, 2, 1, and 1 functions.
Bus `ff` holds 77 uncore functions.

## Host Platform Summary

- **CPU / Uncore:** Intel Xeon E5 v4 family (Broadwell-EP), `DMI2` host bridge, PCIe root ports, IIO, and 77 uncore functions on bus `ff`.
- **Chipset:** Intel C610/X99 series (Wellsburg) — sSATA AHCI, xHCI, dual EHCI, `HD` Audio, `LPC`, SMBus, `MEI`, `SPSR`, and PCIe root ports.
- **Graphics / HDMI Audio:** `AMD`/`ATI` Ellesmere `[Radeon RX 470/480/570/570X/580/580X/590]` (`rev c7`) + Ellesmere HDMI Audio.
- **Networking:** Dual Intel I210 Gigabit Network Connection (`rev 03`) on buses `05` and `06`.

## Pre-Implementation Host Capture Note

`~/lspci.log` was captured without numeric IDs (`-nn`). Before implementing any device, run the command below on the target host to lock Vendor:Device IDs, Subsystem IDs, BAR types/sizes, and MSI/MSI-X capabilities:

```bash
lspci -nnvvv -s <BDF>
```

---

## Tier A — Prioritised Device-by-Device Bring-Up Roadmap (18 Functions + 2 Cross-Referenced)

| Order | Item ID | Target Path | PCI BDF(s) | Count | Description & Scope | Host Unit | Formal Proofs | QEMU Device | Bare Metal | Server Wired |
| :--- | :--- | :--- | :--- | ---: | :--- | :--- | :--- | :--- | :--- | :--- |
| `0.1` | `pcie-bus` | `include/victorios/hal/` + `kernel/` | `00:00.0`, `00:01.0`, `00:03.0`, `00:03.2`, `00:1c.0`, `00:1c.2`, `00:1c.3`, `00:1f.0` (plus audit of `00:05.4` I/O `APIC` and `00:05.0` VT-d) | 8 (+2 audited) | Multi-bus PCIe/ECAM (`MCFG`) scanning (`PcieEcam.hpp`), Type-1 bridge traversal (`Pci.hpp`), MSI/MSI-X encoders, `IoApicRouter` (up to `4` units, `64` IRQ lines), and VT-d audit. | `Pass` | `Pass` | `Pass (core)` | `Pending` | `Core` |
| `0.2` | `userspace-drivers-framework` | `userspace/drivers/` + `vanguard.toml` + `tools/victorios_verify_hooks.py` | *(framework)* | 0 | `userspace/drivers/CMakeLists.txt`, `ExternalUserspaceDrivers` in `models/sysml/architecture/system.sysml`, `vanguard.toml` wiring, and `_audit_external_userspace_drivers`. | `N/A` | `Pass` | `N/A` | `N/A` | `N/A` |
| `1.1` | `c610-ahci` | `include/victorios/hal/AhciBlock.hpp` + `userspace/blk/` + `userspace/drivers/storage/intel/c610_ahci/` | `00:11.4` | 1 | Intel C610/X99 sSATA AHCI (`8086:8d62`, `BAR5=0xfbf1b000` `2 kB`, `IRQ 43`): multi-port discovery, 64-bit DMA/`CAP.S64A`, BIOS handoff, recovery, and `PRDBC` checks. | `Pass` | `Pass` | `Pass (ich9-ahci)` | `Pending` | `Yes (blk.elf)` |
| `1.2` | `i801-smbus` | `userspace/drivers/smbus/intel/i801/` | `00:1f.3` | 1 | Intel C610/X99 SMBus (`8086:8d22`, subsys `1043:8600`, `rev 05`, `BAR0=0xfbf15000`, `BAR4=0x0580`, `IRQ 18` Pin C) plus ICH9 (`8086:2930`). | `Pass` | `Pass` | `Pass (ich9-smbus)` | `Pending` | `Yes (drv.elf)` |
| `2.1` | `intel-i210` | `userspace/drivers/net/intel/i210/` | `05:00.0`, `06:00.0` | 2 | Dual Intel I210 GbE (`8086:1533`, `BAR0=0xfbd00000`/`0xfbc00000` `512 kB`, `BAR3=0xfbd80000`/`0xfbc80000` `16 kB`, `IRQ 18`/`19`): MAC filter `AV`, sentinel rings, and rollback. | `Pass` | `Pass` | `Pass (igb)` | `Pass (VFIO 0c:00.0)` | `Yes (net.elf)` |
| `3.1` | `intel-xhci` | `userspace/drivers/usb/generic/xhci/` | `00:14.0` | 1 | Intel C610/X99 USB xHCI (`8086:8d31`, `0x0C0330`, `BAR0=0xfbf00000` `64 kB`, `IRQ 42`): scratchpads, command backpressure, ERST, and `PORTSC` preservation. | `Pass` | `Pass` | `Pass (qemu-xhci)` | `Pass (bare metal + HID)` | `Yes (drv.elf)` |
| `3.2` | `intel-ehci` | `userspace/drivers/usb/generic/ehci/` | `00:1a.0`, `00:1d.0` | 2 | Dual Intel C610/X99 USB EHCI (`8086:8d2d`/`8086:8d26`, `0x0C0320`, `BAR0=0xfbf17000`/`0xfbf16000` `1 kB`, `IRQ 18`/`21`): `QH` endpoints, `5`-page `QTD`, and `IAA` quiesce. | `Pass` | `Pass` | `Pass (ich9-ehci)` | `Pass (bare metal)` | `Yes (drv.elf)` |
| `4.1` | `hda` | `userspace/drivers/audio/generic/hda/` | `00:1b.0`, `01:00.1` | 2 | Shared `HD` Audio 1.0a (`8086:8d20` `BAR0=0xfbf10000` `16 kB` `IRQ 45`; `1002:aaf0` `BAR0=0xfbe60000` `16 kB` `IRQ 47`): CORB/RIRB correlation, unsol queue, and streams. | `Pass` | `Pass` | `Pass (ich9-hda)` | `Pass (bare metal)` | `Yes (drv.elf)` |
| `5a` | `amd-ellesmere-init` | `userspace/drivers/gpu/amd/ellesmere/` | `01:00.0` | 1 | AMD Ellesmere RX 480 (`1002:67df`, `BAR0=0xc0000000` `256 MB`, `BAR2=0xd0000000` `2 MB`, `BAR5=0xfbe00000` `256 kB`, `IRQ 49`): bridge discovery, fuzz-tested AtomBIOS, and GOP preservation. | `Pass` | `Pass` | `Pending` | `Pass (bare metal HDMI/DCE)` | `Yes (drv.elf)` |
| `5b` | `amd-ellesmere-mm` | `userspace/drivers/gpu/amd/ellesmere/` | *(shares `01:00.0`)* | 0 | `GPUVM` `PTE` encoder, disjoint `VRAM` carve-out allocator, and bounded `SMC` indirect register window. | `Pass` | `Pass` | `Pending` | `Pending` | `Yes (drv.elf)` |
| `5c` | `amd-ellesmere-rings` | `userspace/drivers/gpu/amd/ellesmere/` | *(shares `01:00.0`)* | 0 | `GFX`, `SDMA`, and `MEC` `DMA` rings, `NOP` wrapping, writeback fences, and bounded `SRBM_SOFT_RESET`. | `Pass` | `Pass` | `Pending` | `Pass (bare metal HDMI/DCE)` | `Yes (drv.elf)` |
| `5d` | `amd-ellesmere-display` | `userspace/drivers/gpu/amd/ellesmere/` | *(shares `01:00.0`)* | 0 | Native `DCE` 11.2 primary surface modesetting and `/dev/fb0` `FramebufferSurface` export. | `Pass` | `Pass` | `Pending` | `Pass (bare metal HDMI/DCE)` | `Yes (drv.elf)` |
| `5e` | `amd-ellesmere-opencl` | `userspace/drivers/gpu/amd/ellesmere/` | *(shares `01:00.0`)* | 0 | 24-byte `AMD` topology descriptor, generation-tagged buffer table, and hardware-bound `MEC` doorbell bridge for `userspace/libs/opencl/`. | `Pass` | `Pass` | `Pending` | `Pending` | `Yes (drv.elf)` |

**Tier A function subtotal:** `8 + 1 + 1 + 2 + 1 + 2 + 2 + 1 = 18` functions (plus `00:05.0` and `00:05.4` cross-referenced with Tier B below for auditing in Phase `0.1`).

---

## Tier B-RAS — Reliability & Fault-Attribution Roadmap (`36` Functions + `#MC` Core)

| Order | Item ID | Target Path | PCI BDF(s) | Locked Host ID(s) | Count | Description & Scope | Host Unit | Formal Proofs | QEMU Device | Bare Metal | Server Wired |
| :--- | :--- | :--- | :--- | :--- | ---: | :--- | :--- | :--- | :--- | :--- | :--- |
| `B.0` | `x86_64-mca` | `include/victorios/arch/x86_64/MachineCheck.hpp` + `kernel/KernelIrq.cpp` | *(CPU MSRs)* | Intel SDM Vol. 3B | 0 | Bounded `MCA` bank decoder and `#MC` vector 18 logging before halt. | `Pass` | `Pass` | `Pass (core)` | `Pending` | `Core` |
| `B.1` | `xeon-iio-ras` | `include/victorios/hal/PcieEcam.hpp` + `userspace/drivers/ras/intel/xeon_iio_ras/` | `00:05.2` (+ root ports) | `8086:6f2a` (`rev 01`) | 1 | `IIO` Global Error registers (`GFERRST`/`GNERRST`) correlated with PCIe `AER` extended capability snapshots. | `Pass` | `Pass` | `Pass (q35 ecam)` | `Pass (bare metal)` | `Yes (drv.elf)` |
| `B.2` | `xeon-imc-edac` | `userspace/drivers/ras/intel/xeon_imc_edac/` | `ff:13.0`–`13.3`, `ff:13.6`–`13.7`, `ff:14.0`–`14.7`, `ff:16.0`–`16.3`, `ff:16.6`–`16.7`, `ff:17.0`–`17.7` | `8086:6fa8/6f71/6faa/6fab/6fae/6faf`, `6fb0..6fb3/6fbc..6fbf`, `6f68/6f79/6f6a/6f6b/6f6e/6f6f`, `6fd0..6fd3/6fb8..6fbb` | 28 | `MC0`/`MC1` `TAD` address decoding, `ECC` corrected/uncorrected counts, and `DIMM` thermal/throttling status. | `Pass` | `Pass` | `Pass (q35 ecam)` | `Pass (bare metal)` | `Yes (drv.elf)` |
| `B.3` | `xeon-pcu-ras` | `userspace/drivers/ras/intel/xeon_pcu_ras/` | `ff:1e.0`–`1e.4`, `ff:1f.0`, `ff:1f.2` | `8086:6f98/6f99/6f9a/6fc0/6f9c/6f88/6f8a` | 7 | `PCU` `CATERR`/`IERR`/`MCERR` error-source attribution, `THERMTRIP`, `PROCHOT`, `VR` hot, and power-limit clipping. | `Pass` | `Pass` | `Pass (q35 ecam)` | `Pass (bare metal)` | `Yes (drv.elf)` |

**Tier B-RAS function subtotal:** `1 + 28 + 7 = 36` functions.

---

## Tier B (Deferred) — Optional Platform Telemetry and Firmware-Managed Devices (`47` Functions)

These functions are already handled by core boot/firmware, require no OS driver for baseline reliability, or expose pure `PMU`/debug registers reserved for future observability work.

### Bus `00` Platform & System Management (`5` Functions)

| BDF(s) | Count | Class / Device Description | Disposition |
| :--- | ---: | :--- | :--- |
| `00:05.0` | 1 | System peripheral: Xeon `E7` v4/E5 v4/`E3` v4/D Map/VTd_Misc/System Management (`rev 01`) | VT-d DMA remapping covered by `include/victorios/hal/IommuVtd.hpp` (audited in Phase `0.1`); misc registers deferred. |
| `00:05.1` | 1 | System peripheral: Xeon `E7` v4/E5 v4/`E3` v4/D IIO Hot Plug (`rev 01`) | Deferred (optional PCIe hot-plug). |
| `00:05.4` | 1 | `PIC`: Xeon `E7` v4/E5 v4/`E3` v4/D I/O `APIC` (`rev 01`) | Audited in Phase `0.1` for multi-IOAPIC routing; dedicated driver not required. |
| `00:11.0` | 1 | Unassigned class `[ff00]`: C610/X99 series chipset `SPSR` (`rev 05`) | Deferred (firmware-managed server platform services). |
| `00:16.0` | 1 | Communication controller: C610/X99 series chipset `MEI` Controller `#1` (`rev 05`) | Deferred (optional Management Engine interface). |

### Bus `ff` Xeon E5 v4 Uncore Functions (`42` Functions)

| BDF Range(s) | Count | Subsystem / Function Group | Disposition |
| :--- | ---: | :--- | :--- |
| `ff:0b.0`–`ff:0b.3` | 4 | `R3` `QPI` Link 0/1 (`0b.0`), performance counters (`0b.1`, `0b.2`), and Link Debug (`0b.3`) (`rev 01`) | Deferred (optional uncore `PMU`/telemetry). |
| `ff:0c.0`–`ff:0c.7`, `ff:0d.0`–`ff:0d.7`, `ff:0e.0`–`ff:0e.1`, `ff:0f.0`–`ff:0f.6` | 25 | Caching Agents (`CBo`) across slices (`8 + 8 + 2 + 7 = 25`, `rev 01`) | Deferred (firmware/CPU-managed coherence). |
| `ff:0e.2`–`ff:0e.5` | 4 | Unassigned class `[ffff]`: Intel Corporation Device `6ff2`, `6ff3`, `6ff4`, `6ff5` (`rev 01`) | Deferred (undocumented/reserved uncore functions). |
| `ff:10.0`–`ff:10.1` | 2 | R2PCIe Agent (`10.0`) and performance counters (`10.1`) (`rev 01`) | Deferred (optional uncore `PMU`/telemetry). |
| `ff:10.5`–`ff:10.7` | 3 | Ubox (`10.5`, `10.7`) and performance counters (`10.6`) (`rev 01`) | Deferred (optional uncore routing/`PMU`). |
| `ff:12.0`–`ff:12.1`, `ff:12.4`–`ff:12.5` | 4 | Home Agent 0 (`12.0`–`12.1`) and Home Agent 1 (`12.4`–`12.5`) with performance counters (`rev 01`) | Deferred (optional memory coherence `PMU`). |

**Total accounted PCI functions:** `18` (Tier A) `+ 36` (Tier B-RAS) `+ 5` (Bus `00` deferred) `+ 42` (Bus `ff` deferred) `= 101` functions.

---

## Add-On Hardware Drivers (Outside `~/lspci.log` Baseline)

| Item ID | Target Path | PCI BDF(s) | Locked Host ID(s) | Count | Description & Scope | Host Unit | Formal Proofs | QEMU Device | Bare Metal | Server Wired |
| :--- | :--- | :--- | :--- | ---: | :--- | :--- | :--- | :--- | :--- | :--- |
| `addon-grid-k1` | `userspace/drivers/gpu/nvidia/gk107gl/` | `05:00.0`–`08:00.0` | `10de:0ff2` (`10de:1012`, `rev a1`) | 4 | Quad-`GPU` `NVIDIA` `GK107GL` `GRID` `K1` (`BAR0` `16 MB`, `BAR1` `128 MB`, `BAR3` `32 MB`, `IRQ 55` on `05:00.0`): `PLX` multi-bus probe, `BIT` `VBIOS`, Kepler `PTE`/`PDE`/`PRAMIN`/`TLB`, `RAMIN`/`RAMFC`/`PFIFO` runlist, `PDISP`, `PTHERM`, and OpenCL `SM` 3.0 bridge. | `Pass` | `Pass` | `N/A` | `Pass (bare metal 4x)` | `Yes (drv.elf)` |

---

## Progress Log

| Date | Item ID | Status | Evidence & Notes |
| :--- | :--- | :--- | :--- |
| 2026-12-28 | `roadmap-init` | `Created` | Initialised `driver-development` skill and indexed all 101 PCI functions from `~/lspci.log`. |
| 2026-12-28 | `layout-option-a` | `Updated` | Adopted Option A layout (`userspace/drivers/<category>/<vendor>/<device>/`) across `vanguard.toml`, skill, template, roadmap, and validator. |
| 2026-12-28 | `userspace-drivers-framework` | `In Progress` | Pre-wired `userspace/drivers/CMakeLists.txt`, root `CMakeLists.txt`, `vanguard.toml`, `_audit_external_userspace_drivers`, `Driver-only verification` in `AGENTS.md`, and `parse_lspci.py`. |
| 2026-12-28 | `i801-smbus` | `Host Verified` | Captured `00:1f.3` (`8086:8d22`, subsys `1043:8600`, `BAR0=0xfbf15000`, `BAR4=0x0580`, `IRQ 18` Pin C). Added `ExternalUserspaceDrivers` in `system.sysml`, `I801Model.sysml`, freestanding C++23 driver, `Z3`/`ESBMC`/`TLA+` proofs, `I801Test.cpp`, docs, and `vanguard.toml` wiring. |
| 2026-12-29 | `pcie-bus` & `c610-ahci` | `Host Verified` | Added `PcieEcam.hpp`, `IoApicRouter` (4 units, 64 IRQs), `BFS` Type-1 bridge scan in `Pci.hpp`, core `AhciBlock.hpp` hardening, and standalone `userspace/drivers/storage/intel/c610_ahci/` with proofs and `GTest`. |
| 2026-12-29 | `i210`, `xhci`, `ehci`, `hda` | `Host Verified` | Implemented and verified all four drivers under `userspace/drivers/` with `SysML` v2 models, `Z3`/`TLA+`/`ESBMC` proofs, vacuity probes, `GTest` suites, and Vanguard wiring. |
| 2026-12-29 | `amd-ellesmere` (`5a`–`5e`) | `Host Verified` | Implemented `userspace/drivers/gpu/amd/ellesmere/` covering AtomBIOS/GOP, `GPUVM`/`VRAM`, `PM4` rings, `DCE` 11.2, and OpenCL bridge with `fuzz_ellesmere_vbios` and full proofs. |
| 2026-12-29 | `tier-a-audit` | `Host Verified` | Fixed `BAR` alignment checks (`c610_ahci`, `ehci`, `i210`, `ellesmere`), volatile `QTD` polling (`ehci`), `RAH0.AV` arming (`i210`), and 4-byte aligned `MMIO` with `R/W1C` masking (`hda`). All 7/7 drivers pass `parse_lspci.py`, scaffolds, proofs, and tests. |
| 2026-12-29 | `tier-b-ras` (`B.0`–`B.3`) | `Host Unit + Proofs` | Locked Broadwell-EP IDs via `lspci -nnvv`. Added `MachineCheck.hpp` + `#MC` logging, `PcieEcam.hpp` extended-cap/`AER` inspector, and `xeon_iio_ras`, `xeon_imc_edac`, and `xeon_pcu_ras` drivers with proofs, `GTest`, and `10/10` `parse_lspci.py` coverage. |
| 2026-12-29 | `review-001-p0-p2` | `Host Unit + Proofs` | Fixed `F-01`–`F-08` and audit items `A-02`–`A-04`. Added `Ellesmere` `MEC`/`HQD`/doorbell submission, `EHCI` endpoints/`5`-page `QTD`/`IAA`, `AHCI` recovery/`PRDBC`, `xHCI` backpressure/scratchpads, `HDA` `RIRB` correlation, `i210` sentinel/rollback, `IIO` `ERR_COR` BDF, `IMC` `RW1C` clear, and CMake `3.25` labels. Replaced single status label with five evidence columns. |
| 2026-12-29 | `p3-prod-integration-and-guards` | `Server Wired + QEMU` | Wired `blk.elf` to `c610_ahci` and `net.elf`/kernel to dual `e1000`+`i210`/`igb`. Added `qemu_i210_net_test` (`-device igb`), `Blk c610_ahci: OK` boot marker, Vanguard hooks (`CMake` `3.25`, `submitDispatch`, `volatile` DMA), scaffold checks, and updated `SKILL.md` checklist. |
| 2026-12-29 | `qemu-platform-drivers` | `Server Wired + QEMU` | Wired `i801`, `xhci`, `ehci`, and `hda` into `kernel/KernelPlatformDevices.cpp` (with dedicated VT-d domains) and Ring-3 `drv.elf` (`DriverPlatformDevices.cpp`). Added `qemu_platform_drivers_test` covering `ich9-smbus`, `qemu-xhci`, `ich9-ehci`, and `ich9-hda`. |
| 2026-12-30 | `addon-grid-k1` | `Host Unit + Proofs` | Added `userspace/drivers/gpu/nvidia/gk107gl/` for quad-`GPU` `NVIDIA` `GK107GL` `GRID` `K1` (`10de:0ff2`, subsys `10de:1012`, `05:00.0`–`08:00.0`) with `SysML` v2 model, `Z3`/`TLA+`/`ESBMC` proofs, vacuity probe, fuzzer, and host tests. |
| 2026-12-30 | `addon-grid-k1-stage2` | `Server Wired` | Added Stage-2 Kepler `PDE`, `RAMIN`/`RAMFC`, `NV_PFIFO_CHAN_CTRL`, and runlist setup (`Gk107glFifo.hpp`); wired up to `4` `GK107GL` GPUs into `kernel/KernelPlatformDevices.cpp` (VT-d domains `6..9`) and `drv.elf` (`DriverPlatformDevices.cpp`), plus `--vfio-pci` in `tools/run_qemu.py`. |
| 2026-12-30 | `vfio-hw-bringup` | `VFIO Hardware Verified` | Added `EHCI` (`>= 50 ms` `T_DRSTR`) and `HDA` (`>= 521 µs` post-`CRST`) timing waits in `DriverPlatformDevices.cpp` plus `--no-e1000` in `tools/run_qemu.py`. Proved `i210` (`0c:00.0`), `ehci` (`00:1a.0`), `hda` (`00:1b.0`), and `gk107gl` (`05:00.0`) simultaneously under `QEMU` `KVM`/`VFIO` + Intel `VT-d`. |
| 2026-12-30 | `vfio-6-of-6-hw-proven` | `VFIO Hardware Verified` | Sized `xHCI` `BAR0` to `64 kB` / `34` DMA pages, fixed Kepler `MMU` `TLB` `TRIGGER` bit (`0x80000001`), added quad-`GK107GL` telemetry, and wired `Ellesmere` into `kernel`/`drv.elf`. Proved `xhci` (`00:14.0`), all 4 `gk107gl` (`05:00.0`–`08:00.0`, Stage-2 `PFIFO` `OK`), `ellesmere` (`01:00.0`, `srbm=0x20000040`, `MEC` `OK`), and `AMD` `hda` (`01:00.1`) under `QEMU` `KVM`/`VFIO` + Intel `VT-d`. |
| 2027-01-01 | `amd-ellesmere-display-and-gop` | `Host Unit + Proofs + Wired` | Raised `GOP` limits to `64 MB` and added fallback mode selection. Added `--vfio-gpu` flags to `tools/run_qemu.py`. Fixed Polaris `DCE` 11.2 offsets, pipe probing, page flips, and `BAR0` `VRAM` cap slot `42`. |
| 2027-01-01 | `bare-metal-hdmi-and-xhci-hid` | `Bare Metal Verified` | Booted `benchie` on bare metal over RX 480 HDMI with Logi Bolt `xHCI` Boot-`HID` keyboard input and Bosun overlay trigger. Added `USBLEGSUP` handoff, Intel port routing, soft-fail `blk.elf`, and HDMI boot log mirroring. |
