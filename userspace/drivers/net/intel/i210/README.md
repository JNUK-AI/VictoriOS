# Intel `I210` Gigabit Ethernet Driver (`i210`)

This driver supports dual Intel `I210` (`8086:1533`, host `05:00.0` and `06:00.0`), `I211` (`8086:1539`), and `82576` (`8086:10c9`).

## Key Capabilities

- Discovers controllers behind `PCI` root ports using breadth-first bus traversal.
- Masks read/write-one-to-clear `PCI` status bits before enabling `MMIO` and bus-master `DMA`.
- Validates `MAC` addresses, `128 B`-aligned `DMA` rings, and `[14..1518 B]` Ethernet frames.
- Zeroes failed receive buffer slots and supports bounded reset and queue enable polling.

## Reference Specifications

- [Intel Ethernet Controller I210 Datasheet, Revision 3.7 (Doc. 333016)](https://www.intel.com/content/www/us/en/content-details/333016/intel-ethernet-controller-i210-datasheet.html)
- [Intel Ethernet Controller I210 Datasheet, Revision 3.7 (Direct Document)](https://cdrdv2-public.intel.com/333016/333016%20-%20I210_Datasheet_v_3_7.pdf)
