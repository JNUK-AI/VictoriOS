# Intel I801 SMBus Driver (`i801`)

Freestanding Ring-3 C++23 driver for Intel C610/X99 (`8086:8d22`) and ICH9 (`8086:2930`) SMBus controllers.

## Hardware Target (`00:1f.3`)

- **Device:** Intel Corporation C610/X99 series chipset SMBus Controller (`8086:8d22`, `rev 05`).
- **Subsystem:** ASUSTeK (`1043:8600`).
- **Interrupt:** Pin C routed to `IRQ 18`.
- **BAR0 MMIO:** `0xfbf15000` (64-bit, non-prefetchable, `256` bytes).
- **BAR4 I/O:** `0x0580` (`32` bytes, `0x0580` to `0x059F`).
- **QEMU Target:** `-device ich9-smb` (`8086:2930`).

## Scope

Supports PCI probing, `HOSTC` sanitisation, Quick, Byte, Byte Data, Word Data, and 32-byte Block Data transfers.
Supports `INUSE_STS` bus semaphore control and `SPD_WD` EEPROM write protection.

## Build and Test

Build and run the `GTest` suite from the repository root:

```bash
cmake -B build -G Ninja -DBUILD_TESTING=ON -DVICTORIOS_DRIVERS_BUILD_TESTS=ON -DCMAKE_CXX_COMPILER=/usr/bin/clang++ -DCMAKE_C_COMPILER=/usr/bin/clang
cmake --build build --target i801_tests
ctest --test-dir build --no-tests=error -R "^i801_tests$" --output-on-failure -V
```

## Reference Specifications

- [Intel C610 Series Chipset and X99 Chipset Platform Controller Hub Datasheet (Doc. 330788)](https://www.intel.com/content/www/us/en/products/docs/chipsets/c610-x99-chipset-datasheet.html)
- [System Management Bus Specification, Version 2.0](https://smbus.org/specs/smbus20.pdf)

## Documentation

- Architecture: [ARCHITECTURE.md](ARCHITECTURE.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- TCB Assumptions: [verification/tcb_assumptions.md](verification/tcb_assumptions.md)
- `SysML` v2 Model: `models/sysml/I801Model.sysml`
- Formal Verification: `verification/`
