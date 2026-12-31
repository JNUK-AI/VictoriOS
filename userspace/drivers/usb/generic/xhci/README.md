# Generic `USB` 3.0 `XHCI` Driver (`xhci`)

This driver supports `PCI` class `0x0C0330` including Intel C610/X99 `XHCI` (`8086:8d31`, host `00:14.0`) and `QEMU` `qemu-xhci`.

## Key Capabilities

- Decodes 64-bit `BAR0` (`64 kB` aligned) and masks read/write-one-to-clear `PCI` status bits.
- Validates `64 B`-aligned `DMA` rings against controller 64-bit addressing support.
- Sanitises `PORTSC` writes so change bits and port enable flags remain protected.
- Manages Command and Event `TRB` rings with producer/consumer cycle toggling.

## Reference Specifications

- [eXtensible Host Controller Interface for Universal Serial Bus (XHCI) Specification, Revision 1.2](https://www.intel.com/content/dam/www/public/us/en/documents/technical-specifications/extensible-host-controler-interface-usb-xhci.pdf)
