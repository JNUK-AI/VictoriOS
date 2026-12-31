# Engineering Report: VFIO Hardware Bring-Up Timing

- **Date:** `2026-12-30`
- **Scope:** `6` non-report file(s), `+73` / `-16` lines (`Delta = +57` LOC)

## 1. Executive Summary

This change fixes two real-hardware timing defects found during `QEMU` `VFIO` bring-up of Intel C610 `EHCI` (`00:1a.0`) and `HD Audio` (`00:1b.0`). It adds bounded Ring-3 tick waits in `DriverPlatformDevices.cpp` under new leaf requirement `VICTORIOS-SRV-DRV-001-12` (`1,399` `SysML` v2 requirements). It adds `--no-e1000` to `tools/run_qemu.py` so physical Intel `I210` (`0c:00.0`) binds ahead of emulated networking. All four devices (`i210`, `ehci`, `hda`, and `gk107gl`) passed simultaneously on real silicon under Intel `VT-d`.

## 2. Architectural and Behavioural Analysis

Previously, `EHCI` held `PORTSC.PR` for `50,000` `pause` loops (under `1 ms`), failing the `50 ms` USB 2.0 reset requirement. Similarly, `HDA` read `STATESTS` immediately after `GCTL.CRST` without waiting for the `521 µs` codec link settle window. `waitDriverTicks()` yields via `sysGetTicks()` and `sysYield()` using a `5,000,000`-iteration cap to preserve bounded Ring-3 progress. `VICTORIOS-SRV-DRV-001-12` keeps `VICTORIOS-SRV-DRV-001-09` within the `10`-symbol leaf fan-out limit.

```mermaid
flowchart LR
    V["VFIO (4 Physical Devices)"] --> K["kernel.elf (VT-d)"]
    K --> N["net.elf (I210 0c:00.0)"]
    K --> R["drv.elf (DriverPlatformDevices)"]
    R --> E["EHCI 00:1a.0 (60 ms reset)"]
    R --> H["HDA 00:1b.0 (20 ms settle)"]
    R --> G["GK107GL 05:00.0"]
```

```mermaid
sequenceDiagram
    autonumber
    participant R as drv.elf
    participant T as Kernel Timer (10 ms)
    participant E as EHCI 00:1a.0
    participant H as HDA 00:1b.0
    R->>E: Assert PORTSC.PR reset
    R->>T: waitDriverTicks(6) (50..60 ms)
    R->>E: Clear PR and fetch GET_DESCRIPTOR
    R->>H: Deassert GCTL.CRST
    R->>T: waitDriverTicks(2) (10..20 ms)
    R->>H: Read STATESTS, run CORB/RIRB verb
```

## 3. Mathematical and Scientific Formulation

The kernel timer runs at `100 Hz` (`10 ms` per tick). Waiting $n$ tick edges guarantees at least $(n - 1) \times 10\ \text{ms}$ elapsed time:

$$
t_{\text{EHCI}} \ge (6 - 1) \times 10\ \text{ms} = 50\ \text{ms} = T_{\text{reset}}
$$

$$
t_{\text{HDA}} \ge (2 - 1) \times 10\ \text{ms} = 10\ \text{ms} \gg 0.521\ \text{ms}
$$

Diff-scale statistics across the `6` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 73 - 16 = 57, \qquad \mu_L = 14.83\ \text{LOC/file}, \qquad \sigma_L = 11.48\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for vfio-hardware-bringup-timing](figures/2026-12-30-vfio-hardware-bringup-timing-diff-profile.svg)

```mermaid
xychart-beta
    title "Hardware Timing Margins vs Specification Minimums (ms)"
    x-axis ["EHCI min", "EHCI wait", "HDA min", "HDA wait"]
    y-axis "Duration (ms)" 0 --> 60
    bar [50, 50, 0.521, 10]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 1 | +30 | -8 | 38 |
| `models` | 2 | +29 | -0 | 29 |
| `tools` | 1 | +8 | -3 | 11 |
| `.agents` | 1 | +5 | -4 | 9 |
| `(root)` | 1 | +1 | -1 | 2 |

## 5. Verification Evidence

- Live `QEMU` `KVM`/`VFIO` boot (`python3 tools/run_qemu.py --kvm --no-e1000 --vfio-pci 00:1b.0 --vfio-pci 00:1a.0 --vfio-pci 0c:00.0 --vfio-pci 05:00.0`) logged `PCI i210/igb: OK`, `PCI ehci: OK`, `PCI hda: OK`, `PCI gk107gl: OK`, `IOMMU VT-d: OK`, `Net i210: OK`, `Drv ehci: OK`, `Drv hda: OK`, and `Drv gk107gl: OK`.
- Targeted CTest (`7/7`) passed in `104.80 s` (`qemu_uefi_boot_test`, `qemu_i210_net_test`, `qemu_platform_drivers_test`, `webkit_format_check`, `ste100_style_check`, `module_dag_check`, `code_standards_check`).
- Full parallel CTest (`ctest --test-dir build -j 8 --output-on-failure`) passed `35/36` tests in `362.97 s` (`sysml_verify` hit a transient Vanguard parallel-`TLC` `/tmp/*.tla` race).
- Retrying `ctest --test-dir build --output-on-failure -R '^sysml_verify$'` passed `1/1` in `310.60 s`, completing `36/36` verified gates.

## 6. Risks, Limitations, and Trade-Offs

- `waitDriverTicks()` rounds up to `10 ms` tick boundaries and adds roughly `70 ms` total boot time on `EHCI` plus `HDA`.
- Parallel `TLC` invocations in Vanguard `dbea860` share `/tmp` unless `-Djava.io.tmpdir={tmpdir}` is passed in `_build_tlc_command()`. That upstream fix lies outside this commit.
- `Drv gk107gl fifo: OK` and secondary `GRID` `K1` GPUs (`06:00.0`–`08:00.0`) remain follow-up bring-up items.
- Reverting this commit cleanly restores the prior timing loops, `run_qemu.py`, and `host-hardware-roadmap.md`.
