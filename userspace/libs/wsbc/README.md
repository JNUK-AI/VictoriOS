# Warspite bytecode (WSBC) runtime

`VO-02` provides a hosted C++23 library. Link the CMake target `wsbc` and include `<wsbc/Runtime.hpp>`.
Construct `wsbc::Runtime` with the complete binary string. Invalid modules throw `std::runtime_error`.
Call `invoke` with the export name, positional arguments and optional grants.
See [the native tests](tests/RuntimeTest.cpp) for a capability and its callback.

Run these commands from this directory with GoogleTest installed.

```sh
cmake -S . -B build -G Ninja -DCMAKE_CXX_COMPILER=clang++
cmake --build build
ctest --test-dir build --output-on-failure
```

The standalone host accepts a single JSON envelope on standard input with `wsbc-run --run-bc -`.
Use a hexadecimal module in `bc_hex` and an ordered array in `calls`.
A rejected module produces a diagnostic and exit status one. A call trap stays in the result array.
Neither the host nor the library needs a compiler at run time.

The binary fixtures come from Warspite `7de0b949540564188ad6406ad62866a3cda06def`.
The numbered modules follow the order in `verification/wsbc/v1/corpus.json`.
The map fixture uses the following source with `warspite --target=bc -`.

```
fn map_keys(m: Map<bytes, int>) -> [bytes] { return Map::keys(m); }
```
