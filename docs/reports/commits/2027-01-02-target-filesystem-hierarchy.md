# Engineering Report: Target Filesystem Hierarchy

- **Date:** `2027-01-02`
- **Scope:** `37` non-report file(s), `+333` / `-142` lines (`Delta = +191` LOC)

## 1. Executive Summary

This change enforces a three-tier `FHS 3.0` target filesystem hierarchy across `37` files (`+333` / `-142` lines).
Core OS utilities from `ports/` and runtime libraries (`ld-victorios.so.1`, `libc.so`) reside in `/bin` and `/lib`.
Userspace programs and shared libraries reside in `/usr/bin` and `/usr/lib`, and external components use `/usr/local/bin` and `/usr/local/lib`.
Optional self-test artefacts move to `/usr/libexec/tests` behind `VICTORIOS_BUNDLE_SELFTESTS`.
Updates cover `PATH`, `dlopen` search order, `AT_SECURE` filtering, canonical path deduplication, and shell `type` and `command -v` builtins.
All host tests, static Vanguard gates, `SysML` traceability checks, and six `QEMU` suites pass.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["ports (2 files, +115/-15)"]
    Commit --> S0
    S1["libc (6 files, +72/-39)"]
    Commit --> S1
    S2["tests (14 files, +68/-33)"]
    Commit --> S2
    S3["tools (4 files, +32/-28)"]
    Commit --> S3
    S4["cmake (3 files, +25/-12)"]
    Commit --> S4
    S5["(root) (2 files, +5/-4)"]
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
    participant App as Caller
    participant Ldso as openSharedObjectFile
    participant Vfs as VFS
    participant Ver as verifyDlopenImagePolicy
    App->>Ldso: dlopen(bareName)
    Ldso->>Vfs: Try /lib/ then /usr/lib/ on ENOENT
    alt AT_SECURE is clear
        Ldso->>Vfs: Try /usr/local/lib/ on ENOENT
    end
    Ldso->>Ldso: Deduplicate by resolvedPath and retain
    Ldso->>Ver: Verify .verity sidecar against resolvedPath
    Ver-->>App: Return handle or fail closed
```

`VfsCore::initBootstrapDirs` pre-creates `/lib`, `/usr/bin`, `/usr/local`, `/usr/local/bin`, and `/usr/local/lib`.
`importTarEntry` creates `/usr/libexec/tests` only when the build bundles self-test artefacts.
`execvp` and `posix_spawnp` use `/bin:/usr/bin:/usr/local/bin` and handle trailing `:` segments correctly.
The `xcu` shell implements `type` and `command -v` across functions, shell-only builtins, and `PATH` directories.

## 3. Mathematical and Scientific Formulation

For a bare library name, `openSharedObjectFile` probes at most `3` tier prefixes when `AT_SECURE` is inactive.
With `AT_SECURE` active, the loader skips `/usr/local/lib/` and probes at most `2` prefixes:

$$
1 \le k \le 3 - s, \qquad s \in \{0, 1\}
$$

Adding `resolvedPath[256]` increases `LoadedObjectInfo` stride by `256 B` across `kMaxDlopenObjects = 8` static slots:

$$
S_{\text{info}} = 104 + 256 = 360\ \text{B}, \qquad 8 \times 256 = 2048\ \text{B}
$$

Disabling `VICTORIOS_BUNDLE_SELFTESTS` omits `7` self-test entries and produces a `1,497,600 B` release ramdisk archive.
Diff-scale statistics across the `37` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 333 - 142 = 191
$$

$$
\mu_L = 12.84\ \text{LOC/file}, \qquad \sigma_L = 22.07\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for target-filesystem-hierarchy](figures/2027-01-02-target-filesystem-hierarchy-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["ports", "libc", "tests", "tools", "cmake", "(root)"]
    y-axis "Changed Lines" 0 --> 130
    bar [130, 111, 101, 60, 37, 9]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `ports` | 2 | +115 | -15 | 130 |
| `libc` | 6 | +72 | -39 | 111 |
| `tests` | 14 | +68 | -33 | 101 |
| `tools` | 4 | +32 | -28 | 60 |
| `cmake` | 3 | +25 | -12 | 37 |
| `(root)` | 2 | +5 | -4 | 9 |
| `models` | 1 | +4 | -4 | 8 |
| `kernel` | 1 | +4 | -4 | 8 |
| `userspace` | 3 | +3 | -3 | 6 |
| `include` | 1 | +5 | -0 | 5 |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| `cmake --build build` | `PASS` | `143/143` targets compiled cleanly |
| `host_unit_tests`, `posture_os_spec_test`, `cmake_audits_test` | `PASS` | Includes `VfsTest` bootstrap directory assertions |
| `vsh_tests`, `vtop_tests`, `irondukectl_tests` | `PASS` | Userspace program tests green |
| `host_coverage_check` | `PASS` | Coverage thresholds met |
| `webkit_format_check` | `PASS` | Zero formatting deviations |
| `doxygen_coverage_check` | `PASS` | Clean under `WARN_AS_ERROR` |
| `ste100_style_check` | `PASS` | Prose, British English, and SI units verified |
| `module_dag_check`, `code_standards_check` | `PASS` | Header graph acyclic and standards clean |
| Vanguard `SysML` and traceability audit | `PASS` | `1845` requirements, `9681` symbols, `0` orphans |
| Release ramdisk (`VICTORIOS_BUNDLE_SELFTESTS=OFF`) | `PASS` | `1,497,600 B`, zero `libexec` entries |
| `qemu_uefi_boot_test`, `qemu_smp4_boot_test` | `PASS` | Single-core and four-core boot verified |
| `qemu_xcu_utilities_test`, `qemu_vsh_vtop_test` | `PASS` | Shell `type`, `command -v`, and `/usr/bin/vsh` verified |
| `qemu_ironduke_mount_test`, `qemu_verified_boot_test` | `PASS` | Mount and verified boot paths green |

## 6. Risks, Limitations, and Trade-Offs

- `confstr(_CS_PATH)` stays `/bin:/usr/bin` for `POSIX.1-2024` standard lookup, while default `PATH` adds `/usr/local/bin`.
- `AT_SECURE` mode excludes `/usr/local/lib/` so privileged processes cannot load untrusted external libraries.
- `LoadedObjectInfo::resolvedPath` adds `2048 B` of static storage inside `ld-victorios.so.1`.
- Reverting this commit cleanly restores the previous single-tier paths and ramdisk layout.
