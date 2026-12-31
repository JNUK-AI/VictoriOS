# Generic `USB` 2.0 `EHCI` Driver (`ehci`)

This driver supports `PCI` class `0x0C0320` including dual Intel C610/X99 `EHCI` (`8086:8d2d` `00:1a.0` and `8086:8d26` `00:1d.0`).

## Key Capabilities

- Decodes `1 kB`-aligned `BAR0` and masks read/write-one-to-clear `PCI` status bits.
- Performs bounded `BIOS`-to-OS ownership handoff through the `EECP` capability register.
- Sanitises `PORTSC` writes so change status flags are not cleared accidentally.
- Supports companion or `XHCI` port ownership handback through `releaseToCompanion()`.

## Reference Specifications

- [Enhanced Host Controller Interface (EHCI) Specification for Universal Serial Bus, Revision 1.0](https://www.intel.com/content/www/us/en/io/universal-serial-bus/enhanced-host-controller-interface-specification.html)
