# Automated Quality Gates

VictoriOS enforces `13` automated CMake Test (`CTest`) quality gates on branch `beagle`.
Every change must pass all gates before merge.

## Run All Gates

Configure, build, and run every gate from the repository root:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build
ctest --test-dir build --output-on-failure -V
```

Run individual Vanguard governance gates directly during iteration:

```bash
python3 tools/vanguard/vanguard.py dag .
python3 tools/vanguard/vanguard.py ste100 . build
python3 tools/vanguard/vanguard.py code-standards . build
python3 tools/vanguard/vanguard.py test-matrix . build
python3 tools/vanguard/vanguard.py sysml-verify . build
```

## Gate Reference

| CTest Target | Verification Scope | Tooling |
| :--- | :--- | :--- |
| `host_unit_tests` | Core headers, memory, `IPC`, `VFS`, networking, `vDSO`, locks, and `libc` | `GTest` (`victorios_host_tests`) |
| `qemu_uefi_boot_test` | Headless `UEFI` boot, higher-half kernel, `Ring-3` servers, and init script | `QEMU` + `OVMF` (`tests/qemu/test_boot.py`) |
| `qemu_xcu_utilities_test` | Functional checks across all `89` sovereign `XCU` utilities, `sh`, and `man` | `QEMU` + `OVMF` (`tests/qemu/test_xcu_utilities.py`) |
| `webkit_format_check` | WebKit style across all C and C++ files | `clang-format` (`tools/vanguard`) |
| `doxygen_coverage_check` | Doxygen generation and AST comment coverage | `doxygen` (`tools/vanguard`) |
| `ste100_style_check` | `ASD-STE100`, British English, metric SI units, and [acronym-allowlist.json](acronym-allowlist.json) | Python (`tools/vanguard`) |
| `host_coverage_check` | Line (`>= 90%`), function (`>= 95%`), branch (`>= 70%`), and per-file coverage | `g++` + `gcov` (`tools/vanguard`) |
| `sysml_verify` | Core `SysML` v2 models, hygiene, granularity, zero-orphan-code, `ABI`, proofs, and matrix | `syster`, `TLC`, `Z3`, `ESBMC` |
| `qemu_smp4_boot_test` | Multi-core (`-smp 4`) boot, `AP` startup, and `TLB` shootdown checks | `QEMU` + `OVMF` (`tests/qemu/test_smp_boot.py`) |
| `host_sanitisers_and_fuzz_check` | `ASan`/`UBSan` core suites plus `2` `libFuzzer` targets | Clang (`tools/vanguard`) |
| `test_matrix_check` | `11`-discipline full-spectrum testing matrix with zero waivers | Python (`tools/vanguard`) |
| `code_standards_check` | Clean Code, Object-Oriented Programming (`OOP`), namespaces, and `MISRA` C++:2023 rules | `libclang` + Python (`tools/vanguard`) |
| `module_dag_check` | Acyclic header dependency graph matching `ModuleDagSpec` | Python (`tools/vanguard`) |

*Acronyms introduced here: virtual Dynamic Shared Object (`vDSO`).*

## Related Documents

- Project Overview: [README.md](../README.md)
- Agent Engineering Rules: [AGENTS.md](../AGENTS.md)
- System Architecture: [ARCHITECTURE.md](../ARCHITECTURE.md)
