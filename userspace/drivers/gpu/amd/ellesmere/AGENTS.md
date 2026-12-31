# Agent Guide — `ellesmere`

This directory holds the freestanding Ring-3 `AMD` Ellesmere Polaris `GPU` driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `gpu::amd::ellesmere`.
- Update `models/sysml/EllesmereModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `ellesmere_tests`, `ellesmere_proof.py`, `ellesmere_bmc.cpp`, and `Ellesmere.tla` after edits.
