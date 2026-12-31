# Agent Guide — `hda`

This directory holds the freestanding Ring-3 shared Intel and `AMD` `HDA` audio driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `audio::generic::hda`.
- Update `models/sysml/HdaModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `hda_tests`, `hda_proof.py`, `hda_bmc.cpp`, and `Hda.tla` after edits.
