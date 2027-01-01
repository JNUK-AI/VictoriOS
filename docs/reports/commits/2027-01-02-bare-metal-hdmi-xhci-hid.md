# Engineering Report: Bare Metal Hdmi Xhci Hid

- **Date:** `2027-01-02`
- **Scope:** `34` non-report file(s), `+2247` / `-168` lines (`Delta = +2079` LOC)

## 1. Executive Summary

This change enables bare-metal VictoriOS boot on the Xeon E5 v4 `benchie` host over RX 480 HDMI with a wireless Logi Bolt keyboard.
The patch raises Graphics Output Protocol (`GOP`) framebuffer limits to `64 MB` and adds bounded fallback mode selection.
It fixes Polaris Display and Control Engine (`DCE`) 11.2 register offsets, adds active pipe probing, and maps `BAR0` video memory in capability slot `42`.
It mirrors `drv.elf` boot progress to HDMI, makes `blk.elf` fail softly without storage, and adds `USBLEGSUP` handoff for `xHCI` and `EHCI`.
It routes Intel Wellsburg `USB` ports to `xHCI` and adds native `xHCI` Boot-`HID` keyboard polling with UK `ISO` punctuation and `Cmd` diagnostics triggers.

Review fixes bound `DCBAA` slot indexing, prevent `GOP` and `EHCI` integer wraparound, fail closed on halted endpoints, and validate `EHCI` configuration headers.
`Vt100Terminal` now places hot cursor metadata before `m_cells` so write-protected page-fault injection reliably traps on every console write.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (16 files, +1532/-106)"]
    Commit --> S0
    S1["tests (3 files, +200/-0)"]
    Commit --> S1
    S2["models (3 files, +147/-2)"]
    Commit --> S2
    S3["include (4 files, +113/-14)"]
    Commit --> S3
    S4["kernel (3 files, +91/-9)"]
    Commit --> S4
    S5["boot (1 files, +81/-10)"]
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

The framebuffer geometry check avoids 64-bit multiplication overflow before clamping oversized firmware reports:

$$
0 < p \cdot h \le \frac{64 \times 1024^2}{4} = 16\,777\,216\ \text{pixels}
$$

Each `xHCI` Device Context Base Address Array (`DCBAA`) index is statically bounded to $0 < s < 128$, keeping writes below the Command Ring at offset `1024 B`.
Every `EHCI` extended capability walk checks `0x40 <= off <= 0xF8` so reading `USBLEGCTLSTS` at `off + 4` cannot wrap an 8-bit offset.
`DCE` 11.2 primary surface flips write `SurfHigh` before `SurfLow` under `GRPH_UPDATE_LOCK` and bound polling to `PollLimit`.
The `xHCI` extended capability walk bounds iterations to `16`, and `EHCI` hardware register polls cap iterations at `200000`.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 2247 - 168 = 2079
$$

$$
\mu_L = 71.03\ \text{LOC/file}, \qquad \sigma_L = 114.83\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for bare-metal-hdmi-xhci-hid](figures/2027-01-02-bare-metal-hdmi-xhci-hid-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "tests", "models", "include", "kernel", "boot"]
    y-axis "Changed Lines" 0 --> 1640
    bar [1638, 200, 149, 127, 100, 91]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 16 | +1532 | -106 | 1638 |
| `tests` | 3 | +200 | -0 | 200 |
| `models` | 3 | +147 | -2 | 149 |
| `include` | 4 | +113 | -14 | 127 |
| `kernel` | 3 | +91 | -9 | 100 |
| `boot` | 1 | +81 | -10 | 91 |
| `tools` | 1 | +68 | -16 | 84 |
| `.agents` | 1 | +12 | -10 | 22 |
| `docs` | 1 | +2 | -1 | 3 |
| `(root)` | 1 | +1 | -0 | 1 |

## 5. Verification Evidence

All builds, unit tests, proofs, coverage gates, and Quick Emulator (`QEMU`) checks passed after the final review edits:

- `cmake --build build`: exit `0` (`53/53` targets rebuilt cleanly; `EfiMain.cpp` `799` lines, `DriverPlatformDevices.cpp` `798` lines, `DriverMain.cpp` `791` lines).
- `./build/victorios_host_tests`: exit `0` (`552/552` tests passed).
- `./build/userspace/drivers/usb/generic/xhci/xhci_tests`: exit `0` (`4/4` tests passed).
- `./build/userspace/drivers/usb/generic/ehci/ehci_tests`: exit `0` (`2/2` tests passed).
- `./build/userspace/drivers/gpu/amd/ellesmere/ellesmere_tests`: exit `0` (`7/7` tests passed).
- `Z3` and `ESBMC` proofs passed for `xhci`, `ehci`, and `ellesmere`, with vacuity probes failing as expected.
- `host_coverage_check`: exit `0` (`28.82 s`).
- `webkit_format_check`, `ste100_style_check`, `module_dag_check`, and `code_standards_check`: exit `0` (verified in host and container `pre-commit` hook).
- `qemu_uefi_boot_test`: exit `0` (`17.98 s`).
- `qemu_platform_drivers_test`: exit `0` (`13.67 s`; confirmed `[VICTORIOS] Drv xhci kbd: OK port=04 slot=01 ep=81`).
- `syster` validation, `@NormativeRef`, traceability, and proof hygiene: exit `0` (`80` models, `1750/1750` requirements cited).
- Rebased onto `jervis`, this change wires `DriverXhciHid.cpp` in `cmake/CoreUserspace.cmake` and extracts `boot/uefi/EfiGop.cpp` in `cmake/Bootloader.cmake`.
- It moves five VT-d helpers to `kernel/KernelPlatformIrqRas.cpp` and clears `ellesmereFrames[3]` when VT-d fails closed.
- It serialises voted network quarantine teardown in `kernel/KernelVotedIpcLifecycle.cpp` so pending masks clear only after hardware-owner promotion.
- It caps read-only page registration under mixed EDAC policies in kernel/KernelEdac.cpp so larger .text segments never starve writable data pages.
- Bare-metal verification on `benchie`: booted to `victorios#` over RX 480 HDMI with Logi Bolt keyboard input and Bosun overlay working.

## 6. Risks, Limitations, and Trade-Offs

- The `xHCI` Boot-`HID` driver currently binds the first root-port keyboard without traversing external `USB` hubs.
- Logitech receivers in Windows mode emit `GUI` from `opt` and `Alt` from `cmd`; press `Fn + O` for `3 s` to switch to Mac mode.
- The `benchie` host uses Debian 13 binaries that differ from Fedora hashes in `verification/toolchain.lock`; full container CI runs in `pre-push`.
- Rollback requires reverting this commit on `bare-metal`; no persistent disk format changes were introduced.
