# i801 Agent Engineering Guide

This guide defines mandatory rules for contributors working on `userspace/drivers/smbus/intel/i801/` inside **VictoriOS**.
Follow root rules in [AGENTS.md](../../../../../AGENTS.md) alongside these driver rules.

## Mandatory Engineering Rules

- **SysML v2 First:** Update `models/sysml/I801Model.sysml` before changing driver behaviour.
- **Direct Doc Blocks:** Add a `doc /* ... */` block to every `SysML` v2 `package` and `def`.
- **Normative Citations:** Tag every requirement with `@NormativeRef` (`'standard'`, `volume`, `clause`, `normType`).
- **Verification Traceability:** Link every requirement in `@VerificationTrace` to code, proofs, and `GTest` tests.
- **Freestanding C++23 Subset:** Never include host C++ STL headers in `include/` or `src/`.
- **Bounded Hardware Logic:** Bound every polling loop statically and clear `AUX_CTL` after block transfers.
- **Fail-Closed Safety:** Reject invalid BAR4 bases, invalid addresses, and write-protected SPD writes.
- **WebKit Formatting:** Format all `.hpp` and `.cpp` files with root `.clang-format`.
- **Doxygen Documentation:** Add `///` Doxygen comments and `@satisfies` tags to every declaration.
- **Simplified Technical English:** Write active British English sentences of `<= 25` words (`<= 20` procedural).

## Build and Verification Commands

1. Configure from the repository root with Clang, CMake, and Ninja:

```bash
cmake -B build -G Ninja -DBUILD_TESTING=ON -DVICTORIOS_DRIVERS_BUILD_TESTS=ON -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
```

2. Build the `i801_tests` target:

```bash
cmake --build build --target i801_tests
```

3. Run `i801_tests` in `CTest`:

```bash
ctest --test-dir build --no-tests=error -R "^i801_tests$" --output-on-failure -V
```

4. Complete the [root driver-only verification](../../../../../AGENTS.md#driver-only-verification) gates and proofs with argument `smbus/intel/i801`.
5. Use [full verification](../../../../../AGENTS.md#full-verification) when changes also affect core OS or QEMU files.

## Related Documents

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Overview: [README.md](README.md)
- TCB Assumptions: [verification/tcb_assumptions.md](verification/tcb_assumptions.md)
- Root Guide: [../../../../../AGENTS.md](../../../../../AGENTS.md)
