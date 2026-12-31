# Intel I801 SMBus Driver Architecture

This driver controls Intel C610/X99 (`8086:8d22`) and ICH9 (`8086:2930`) SMBus host controllers.
It lives under `userspace/drivers/smbus/intel/i801/` as a freestanding Ring-3 C++23 module.

## Component Flow

```mermaid
flowchart LR
    Pci["probeI801Pci"] --> Info["I801DeviceInfo"]
    Info --> Drv["I801Driver<Io>"]
    Drv --> Port["Ring3I801PortIo"]
    Port --> Sys["sysPortReadByte / sysPortWriteByte"]
```

## Modules and Layout

| Path | Responsibility |
| :--- | :--- |
| `include/smbus/intel/i801/I801Types.hpp` | PCI constants, register offsets, bitmasks, `SmbusStatus`, and validators. |
| `src/I801Types.cpp` | Pure BAR4 decoding, `HOSTC` sanitisation, address checks, and status mapping. |
| `include/smbus/intel/i801/I801Driver.hpp` | PCI probe, bounded scalar and block transfers, semaphore, and abort logic. |
| `include/smbus/intel/i801/I801Ring3PortIo.hpp` | Ring-3 `IoPort` capability adapter confined to one slot. |
| `tests/I801Test.cpp` | Host `GTest` suite with deterministic PCI and SMBus port mocks. |
| `models/sysml/I801Model.sysml` | `SysML` v2 standards, requirements, block contract, and verification traces. |
| `verification/smt/i801_proof.py` | `Z3` SMT proofs for BAR4, `HOSTC`, addresses, words, and blocks. |
| `verification/bmc/i801_bmc.cpp` | `ESBMC`/`CBMC` harness with vacuity probe and symbolic checks. |
| `verification/tla/I801.tla` | `TLA+` model for semaphore exclusivity, polling bounds, and `E32B` cleanup. |

## Requirements and Standards

| Requirement | Summary | Normative Source |
| :--- | :--- | :--- |
| `VICTORIOS-DRV-I801-001` | Validate device identity, BAR4 alignment, and `HOSTC` flags before access. | Intel C610/X99 PCH Datasheet |
| `VICTORIOS-DRV-I801-002` | Enforce address bounds, SPD write protection, and error precedence. | SMBus Specification 2.0 |
| `VICTORIOS-DRV-I801-003` | Execute bounded transfers with `KILL` recovery and `E32B` cleanup. | Intel C610/X99 PCH Datasheet |
| `VICTORIOS-DRV-I801-004` | Confine Ring-3 port I/O to capability syscalls. | Intel C610/X99 PCH Datasheet |

## Formal Verification Invariants

- `SemaphoreMutexInv`: Every active or aborting transfer holds a valid client owner in `INUSE_STS`.
- `PollsBoundedInv`: Status polling never exceeds `MaxPolls`.
- `IdleCleanAuxInv`: `AUX_CTL.E32B` clears before returning to idle, done, or faulted states.
- `ActiveImpliesInitInv`: Transfers run only after initialisation succeeds.

## Related Documents

- Overview: [README.md](README.md)
- Engineering Rules: [AGENTS.md](AGENTS.md)
- TCB Assumptions: [verification/tcb_assumptions.md](verification/tcb_assumptions.md)
