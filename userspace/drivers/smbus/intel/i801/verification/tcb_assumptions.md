# Trusted Computing Base (TCB) Assumptions — `i801`

This document records hardware and syscall boundary files for `userspace/drivers/smbus/intel/i801/`.

## Audited Boundaries

| File | Scope |
| :--- | :--- |
| `userspace/drivers/smbus/intel/i801/include/smbus/intel/i801/I801Ring3PortIo.hpp` | Ring-3 port I/O adapter forwarding reads and writes to `sysPortReadByte` and `sysPortWriteByte`. |

## Hardware Semantics

- Intel C610/X99 (`8086:8d22`, `00:1f.3`, `BAR4 = 0x0580`, `IRQ 18` Pin C) and ICH9 (`8086:2930`) SMBus registers follow root `VICTORIOS-TCB-004`.
- The kernel enforces `IoPort` capability bounds covering only the 32-byte BAR4 aperture (`0x0580` to `0x059F` on host `00:1f.3`).
- Pure register transitions, address validation, status classification, and bounded polling remain outside this TCB boundary.
