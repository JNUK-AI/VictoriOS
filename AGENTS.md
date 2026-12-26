# Agent Engineering Guide

This guide defines mandatory rules for contributors and automated agents working on **VictoriOS**. The project is a formally verified, base `POSIX.1-2024` compliant (not certified) `x86_64` SMP reference microkernel OS driven by `SysML` v2. See [ARCHITECTURE.md](ARCHITECTURE.md) and [README.md](README.md).

## Mandatory Engineering Rules

- **SysML v2 First:** Update models in `models/sysml/` before adding or changing any subsystem. Add a `doc /* ... */` block to every `package` and `def`. Wire every `part`, `port`, and `action` definition to a usage.
- **Normative Citations:** Tag every `SysML` v2 `requirement` with `@NormativeRef` (`standard`, `volume`, `clause`, `normType`). `tools/vanguard` rejects uncited requirements.
- **Formal Verification:** Pair each kernel, server, and `libc` module with `ESBMC`/`CBMC` harnesses and `Z3` or `TLA+` proofs.
- **External Userspace Components:** Place every driver, library, or program outside the core OS in its own folder under `userspace/` (`drivers/`, `libs/`, or `programs/`). Model each component first in its local `models/sysml/` folder using `SysML` v2 with `@NormativeRef` and `@VerificationTrace`. Pair its code with local formal proofs (`verification/bmc/`, `verification/smt/`, or `verification/tla/`), optional `TCB` assumptions, and host `GTest` tests. Follow the same zero-orphan-code and formal verification process as the base OS.
- **TCB Documentation:** Record hardware, assembly, and UEFI assumptions in `verification/tcb_assumptions.md` and `models/sysml/verification/assumptions.sysml`.
- **Verifiable C++23 Subset:** Write pure, modular state transitions with bounded loops, explicit invariants, and zero UB.
- **Hardware Isolation:** Keep assembly and MMIO access separate from verifiable state-transition logic.
- **SMP Safety and Lock Hierarchy:** Protect shared kernel state with typed `IrqSpinLock` or `SpinLock` in documented lock order. Isolate per-CPU state via `GS`, use explicit atomic memory ordering, and keep QEMU `-smp 4` tests green.
- **Security and Zeroization:** Enforce `W^X`, `SMEP`, `SMAP`, and `copyFromUser`/`copyToUser`. Zero recycled memory and `FPU`/`SSE` state before reuse.
- **Fail-Closed and Bounded Ring-0 Code:** Prove rollback on allocation failure with zero leaks. Bound every Ring-0 loop statically.
- **Proof Integrity and Toolchain Pinning:** Keep `verification/toolchain.lock` current. Keep `vanguard.toml` schema-valid (fail-closed; put project extensions under `[custom]`), `[granularity]`, `strict_tcb_paths`, vacuity checks, host sanitisers, `libFuzzer` targets, and `test_matrix_check` green.
- **Module Architecture (`ARCH-001`):** Declare subsystem dependencies in a `ModuleDagSpec` `SysML` v2 model and keep all header and library graphs acyclic via `vanguard.py dag`.
- **TDD:** Write host GoogleTest (`GTest`) unit tests alongside freestanding code. Keep `gcov` at `>= 90%` lines, `>= 95%` functions, and `>= 70%` branches under `include/victorios/` (per-file `>= 80%` lines, `>= 60%` branches).
- **Zero Host STL:** Never include host C++ STL headers in `include/victorios/`, `boot/`, `kernel/`, `libc/`, or core Ring-3 servers under `userspace/{init,drv,blk,vfs,net,posix,lib}/`. Use `<stdint.h>`, `<stddef.h>`, and `victorios::types`. External libraries under `userspace/libs/` use hosted C++23 (`ISO/IEC 14882:2024`) and `POSIX.1-2024` with zero third-party dependencies and zero back-dependencies.
- **WebKit Formatting:** Format all `.hpp`, `.cpp`, `.h`, and `.c` files with `clang-format -i` using `.clang-format`.
- **Clean Code, Object-Oriented Programming (`OOP`), and `MISRA` C++:2023:** Follow `tools/vanguard/rules/CODING_STANDARDS.md` across Python and C++23 sources. Keep files within `<= 800` lines (`CC-009`), functions within `<= 50` body lines, `<= 5` parameters, `<= 4` nesting levels, and `<= 12` cyclomatic complexity. Apply `OOP` with encapsulated state, `const` defaults, obvious-only `auto`, `explicit`, `override`, `final`, virtual base destructors, and Rule of Zero or Five. Match C++23 namespaces to directory paths (`MISRA-M23-022`). Annotate unavoidable C++23 conflicts inline with `// misra-cpp23-exempt: <RULE-ID> (<feature-key>) - <rationale>`.
- **Doxygen Documentation:** Add `///` Doxygen comments to every namespace, struct, class, enum, field, method, function, concept, type alias, and constant.
- **Simplified Technical English (`ASD-STE100`), British English, and SI Units:** Write active British English sentences of `<= 25` words (`<= 20` procedural) using metric SI units. Expand specialised acronyms on first use; acronyms in [docs/acronym-allowlist.json](docs/acronym-allowlist.json) need no expansion.

## Build and Verification Commands

Configure the project with Clang, CMake, and Ninja:

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
```

Build all targets:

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

Run all CMake Test (`CTest`) quality gates after every change:

```bash
ctest --test-dir build --output-on-failure -V
```

Never run two QEMU suites at once. A killed run can leave a stale `qemu-system-x86_64` process holding the lock on `build/posix_compliance/compliance-esp.img`. Check with `pgrep -f "qemu-system-x86_64 -machine"` and kill stale processes first.

Run Vanguard governance gates directly when iterating:

```bash
python3 tools/vanguard/vanguard.py dag .
python3 tools/vanguard/vanguard.py ste100 . build
python3 tools/vanguard/vanguard.py code-standards . build
python3 tools/vanguard/vanguard.py test-matrix . build
python3 tools/vanguard/vanguard.py sysml-verify . build
```

## Agent Skills

Follow the upstream Vanguard requirements-capture skills before large changes:

- [greenfield-requirements-capture](tools/vanguard/.agents/skills/greenfield-requirements-capture/SKILL.md) governs new greenfield subsystems and formal model creation.
- [feature-requirements-capture](tools/vanguard/.agents/skills/feature-requirements-capture/SKILL.md) governs brownfield feature changes, migrations, and multi-phase plans.

## Quality Gates

All existing gates must pass before finishing a task:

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
