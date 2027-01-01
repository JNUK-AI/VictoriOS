# Engineering Report: Fix df Column Alignment And Option Handling

- **Date:** `2027-01-01`
- **Scope:** `3` non-report file(s), `+283` / `-18` lines (`Delta = +265` LOC)

## 1. Executive Summary

This commit fixes column alignment and option parsing in the sovereign `df` utility inside `ports/xcu/xcu_sys.c`.
Previously, `df -h` ignored `-h` and printed single-space-separated `512-blocks` with no column widths.
The new implementation parses `-h`, `-H`, `-k`, `-P`, `-t`, `--`, and invalid options with fail-closed error handling.
It renders dynamically sized right-aligned numeric columns, resolves mount points for `/` and `/mnt`, and checks `stdout` write errors.
It also updates `docs/man/man1/df.1` and adds formatting and edge-case assertions to `tests/qemu/test_xcu_utilities.py`.

## 2. Architectural and Behavioural Analysis

The refactored `df` code splits parsing, arithmetic, mount resolution, formatting, and table rendering into bounded `static` helpers.
It stays within 786 lines, preserving headroom below the 800-line file limit in `ports/xcu/xcu_sys.c`.
Percentage calculation uses a 7-iteration binary search with 128-bit multiplication and comparison, avoiding `__udivti3` under `-nostdlib`.
Block scaling rounds fractional blocks upward when the fragment size is not an exact multiple of the target unit.
When an operand resides on an unknown device, `df` resolves its real path and walks parent directories to locate the mount point.

```mermaid
flowchart LR
    Commit["Repository Diff"]
    S0["ports/xcu/xcu_sys.c (1 file, +233/-17)"]
    S1["tests/qemu/test_xcu_utilities.py (1 file, +44/-0)"]
    S2["docs/man/man1/df.1 (1 file, +6/-1)"]
    Gate["QEMU And Vanguard Gates"]
    Commit --> S0
    Commit --> S1
    Commit --> S2
    S0 --> Gate
    S1 --> Gate
    S2 --> Gate
```

```mermaid
sequenceDiagram
    autonumber
    participant User as Shell Caller
    participant Df as xcu_df
    participant Vfs as statvfs And stat
    participant Out as Formatted Table
    User->>Df: Run df with options and paths
    Df->>Df: Parse -h, -H, -k, -P, -t, and --
    Df->>Vfs: Query target statistics and device ID
    Vfs-->>Df: Return blocks, fragment size, and st_dev
    Df->>Df: Compute exact ceiling percentage and widths
    Df-->>Out: Print aligned header, rows, and optional total
    Out-->>User: Exit 0 or 1 on query or write error
```

## 3. Mathematical and Scientific Formulation

Diff-scale statistics across the `3` non-report files are:

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 283 - 18 = 265
$$

$$
\mu_L = \frac{283 + 18}{3} = 100.33\ \text{churn/file}
$$

For used count $u > 0$ and available count $a > 0$, the exact ceiling percentage $p \in [1, 100]$ satisfies:

$$
p = \min \{ m \in [1, 100] \mid (100 - m) \cdot u \le m \cdot a \}
$$

This inequality uses only 128-bit multiplication and comparison, preventing overflow and avoiding compiler runtime division helpers.

## 4. Quantitative Findings and Visualisations

```mermaid
xychart-beta
    title "Total Line Churn by File (LOC)"
    x-axis ["xcu_sys.c", "test_xcu_utilities.py", "df.1"]
    y-axis "Changed Lines" 0 --> 260
    bar [250, 44, 7]
```

| File | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: |
| `ports/xcu/xcu_sys.c` | +233 | -17 | 250 |
| `tests/qemu/test_xcu_utilities.py` | +44 | -0 | 44 |
| `docs/man/man1/df.1` | +6 | -1 | 7 |

## 5. Verification Evidence

| Verification Check | Result | Notes |
| :--- | :--- | :--- |
| Host `df` math unit test | `PASS` | `ASan` and `UBSan` checks on scaling, percentage, and human formatting |
| `cmake --build build` | `PASS` | Clean `-nostdlib` link of `xcu.elf` with zero warnings |
| `qemu_xcu_utilities_test` | `PASS` | Exact alignment, flags, `/mnt` `ext2`, subpaths, and errors verified in QEMU |
| `doxygen_coverage_check` | `PASS` | Passed in 9.50 s |
| `ste100_style_check` | `PASS` | Passed in 2.76 s |
| `module_dag_check` | `PASS` | Passed in 0.31 s |
| `code_standards_check` | `PASS` | Passed in 4.11 s |
| C-ABI file length and man page hooks | `PASS` | `198 files, max 800 lines`; `89/89 FreeBSD mdoc(7) pages` |

- `ports/xcu/xcu_sys.c` stays at 786 lines with zero formatting difference against WebKit rules.
- Full containerised verification runs via the `pre-commit` and `pre-push` hooks in Podman.

## 6. Risks, Limitations, and Trade-Offs

- Human-readable output (`-h` and `-H`) uses round-half-up arithmetic rather than GNU coreutils ceiling rounding.
- Option `-t` prints a total summary line matching `docs/man/man1/df.1` instead of filtering by filesystem type.
- Default `df` with no operands probes `/` and `/mnt`; listing arbitrary external mount providers awaits `/proc/mounts`.
- Reverting this commit restores single-space `df` output without `-h`, `-H`, `-P`, `-t`, or multi-operand support.
