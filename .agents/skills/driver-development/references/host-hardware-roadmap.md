# VictoriOS Host Hardware Bring-Up Roadmap (`~/lspci.log`)

This roadmap tracks every one of the **101 PCI functions** captured in `~/lspci.log` (20 on bus `00`, 2 on bus `01`, 1 on bus `05`, 1 on bus `06`, and 77 Xeon uncore functions on bus `ff`).

## Host Platform Summary

- **CPU / Uncore:** Intel Xeon E5 v4 family (Broadwell-EP), DMI2 host bridge, PCIe root ports, IIO, and 77 uncore functions on bus `ff`.
- **Chipset:** Intel C610/X99 series (Wellsburg) — sSATA AHCI, xHCI, dual EHCI, HD Audio, LPC, SMBus, MEI, SPSR, and PCIe root ports.
- **Graphics / HDMI Audio:** AMD/ATI Ellesmere `[Radeon RX 470/480/570/570X/580/580X/590]` (`rev c7`) + Ellesmere HDMI Audio.
- **Networking:** Dual Intel I210 Gigabit Network Connection (`rev 03`) on buses `05` and `06`.

## Pre-Implementation Host Capture Note

`~/lspci.log` was captured without numeric IDs (`-nn`). Before implementing any device, run the command below on the target host to lock Vendor:Device IDs, Subsystem IDs, BAR types/sizes, and MSI/MSI-X capabilities:

```bash
lspci -nnvvv -s <BDF>
```

---

## Tier A — Prioritised Device-by-Device Bring-Up Roadmap (18 Functions + 2 Cross-Referenced)

| Order | Item ID | Target Path | PCI BDF(s) | Count | Description & Scope | QEMU Test | Status |
| :--- | :--- | :--- | :--- | ---: | :--- | :--- | :--- |
| `0.1` | `pcie-bus` | `include/victorios/hal/` + `kernel/` | `00:00.0`, `00:01.0`, `00:03.0`, `00:03.2`, `00:1c.0`, `00:1c.2`, `00:1c.3`, `00:1f.0` (plus audit of `00:05.4` I/O APIC and `00:05.0` VT-d) | 8 (+2 audited) | Multi-bus PCIe/ECAM (`MCFG`) scanning, PCIe root port bridge traversal, MSI/MSI-X capability framework, multi-IOAPIC audit, and multi-DRHD VT-d audit. Blocks buses `01`, `05`, and `06` because `Pci.hpp` currently scans bus `0` only via `0x0CF8`/`0x0CFC`. | `-machine q35 -device intel-iommu,intremap=on` | `Not Started` (`Partial (Core OS)`: bus 0 PCI, single IOAPIC, VT-d) |
| `0.2` | `userspace-drivers-framework` | `userspace/drivers/` + `vanguard.toml` + `tools/victorios_verify_hooks.py` | *(framework)* | 0 | Create `userspace/drivers/CMakeLists.txt`, add `ExternalUserspaceDrivers` to `models/sysml/architecture/system.sysml`, wire `vanguard.toml` (`[doxygen.ast_profiles]`, `[ste100]`, `[sanitisers]`, `[testing.gates]`, `[code_standards]`), and add `_audit_external_userspace_drivers`. | N/A | `Host Verified` |
| `1.1` | `c610-ahci` | `include/victorios/hal/AhciBlock.hpp` + `userspace/blk/` | `00:11.4` | 1 | Audit and harden Intel C610/X99 sSATA Controller `[AHCI mode]` (`rev 05`): multi-port discovery beyond port `1`, 64-bit DMA/`CAP` validation, optional IRQ mode, and error rollback. | `-device ich9-ahci` | `Partial (Core OS)` |
| `1.2` | `i801-smbus` | `userspace/drivers/smbus/intel/i801/` | `00:1f.3` | 1 | Intel C610/X99 SMBus Controller (`8086:8d22`, subsys `1043:8600`, `rev 05`, `BAR0=0xfbf15000`, `BAR4=0x0580`, `IRQ 18` Pin C) plus ICH9 (`8086:2930`). Freestanding Ring-3 core, proofs, `GTest` suite, and `ExternalUserspaceDrivers` wiring. | `-device ich9-smb` | `Host Verified (Pending host Vanguard/QEMU run)` |
| `2.1` | `intel-i210` | `userspace/drivers/net/intel/i210/` | `05:00.0`, `06:00.0` | 2 | Dual-instance Intel I210 Gigabit Network Connection (`rev 03`) on PCIe buses `05` and `06`: BAR0 MMIO, iNVM/MAC read, advanced TX/RX rings, MSI-X/IRQ, VT-d DMA confinement, and `net.elf` adapter. | `-device igb` + host mocks | `Not Started` |
| `3.1` | `intel-xhci` | `userspace/drivers/usb/generic/xhci/` | `00:14.0` | 1 | Intel C610/X99 USB xHCI Host Controller (`rev 05`): TRB rings, DCBAA, scratchpad buffers, root hub ports, and HID / mass-storage class layering. | `-device qemu-xhci` | `Not Started` |
| `3.2` | `intel-ehci` | `userspace/drivers/usb/generic/ehci/` | `00:1a.0`, `00:1d.0` | 2 | Intel C610/X99 USB Enhanced Host Controllers `#2` and `#1` (`rev 05`): USB 2.0 async/periodic schedules and xHCI port-routing handoff. | `-device usb-ehci` | `Not Started` |
| `4.1` | `hda` | `userspace/drivers/audio/generic/hda/` | `00:1b.0`, `01:00.1` | 2 | Shared Intel HD Audio 1.0a controller driver (CORB/RIRB, codec verbs, BDL DMA streams) covering C610/X99 HD Audio (`rev 05`) and AMD Ellesmere HDMI Audio. | `-device intel-hda -device hda-duplex` | `Not Started` |
| `5a` | `amd-ellesmere-init` | `userspace/drivers/gpu/amd/ellesmere/` | `01:00.0` | 1 | AMD Ellesmere `[Radeon RX 470/480/570/570X/580/580X/590]` (`rev c7`): PCIe BAR0/BAR2/BAR5 discovery, fuzz-tested AtomBIOS/VBIOS parser, and GOP scanout preservation. | Host mocks + fuzz | `Not Started` |
| `5b` | `amd-ellesmere-mm` | `userspace/drivers/gpu/amd/ellesmere/` | *(shares `01:00.0`)* | 0 | VRAM/GART page-table manager, VT-d IOMMU domain confinement, and bounded MMIO/SMC register interface. | Host mocks + SMT/BMC | `Not Started` |
| `5c` | `amd-ellesmere-rings` | `userspace/drivers/gpu/amd/ellesmere/` | *(shares `01:00.0`)* | 0 | GFX, SDMA, and Compute MEC rings, PM4 command packet builder, fences, and bounded reset/recovery. | Host mocks + TLA+ | `Not Started` |
| `5d` | `amd-ellesmere-display` | `userspace/drivers/gpu/amd/ellesmere/` | *(shares `01:00.0`)* | 0 | Native DCE 11.x modesetting and `/dev/fb0` / Ring-3 display server integration. | Host mocks + bare metal | `Not Started` |
| `5e` | `amd-ellesmere-opencl` | `userspace/drivers/gpu/amd/ellesmere/` | *(shares `01:00.0`)* | 0 | Compute submission bridge for `userspace/libs/opencl/`. | Host mocks + bare metal | `Not Started` |

**Tier A function subtotal:** `8 + 1 + 1 + 2 + 1 + 2 + 2 + 1 = 18` functions (plus `00:05.0` and `00:05.4` cross-referenced with Tier B below for auditing in Phase `0.1`).

---

## Tier B — Optional Platform Telemetry, RAS, and Firmware-Managed Devices (83 Functions, Deferred)

These functions are either already handled by core boot/firmware, require no OS driver for baseline operation, or expose vendor-specific Xeon E5 v4 telemetry/RAS/power registers reserved for a future observability phase (under `userspace/drivers/platform/intel/xeon_uncore/` if ever implemented).

### Bus `00` Platform & System Management (6 Functions)

| BDF(s) | Count | Class / Device Description | Disposition |
| :--- | ---: | :--- | :--- |
| `00:05.0` | 1 | System peripheral: Xeon E7 v4/E5 v4/E3 v4/D Map/VTd_Misc/System Management (`rev 01`) | VT-d DMA remapping covered by `include/victorios/hal/IommuVtd.hpp` (audited in Phase `0.1`); misc registers deferred. |
| `00:05.1` | 1 | System peripheral: Xeon E7 v4/E5 v4/E3 v4/D IIO Hot Plug (`rev 01`) | Deferred (optional PCIe hot-plug). |
| `00:05.2` | 1 | System peripheral: Xeon E7 v4/E5 v4/E3 v4/D IIO RAS/Control Status/Global Errors (`rev 01`) | Deferred (optional RAS/telemetry). |
| `00:05.4` | 1 | PIC: Xeon E7 v4/E5 v4/E3 v4/D I/O APIC (`rev 01`) | Audited in Phase `0.1` for multi-IOAPIC routing; dedicated driver not required. |
| `00:11.0` | 1 | Unassigned class `[ff00]`: C610/X99 series chipset SPSR (`rev 05`) | Deferred (firmware-managed server platform services). |
| `00:16.0` | 1 | Communication controller: C610/X99 series chipset MEI Controller `#1` (`rev 05`) | Deferred (optional Management Engine interface). |

### Bus `ff` Xeon E5 v4 Uncore Functions (77 Functions)

| BDF Range(s) | Count | Subsystem / Function Group | Disposition |
| :--- | ---: | :--- | :--- |
| `ff:0b.0`–`ff:0b.3` | 4 | R3 QPI Link 0/1 (`0b.0`), performance counters (`0b.1`, `0b.2`), and Link Debug (`0b.3`) (`rev 01`) | Deferred (optional uncore PMU/telemetry). |
| `ff:0c.0`–`ff:0c.7`, `ff:0d.0`–`ff:0d.7`, `ff:0e.0`–`ff:0e.1`, `ff:0f.0`–`ff:0f.6` | 25 | Caching Agents (`CBo`) across slices (`8 + 8 + 2 + 7 = 25`, `rev 01`) | Deferred (firmware/CPU-managed coherence). |
| `ff:0e.2`–`ff:0e.5` | 4 | Unassigned class `[ffff]`: Intel Corporation Device `6ff2`, `6ff3`, `6ff4`, `6ff5` (`rev 01`) | Deferred (undocumented/reserved uncore functions). |
| `ff:10.0`–`ff:10.1` | 2 | R2PCIe Agent (`10.0`) and performance counters (`10.1`) (`rev 01`) | Deferred (optional uncore PMU/telemetry). |
| `ff:10.5`–`ff:10.7` | 3 | Ubox (`10.5`, `10.7`) and performance counters (`10.6`) (`rev 01`) | Deferred (optional uncore routing/PMU). |
| `ff:12.0`–`ff:12.1`, `ff:12.4`–`ff:12.5` | 4 | Home Agent 0 (`12.0`–`12.1`) and Home Agent 1 (`12.4`–`12.5`) with performance counters (`rev 01`) | Deferred (optional memory coherence PMU). |
| `ff:13.0`–`ff:13.3`, `ff:13.6`–`ff:13.7`, `ff:14.0`–`ff:14.7` | 14 | Memory Controller 0 (`TA/Thermal/RAS`, `Channel TAD`, `Ch 0/1 Thermal & Error`) and DDRIO Channel `0/1` Broadcast/Interface (`rev 01`) | Deferred (optional EDAC/thermal telemetry). |
| `ff:16.0`–`ff:16.3`, `ff:16.6`–`ff:16.7`, `ff:17.0`–`ff:17.7` | 14 | Memory Controller 1 (`TA/Thermal/RAS`, `Channel TAD`, `Ch 0/1 Thermal & Error`) and DDRIO Channel `2/3` Broadcast/Interface (`rev 01`) | Deferred (optional EDAC/thermal telemetry). |
| `ff:1e.0`–`ff:1e.4`, `ff:1f.0`, `ff:1f.2` | 7 | Power Control Unit (`5 + 2 = 7`, `rev 01`) | Deferred (firmware-managed power control). |

**Total accounted PCI functions:** `18` (Tier A) `+ 6` (Bus `00` Tier B) `+ 77` (Bus `ff` Tier B) `= 101` functions.

---

## Progress Log

| Date | Item ID | Status | Evidence & Notes |
| :--- | :--- | :--- | :--- |
| 2026-12-28 | `roadmap-init` | `Created` | Initialised `driver-development` skill and indexed all 101 PCI functions from `~/lspci.log`. |
| 2026-12-28 | `layout-option-a` | `Updated` | Adopted Option A layout (`userspace/drivers/<category>/<vendor>/<device>/`) across `vanguard.toml`, skill, template, roadmap, and validator. |
| 2026-12-28 | `userspace-drivers-framework` | `In Progress` | Pre-wired `userspace/drivers/CMakeLists.txt`, root `CMakeLists.txt`, `vanguard.toml`, `_audit_external_userspace_drivers`, `Driver-only verification` in `AGENTS.md`, and `parse_lspci.py`. |
| 2026-12-28 | `i801-smbus` | `Host Verified` | Captured `00:1f.3` (`8086:8d22`, subsys `1043:8600`, `BAR0=0xfbf15000`, `BAR4=0x0580`, `IRQ 18` Pin C). Added `ExternalUserspaceDrivers` in `system.sysml`, `I801Model.sysml`, freestanding C++23 driver, `Z3`/`ESBMC`/`TLA+` proofs, `I801Test.cpp`, docs, and `vanguard.toml` wiring. Host Vanguard/QEMU pending. |
