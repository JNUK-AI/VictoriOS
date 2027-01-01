# Engineering Report: Kernel File Splits And Uid Gid Fix

- **Date:** `2026-12-31`
- **Scope:** `18` non-report file(s), `+2392` / `-2303` lines (`Delta = +89` LOC)

## 1. Executive Summary

This change splits six kernel units that approached or reached the `800`-line `CC-009` ceiling into twelve smaller, cohesive files.
Each split file now sits between `271` and `539` lines, creating at least `261` lines of headroom for future kernel work.
The change updates `CMakeLists.txt`, cross-unit header declarations, and `SysML` v2 `@VerificationTrace` bindings so every leaf binds one file and at most `10` symbols.
It also reorders `setgid(1000)` before `setuid(1000)` in `tests/posix/posix/042_uid_gid.c`, restoring in-tree `POSIX` compliance to `192/192`.
The build, five host `CTest` gates, guarded-stack audit, and all `KVM` runtime and `POSIX` suites passed with zero regressions.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["kernel (14 files, +2356/-2273)"]
    Commit --> S0
    S1["models (2 files, +27/-27)"]
    Commit --> S1
    S2["tests (1 files, +3/-3)"]
    Commit --> S2
    S3["(root) (1 files, +6/-0)"]
    Commit --> S3
    Gate["Verification Gates"]
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
    S3 --> Gate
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

Three structural invariants govern this refactor across the split microkernel units and `SysML` v2 traceability graph:

1. **File-size ceiling (`CC-009`):** Every split header and source unit satisfies $L_f \le 539 < 800$ lines.
   Specifically, `KernelInternal.hpp` drops from `799` to `429` lines (`KernelBackends.hpp` `378`), and `KernelMm.cpp` drops from `800` to `539` lines (`KernelMmSyscalls.cpp` `271`).
   `KernelEdac.cpp` drops from `798` to `475` lines (`KernelEdacScrub.cpp` `341`), and `KernelVotedVfs.cpp` drops from `797` to `524` lines (`KernelVotedVfsOutbound.cpp` `280`).
   `KernelVotedPosix.cpp` drops from `798` to `288` lines (`KernelVotedPosixReplay.cpp` `514`), and `KernelM6.cpp` drops from `795` to `294` lines (`KernelM6Setup.cpp` `495`).
2. **Traceability leaf bound:** Every leaf maps to one file ($|C_r| = 1$) and at most ten symbols ($|S_r| \le 10$).
   Cross-unit declarations in `KernelDeclarations.hpp` (`786` lines) and `KernelReliability.hpp` (`698` lines) omit `@satisfies` tags to preserve leaf fanout bounds.
3. **Privilege-drop ordering:** Under `POSIX.1-2024`, `tests/posix/posix/042_uid_gid.c` calls `setgid(1000)` while `euid == 0` before `setuid(1000)` revokes root privilege.

For maximum split headroom across the twelve split files:

$$
H_{\min} = 800 - \max_{f} L_f = 800 - 539 = 261\ \text{lines}
$$

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 2392 - 2303 = 89
$$

$$
\mu_L = 260.83\ \text{LOC/file}, \qquad \sigma_L = 192.07\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for kernel-file-splits-and-uid-gid-fix](figures/2026-12-31-kernel-file-splits-and-uid-gid-fix-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["kernel", "models", "tests", "(root)"]
    y-axis "Changed Lines" 0 --> 4630
    bar [4629, 54, 6, 6]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `kernel` | 14 | +2356 | -2273 | 4629 |
| `models` | 2 | +27 | -27 | 54 |
| `tests` | 1 | +3 | -3 | 6 |
| `(root)` | 1 | +6 | -0 | 6 |

## 5. Verification Evidence

- `cmake --build build`: exit `0` (`39/39` initial steps and `38/38` after final comment/extraction edits; `kernel.elf` and `victorios-esp.img`).
- `host_unit_tests`: passed (`0.20 s`).
- `module_dag_check`: passed (`0.26 s`).
- `doxygen_coverage_check`: passed (`220.79 s`, zero warnings after final edits).
- `ste100_style_check`: passed (`4.31 s` after final edits).
- `code_standards_check`: passed (`81.32 s`, zero findings after extracting `initM6EnsembleAndCaps()` to meet `CC-004`).
- `_audit_guarded_stacks`: passed (`20` stack declarations verified in `kernel/KernelMm.cpp`).
- `@satisfies` leaf audit: all `21` touched leaf IDs bind one file each with at most `10` symbols.
- `python3 tests/qemu/test_smp_boot.py build --kvm`: passed (re-verified after final edits).
- `python3 tests/qemu/test_fault_injection.py build --kvm --jobs 2`: passed (all `18` live `-smp 4` scenarios).
- `python3 tools/verify_posix_compliance.py --smp 4 --kvm`: `ansi` `65/65`, `posix` `127/127` (`192/192` total), `posix2024_shell` `3/3`, `posix2024_xcu` `15/15`.

## 6. Risks, Limitations, and Trade-Offs

- **Formatting and container gates:** Debian host `clang-format` `19.1.7` rejects `SpaceInEmptyBraces: Never`.
  Authoritative `webkit_format_check` and `sysml_verify` gates execute inside the pinned Fedora `44` Podman container via `pre-commit`.
- **Guarded-stack hook coupling:** `tools/victorios_verify_hooks.py` checks `unmapKernelStackGuards()` inside `kernel/KernelMm.cpp`, so that function remains in `KernelMm.cpp`.
- **Residual header sizes:** `KernelDeclarations.hpp` (`786` lines) remains close to the `800`-line limit and is a candidate for future splitting.
- **No behavioural change in kernel code:** All moved functions retain identical logic and lock ordering; `initM6EnsembleAndCaps()` only factors out setup calls to preserve `CC-004`.
- **Rollback strategy:** Reverting this commit restores the six monolithic kernel files, prior `SysML` traces, and original `042_uid_gid.c` without changing on-disk formats.
