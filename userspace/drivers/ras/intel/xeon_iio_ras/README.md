# Intel Xeon `IIO` `RAS` Driver (`xeon_iio_ras`)

Freestanding Ring-3 C++23 driver for Intel Xeon E5 v4 `IIO` `RAS` (`8086:6f2a`, host `00:05.2`) and `PCI` Express `AER` attribution.

## Key Capabilities

- Probes `00:05.2` with strict device and function bounds validation.
- Captures `GFERRST`, `GNERRST`, and `VT-d` uncorrectable error status registers.
- Correlates root-port `AER` status and error source `BDF` via `PcieAerInspector`.
- Clears sticky status bits safely using write-one-to-clear operations.

## Reference Specifications

- [Intel Xeon Processor E5 v4 Datasheet, Volume 2 (Doc. 333810)](https://www.intel.com/content/www/us/en/design/resource-design-center.html)
- [PCI Express Base Specification](https://pcisig.com/specifications)
