# Engineering Report: Fix `fuzz_crypto` `UBSan` and `pre-push` `RSS` Inheritance

- **Date:** `2026-12-31`
- **Scope:** `2` non-report file(s), `+26` / `-18` lines (`Delta = +8` LOC)

## 1. Executive Summary

This change fixes two `pre-push` failures on `fuzz_crypto`. In `include/victorios/crypto/Blake3SipHash.hpp`, `sipHash24Keyed` attached `VICTORIOS_ALLOW_UNSIGNED_WRAP` to the outer function, not the nested `sipRound` lambda. That triggered four unsigned-integer-overflow diagnostics under `UBSan`. Moving `rotl64` and `round` into a local `SipOps` struct attaches the attribute directly to `SipOps::round`, cutting `UBSan` diagnostics from `4` to `0` across `5000` runs.

In `vanguard.toml`, `[hooks.pre_push]` previously ran `doxygen` before `sanitisers` inside one Python process. In-process Clang `AST` `JSON` parsing raised `ru_maxrss` to `6042 MB`. Linux inherited that peak across `fork` and `execve` into `fuzz_crypto`, tripping libFuzzer's `2048 MB` limit. Running `sanitisers` first preserves the `2048 MB` guard without editing `tools/vanguard`.

## 2. Architectural and Behavioural Analysis

```mermaid
flowchart LR
    D["doxygen (AST JSON parse)"] -->|"ru_maxrss = 6042 MB"| S["sanitisers (fork+exec)"]
    S -->|"inherited > 2048 MB"| F["fuzz_crypto OOM abort"]
```

```mermaid
flowchart LR
    S2["sanitisers (first)"] -->|"ru_maxrss <= 156 MB"| C2["coverage"]
    C2 --> D2["doxygen"]
    D2 --> V2["sysml-verify"]
```

## 3. Mathematical and Scientific Formulation

Under modular 64-bit arithmetic in `SipHash`-2-4, each round computes four wrapping additions modulo $2^{64}$:

$$
v_i' \equiv v_i + v_j \pmod{2^{64}}, \qquad i, j \in \{0, 1, 2, 3\}
$$

For Linux peak resident set size (`RSS`) inheritance across `fork` and `execve`, the child guard condition holds when:

$$
R_{\text{parent}} \le R_{\text{limit}} = 2048\ \text{MB}
$$

Previously $R_{\text{parent}} = 6042\ \text{MB} > 2048\ \text{MB}$, triggering `ERROR: libFuzzer: out-of-memory`. Running `sanitisers` before `doxygen` keeps the parent peak below the guard limit.

$$
\Delta L = L_{\text{added}} - L_{\text{deleted}} = 26 - 18 = 8
$$

$$
\mu_L = 22.00\ \text{LOC/file}, \qquad \sigma_L = 19.00\ \text{LOC/file}
$$

## 4. Quantitative Findings and Visualisations

![Subsystem diff profile for fix-fuzz-crypto-ubsan-and-prepush-rss](figures/2026-12-31-fix-fuzz-crypto-ubsan-and-prepush-rss-diff-profile.svg)

```mermaid
xychart-beta
    title "Total Line Churn by Subsystem (LOC)"
    x-axis ["include", "(root)"]
    y-axis "Changed Lines" 0 --> 50
    bar [41, 3]
```

| Subsystem | Files | Added | Deleted | Total Churn |
| :--- | ---: | ---: | ---: | ---: |
| `include` | 1 | +24 | -17 | 41 |
| `(root)` | 1 | +2 | -1 | 3 |

## 5. Verification Evidence

- Compiled `tests/fuzz/FuzzCrypto.cpp` with `-std=c++23 -O1 -g -fsanitize=fuzzer,address,undefined,unsigned-integer-overflow -Werror` and executed `5000` runs (`-max_len=1280 -close_fd_mask=3`): exit `0`, `30.62 s`, `0` `UBSan` diagnostics.
- Built `victorios_host_tests` and executed `--gtest_filter='*Crypto*:*Blake3*:*SipHash*'`: `12/12` tests passed in `0.50 s`.
- Executed `ctest --test-dir build --output-on-failure -R '^(webkit_format_check|code_standards_check|constant_time_ast_test|ste100_style_check)$'`: `4/4` passed (`constant_time_ast_test` `2.37 s`, `webkit_format_check` `6.63 s`, `ste100_style_check` `6.24 s`, `code_standards_check` `114.08 s`).
- Verified Linux `ru_maxrss` inheritance directly in Python: parent `210.23 MB` produced child `210.59 MB` immediately after `execve`.

## 6. Risks, Limitations, and Trade-Offs

- Moving `doxygen` after `sanitisers` keeps `doxygen` before `sysml-verify`, preserving XML inputs.
- Upstream `tools/vanguard` remains unmodified; isolating each hook gate in a child process belongs in a future Vanguard update.
- `verification/toolchain.lock` on `origin/jervis` still pins Fedora 44 container toolchains, which differ from this Debian host.
- Rollback requires reverting this commit cleanly.
