# Agent Engineering Guide

This guide defines mandatory rules for contributors and automated agents working on **VictoriOS**. The project is a formally verified, base `POSIX.1-2024` compliant (not certified) `x86_64` SMP reference microkernel OS driven by `SysML` v2. See [ARCHITECTURE.md](ARCHITECTURE.md) and [README.md](README.md).

## Mandatory Engineering Rules

- **SysML v2 First:** Update models in `models/sysml/` before adding or changing any subsystem. Add a `doc /* ... */` block to every `package` and `def`. Wire every `part`, `port`, and `action` definition to a usage.
- **Normative Citations:** Tag every `SysML` v2 `requirement` with `@NormativeRef` (`standard`, `volume`, `clause`, `normType`). `tools/vanguard` rejects uncited requirements.
- **Formal Verification:** Pair each kernel, server, and `libc` module with `ESBMC`/`CBMC` harnesses and `Z3` or `TLA+` proofs.
- **External Userspace Components:** Place external drivers in `userspace/drivers/<category>/<vendor>/<device>/`, driven by `lspci.log`. Place libraries in `userspace/libs/` and programs in `userspace/programs/`. Model each component first in its local `models/sysml/` folder using `SysML` v2 with `@NormativeRef` and `@VerificationTrace`. Pair its code with local formal proofs (`verification/bmc/`, `verification/smt/`, or `verification/tla/`), optional `TCB` assumptions, and host `GTest` tests. Follow the same zero-orphan-code and formal verification process as the base OS.
- **Target Filesystem Hierarchy:** Place Core OS utilities (`ports/`) in `/bin` and core runtime libraries (`libc/`, `ld-victorios.so.1`) in `/lib`. Place userspace programs (`userspace/programs/`) in `/usr/bin` and dynamic userspace libraries (`userspace/libs/`) in `/usr/lib`. Place external programs (`external/`) in `/usr/local/bin` and external shared libraries in `/usr/local/lib`. Place optional self-test artefacts (`tests/userland/`) in `/usr/libexec/tests`; omit `/sbin`, `/lib64`, and `/usr/lib64`.
- **TCB Documentation:** Record hardware, assembly, and UEFI assumptions in `verification/tcb_assumptions.md` and `models/sysml/verification/assumptions.sysml`.
- **Verifiable C++23 Subset:** Write pure, modular state transitions with bounded loops, explicit invariants, and zero UB.
- **Hardware Isolation:** Keep assembly and MMIO access separate from verifiable state-transition logic.
- **SMP Safety and Lock Hierarchy:** Protect shared kernel state with typed `IrqSpinLock` or `SpinLock` in documented lock order. Isolate per-CPU state via `GS`, use explicit atomic memory ordering, and keep QEMU `-smp 4` tests green.
- **Security and Zeroization:** Enforce `W^X`, `SMEP`, `SMAP`, and `copyFromUser`/`copyToUser`. Zero recycled memory and `FPU`/`SSE` state before reuse.
- **Fail-Closed and Bounded Ring-0 Code:** Prove rollback on allocation failure with zero leaks. Bound every Ring-0 loop statically.
- **Proof Integrity and Toolchain Pinning:** Keep `verification/toolchain.lock` current. Keep `vanguard.toml` schema-valid (fail-closed; put project extensions under `[custom]`), `[granularity]`, `strict_tcb_paths`, vacuity checks, host sanitisers, `libFuzzer` targets, and `test_matrix_check` green.
- **Module Architecture (`ARCH-001`):** Declare subsystem dependencies in a `ModuleDagSpec` `SysML` v2 model and keep all header and library graphs acyclic via `vanguard.py dag`.
- **TDD:** Write host GoogleTest (`GTest`) unit tests alongside freestanding code. Keep `gcov` at `>= 90%` lines, `>= 95%` functions, and `>= 70%` branches under `include/victorios/` (per-file `>= 80%` lines, `>= 60%` branches).
- **Zero Host STL:** Never include host C++ STL headers in `include/victorios/`, `boot/`, `kernel/`, `libc/`, `userspace/drivers/` (except `tests/`), or core Ring-3 servers under `userspace/{init,drv,blk,vfs,net,posix,lib}/`. Use `<stdint.h>`, `<stddef.h>`, and `victorios::types`. External libraries under `userspace/libs/` use hosted C++23 (`ISO/IEC 14882:2024`) and `POSIX.1-2024` with zero third-party dependencies and zero back-dependencies.
- **WebKit Formatting:** Format all `.hpp`, `.cpp`, `.h`, and `.c` files with `clang-format -i` using `.clang-format`.
- **Clean Code, Object-Oriented Programming (`OOP`), and `MISRA` C++:2023:** Follow `tools/vanguard/rules/CODING_STANDARDS.md` across Python and C++23 sources. Keep files within `<= 800` lines (`CC-009`), functions within `<= 50` body lines, `<= 5` parameters, `<= 4` nesting levels, and `<= 12` cyclomatic complexity. Apply `OOP` with encapsulated state, `const` defaults, obvious-only `auto`, `explicit`, `override`, `final`, virtual base destructors, and Rule of Zero or Five. Match C++23 namespaces to directory paths (`MISRA-M23-022`). Annotate unavoidable C++23 conflicts inline with `// misra-cpp23-exempt: <RULE-ID> (<feature-key>) - <rationale>`.
- **Doxygen Documentation:** Add `///` Doxygen comments to every namespace, struct, class, enum, field, method, function, concept, type alias, and constant.
- **Simplified Technical English (`ASD-STE100`), British English, and SI Units:** Write active British English sentences of `<= 25` words (`<= 20` procedural) using metric SI units. Expand specialised acronyms on first use; acronyms in [docs/acronym-allowlist.json](docs/acronym-allowlist.json) need no expansion.

## Build and Verification Commands

Configure the project with Clang, CMake, and Ninja:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
```

The `CMake` preflight checks `verification/toolchain.lock`, which pins Fedora 44 via `${VANGUARD_TOOLS_DIR}` (default `.cache/verify-tools`).
On non-pinned hosts, pass `-DVICTORIOS_SKIP_ENV_CHECK=ON` for local builds and use `tools/ci_container.py` for authoritative containerised verification.
When running `tools/vanguard/scripts/provision_tools.py` for VictoriOS, pass `--tools-dir .cache/verify-tools` so tools do not land in the submodule cache.

### Library-only verification

Use this workflow when only libraries under `userspace/libs/` change, including their tests, models, proofs and documentation.
Include each changed library and every library that the change affects through direct or indirect dependencies.
Check the CMake links and public interfaces. For example, a shared `gguf` contract can affect `tokenizer`, `compute` and `opencl`.
Use full verification for changes that affect the OS, shared project infrastructure or an uncertain scope.

1. Configure from the repository root as above. Enable `BUILD_TESTING` and `VICTORIOS_LIBS_BUILD_TESTS`.
2. Follow each affected library guide. Build only its named test target and run its exact CTest entry.
3. Run these Vanguard gates once for the change. They scan shared sources without executing OS tests.

```bash
ctest --test-dir build --no-tests=error --output-on-failure -R '^(webkit_format_check|doxygen_coverage_check|ste100_style_check|module_dag_check|code_standards_check)$'
```

4. Check that all five gates passed. Stop on any failure or missing test.
5. Run the Vanguard model audits and local proofs below. Replace `opencl` with the space-separated list of affected libraries.

```bash
PYTHONPATH=tools/vanguard python3 - opencl <<'PY'
from pathlib import Path
import sys
from vanguard.config import load_config
from vanguard.hooks import load_hook_module
from vanguard.proof_hygiene import audit_proof_hygiene
from vanguard.proofs import run_bmc_proofs, run_smt_proofs, run_tla_checks, verify_executed_proofs
from vanguard.sysml import validate_sysml_models
from vanguard.toolchain import verify_toolchain_lock
from vanguard.traceability import audit_requirements_and_traceability, audit_zero_orphan_code

config = load_config(Path.cwd())
tools = verify_toolchain_lock(config)
models = validate_sysml_models(config, tools)
_, rows = audit_requirements_and_traceability(config, models)
audit = audit_zero_orphan_code(config, rows, Path("build/docs/doxygen/xml").resolve())
hooks = load_hook_module(config)
hooks.post_traceability_audit(config.source_root, rows, audit)
audit_proof_hygiene(config, rows)

for name in sys.argv[1:]:
    prefix = f"userspace/libs/{name}/"
    local = [row for row in rows if prefix in row["component"]]
    if not local:
        raise SystemExit(f"No verification traces for {name}")
    # Narrow only proof discovery in memory. Keep Vanguard's solver limits and checks.
    for kind in ("smt", "tla", "bmc"):
        directory = f"{prefix}verification/{kind}"
        config.proofs[kind + "_dirs"] = [directory] if Path(directory).is_dir() else []
        config.proofs[kind + "_globs"] = []
    results = run_smt_proofs(config, tools) + run_tla_checks(config, tools) + run_bmc_proofs(config, tools)
    verify_executed_proofs(local, {result["file"] for result in results})
PY
```

Report the selected libraries, tests, proofs and gate results. Identify any missing evidence. Never claim full verification from this workflow.

Do not run unfiltered CTest, OS host tests, OS coverage, OS sanitiser suites or QEMU for library-only checks.
Both `sysml_verify` and `test_matrix_check` invoke the OS test matrix, including QEMU. Avoid their direct Vanguard commands here.

Keep the configured Git hooks and continuous integration gates intact. The pre-push hook still requires full verification.

### Driver-only verification

Use this workflow when only freestanding drivers under `userspace/drivers/<category>/<vendor>/<device>/` change, including tests, models, proofs and documentation.
Use full verification when changes affect the OS, shared project infrastructure or an uncertain scope.

1. Confirm `tools/vanguard/vanguard.py` exists before verification; initialise `tools/vanguard` first when absent.
2. Configure from the repository root with `-DBUILD_TESTING=ON` and `-DVICTORIOS_DRIVERS_BUILD_TESTS=ON`.
3. Build only `<device>_tests` and run its exact CTest entry.
4. Run these five shared Vanguard gates once without executing OS tests.

```bash
ctest --test-dir build --no-tests=error --output-on-failure -R '^(webkit_format_check|doxygen_coverage_check|ste100_style_check|module_dag_check|code_standards_check)$'
```

5. Check that all five gates passed. Stop on any failure or missing test.
6. Run the Vanguard model audits and local proofs below. Pass `<category>/<vendor>/<device>` paths such as `smbus/intel/i801`.

```bash
PYTHONPATH=tools/vanguard python3 - smbus/intel/i801 <<'PY'
from pathlib import Path
import sys
from vanguard.config import load_config
from vanguard.hooks import load_hook_module
from vanguard.proof_hygiene import audit_proof_hygiene
from vanguard.proofs import run_bmc_proofs, run_smt_proofs, run_tla_checks, verify_executed_proofs
from vanguard.sysml import validate_sysml_models
from vanguard.toolchain import verify_toolchain_lock
from vanguard.traceability import audit_requirements_and_traceability, audit_zero_orphan_code

config = load_config(Path.cwd())
tools = verify_toolchain_lock(config)
models = validate_sysml_models(config, tools)
_, rows = audit_requirements_and_traceability(config, models)
audit = audit_zero_orphan_code(config, rows, Path("build/docs/doxygen/xml").resolve())
hooks = load_hook_module(config)
hooks.post_traceability_audit(config.source_root, rows, audit)
audit_proof_hygiene(config, rows)

for driver_path in sys.argv[1:]:
    prefix = f"userspace/drivers/{driver_path}/"
    local = [row for row in rows if prefix in row["component"]]
    if not local:
        raise SystemExit(f"No verification traces for {driver_path}")
    # Narrow only proof discovery in memory. Keep Vanguard's solver limits and checks.
    for kind in ("smt", "tla", "bmc"):
        directory = f"{prefix}verification/{kind}"
        config.proofs[kind + "_dirs"] = [directory] if Path(directory).is_dir() else []
        config.proofs[kind + "_globs"] = []
    results = run_smt_proofs(config, tools) + run_tla_checks(config, tools) + run_bmc_proofs(config, tools)
    verify_executed_proofs(local, {result["file"] for result in results})
PY
```

Report the selected drivers, tests, proofs and gate results. Identify any missing evidence. Never claim full verification from this workflow.
Do not run unfiltered CTest, OS host tests, OS coverage, OS sanitiser suites or QEMU for driver-only checks.

### Full verification

Build all targets for full verification:

```bash
cmake --build build
```

Run the sovereign interactive `/bin/sh` shell in QEMU (pass `--with-selftests` or `--kvm` when needed):

```bash
python3 tools/run_qemu.py
```

Run the Core OS microbenchmark suite in QEMU (sequentially per `-smp` setting; supports `--compare-rev`, `--skip-selftests`, and `--kvm`):

```bash
python3 tools/bench_core_os.py --smp 1 --compare build/benchmarks/baseline_smp1.json
python3 tools/bench_core_os.py --smp 4 --compare build/benchmarks/baseline_smp4.json
```

Run all CTest entries for full verification:

```bash
ctest --test-dir build --output-on-failure -V -j 8
```

Never run two QEMU suites at once. A killed run can leave a stale `qemu-system-x86_64` process holding the lock on `build/posix_compliance/compliance-esp.img`. Check with `pgrep -f "qemu-system-x86_64 -machine"` and kill stale processes first.

Use these direct Vanguard commands only during full verification:

```bash
python3 tools/vanguard/vanguard.py dag .
python3 tools/vanguard/vanguard.py ste100 . build
python3 tools/vanguard/vanguard.py code-standards . build
python3 tools/vanguard/vanguard.py test-matrix . build
python3 tools/vanguard/vanguard.py sysml-verify . build
```

## Agent Skills

Follow the project and upstream Vanguard skills before large changes:

- [driver-development](.agents/skills/driver-development/SKILL.md) governs device-by-device hardware driver development under `userspace/drivers/` and `include/victorios/hal/`.
- [greenfield-requirements-capture](tools/vanguard/.agents/skills/greenfield-requirements-capture/SKILL.md) governs new greenfield subsystems and formal model creation.
- [feature-requirements-capture](tools/vanguard/.agents/skills/feature-requirements-capture/SKILL.md) governs brownfield feature changes, migrations, and multi-phase plans.
- [performance-profiling](.agents/skills/performance-profiling/SKILL.md) governs repeatable benchmarking, reliability profile sweeps, and hotspot attribution without `gprof`.
- [security-audit](.agents/skills/security-audit/SKILL.md) governs program security audits, threat modelling, sanitiser and fuzzing checks, and adversarial hardening under `userspace/programs/` and `userspace/libs/`.

## Quality Gates

For library-only work, complete [library-only verification](#library-only-verification).
For driver-only work, complete [driver-only verification](#driver-only-verification).
For full verification, pass all library tests and the following gates:

1. `host_unit_tests` runs the host `GTest` suite.
2. `qemu_uefi_boot_test` boots `BOOTX64.EFI` and `kernel.elf` in QEMU with OVMF.
3. `qemu_xcu_utilities_test` checks all 89 sovereign `XCU` utilities, `sh`, and `man` in QEMU.
4. `webkit_format_check` verifies WebKit formatting across all C and C++ files.
5. `doxygen_coverage_check` runs `doxygen` (`WARN_AS_ERROR`) and checks AST comment coverage.
6. `ste100_style_check` checks `ASD-STE100`, British English, and metric SI unit rules across Markdown and `///` comments.
7. `host_coverage_check` verifies `gcov` aggregate and per-file line, function, and branch coverage under `include/victorios/`.
8. `sysml_verify` checks `SysML` v2, hygiene, granularity, `TCB` paths, traceability, man pages, proofs, and the testing matrix.
9. `qemu_smp4_boot_test` boots with `-smp 4` and checks AP startup and `TLB` shootdowns.
10. `host_sanitisers_and_fuzz_check` runs `ASan`/`UBSan` host tests and bounded `libFuzzer` smoke checks.
11. `test_matrix_check` runs the 11-discipline full-spectrum testing matrix.
12. `code_standards_check` enforces Clean Code bounds, `OOP` discipline, directory-aligned namespaces, and `MISRA` C++:2023 rules via native `libclang`.
13. `module_dag_check` verifies the acyclic header dependency graph against `ModuleDagSpec`.

## Repository Layout

| Directory | Purpose | Status |
| :--- | :--- | :--- |
| `models/sysml/` | `SysML` v2 requirements, architecture, behaviour, and verification cases | Active |
| `verification/` | `TLA+`, `Z3` SMT, `ESBMC`/`CBMC` harnesses, and `tcb_assumptions.md` | Active |
| `docs/` | Acronym allowlist and project documentation | Active |
| `include/victorios/` | Shared freestanding C++23 core headers and HAL | Active |
| `boot/uefi/` | Custom PE/COFF UEFI bootloader | Active |
| `kernel/` | Freestanding ELF64 microkernel and `x86_64` assembly | Active |
| `userspace/` | Core Ring-3 servers (`init`, `drv`, `blk`, `vfs`, `net`, `posix`) and external `drivers/`, `libs/`, and `programs/` with local `models/sysml/` and `verification/` | Active |
| `libc/` | In-tree freestanding C++23 `libc.a`, `libm.a`, and C headers | Active |
| `ports/` | Sovereign `POSIX.1-2024` `XCU` utilities (`ports/xcu/`) | Active |
| `tests/` | Host `GTest` unit tests, Core OS microbenchmarks (`tests/bench/`), userland smoke apps (`tests/userland/`), and QEMU tests | Active |
| `tools/` | Vanguard submodule (`tools/vanguard`), verification hooks, cross-build scripts, `bench_core_os.py`, and `run_qemu.py` | Active |
| `external/` | Self-verified external ecosystem submodules (such as `external/fs/ironduke`) | Active |
