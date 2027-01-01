# Engineering Report: Macos Arm64 Cross Platform Support

- **Date:** `2026-12-31`
- **Scope:** `27` non-report file(s), `+274` / `-174` lines (`Delta = +100` LOC)

## 1. Executive Summary

This change enables native macOS `arm64` host builds and cross-platform tooling across `27` files on merged `jervis` (`472c3f0`) while keeping Linux behaviour unchanged. It replaces hard-coded Linux executable paths in `CMakeLists.txt`, `vanguard.toml`, `tools/`, and `tests/qemu/` with dynamic lookup and Homebrew fallbacks. It also fixes a `2`-byte stack over-read in `PrintfScanf.hpp` on `64`-bit `long double` hosts and resolves `arm64` compile errors across drivers, libraries, and host tests. All `479` targets, `22/22` unit tests, coverage, sanitisers, `module_dag_check`, `STE-100`, `6/6` QEMU suites, and `6/6` non-`ctest` matrix gates pass natively on macOS.

## 2. Architectural and Behavioural Analysis

Previously, build files and Python scripts assumed fixed Linux paths such as `/usr/bin/clang++`, `/usr/bin/ar`, `/usr/bin/ld.lld`, and Fedora OVMF directories. Freestanding flags also omitted `-nostdinc++`, causing Homebrew `clang` `23` to pull host `libc++` headers into freestanding builds. On `arm64`, `PrintfScanf.hpp` read an `80`-bit extended float even when `sizeof(long double) == 8`, and `X8664Kernels.cpp` contained recursive unqualified calls.

The fix adds dynamic executable lookup, explicit `-nostdinc++` and `--target=x86_64-unknown-none-elf` flags, and portable `#if` guards. It leaves `verification/toolchain.lock`, `containers/ci/image.json`, `tools/ci_container.py`, and `tools/vanguard` untouched.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["tools (7 files, +109/-23)"]
    Commit --> S0
    S1["userspace (6 files, +5/-119)"]
    Commit --> S1
    S2["(root) (2 files, +94/-11)"]
    Commit --> S2
    S3["tests (11 files, +58/-16)"]
    Commit --> S3
    S4["include (1 files, +8/-5)"]
    Commit --> S4
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
    S4 --> Gate
```

```mermaid
sequenceDiagram
    autonumber
    participant Dev as Developer Host
    participant CMake as CMake and Scripts
    participant Tools as Tool Resolution
    participant Gate as Verification Gates
    Dev->>CMake: Configure build or run QEMU test
    CMake->>Tools: Search PATH, .cache/verify-tools, and Homebrew
    Tools-->>CMake: Return clang, lld, OVMF, and disk tool paths
    CMake->>Gate: Execute host tests, QEMU, and Vanguard checks
    Gate-->>Dev: Report PASS verdict across platforms
```

## 3. Mathematical and Scientific Formulation

The `emitPrintfHexFloat` helper avoids out-of-bounds reads by selecting the extended-precision path only when `sizeof(long double)` is at least `16` bytes:

$$
B_{\text{rd}}(S_{\text{ld}}) = \begin{cases} 16 & S_{\text{ld}} \ge 16 \\ 8 & S_{\text{ld}} < 16 \end{cases}
$$

When $S_{\text{ld}} < 16$, the helper casts the value to `double` before formatting. With $S_{\text{ld}} = 8$ on macOS `arm64`, the old path over-read by $10 - 8 = 2\ \text{bytes}$ when inspecting extended-float payload words.

Diff-scale statistics across the `27` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 274 - 174 = 100
$$

$$
\mu_L = 16.59\ \text{LOC/file}, \qquad \sigma_L = 17.50\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for macos-arm64-cross-platform-support](figures/2026-12-31-macos-arm64-cross-platform-support-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["tools", "userspace", "(root)", "tests", "include"]
    y-axis "Changed Lines" 0 --> 140
    bar [132, 124, 105, 74, 13]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `tools` | 7 | +109 | -23 | 132 |
| `userspace` | 6 | +5 | -119 | 124 |
| `(root)` | 2 | +94 | -11 | 105 |
| `tests` | 11 | +58 | -16 | 74 |
| `include` | 1 | +8 | -5 | 13 |

| Verification Check (Native macOS `arm64`) | Exit Code | Wall Time (s) | Result |
| :--- | ---: | ---: | :--- |
| `cmake --build build` (`479` targets) | `0` | `19.00` | `PASS` |
| `ctest -L unit` (`22/22`) | `0` | `7.89` | `PASS` |
| `host_coverage_check` | `0` | `25.80` | `PASS` |
| `host_sanitisers_and_fuzz_check` | `0` | `100.95` | `PASS` |
| `module_dag_check` | `0` | `0.19` | `PASS` |
| `qemu_uefi_boot_test` | `0` | `7.07` | `PASS` |
| `qemu_smp4_boot_test` | `0` | `7.11` | `PASS` |
| `qemu_xcu_utilities_test` | `0` | `4.87` | `PASS` |
| `qemu_fault_injection_test` | `0` | `55.79` | `PASS` |
| `qemu_i210_net_test` | `0` | `9.11` | `PASS` |
| `qemu_platform_drivers_test` | `0` | `15.42` | `PASS` |

## 5. Verification Evidence

- Native macOS configure and build with Homebrew `clang` `23.1.8` and `-DVICTORIOS_SKIP_ENV_CHECK=ON` exited `0` across all `479` targets in `19 s`.
- Native `ctest -L unit` (`22/22`, `7.89 s`), `host_coverage_check` (`25.80 s`), `host_sanitisers_and_fuzz_check` (`100.95 s`), and `module_dag_check` (`0.19 s`) exited `0`.
- Native `ste100` passed across `794` files and `49416` sentences.
- Native QEMU suites exited `0` (`6/6`) in `99.39 s`, covering UEFI boot, SMP-4, `89` XCU utilities, live fault injection, I210, and platform drivers.
- Non-`ctest` `test_matrix` disciplines exited `0` (`6/6`): `performance_host_budget` (`494` tests, `0.66 s`), `security_static_scan` (`452` files, `0.35 s`), `resilience_fault_paths` (`135` tests, `0.10 s`), `usability_qemu_cli` (`0.17 s`), `accessibility_qemu_cli` (`0.16 s`), and `accessibility_svg_diagrams` (`0.01 s`).
- `clang-format --dry-run --Werror` passed on all `12` edited C++ files, and Python clean-code reported `0` findings on all `13` edited scripts.
- `tests/qemu/test_fault_injection.py` stays within the `800`-line limit (`799` lines).
- `verification/toolchain.lock` remains pinned to upstream Linux hashes and is excluded from this commit.

## 6. Risks, Limitations, and Trade-Offs

- On `64`-bit `long double` hosts such as macOS `arm64`, `%La` formats values through `double` instead of `80`-bit extended precision. Freestanding `x86_64` builds and Linux hosts retain the full `80`-bit path.
- `vanguard.toml` resolves `clang++`, `g++`, `gcov`, and `doxygen` via `PATH` rather than `/usr/bin/`. Standard Linux hosts resolve identical system binaries.
- `tools/vanguard/vanguard/proofs.py` uses `RLIMIT_AS`, which macOS rejects, so full `sysml-verify` runs require Linux or the local `linux/amd64` Podman container.
- `Zen3` `#else` stubs removed dead unpacked variables without changing `AVX2` code paths.
- Reverting this commit restores the original Linux-only paths and compiler flag lists cleanly.
