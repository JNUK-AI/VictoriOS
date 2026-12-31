# Engineering Report: NVIDIA GK107GL VFIO wiring and Stage-2 PFIFO

- **Date:** `2026-12-30`
- **Scope:** `25` non-report file(s), `+1061` / `-19` lines (`Delta = +1042` LOC)

## 1. Executive Summary

This change wires the `NVIDIA` `GK107GL` `GRID` `K1` driver into `kernel.elf`, `drv.elf`, and `QEMU` `VFIO` passthrough. It also adds Stage-2 `RAMIN`, `PDE`, and `PFIFO` channel and runlist encoding in `Gk107glFifo.hpp` and `Gk107glMm.cpp`. Up to four GPUs attach behind Intel `VT-d` domains `6`–`9` with isolated `BAR0` and `64 kB` `DMA` pools. All `36/36` CTest gates passed (`2,586.91 s`, `1,398` `SysML` v2 requirements, `0` orphans). A live `QEMU` `KVM` `VFIO` boot on physical `05:00.0` logged `PCI gk107gl: OK` and `Drv gk107gl: OK`.

## 2. Architectural and Behavioural Analysis

The microkernel probes up to four `GK107GL` devices (`10de:0ff2`, `0ffa`, `0ffe`), creates `VT-d` domains, and populates `drv.elf` CNode slots `18`–`25`. `DriverPlatformDevices.cpp` maps each `16 MB` `BAR0` and `64 kB` `DMA` pool inside the shared Ring-3 window. It probes `PROM` `VBIOS` headers at `BAR0 + 0x300000` and invokes Stage-2 `PFIFO` setup. `tools/run_qemu.py` adds `--vfio-pci <BDF>` and enables `intel-iommu` `caching-mode=on` automatically when passthrough is active.

```mermaid
flowchart LR
    VFIO["QEMU VFIO (05..08:00.0)"] --> K["KernelPlatformDevices (VT-d, CNode 18..25)"]
    K --> D["DriverPlatformDevices (BAR0, DMA, PROM)"]
    D --> Drv["Gk107glDriver"]
    Drv --> Mm["Gk107glMm (PDE, PRAMIN)"]
    Drv --> Fifo["Gk107glFifo (RAMIN, RAMFC, PFIFO)"]
```

```mermaid
sequenceDiagram
    autonumber
    participant K as kernel.elf
    participant V as Intel VT-d
    participant R as drv.elf
    participant G as GK107GL BAR0
    K->>V: Create domains 6..9 and map 64 kB DMA
    K->>R: Mint BAR0 and DMA caps into slots 18..25
    R->>G: Read PMC BOOT_0, PTHERM, and 256 B PROM
    R->>G: Write PDE, RAMIN, and PFIFO runlist
```

## 3. Mathematical and Scientific Formulation

Each `GPU` index $i \in \{0, 1, 2, 3\}$ maps a `16 MB` `BAR0` aperture and a `64 kB` `DMA` pool inside `[0x0000700008000000, 0x000070000C610000)` using stride `0x01200000`:

$$
V_{\text{BAR0}}(i) = \text{0x0000700008000000} + i \times \text{0x01200000}, \qquad V_{\text{DMA}}(i) = V_{\text{BAR0}}(i) + \text{0x01000000}
$$

For any `4 kB`-aligned 40-bit small page-table address $p$, the `KeplerPde` encoder stores `p >> 8` inside `word1[31:4]`:

$$
\text{decode}(\text{encode}(p, s, t)) = \bigl(((p \gg 8) \mathbin{\&} \text{0xFFFFFFF0}) \ll 8\bigr) = p
$$

For any `4 kB`-aligned 40-bit `RAMIN` address $r$ and target bits $b \in \{0, 2, 3\}$, `PFIFO` channel control encodes:

$$
\text{word0}(r, b) = (1 \ll 31) \mathbin{|} (b \ll 28) \mathbin{|} \bigl((r \gg 12) \mathbin{\&} \text{0x0FFFFFFF}\bigr)
$$

Diff-scale statistics across the `25` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 1061 - 19 = 1042, \qquad \mu_L = 43.20\ \text{LOC/file}, \qquad \sigma_L = 56.79\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

Each `GPU` uses `16,384 kB` of `BAR0` `MMIO`, a `64 kB` host `DMA` pool, and `16 kB` of `VRAM` control tables (`RAMIN`, `PDB`, `PT`, runlist).

![Subsystem diff profile for gk107gl-vfio-and-stage2-pfifo](figures/2026-12-30-gk107gl-vfio-and-stage2-pfifo-diff-profile.svg)

```mermaid
xychart-beta
    title "Per-GPU Host DMA and VRAM Table Footprint (kB)"
    x-axis ["DMA pool", "RAMIN", "PDB", "PT", "Runlist"]
    y-axis "Size (kB)" 0 --> 70
    bar [64, 4, 4, 4, 4]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 13 | +777 | -11 | 788 |
| `kernel` | 1 | +151 | -1 | 152 |
| `models` | 3 | +58 | -0 | 58 |
| `include` | 1 | +30 | -3 | 33 |
| `tools` | 1 | +25 | -1 | 26 |
| `(root)` | 3 | +13 | -1 | 14 |
| `docs` | 1 | +4 | -0 | 4 |
| `.agents` | 1 | +2 | -1 | 3 |
| `verification` | 1 | +1 | -1 | 2 |

## 5. Verification Evidence

Full verification (`ctest --test-dir build --output-on-failure -V`) exited `0` with `36/36` tests passed in `2,586.91 s`:

- `host_unit_tests`: `0.25 s` (`446` tests, `80` suites).
- `qemu_uefi_boot_test`, `qemu_smp4_boot_test`, `qemu_xcu_utilities_test`, `qemu_i210_net_test`, `qemu_platform_drivers_test`: `4.91 s`, `5.94 s`, `5.02 s`, `4.57 s`, `5.29 s`.
- `webkit_format_check` (`5.84 s`), `doxygen_coverage_check` (`253.21 s`), `ste100_style_check` (`4.97 s`), `module_dag_check` (`0.40 s`), `code_standards_check` (`79.23 s`).
- `host_coverage_check` (`178.84 s`), `host_sanitisers_and_fuzz_check` (`758.16 s`), `test_matrix_check` (`219.51 s`), `sysml_verify` (`1,060.44 s`).
- `gk107gl_tests`: `0.01 s`; `Z3` (`0.36 s`), `TLA+` (`0.957 s`), and `ESBMC` (`21.492 s` with `VANGUARD_VACUITY_PROBE`) passed with `1,398` requirements and `0` orphans.

Post-patch `tools/run_qemu.py` (`caching-mode=on`) passed `qemu_uefi_boot_test` (`5.31 s`), `code_standards_check` (`92.43 s`), and `build_qemu_command` assertions.

Live hardware boot (`sudo python3 tools/run_qemu.py --kvm --vfio-pci 05:00.0`) on `GRID` `K1` `05:00.0` logged:

- `[VICTORIOS] PCI gk107gl: OK`
- `[VICTORIOS] IOMMU VT-d: OK`
- `[VICTORIOS] Drv gk107gl: OK`

## 6. Risks, Limitations, and Trade-Offs

- On the live `05:00.0` boot, `Drv gk107gl fifo: OK` did not yet print. Stage-2 `PFIFO` status telemetry and timeout diagnosis remain follow-up work.
- Full shader or compute execution still needs `VBIOS` `DEVINIT` (for secondary GPUs `06:00.0`–`08:00.0`), `PGRAPH` Falcon microcode, and a `256 B` `QMD`.
- Host `VFIO` runs require Intel `VT-d` enabled in firmware, `intel_iommu=on`, `/dev/vfio/<group>` access, and sufficient `memlock` quota.
- Non-passthrough `QEMU` runs omit `caching-mode=on` to keep default `intel-iommu` behaviour unchanged.
- Reverting this commit cleanly restores the pre-wiring kernel, `drv.elf`, and `run_qemu.py` state without breaking `i801`, `xHCI`, `EHCI`, or `HDA`.
