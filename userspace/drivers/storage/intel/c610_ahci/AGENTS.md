# Agent Guide — `c610_ahci`

This directory holds the freestanding Ring-3 Intel C610/X99 and ICH9 `AHCI` storage driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `storage::intel::c610_ahci`.
- Update `models/sysml/C610AhciModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `c610_ahci_tests`, `c610_ahci_proof.py`, `c610_ahci_bmc.cpp`, and `C610Ahci.tla` after edits.
