# Engineering Report: Fix Platform Drivers Review Findings

- **Date:** `2026-12-30`
- **Scope:** `28` non-report file(s), `+850` / `-151` lines (`Delta = +699` LOC)

## 1. Executive Summary

This commit resolves all nine correctness and bug findings from the post-commit review of `61c5268`.
The fixes cover multi-port `I210` discovery, `PCI` `MSI` offset bounds, and `MSI` acknowledgement without an active `IOAPIC`.
The patch also hardens `/dev/audio0` and `/dev/gpu*` privilege checks, virtual device metadata, and per-open-description `GPU` replies.
It keeps `EHCI` running after probe, arms non-blocking periodic Boot-`HID` polling, and prevents `IMC` corrected-error double counting.
Finally, `HdaPcmEngine` aligns stereo `S16_LE` frames to 4 bytes and silences the ring after completion drain.
All `37` CTest gates pass across host tests, static analysis, formal proofs, and `QEMU` integration runs.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["userspace (13 files, +622/-129)"]
    Commit --> S0
    S1["models (2 files, +87/-0)"]
    Commit --> S1
    S2["tests (4 files, +52/-2)"]
    Commit --> S2
    S3["include (4 files, +31/-8)"]
    Commit --> S3
    S4["kernel (4 files, +25/-12)"]
    Commit --> S4
    S5["verification (1 files, +33/-0)"]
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

For `PcieMsiEncoder::programPciMsi`, let `c` be the capability offset and `n` be the required byte width:

$$
n = 12 + 4 \cdot b_{64} + 4 \cdot b_{\text{mask}}, \qquad 64 \le c \land c + n \le 256
$$

Every accessed register offset `c + k` for `k` in `{0, 4, 8, 12, 16}` remains strictly within `[0x40, 0xFC]`.
No 8-bit truncation wraps into configuration header bytes `0x00..0x0C`.

For `VRAM` bump allocation, let `b = max(nextOff, 0x01000000)` and `a = (max(r, 4096) + 4095) & ~4095`:

$$
b < L_{\text{vram}} \land a \le L_{\text{vram}} - b \implies b + a \le L_{\text{vram}}
$$

The allocator preserves the `16 MB` reserved region (`0x00800000..0x00A00000`) and prevents 64-bit integer wraparound.

For `EDAC` hardware `CE` forwarding, kernel counter `C` updates monotonically under bounded compare-exchange:

$$
C' = \max(C, C_{\text{total}})
$$

Replaying cumulative hardware register totals after `drv.elf` failover therefore adds zero duplicate errors.
Periodic `EHCI` Boot-`HID` polling checks one `qTD` token per slot in `O(1)` time without blocking spin loops.
`HdaPcmEngine` preserves `(m_writeOffset mod 4) = 0` across arbitrary write lengths via a 4-byte staging buffer.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 850 - 151 = 699
$$

$$
\mu_L = 35.75\ \text{LOC/file}, \qquad \sigma_L = 48.71\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for fix-platform-drivers-review-findings](figures/2026-12-30-fix-platform-drivers-review-findings-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["userspace", "models", "tests", "include", "kernel", "verification"]
    y-axis "Changed Lines" 0 --> 760
    bar [751, 87, 54, 39, 37, 33]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `userspace` | 13 | +622 | -129 | 751 |
| `models` | 2 | +87 | -0 | 87 |
| `tests` | 4 | +52 | -2 | 54 |
| `include` | 4 | +31 | -8 | 39 |
| `kernel` | 4 | +25 | -12 | 37 |
| `verification` | 1 | +33 | -0 | 33 |

## 5. Verification Evidence

- `cmake --build build`: exit `0`, rebuilt `kernel.elf`, `drv.elf`, `net.elf`, `posix.elf`, `victorios_host_tests`, and `hda_tests`.
- `./build/victorios_host_tests --gtest_filter='PcieEcamTest.*:*Vfs*'`: exit `0`, `17/17` passed in `0.087 s`.
- `./build/userspace/drivers/audio/generic/hda/hda_tests`: exit `0`, `5/5` passed in `0.001 s`.
- `.cache/verify-tools/z3-venv/bin/python verification/smt/pcie_ecam_proof.py`: exit `0`, `10/10` proof and non-vacuity checks passed.
- `python3 tools/vanguard/vanguard.py code-standards . build`: exit `0`, `findings=0` (`python=61`, `cpp=378`).
- `ctest --test-dir build --output-on-failure -j 8`: `36/37` passed in `419.69 s` (only `sysml_verify` flagged dual-file leaf `VICTORIOS-SRV-DRV-001-24`).
- `ctest --test-dir build --output-on-failure -R '^doxygen_coverage_check$'`: exit `0`, passed in `260.27 s`.
- `ctest --test-dir build --output-on-failure -R '^(ste100_style_check|sysml_verify)$'`: exit `0`, `ste100_style_check` `5.24 s`, `sysml_verify` `422.40 s`.
- `python3 tests/qemu/test_i210_net.py build`: exit `0`, verified `port: 0/2` and `port: 1/2`.
- `python3 tests/qemu/test_platform_drivers.py build`: exit `0`, verified `SMP-4` failover, character device nodes, `EHCI`, and `/proc/ras`.
- Note: `code_standards_check` and all other `34` suites passed in the prior full run; only `VICTORIOS-SRV-DRV-001-24` changed afterward.

## 6. Risks, Limitations, and Trade-Offs

- `EHCI` periodic Boot-`HID` assumes a direct device at address `1` after root-port reset; hubs remain deferred.
- If a device halts its periodic `qTD`, `pollEhciPeriodicHidSlot` unlinks the queue head cleanly without stalling `drv.elf`.
- `GpuFdSlot` holds at most `32` concurrent open `GPU` file descriptions and returns `EMFILE` when full.
- `VRAM` allocation uses a monotonic bump pointer; freeing individual handles does not reclaim address space yet.
- `HdaPcmEngine` zeroes the `4 kB` ring on the final `BCIS` drain; partial trailing bytes stay staged until the next write.
- File lengths stay within `800` lines (`PosixHelpers.cpp` at `799`, `DriverPlatformDevices.cpp` at `786`).
- Reversion uses `git revert` on this single self-contained commit without altering `tools/vanguard` or `lspci.log`.
