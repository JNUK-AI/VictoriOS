# Engineering Report: Platform Drivers Ras Runtime Msi Failover

- **Date:** `2026-12-30`
- **Scope:** `59` non-report file(s), `+4630` / `-413` lines (`Delta = +4217` LOC)

## 1. Executive Summary

This change connects four platform subsystems inside VictoriOS. First, it maps read-only `ECAM` windows and binds Xeon `IIO`, `IMC`, and `PCU` `RAS` drivers with `EDAC` telemetry at `/proc/ras`. Second, it moves platform drivers into persistent `.bss` storage inside `drv.elf`. It adds `USB` Boot-`HID`, dual `EHCI`, `HDA` `PCM` audio at `/dev/audio0`, `GPU` control devices, and multi-`I210` port selection.

Third, it adds standard `PCI` `MSI` allocation with virtual indices `32..62` and hardware `Irq` capability slots `33..41`. Fourth, it extends `drv.elf` Active-Standby failover to revoke, re-grant, and re-initialise all platform devices. It also clears `HDA` `RIRBSTS` with `RIRBCTL.RINTCTL` enabled so soft-reset failover never stalls `CORB` commands. All `37/37` CTest checks pass.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (19 files, +1623/-178)"]
    Commit --> S0
    S1["include (6 files, +993/-77)"]
    Commit --> S1
    S2["models (8 files, +739/-8)"]
    Commit --> S2
    S3["kernel (11 files, +577/-119)"]
    Commit --> S3
    S4["tests (5 files, +443/-24)"]
    Commit --> S4
    S5["verification (6 files, +216/-0)"]
    Commit --> S5
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
    S4 --> Gate
    S5 --> Gate
```

```mermaid
sequenceDiagram
    autonumber
    participant Dev as Developer or Agent
    participant Git as Git Hook or CI
    participant Gate as Vanguard Verification
    Dev->>Git: Stage changes and commit message
    Git->>Gate: Classify diff and validate report
    Gate-->>Git: PASS, EXEMPT, or FAIL verdict
    Git-->>Dev: Accept or block commit
```

## 3. Mathematical and Scientific Formulation

Each `PCI` `MSI` allocation selects the lowest free index $m \in [32, 62]$, mapping to interrupt vector $v = 48 + m \in [80, 110]$. This range stays disjoint from the timer (`32`) and inter-processor interrupts (`>= 112`).

Each `HDA` `PCM` write copies at most $4096\ \text{B}$ into a cyclic ring of size $R = 4096\ \text{B}$. The write index advances by $w' = (w + 1) \bmod R$. Every `USB` descriptor step consumes at least $2\ \text{B}$ and stops after at most $64$ iterations, guaranteeing linear bounded parsing.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 4630 - 413 = 4217
$$

$$
\mu_L = 85.47\ \text{LOC/file}, \qquad \sigma_L = 119.21\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for platform-drivers-ras-runtime-msi-failover](figures/2026-12-30-platform-drivers-ras-runtime-msi-failover-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "include", "models", "kernel", "tests", "verification"]
    y-axis "Changed Lines" 0 --> 1810
    bar [1801, 1070, 747, 696, 467, 216]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 19 | +1623 | -178 | 1801 |
| `include` | 6 | +993 | -77 | 1070 |
| `models` | 8 | +739 | -8 | 747 |
| `kernel` | 11 | +577 | -119 | 696 |
| `tests` | 5 | +443 | -24 | 467 |
| `verification` | 6 | +216 | -0 | 216 |
| `(root)` | 2 | +30 | -1 | 31 |
| `.agents` | 1 | +6 | -6 | 12 |
| `docs` | 1 | +3 | -0 | 3 |

## 5. Verification Evidence

All required verification commands exited with code `0`:

- `cmake --build build`: built `93/93` targets with zero warnings under `-Werror` and `-Wthread-safety`.
- `ctest --test-dir build --output-on-failure -j 8`: `37/37` tests passed (`100%`) in `668.46 s`.
- `host_coverage_check`: passed in `24.64 s`.
- `host_sanitisers_and_fuzz_check`: passed in `262.49 s`.
- `doxygen_coverage_check`: passed in `278.29 s`.
- `sysml_verify`: passed in `321.15 s` (`1477` requirements, `594` files, `7996` symbols, `0` fan-out violations, `42` `SMT`, `88` `BMC`, `32` `TLA+`).
- `test_matrix_check`: passed in `111.00 s`.
- `code_standards_check`: passed in `61.33 s` (`0` findings).
- `ste100_style_check`, `webkit_format_check`, and `module_dag_check`: passed in `5.82 s`, `6.53 s`, and `0.41 s`.
- `qemu_fault_injection_test`, `qemu_platform_drivers_test`, `qemu_i210_net_test`, `qemu_smp4_boot_test`, `qemu_xcu_utilities_test`, and `qemu_uefi_boot_test`: passed in `31.71 s`, `13.22 s`, `8.05 s`, `5.85 s`, `5.13 s`, and `5.04 s`.
- All `22` host and component `GTest` executables passed in `0.62 s` total.

## 6. Risks, Limitations, and Trade-Offs

- `QEMU` `q35` exposes `ECAM` windows but lacks real Xeon uncore `IIO`, `IMC`, and `PCU` silicon registers; hardware validation requires a Xeon host.
- `usb_hid_bmc.cpp` proves setup-packet encoders symbolically and exercises multi-loop decoders concretely to keep `Z3` solving within `4.286 s`; full usage bounds reside in `usb_hid_proof.py`.
- `HDA` failover enables `RIRBCTL.RINTCTL` while leaving global `INTCTL` at `0`, so `RIRBSTS` clears `rirb_count` without spurious interrupts.
- Revert the single commit to roll back all four areas atomically without leaving partial capability slots or orphaned `SysML` references.
