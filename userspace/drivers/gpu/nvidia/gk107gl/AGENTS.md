# Agent Guide — `gk107gl`

This directory holds the freestanding Ring-3 `NVIDIA` Kepler `GK107GL` `GRID` `K1` `GPU` driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `gpu::nvidia::gk107gl`.
- Update `models/sysml/Gk107glModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `gk107gl_tests`, `gk107gl_proof.py`, `gk107gl_bmc.cpp`, and `Gk107gl.tla` after edits.
