# Agent Guide — `xeon_pcu_ras`

This directory holds the freestanding Ring-3 Intel Xeon E5 v4 `PCU` `RAS` driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `ras::intel::xeon_pcu_ras`.
- Update `models/sysml/XeonPcuRasModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `xeon_pcu_ras_tests`, `xeon_pcu_ras_proof.py`, `xeon_pcu_ras_bmc.cpp`, and `XeonPcuRas.tla` after edits.
