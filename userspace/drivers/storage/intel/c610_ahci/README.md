# Intel C610/X99 `AHCI` Driver (`c610_ahci`)

This driver supports Intel C610/X99 sSATA (`8086:8d62`, host `00:11.4`), C610/X99 SATA (`8086:8d02`), and ICH9 `AHCI` (`8086:2922`).

## Key Capabilities

- Validates `2 kB` (14-port) and `4 kB` (30-port) `ABAR` register apertures.
- Masks read/write-one-to-clear `PCI` status bits before enabling `MMIO` and bus-master `DMA`.
- Checks `DMA` ranges against `CAP.S64A` and zeroes buffers on initialisation or read failure.
- Performs bounded `CAP2.BOH`/`BOHC` `BIOS`/OS ownership handoff before port startup.

## Reference Specifications

- [SATA Advanced Host Controller Interface (AHCI) Specification, Revision 1.3.1](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/serial-ata-ahci-spec-rev1-3-1.pdf)
- [Intel C610 Series Chipset and X99 Chipset Platform Controller Hub Datasheet (Doc. 330788)](https://www.intel.com/content/www/us/en/products/docs/chipsets/c610-x99-chipset-datasheet.html)
