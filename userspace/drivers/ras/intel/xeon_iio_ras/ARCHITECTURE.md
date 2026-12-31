# Architecture — `xeon_iio_ras`

`userspace/drivers/ras/intel/xeon_iio_ras/` attributes `PCI` Express and `IIO` fabric faults on Intel Xeon E5 v4 platforms.

## Modules

- `XeonIioRasTypes.hpp` / `XeonIioRasTypes.cpp`: Device identifiers, register offsets, severity/root-cause enums, and pure classifiers.
- `XeonIioRasDriver.hpp`: Bounded `00:05.2` probe, `IIO` global error snapshot, `AER` correlation, and `R/W1C` clear.
- `XeonIioRasRing3Adapter.hpp`: Audited Ring-3 capability-confined `ECAM` frame mapper.
