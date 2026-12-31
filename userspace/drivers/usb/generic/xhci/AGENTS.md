# Agent Guide — `xhci`

This directory holds the freestanding Ring-3 generic `USB` 3.0 `XHCI` host controller driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `usb::generic::xhci`.
- Update `models/sysml/XhciModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `xhci_tests`, `xhci_proof.py`, `xhci_bmc.cpp`, and `Xhci.tla` after edits.
