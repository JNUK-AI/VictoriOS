# Agent Guide — `xeon_iio_ras`

This directory holds the freestanding Ring-3 Intel Xeon E5 v4 `IIO` `RAS` driver.

## Rules

- Keep all headers and `src/` free of host C++ STL headers.
- Match namespaces to `ras::intel::xeon_iio_ras`.
- Update `models/sysml/XeonIioRasModel.sysml` before changing driver code.
- Format C++ files with WebKit `.clang-format` rules.
- Build and run `xeon_iio_ras_tests`, `xeon_iio_ras_proof.py`, `xeon_iio_ras_bmc.cpp`, and `XeonIioRas.tla` after edits.
