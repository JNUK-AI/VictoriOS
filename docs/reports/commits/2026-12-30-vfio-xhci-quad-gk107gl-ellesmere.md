# Engineering Report: VFIO xHCI, Quad GK107GL, and Ellesmere

- **Date:** `2026-12-30`
- **Scope:** `13` non-report file(s), `+392` / `-43` lines (`Delta = +349` LOC)

## 1. Executive Summary

This change completes real-hardware `VFIO` bring-up across all six pass-through-capable VictoriOS drivers (`9` physical `PCIe` functions). It expands `xHCI` `BAR0` mapping to `64 kB` with `34` `DMA` pages (`136 kB`). It fixes the Kepler `MMU` `TLB` `TRIGGER` bit (`0x80000001`) and adds quad-`GK107GL` Stage-2 diagnostics. It wires `AMD` Ellesmere (`01:00.0`) into `kernel.elf` and `drv.elf` under `VICTORIOS-SMP-001-26` and `VICTORIOS-SRV-DRV-001-13` (`1,401` requirements). Full parallel CTest (`36/36`) passed in `592.56 s`.

## 2. Architectural and Behavioural Analysis

`KernelPlatformDevices.cpp` now probes `AMD` Ellesmere (`1002:67df`, `67ef`, `6fdf`), isolates it in `VT-d` domain `10`, and populates CNode slots `26`–`28`. `DriverPlatformDevices.cpp` maps `BAR5` (`256 kB`), `BAR2` (`2 MB`), and `DMA` (`16 kB`), verifies `SRBM_STATUS`, and configures the `MEC` queue. For Kepler `GK107GL`, `invalidateMmuTlb()` writes bit `31` (`TRIGGER`) and polls bit `31` clear while bit `0` (`ALL_VA`) stays set.

```mermaid
flowchart LR
    VFIO["VFIO (9 Functions)"] --> K["kernel.elf (VT-d)"]
    K --> X["xHCI 00:14.0 (64 kB BAR0)"]
    K --> G["GK107GL 05..08:00.0 (4 GPUs)"]
    K --> E["Ellesmere 01:00.0 (Domain 10)"]
    K --> A["HDA 00:1b.0 + 01:00.1"]
```

```mermaid
sequenceDiagram
    autonumber
    participant K as kernel.elf
    participant R as drv.elf
    participant G as GK107GL / Ellesmere
    K->>G: Map BARs, allocate DMA, attach VT-d
    K->>R: Mint slots 18..28 and PlatformDeviceInfo (136 B)
    R->>G: Trigger MMU TLB 0x80000001 and poll bit 31
    R->>G: Bind PFIFO runlist and Ellesmere MEC HQD
```

## 3. Mathematical and Scientific Formulation

`PlatformDeviceInfo` grows from `112 B` to `136 B` by adding one `24 B` `EllesmerePlatformSlot`:

$$
S_{\text{info}} = 112\ \text{B} + 24\ \text{B} = 136\ \text{B}
$$

The `xHCI` `DMA` pool allocates `34` `4 kB` pages (`136 kB`), leaving `32` pages after the `8 kB` ring base:

$$
B_{\text{xHCI}} = 34 \times 4\ \text{kB} = 136\ \text{kB}
$$

Diff-scale statistics across the `13` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 392 - 43 = 349, \qquad \mu_L = 33.46\ \text{LOC/file}, \qquad \sigma_L = 53.86\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for vfio-xhci-quad-gk107gl-ellesmere](figures/2026-12-30-vfio-xhci-quad-gk107gl-ellesmere-diff-profile.svg)

```mermaid
xychart-beta
    title "Live GK107GL Die Temperatures Across All Four GPUs (C)"
    x-axis ["05:00.0", "06:00.0", "07:00.0", "08:00.0"]
    y-axis "Temperature (C)" 0 --> 50
    bar [31, 33, 39, 38]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 3 | +149 | -31 | 180 |
| `kernel` | 1 | +138 | -3 | 141 |
| `models` | 3 | +58 | -0 | 58 |
| `include` | 1 | +28 | -2 | 30 |
| `(root)` | 3 | +12 | -1 | 13 |
| `.agents` | 1 | +6 | -5 | 11 |
| `verification` | 1 | +1 | -1 | 2 |

## 5. Verification Evidence

- Live `QEMU` `KVM`/`VFIO` hardware boots on `benchie` proved:
  - `xHCI` (`00:14.0`): `PCI xhci: OK`, `IOMMU VT-d: OK`, `Drv xhci: OK`.
  - Quad `GK107GL` (`05:00.0`–`08:00.0`): all four logged `boot0=0x0E7320A2`, `fifo=0`, `mmu=0x00000001`, `rl=0x00000000` (`31 °C`, `33 °C`, `39 °C`, `38 °C`).
  - `AMD` Ellesmere (`01:00.0`): `PCI ellesmere: OK`, `Drv ellesmere: OK srbm=0x20000040`, `Drv ellesmere mec: OK`.
  - `AMD` `HDMI` `HDA` (`01:00.1`): `PCI hda: OK`, `Drv hda: OK`.
- Full parallel CTest (`ctest --test-dir build -j 8 --output-on-failure`) passed `36/36` in `592.56 s`.
- Key gates: `host_coverage_check` (`23.12 s`), `test_matrix_check` (`67.10 s`), `doxygen_coverage_check` (`241.44 s`), `host_sanitisers_and_fuzz_check` (`259.61 s`), `code_standards_check` (`84.33 s`), `sysml_verify` (`325.41 s`).
- Local proofs passed: `gk107gl_proof.py` (`0.324 s`), `Gk107gl.tla` (`0.944 s`), `gk107gl_bmc.cpp` (`13.027 s` with `VANGUARD_VACUITY_PROBE`).

## 6. Risks, Limitations, and Trade-Offs

- `01:00.0` and `01:00.1` share host `IOMMU` group `58`, so `QEMU` passes them in separate invocations under `intel-iommu`.
- Five remaining drivers (`c610_ahci`, `i801`, `xeon_iio_ras`, `xeon_imc_edac`, `xeon_pcu_ras`) need a bare-metal `UEFI` boot.
- Reverting this commit restores the prior `PlatformDeviceInfo` size (`112 B`), `xHCI` sizing, and `GK107GL` `TLB` polling cleanly.
