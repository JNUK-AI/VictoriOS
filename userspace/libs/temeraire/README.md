# Sovereign 2D and 3D Vector Graphics Library (`temeraire`)

`userspace/libs/temeraire/` implements a formally verified, tile-based `C++23` vector and scene rendering library for VictoriOS and Linux hosts.
It serves `64x64` dirty-tile multi-region surfaces for `Dreadnought` and offscreen multisample scene rendering, entity picking, and vector lettering for `Orion`.

## Build and Test

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang -DBUILD_TESTING=ON -DVICTORIOS_LIBS_BUILD_TESTS=ON
cmake --build build --target temeraire temeraire_tests
ctest --test-dir build --output-on-failure -R '^temeraire_tests$'
```

## Formal Assurance

- `models/sysml/temeraire_requirements.sysml`: Normative requirements `TEM-001` through `TEM-010` (`10` parents and `40` leaves).
- `models/sysml/temeraire_architecture.sysml`: Acyclic `TemeraireBlocks` subsystem architecture.
- `models/sysml/temeraire_verification.sysml`: Complete `@VerificationTrace` bindings for all `50` requirements.
- `verification/smt/`: Five `Z3` `SMT` proof scripts covering algebra, bounds, clipping, shading, and tile parity.
- `verification/tla/`: Four `TLA+`/`TLC` models covering target lifecycle, command stacks, backend fallback, and atomic commits.
- `verification/bmc/`: Six `ESBMC` harnesses with unwinding bounds and vacuity probes.
- `verification/fuzz/fuzz_temeraire.cpp`: Bounded `libFuzzer` target checking all core library subsystems.
