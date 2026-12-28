# opencl Agent Engineering Guide

This guide defines mandatory rules for contributors working on `userspace/libs/opencl/` inside **VictoriOS**.
Follow root rules in [AGENTS.md](../../../AGENTS.md) alongside these library rules.

## Mandatory Engineering Rules

- **SysML v2 and TLA+ First:** Update `models/sysml/` and `verification/tla/` before changing behaviour.
- **Direct Doc Blocks:** Add a `doc /* ... */` block to every `SysML` v2 `package` and `def`.
- **Normative Citations:** Tag every requirement with `@NormativeRef` (`'standard'`, `volume`, `clause`, `normType`).
- **Verification Traceability:** Link every requirement in `@VerificationTrace` to code, proofs, and `GTest` tests.
- **Hosted C++23 Subset:** Use hosted C++23 (`ISO/IEC 14882:2024`) and `POSIX.1-2024` only.
- **Zero Back-Dependencies:** Never include core OS headers (`victorios/`, `kernel/`, `boot/`) or external application headers.
- **Zero Third-Party Libraries:** Use only the C++23 standard library, `POSIX`, and declared sibling libraries.
- **GTest Unit Tests:** Add `GTest` cases in `tests/` for every new behaviour and edge case.
- **WebKit Formatting:** Format all `.hpp`, `.cpp`, and `.cl` files with root `.clang-format`.
- **Doxygen Documentation:** Add `///` Doxygen comments to every public and private declaration.
- **Simplified Technical English:** Write active sentences of `<= 25` words (`<= 20` for procedural steps).

## Build and Verification Commands

1. Configure VictoriOS from the repository root with Clang, CMake and Ninja:

```bash
cmake -B build -G Ninja -DBUILD_TESTING=ON -DVICTORIOS_LIBS_BUILD_TESTS=ON -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
```

2. Build the `opencl_tests` target:

```bash
cmake --build build --target opencl_tests
```

3. Run `opencl_tests` in `CTest`:

```bash
ctest --test-dir build --no-tests=error -R "^opencl_tests$" --output-on-failure -V
```

4. For library-only changes, repeat the targeted tests for each affected sibling library.
5. Complete the [root library-only verification](../../../AGENTS.md#library-only-verification) gates and proofs. Do not run OS or QEMU tests.
6. Use [full verification](../../../AGENTS.md#full-verification) when the change also affects the OS or shared project infrastructure.

## Dependencies

- Sibling library `compute` (`userspace/libs/compute`) and `POSIX` `dlopen`.

## Related Documents

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Overview: [README.md](README.md)
- Root Guide: [../../../AGENTS.md](../../../AGENTS.md)
