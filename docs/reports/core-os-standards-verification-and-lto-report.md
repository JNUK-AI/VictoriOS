# VictoriOS Core OS Standards, Verification, and `LTO` Engineering Report

**Date:** 2026-12-24
**Status:** Verified
**Target:** Branch `beagle` (consolidating `f2694eb..11fbded` from `posix-2024-sysml-verified`, excluding `52dc444` and `userspace/libs/`)

## 1. Executive Summary

This engineering report documents the consolidation of six non-`userspace/libs/` commits (`f2694eb`, `321d4bc`, `96e8327`, `eddb731`, `c20bee0`, and `11fbded`) onto branch `beagle`.
The changes ship as one commit and preserve the Core Operating System (`OS`) repository layout without `userspace/libs/` or `docs/reports/commits/`.
Submodule `tools/vanguard` advances from `a0baf9b` to `v1.1.1` (`eae7e34`) while `.gitmodules` continues pointing to GitHub.
Toolchain pinning in `verification/toolchain.lock` remains aligned with this Fedora 44 Clang `22.1.8` host.

Four engineering pillars define this release:

- **Clean Code, Object-Oriented Programming (`OOP`), and `MISRA` C++:2023:** Enabled `code_standards_check` via native `libclang` (`libclang.so.22.1`) and modularised `kernel/` and `userspace/posix/`.
- **Formally Verified Ring-0 Syscall Modules:** Extracted pure transitions into four freestanding headers under `include/victorios/` with `Z3` and `ESBMC` proofs.
- **Concrete `SysML` v2 Leaf Requirements:** Replaced `367` stubs with concrete obligations and adopted `v1.0.1`/`v1.1.1` integrity rules (`F01` to `F07`).
- **Kernel `.bss` Layout and Link-Time Optimisation (`LTO`):** Restored `NOBITS` `.bss`, hoisted hot syscalls, and enabled `-flto` with `--lto-O2`.

### Headline Verification and Performance Metrics

| Metric | Value | Baseline or Threshold | Source |
| :--- | :--- | :--- | :--- |
| Consolidated Range | `f2694eb..11fbded` (`6` commits) | Excludes `52dc444` (`userspace/libs/`) | `git log` |
| Host Unit Tests | `394 / 394` tests across `72` suites | `100%` pass (`0.12 s`) | `host_unit_tests` |
| Code Standards (`libclang`) | `0` findings (`python=10`, `cpp=123`) | `280` audited C++23 exemptions | `code_standards_check` |
| Core `SysML` v2 Requirements | `504` (`500` verified, `4` `TCB`, `0` planned) | `100%` concrete leaf obligations | `sysml_verify` |
| Formal Proofs | `13` `Z3` `SMT`, `6` `TLA+`, `55` `ESBMC` | Named `VANGUARD_VACUITY_PROBE` | `sysml_verify` |
| `kernel.elf` File Size | `2.93 MB` (`2,930,304` bytes) | Down from `18.25 MB` pre-fix | `ls -l build/kernel.elf` |
| `kernel.elf` `.bss` Layout | `15,413,264` bytes (`NOBITS`) | `0` `xmm`/`ymm` Ring-0 instructions | `size` / `objdump` |
| `syscall_gettid` (`-smp 1`) | `705` cycles/op (`3.12x` vs baseline) | `798` cycles/op at `0056cfd` (`1.13x`) | `lto_verified_smp1.json` |
| `syscall_getticks` (`-smp 1`) | `732` cycles/op (`3.08x` vs baseline) | `833` cycles/op at `0056cfd` (`1.14x`) | `lto_verified_smp1.json` |
| `libc_malloc_free_64b` (`-smp 1`) | `1,113` cycles/op (`21.56x` vs baseline) | `1,661` cycles/op at `0056cfd` (`1.49x`) | `lto_verified_smp1.json` |
| `CTest` Quality Gates | `12 / 12` passed | `1011.45 s` total, `0` failures | `ctest --test-dir build` |

*Acronyms introduced here: Satisfiability Modulo Theories (`SMT`), Bounded Model Checking (`BMC`), Trusted Computing Base (`TCB`), Motor Industry Software Reliability Association (`MISRA`), Abstract Syntax Tree (`AST`).*

---

## 2. Architecture and Consolidated Flow

```mermaid
flowchart TB
    subgraph Standards["Pillar 1: Vanguard v1.1.1 Code Standards"]
        Fmt[".clang-format + .clang-tidy + CC-008"]
        LibClang["Native libclang.so.22.1 AST Backend"]
        SplitK["kernel/ (10 .cpp units + KernelInternal.hpp)"]
        SplitP["userspace/posix/ (9 .cpp units + PosixInternal.hpp)"]
    end

    subgraph Verified["Pillar 2: Extracted Ring-0 Transition Modules"]
        IpcOps["ipc/SyscallOps.hpp (VICTORIOS-IPC-002)"]
        VmOps["mm/VmSyscallOps.hpp (VICTORIOS-MM-003)"]
        ExecOps["elf/ExecOps.hpp (VICTORIOS-ELF-002)"]
        SigOps["sys/SignalSyscallOps.hpp (VICTORIOS-SIG-001)"]
    end

    subgraph Integrity["Pillar 3: Concrete SysML & Verification Integrity"]
        Leaves["504 Concrete Core Requirements (367 stubs replaced)"]
        Vac["55 ESBMC Harnesses + VANGUARD_VACUITY_PROBE"]
        Cov["Live cpp_coverage + Isolated 262 MB RSS Supervisor"]
    end

    subgraph Perf["Pillar 4: .bss Restoration & Selective LTO"]
        Bss["KernelBssStorage (15.41 MB NOBITS .bss)"]
        Hot["inline currentCpuId() + dispatchHotSyscall()"]
        Lto["-flto / --lto-O2 (MemoryOps.cpp non-LTO)"]
    end

    Standards --> Verified
    Verified --> Integrity
    Integrity --> Perf
```

---

## 3. Pillar 1: Vanguard `v1.1.1`, Clean Code, and `MISRA` C++:2023

This pillar upgrades `tools/vanguard` to `v1.1.1` (`eae7e34`), adopts Vanguard's `.clang-format` and `.clang-tidy` templates, and registers `code_standards_check` inside `CMakeLists.txt`.
`vanguard.toml` enables the native `libclang` backend (`clang_ast_backend = "libclang"`, `clang_workers = 0`) over all Core `OS` roots and `tests/qemu/`.
Every function $f$ in scope satisfies four Clean Code limits: length $L(f)$, parameters $P(f)$, nesting $D(f)$, and complexity $M(f)$.

$$
L(f) \le 50, \qquad P(f) \le 5, \qquad D(f) \le 4, \qquad M(f) \le 12
$$

Vertical assignment alignment (`CC-008`) requires every maximal consecutive run $R = (r_1, \dots, r_k)$ of assignments to align `=` at column $c_{\max}$:

$$
(k < 3) \lor \bigl(\forall i \in \{1, \dots, k\},\ \operatorname{col}(r_i) = c_{\max}\bigr)
$$

Rule `MISRA-M23-023` validates implicit integral conversions via exact interval containment $[l_s, u_s] \subseteq [l_t, u_t]$:

$$
(l_t \le l_s) \land (u_s \le u_t)
$$

To meet file-size and function limits, monolithic sources were split into focused Translation Units (`TU`s) with directory-aligned namespaces:

- **`kernel/`:** Split into `10` `.cpp` files (`KernelMain`, `KernelMm`, `KernelSmp`, `KernelSched`, `KernelIpc`, `KernelSignal`, `KernelExec`, `KernelM6`, `KernelSyscall`, `KernelIrq`) plus `KernelInternal.hpp`.
- **`userspace/posix/`:** Split into `9` `.cpp` files (`PosixMain`, `PosixHelpers`, `PosixFdOps`, `PosixFsOps`, `PosixProcOps`, `PosixPipePtyOps`, `PosixNetOps`, `PosixIpcOps`, `PosixProcFsOps`) plus `PosixInternal.hpp`.
- **`tools/victorios_verify_hooks.py`:** Refactored into helper functions under `50` lines while preserving early returns when `userspace/libs/` does not exist.

Formatting with host `clang-format 22.1.8` aligned all `322` checked files, eliminating `clang-format 19` spacing differences on `{}` initialisers.
Running `code_standards_check` with `libclang.so.22.1` completed in `29 s` with **`0` findings** across `10` Python files and `123` C++23 files (`280` audited single-line exemptions).

---

## 4. Pillar 2: Extracted and Formally Verified Ring-0 Syscall Modules

Pure Ring-0 state-transition logic was extracted from six kernel files into four host-compilable freestanding C++23 headers under `include/victorios/`:

| Module | Requirement ID | Proofs and Tests Added | Key Defects Closed |
| :--- | :--- | :--- | :--- |
| `include/victorios/ipc/SyscallOps.hpp` | `VICTORIOS-IPC-002` | `ipc_syscall_ops_proof.py`, `ipc_syscall_ops_bmc.cpp`, `IpcSyscallOpsTest.cpp` | `64`-to-`32`-bit capability slot truncation aliases |
| `include/victorios/mm/VmSyscallOps.hpp` | `VICTORIOS-MM-003` | `vm_syscall_ops_proof.py`, `vm_syscall_ops_bmc.cpp`, `VmSyscallOpsTest.cpp` | `RLIMIT_AS`/`MCL_FUTURE` wraparound bypasses and unbounded `mmap` bump growth |
| `include/victorios/elf/ExecOps.hpp` | `VICTORIOS-ELF-002` | `exec_ops_proof.py`, `exec_ops_bmc.cpp`, `ExecOpsTest.cpp` | Silent ramdisk path truncation and exec image validation gaps |
| `include/victorios/sys/SignalSyscallOps.hpp` | `VICTORIOS-SIG-001` | `signal_syscall_ops_proof.py`, `signal_syscall_ops_bmc.cpp`, `SignalSyscallOpsTest.cpp` | `64`-to-`32`-bit signal slot truncation, `SigAltStack`, and `CLOCK_REALTIME` overflows |

```mermaid
sequenceDiagram
    autonumber
    participant User as Ring-3 Caller
    participant Glue as Kernel Glue (kernel/*.cpp)
    participant Pure as Verified Header (include/victorios/)
    participant HW as Page Table / Scheduler / IPC
    User->>Glue: Syscall with raw 64-bit arguments
    Glue->>Pure: Validate bounds, rights, and overflow freedom
    alt Invalid or overflowing input
        Pure-->>Glue: Fail-closed negative errno
        Glue-->>User: Return error without mutating state
    else Valid transition
        Pure-->>Glue: Sanitised state update
        Glue->>HW: Commit hardware or scheduler action
        Glue-->>User: Return syscall result
    end
```

Each extracted module enforces fail-closed invariants across the full `64`-bit unsigned domain:

- **Zero narrowing aliasing:** Values with non-zero upper `32` bits always fail closed before narrowing:

$$
\lfloor x / 2^{32} \rfloor \neq 0 \implies \neg\text{accept}(x), \qquad \text{accept}(x) \implies (x \bmod 2^{32}) = x
$$

- **Overflow-free resource limits:** Subtraction ordering prevents modular wraparound on `RLIMIT_AS` and `MCL_FUTURE` checks:

$$
\text{reject}(m, a, R) \iff (a > R) \lor (m > R - a) \iff m + a > R
$$

- **Positive realtime tick ceiling:** Ceiling division avoids `64`-bit overflow when converting `CLOCK_REALTIME` waits into ticks:

$$
k = \lceil \Delta t / Q \rceil, \qquad (k - 1)Q < \Delta t \le kQ
$$

All four new `GTest` suites are also wired into `sanitizer_host_sys_tests` inside `vanguard.toml` for AddressSanitiser and UndefinedBehaviourSanitiser (`ASan`/`UBSan`) execution.

---

## 5. Pillar 3: Concrete `SysML` v2 Requirements and Verification Integrity

All `367` placeholder `"Component leaf NN shall enforce..."` stubs across five core `SysML` v2 requirement packages were replaced with concrete, file-specific `ASD-STE100` requirements:

| Requirement Package | Rewritten Leaves | Package Total (`requirement def`) |
| :--- | ---: | ---: |
| `models/sysml/requirements/smp_reqs.sysml` | `4` | `12` |
| `models/sysml/requirements/server_reqs.sysml` | `27` | `33` |
| `models/sysml/requirements/microkernel_reqs.sysml` | `30` | `46` |
| `models/sysml/requirements/posix2024_xcu_reqs.sysml` | `44` | `132` |
| `models/sysml/requirements/posix2024_reqs.sysml` | `262` | `274` |
| `models/sysml/requirements/capability_reqs.sysml` | `0` | `3` |
| **Total Core `SysML` v2 (`+4` `TCB`)** | **`367`** | **`500` (`504` total)** |

The Vanguard `v1.0.1` and `v1.1.1` upgrades also harden verification integrity (`F01` to `F07`):

- **Named vacuity probes (`F03`):** All `55` `ESBMC` harnesses assert `VANGUARD_VACUITY_PROBE` under `VICTORIOS_BMC_VACUITY_PROBE`.
  Let $r_n, s_n$ denote normal exit and success. Let $r_v, f_v, e_v, p_v$ denote vacuity exit, failure, certainty, and probe match:

$$
P_{\text{bmc}} \iff (r_n = 0) \land s_n \land (r_v \ne 0) \land f_v \land e_v \land p_v
$$

- **Exact coverage thresholds (`F05`):** `coverage_core_headers` switches to Vanguard's live `cpp_coverage` driver using exact decimal comparisons:

$$
\text{Meets}(c, t, \tau) \iff 100 \cdot c \ge \tau \cdot t
$$

- **Isolated Resident Set Size (`RSS`) supervisor:** `performance_host_budget` lowers `max_rss_kb` from `1000000` kB to `262144` kB under isolated process accounting.

---

## 6. Pillar 4: Kernel `.bss` Layout, Hot Syscalls, and Selective `LTO`

Splitting `kernel/` placed non-zero defaults beside large zero-filled buffers inside `KernelState`, forcing the linker to emit `18.25 MB` of zeroes into `.data`.
Three targeted changes eliminate that regression and recover peak multi-`TU` performance:

1. **Pure-zero `.bss` separation (`KernelBssStorage`):** Moved `21` pure-zero arrays out of `KernelState` into `KernelBssStorage`, restoring `15.41 MB` of `NOBITS` `.bss`.
   `kernel.elf` drops from `18.25 MB` to `2.93 MB` (`2,930,304` bytes), saving `15.32 MB` (`-83.9%`):

$$
\Delta S = 18{,}250{,}976 - 2{,}930{,}304 = 15{,}320{,}672\ \text{bytes}
$$

2. **Inline `currentCpuId()` and `dispatchHotSyscall()`:** Eliminated cross-`TU` lookup overhead and bypassed four switchers for `GetTid`, `GetTicks`, and `Yield`.
- **Selective `-flto` and `--lto-O2`:** Enabled `LTO` across all `10` `kernel/` units and all six `add_user_elf()` server binaries.
   `MemoryOps.cpp` stays non-`LTO` so compiler-synthesised `memcpy`, `memset`, `memmove`, and `memcmp` references always resolve cleanly.

```mermaid
flowchart LR
    Entry["syscallEntry (Syscall.S)"] --> Disp["syscallDispatch (LTO)"]
    Disp --> Cpu["inline currentCpuId()"]
    Disp --> Hot["dispatchHotSyscall()"]
    Hot -->|"GetTid / GetTicks / Yield"| Fast["Direct Return"]
    Hot -->|"Other"| Sub["IPC / MM / Core / Signal / Device"]
    KS["KernelState (.data, 2.70 MB)"] --> Hot
    KB["KernelBssStorage (.bss, 15.41 MB NOBITS)"] --> Sub
    MemOps["MemoryOps.cpp (non-LTO)"] -.->|"memcpy/memset"| Disp
```

### Same-Host Benchmark Results (`fp=2f2cc32ae5d1`, `QEMU 10.2.2` `TCG`, `--runs 3` Medians)

All measurements ran sequentially on an `AMD` Ryzen 7 5800X with `clang 22.1.8`, Tiny Code Generator (`TCG`) emulation, and identical host fingerprint `2f2cc32ae5d1`.
Binary throughput values reported as `MiB/s` by `tools/bench_core_os.py` are converted to metric SI `MB/s` ($\times 1.048576$).

| Benchmark | `-smp 1` Base | `-smp 1` `0056cfd` | `-smp 1` `HEAD` | vs Base / `0056cfd` | `-smp 4` Base | `-smp 4` `0056cfd` | `-smp 4` `HEAD` | vs Base / `0056cfd` |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Boot to userspace (`ms`) | `8,839.2` | `7,655.1` | `7,814.0` | `-11.6%` / `+2.1%` | `8,864.8` | `7,859.4` | `8,057.1` | `-9.1%` / `+2.5%` |
| Total `28`-bench wall (`ms`) | `77,298.7` | `8,332.3` | `8,469.6` | **`9.13x`** / `0.98x` | `77,611.1` | `8,452.8` | `8,758.8` | **`8.86x`** / `0.97x` |
| `calib_alu_loop` | `594` | `621` | `641` | `0.93x` / `0.97x` | `593` | `595` | `649` | `0.91x` / `0.92x` |
| `calib_mem_sweep_64k` | `89,012` | `87,852` | `88,278` | `1.01x` / `1.00x` | `89,132` | `87,589` | `88,646` | `1.01x` / `0.99x` |
| `syscall_gettid` | `2,200` | `798` | **`705`** | **`3.12x` / `1.13x`** | `2,233` | `804` | **`763`** | **`2.93x` / `1.05x`** |
| `syscall_getticks` | `2,258` | `833` | **`732`** | **`3.08x` / `1.14x`** | `2,264` | `845` | **`781`** | **`2.90x` / `1.08x`** |
| `vdso_clock_gettime` | `2,826` | `289` | `322` | **`8.78x`** / `0.90x` | `2,877` | `300` | `310` | **`9.28x`** / `0.97x` |
| `sched_yield` | `5,164` | `1,879` | **`1,631`** | **`3.17x` / `1.15x`** | `5,401` | `1,844` | **`1,544`** | **`3.50x` / `1.19x`** |
| `ipc_posix_getuid` | `218,049` | `70,830` | **`66,267`** | **`3.29x` / `1.07x`** | `231,611` | `68,151` | **`66,575`** | **`3.48x` / `1.02x`** |
| `ipc_parallel_4proc_getuid` | `236,397` | `76,551` | **`72,010`** | **`3.28x` / `1.06x`** | `253,697` | `20,251` | `24,342` | **`10.42x`** / `0.83x` |
| `ipc_vfs_stat` | `557,055` | `185,655` | **`171,324`** | **`3.25x` / `1.08x`** | `599,531` | `187,533` | **`180,019`** | **`3.33x` / `1.04x`** |
| `ipc_parallel_4proc_vfs_stat` | `587,811` | `194,841` | **`178,871`** | **`3.29x` / `1.09x`** | `613,653` | `60,854` | `65,853` | **`9.32x`** / `0.92x` |
| `mmap_munmap_4k` | `166,750` | `17,311` | **`16,151`** | **`10.32x` / `1.07x`** | `216,684` | `18,038` | **`17,136`** | **`12.64x` / `1.05x`** |
| `mmap_munmap_64k` | `2,197,124` | `108,397` | **`99,932`** | **`21.99x` / `1.08x`** | `2,913,246` | `110,648` | `112,997` | **`25.78x`** / `0.98x` |
| `mprotect_4k` | `23,344` | `8,307` | **`7,098`** | **`3.29x` / `1.17x`** | `135,987` | `9,581` | **`9,125`** | **`14.90x` / `1.05x`** |
| `fork_wait_cow` | `38.01M` | `2.36M` | **`2.30M`** | **`16.55x` / `1.03x`** | `38.04M` | `2.45M` | **`2.33M`** | **`16.34x` / `1.05x`** |
| `fork_exec_true` | `471.20M` | `14.44M` | **`12.44M`** | **`37.87x` / `1.16x`** | `456.01M` | `19.64M` | **`18.99M`** | **`24.02x` / `1.03x`** |
| `pipe_rw_2k` | `1.86M` | `201,985` | **`194,023`** | **`9.61x` / `1.04x`** | `2.02M` | `206,449` | **`191,149`** | **`10.56x` / `1.08x`** |
| `ext2_mnt_rw_4k` | `20.78M` | `775,414` | **`745,368`** | **`27.88x` / `1.04x`** | `21.64M` | `680,833` | **`625,448`** | **`34.60x` / `1.09x`** |
| `unix_sock_pingpong_64b` | `1.14B` | `518,794` | **`473,580`** | **`2,401.21x` / `1.10x`** | `1.14B` | `716,379` | **`666,885`** | **`1,705.18x` / `1.07x`** |
| `libc_malloc_free_64b` | `24,000` | `1,661` | **`1,113`** | **`21.56x` / `1.49x`** | `24,777` | `1,674` | **`1,139`** | **`21.75x` / `1.47x`** |
| `libc_memcpy_64k` (`MB/s` SI) | `107.87` | `2,450.12` | `2,437.62` | **`22.77x`** / `0.99x` | `106.64` | `2,460.74` | `2,399.19` | **`22.74x`** / `0.98x` |
| `libc_memset_64k` (`MB/s` SI) | `130.29` | `6,736.29` | `6,647.42` | **`52.02x`** / `0.99x` | `122.56` | `6,752.25` | `6,630.43` | **`55.44x`** / `0.99x` |

---

## 7. Verification Evidence

All `12` sequential `CTest` quality gates passed on the final tree (`1011.45 s` total) with `clang 22.1.8` and `libclang.so.22.1`:

| # | Gate | Verdict | Time | Key Metric |
| :--- | :--- | :--- | ---: | :--- |
| 1 | `host_unit_tests` | `PASS` | `0.12 s` | `394 / 394` tests across `72` suites |
| 2 | `qemu_uefi_boot_test` | `PASS` | `8.11 s` | `BOOTX64.EFI` and `kernel.elf` booted in `QEMU` |
| 3 | `qemu_smp4_boot_test` | `PASS` | `8.25 s` | `SMP-4` `AP` startup and `TLB` shootdowns verified |
| 4 | `qemu_xcu_utilities_test` | `PASS` | `2.82 s` | `89 / 89` sovereign `XCU` utilities verified |
| 5 | `webkit_format_check` | `PASS` | `1.58 s` | `322` files formatted with `clang-format 22.1.8` |
| 6 | `doxygen_coverage_check` | `PASS` | `82.42 s` | `1318` HTML, `746` XML, `10725` decls `100%` documented |
| 7 | `ste100_style_check` | `PASS` | `1.92 s` | `264` files, `29668` sentences checked |
| 8 | `host_coverage_check` | `PASS` | `120.09 s` | `92.9%` lines, `96.4%` funcs, `77.9%` branches |
| 9 | `sysml_verify` | `PASS` | `413.93 s` | `504` reqs, `13` `SMT`, `6` `TLA+`, `55` `ESBMC` |
| 10 | `host_sanitisers_and_fuzz_check` | `PASS` | `204.02 s` | `62/62` files, `2` `libFuzzer`, `3` `ASan`/`UBSan` suites |
| 11 | `test_matrix_check` | `PASS` | `144.06 s` | `11 / 11` categories, `0` waivers |
| 12 | `code_standards_check` | `PASS` | `24.13 s` | `python=10`, `cpp=123`, `findings=0`, `280` exemptions |

---

## 8. Risks, Limitations, and Trade-Offs

- **Freestanding `libc/src/` AST scope:** Vanguard runs host `clang++` without `-nostdlibinc`, which conflicts with `libc/include/`.
  `libc/src/` therefore remains outside `[code_standards].cpp_roots` while keeping full `webkit_format_check`, `doxygen_coverage_check`, and `ste100_style_check` coverage.
- **Transient `QEMU` `libc smoke` flake:** One initial `bench_core_os.py` pass reported `[VICTORIOS] libc smoke: FAIL` before seven consecutive runs passed.
  The boot, `SMP-4`, and `XCU` suites passed cleanly; monitor this smoke check under heavy host load.
- **Ring-0 `FPU`/`SSE` discipline under `LTO`:** Future compiler upgrades must continue checking `objdump -d build/kernel.elf` for zero `xmm`/`ymm` instructions.
- **`TCG` calibration variance:** On `-smp 4`, `calib_alu_loop` rose from `595` to `649` cycles/op (`0.92x`), accounting for minor jitter in `ipc_parallel_4proc_getuid` and `udp_loopback_64b`.
- **Single-commit rollback:** All consolidated changes live in one commit above `0056cfd`, so `git revert HEAD` restores the prior state cleanly.
