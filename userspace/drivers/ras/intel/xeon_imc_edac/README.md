# Intel Xeon `IMC` `EDAC` Driver (`xeon_imc_edac`)

Freestanding Ring-3 C++23 driver for Intel Xeon E5 v4 memory controllers `MC0` (`ff:13.*`/`14.*`) and `MC1` (`ff:16.*`/`17.*`).

## Key Capabilities

- Decodes `TAD` wayness interleaves across four `DRAM` channels (`MC0`/`MC1`).
- Tracks even/odd rank corrected `ECC` error counts and overflow flags.
- Monitors `DIMM` temperature, over-temperature alarms, and thermal throttling.
- Clears latched error counters cleanly through bounded `ECAM` writes.

## Reference Specifications

- [Intel Xeon Processor E5 v4 Datasheet, Volume 2 (Doc. 333810)](https://www.intel.com/content/www/us/en/design/resource-design-center.html)
- [Intel 64 and IA-32 Architectures Software Developer Manuals, Volume 3](https://www.intel.com/content/www/us/en/developer/articles/technical/intel-sdm.html)
