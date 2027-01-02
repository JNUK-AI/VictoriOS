# Portable diagram library

The library provides rectangle picking, directed graph queries and hierarchical layout.
It uses caller-owned storage. It requires no graphics library, operating system service or standard library header.
See [ARCHITECTURE.md](ARCHITECTURE.md) for the storage layout, coordinate rules, and requirement map.

Build and test from this directory.

```sh
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++
cmake --build build
ctest --test-dir build --output-on-failure
```

The [test data](tests/centurion.txt) uses Vanguard's independent reference for Centurion `66aebea154c4097ce1beb3a036dd04bde339dc53`.
Sort the union of requirement identifiers and target paths by byte order. Number them from one.

The header gives vertex count, start identifier and edge count. The start represents `REQ-CPP23-15-01-L01`.
Read one origin and destination per edge in reference order.
The final two rows contain downstream and upstream sets. Each row starts with its size.
