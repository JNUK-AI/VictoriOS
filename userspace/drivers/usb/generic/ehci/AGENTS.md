# Agent Guide — `ehci`

This directory holds the freestanding Ring-3 generic `USB` 2.0 `EHCI` host controller driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `usb::generic::ehci`.
- Update `models/sysml/EhciModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `ehci_tests`, `ehci_proof.py`, `ehci_bmc.cpp`, and `Ehci.tla` after edits.
