# Agent Guide — `xeon_imc_edac`

This directory holds the freestanding Ring-3 Intel Xeon E5 v4 `IMC` `EDAC` driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `ras::intel::xeon_imc_edac`.
- Update `models/sysml/XeonImcEdacModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `xeon_imc_edac_tests`, `xeon_imc_edac_proof.py`, `xeon_imc_edac_bmc.cpp`, and `XeonImcEdac.tla` after edits.
