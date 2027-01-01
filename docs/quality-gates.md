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
| `host_sanitisers_and_fuzz_check` | `ASan`/`UBSan` suites (`host`, drivers, libs) plus `7` `libFuzzer` targets | Clang (`tools/vanguard`) |
| `test_matrix_check` | `11`-discipline full-spectrum testing matrix with zero waivers | Python (`tools/vanguard`) |
| `code_standards_check` | Clean Code, Object-Oriented Programming (`OOP`), namespaces, and `MISRA` C++:2023 rules | `libclang` + Python (`tools/vanguard`) |
| `module_dag_check` | Acyclic header dependency graph matching `ModuleDagSpec` | Python (`tools/vanguard`) |
| `tier8_reliability_ctmc_check` | Tier `T8` exact-rational `CTMC`, `FIT`, and `MTTDL` checks plus handbook table verification | Python (`tools/verify_tier8_ctmc.py`) |
| `tier8_ctmc_unit_tests` | Unit tests for the exact linear solver, `CTMC` validator, `SecDed64`, and drift detection | `unittest` (`tests/ci/test_tier8_ctmc.py`) |

## Containerised Verification (`Podman` and `CI`)

VictoriOS pins its Fedora 44 `Clang` 22, `Vanguard`, `ESBMC`, `Z3`, `TLC`, and `QEMU`/`OVMF` toolchain in [Containerfile](../containers/ci/Containerfile) and [image.json](../containers/ci/image.json).
The [toolchain.lock](../verification/toolchain.lock) file uses portable `${VANGUARD_TOOLS_DIR}` paths instead of host-specific home directories.

GitHub Actions uses two workflows:

- [build-ci-image.yml](../.github/workflows/build-ci-image.yml) builds the `OCI` image, records observed tool digests, and pushes to `ghcr.io/jnuk-ai/victorios-ci`.
- [ci.yml](../.github/workflows/ci.yml) pulls the pinned `@sha256` digest and runs every `CTest` gate offline inside rootless `Podman`.

Run the same containerised gates locally with `Podman`:

```bash
python3 tools/ci_container.py print-image
python3 tools/ci_container.py ctest --build-dir /tmp/victorios-build-ci
python3 tools/ci_container.py check sysml-verify --build-dir /tmp/victorios-build-ci
```

The runner mounts the repository read-only at `/work:ro` with `--pull=never`, `--network=none`, `--read-only`, and `--security-opt no-new-privileges`.
If `image.json` omits a valid `@sha256` digest, the runner fails closed.

### Local Host Provisioning and Non-Pinned Hosts

When `VANGUARD_TOOLS_DIR` is unset, both Vanguard and `tools/check_dev_env.py` resolve `${VANGUARD_TOOLS_DIR}` to `<repo>/.cache/verify-tools`.
Running `tools/vanguard/scripts/provision_tools.py` without `--tools-dir` populates `tools/vanguard/.cache/verify-tools`, not VictoriOS's `.cache/verify-tools`.
Pass `--tools-dir .cache/verify-tools` (or export `VANGUARD_TOOLS_DIR`) when you provision tools for VictoriOS.
Install `esbmc` separately because `provision_tools.py` does not bundle it.

On non-Fedora hosts, `verification/toolchain.lock` digests and `python3.14` paths target the Fedora 44 `CI` container.
Pass `-DVICTORIOS_SKIP_ENV_CHECK=ON` for local `CMake` builds on non-pinned hosts.
Use `tools/ci_container.py` for authoritative `sysml-verify` runs.

*Acronyms introduced here: Continuous Integration (`CI`), Open Container Initiative (`OCI`), virtual Dynamic Shared Object (`vDSO`).*

## Related Documents

- Project Overview: [README.md](../README.md)
- Agent Engineering Rules: [AGENTS.md](../AGENTS.md)
- System Architecture: [ARCHITECTURE.md](../ARCHITECTURE.md)
