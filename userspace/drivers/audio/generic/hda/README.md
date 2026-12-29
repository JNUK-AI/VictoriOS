# Generic Intel and `AMD` `HDA` Driver (`hda`)

This driver supports `PCI` class `0x040300` including Intel C610/X99 `HDA` (`8086:8d20`, host `00:1b.0`) and `AMD` Ellesmere `HDMI` audio (`1002:aaf0`, host `01:00.1`).

## Key Capabilities

- Discovers controllers across `PCI` root ports using breadth-first bus traversal.
- Decodes 64-bit `BAR0` (`16 kB` aligned) and masks read/write-one-to-clear `PCI` status bits.
- Encodes bounded codec verbs and linear audio stream formats cleanly.
- Manages `CORB`/`RIRB` command rings and `BDL` output stream control safely.

## Reference Specifications

- [Intel High Definition Audio (HDA) Specification, Revision 1.0a](https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf)
