# Intel Xeon `PCU` `RAS` Driver (`xeon_pcu_ras`)

Freestanding Ring-3 C++23 driver for Intel Xeon E5 v4 Power Control Unit functions (`ff:1e.0`–`1e.4`, `ff:1f.0`, `ff:1f.2`).

## Key Capabilities

- Decodes `MCA_ERR_SRC_LOG` into `CATERR`, `IERR`, and `MCERR` reset causes.
- Tracks `THERMTRIP`, `PROCHOT`, `VR` hot, over-temperature, and power-limit clipping flags.
- Probes all seven Broadwell-EP `PCU` functions with bounded `BDF` validation.
- Clears sticky error-source bits safely through write-one-to-clear operations.

## Reference Specifications

- [Intel Xeon Processor E5 v4 Datasheet, Volume 2 (Doc. 333810)](https://www.intel.com/content/www/us/en/design/resource-design-center.html)
- [Intel 64 and IA-32 Architectures Software Developer Manuals, Volume 3](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)
