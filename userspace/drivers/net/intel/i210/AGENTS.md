# Agent Guide — `i210`

This directory holds the freestanding Ring-3 Intel `I210` Gigabit Ethernet driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `net::intel::i210`.
- Update `models/sysml/I210Model.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `i210_tests`, `i210_proof.py`, `i210_bmc.cpp`, and `I210.tla` after edits.
