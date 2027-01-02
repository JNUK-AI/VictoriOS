# Sovereign 2D and 3D Vector Graphics Library (`temeraire`)

`userspace/libs/temeraire/` implements a formally verified, tile-based `C++23` vector and scene rendering library.
It targets VictoriOS and Linux hosts with zero third-party graphics dependencies.
It serves `64x64` dirty-tile multi-region surfaces for `Dreadnought`.
It also provides offscreen multisample scene rendering, entity picking, and vector lettering for `Orion`.

## Documentation Index

| Document | Audience & Purpose |
| :--- | :--- |
| [ARCHITECTURE.md](ARCHITECTURE.md) | Pipeline dataflows, state machines, coordinate rules, and memory ownership diagrams |
| [docs/api-map.md](docs/api-map.md) | Header-to-invariant map covering all `18` public headers, `19` source files, and formal proofs |
| [docs/cookbook.md](docs/cookbook.md) | Minimal copyable `C++23` recipes for `DreadnoughtBridge` and `OrionFacade` |
| [AGENTS.md](AGENTS.md) | Mandatory engineering guardrails distilled from `ESC-2027-001` through `ESC-2027-011` |
| [coordinates-and-winding.svg](docs/figures/coordinates-and-winding.svg) | Right-handed camera space, reversed-Z depth, top-left fill rule, and tile hierarchy |
| [memory-and-ownership.svg](docs/figures/memory-and-ownership.svg) | `AttachmentArena`, `MultiRegionSurface` stride, and `CommandList2D` edge-pool rebinding |

## Build and Test

```bash
cmake -B build -G Ninja -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang -DBUILD_TESTING=ON -DVICTORIOS_LIBS_BUILD_TESTS=ON
cmake --build build --target temeraire temeraire_tests
ctest --test-dir build --output-on-failure -R '^temeraire_tests$'
```

## Formal Assurance

- `models/sysml/temeraire_requirements.sysml`: Normative requirements `TEM-001` through `TEM-010` (`10` parents and `41` leaves, including `TEM-002-05`).
- `models/sysml/temeraire_architecture.sysml`: Acyclic `TemeraireBlocks` subsystem architecture.
- `models/sysml/temeraire_verification.sysml`: Complete `@VerificationTrace` bindings for all `51` requirements.
- `verification/smt/`: Five `Z3` `SMT` proof scripts covering algebra, bounds, clipping, shading, and tile parity.
- `verification/tla/`: Four `TLA+`/`TLC` models covering target lifecycle, command stacks, backend fallback, and atomic commits.
- `verification/bmc/`: Six `ESBMC` harnesses with unwinding bounds and vacuity probes.
- `verification/fuzz/fuzz_temeraire.cpp`: Bounded `libFuzzer` target checking all core library subsystems.
