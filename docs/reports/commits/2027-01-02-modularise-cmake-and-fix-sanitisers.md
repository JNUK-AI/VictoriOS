# Engineering Report: Modularise CMake Build, Enforce File-Length Gate, and Fix Sanitiser Suite

- **Date:** `2027-01-02`
- **Scope:** Root `CMakeLists.txt`, `11` `cmake/*.cmake` modules, `tools/cmake_audits.py`, `tools/victorios_verify_hooks.py`, `models/sysml/`, `tests/ci/`, `kernel/KernelPlatformIrqRas.cpp`, `userspace/libs/lineedit/src/Frecency.cpp`, `vanguard.toml`, and `tools/vanguard` submodule (`6920aec`)

## 1. Executive Summary

This commit splits the monolithic `2713`-line root `CMakeLists.txt` into a `19`-line orchestrator and `11` focused modules under `cmake/`.
It adds `tools/cmake_audits.py` to reject any project CMake file above `800` lines, ban `clean-allow` suppressions, and enforce CMake `3.25` compatibility.
It wires those audits into `post_traceability_audit` and `extra_sysml_audits`, backed by `VICTORIOS-CI-001-03` in `SysML` v2 and `cmake_audits_test`.
It also fixes pre-existing `host_sanitisers_and_fuzz_check` failures by setting its working directory to `${CMAKE_SOURCE_DIR}`, ignoring Fedora 44 C++ header paths, and removing unsigned overflow in `saturatingAge`.

## 2. Architectural and Behavioural Analysis

Each subsystem now owns one cohesive CMake module while preserving every target name, compiler flag, link command, archive membership, and CTest property.
`cmake/Libc.cmake` adds fail-closed duplicate-stem guards for static and position-independent object names without renaming existing outputs.
`cmake/ToolchainAndPreflight.cmake` restores `/usr/local/opt` Homebrew lookup paths for Intel macOS alongside `/opt/homebrew/opt`.
`tools/cmake_audits.py` strips whole-line comments, fails closed on missing `cmake_minimum_required`, and prunes only repo-relative `external` and `tools/vanguard` plus detected build directories.
`unit_all` and `integration_qemu_smp4` cap CTest workers at `8` to match `tools/ci_container.py` and prevent `2x` Tiny Code Generator (TCG) oversubscription.
`deferBroadcastPeerMce` defers zero-code broadcast peers so the faulting CPU logs the primary `#MC` syndrome.

```mermaid
flowchart LR
    Root["CMakeLists.txt (19 lines)"]
    Opts["OptionsAndPostures & Toolchain"]
    Core["HostTests, Bootloader & Kernel"]
    User["CoreUserspace, Libc & DynamicLoader"]
    Img["ImagesAndSpecs & Benchmarks"]
    Tests["TestingAndGates.cmake (263 lines)"]
    Audit["tools/cmake_audits.py (800-line cap)"]
    Hooks["victorios_verify_hooks.py"]
    Root --> Opts
    Root --> Core
    Root --> User
    Root --> Img
    Root --> Tests
    Audit --> Hooks
    Audit --> Tests
```

```mermaid
sequenceDiagram
    autonumber
    participant CTest as CTest Runner
    participant San as host_sanitisers_and_fuzz_check
    participant Lib as Frecency.cpp
    participant Aud as cmake_audits.py
    CTest->>San: Run with WORKING_DIRECTORY set to source root
    San->>Lib: Execute lineedit_asan_tests under UBSan
    Lib-->>San: Compute age without unsigned overflow
    CTest->>Aud: Execute cmake_audits_test unit gate
    Aud-->>CTest: Verify 44 project CMake files pass cap
```

## 3. Mathematical and Scientific Formulation

Across `12` top-level CMake files, total build-definition length drops from `2713` lines to `2241` lines:

$$
\Delta L = L_{\text{new}} - L_{\text{old}} = 2241 - 2713 = -472\ \text{lines} \quad (-17.4\%)
$$

The largest module (`cmake/Libc.cmake`) stays well below the `CC-009` limit of `800` lines:

$$
\max_{m \in \mathcal{M}} |m| = 362 < 800 \implies \text{headroom} = 438\ \text{lines}
$$

For `nowSeconds` $a \ge 0$ and `lastVisitSeconds` $b < 0$ in `saturatingAge`, shifting $b$ by $1$ avoids signed and unsigned overflow:

$$
a - b = a + \bigl(-(b + 1) + 1\bigr) \le (2^{63} - 1) + 2^{63} = 2^{64} - 1
$$

## 4. Quantitative Findings and Visualisations

```mermaid
xychart-beta
    title "CMake File Line Counts vs 800-Line Limit"
    x-axis ["Root", "Bench", "Tool", "Boot", "Host", "Opts", "Kernel", "Images", "Gates", "DynXcu", "User", "Libc"]
    y-axis "Lines" 0 --> 800
    bar [19, 59, 65, 106, 118, 163, 225, 232, 263, 274, 355, 362]
```

| File | Lines | Cap Margin | Primary Scope |
| :--- | ---: | ---: | :--- |
| `CMakeLists.txt` | 19 | 781 | Project setup and ordered includes |
| `cmake/Benchmarks.cmake` | 59 | 741 | Reliability preset benchmark targets |
| `cmake/ToolchainAndPreflight.cmake` | 65 | 735 | Toolchain lookup, preflight, and Doxygen |
| `cmake/Bootloader.cmake` | 106 | 694 | `BOOTX64.EFI` object helper and link |
| `cmake/HostTests.cmake` | 118 | 682 | `victorios_host_tests` executable |
| `cmake/OptionsAndPostures.cmake` | 163 | 637 | Posture, security, EDAC, and Iron Duke options |
| `cmake/Kernel.cmake` | 225 | 575 | Looped `.S`, `MemoryOps.cpp`, and `kernel.elf` |
| `cmake/ImagesAndSpecs.cmake` | 232 | 568 | `os_spec.json`, `ramdisk.tar`, and disk images |
| `cmake/TestingAndGates.cmake` | 263 | 537 | CTest suites, Vanguard gates, and macOS env |
| `cmake/DynamicLoaderAndXcu.cmake` | 274 | 526 | `ld-victorios.so`, `libc.so`, and `xcu.elf` |
| `cmake/CoreUserspace.cmake` | 355 | 445 | Ring-3 server ELFs and `add_user_elf()` |
| `cmake/Libc.cmake` | 362 | 438 | Deduplicated `libc.a`, `libm.a`, and `libc_pic.a` |

## 5. Verification Evidence

| Check (Fedora 44 Podman Container) | Result | Notes |
| :--- | :--- | :--- |
| Initial full container CTest | `62/63 PASS` | `388.37 s`; only `host_sanitisers_and_fuzz_check` failed on fixture cwd |
| `host_sanitisers_and_fuzz_check` (re-run) | `PASS` | `224.27 s`; all `33` ASan/UBSan suites and `16` fuzz targets green |
| `webkit_format_check` (re-run) | `PASS` | `2.56 s`; `897` files formatted cleanly |
| `code_standards_check` (re-run) | `PASS` | `5.86 s`; `python=122`, `cpp=546`, `findings=0` |
| `lineedit_tests`, `wsbc_tests`, `diagram_tests`, `ci_container_test` | `PASS` | All targeted unit suites green after fixes |
| `cmake_audits.py` and `post_traceability_audit` | `PASS` | `44` project CMake files verified (`max 800 lines`) |
| `sysml_verify` and `test_matrix_check` | `PASS` | `15.62 s` and `195.66 s` inside pinned container |
| `pre-push` hook suite | `ACTIVE` | Runs containerised `sanitisers`, `coverage`, `doxygen`, and `sysml-verify` on push |

## 6. Risks, Limitations, and Trade-Offs

- Adding `*/include/c++/*` to `unsigned_overflow_ignorelist` suppresses GCC 16 standard-library header noise while preserving checks on project sources.
- Keeping existing `static_*.o` and `pic_*.o` filenames avoids churn in downstream rules. If names collide, duplicate-stem guards fail closed.
- Reverting this commit restores the monolithic `CMakeLists.txt`, removes `tools/cmake_audits.py`, and reintroduces the sanitiser working-directory failure.
