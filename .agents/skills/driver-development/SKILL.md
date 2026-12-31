---
name: driver-development
description: >-
  Guides device-by-device hardware driver development in VictoriOS under
  userspace/drivers/ and include/victorios/hal/. Use this skill when adding,
  porting, hardening, verifying, or planning drivers for host PCI/PCIe devices,
  including advancing the ~/lspci.log hardware bring-up roadmap.
---

# VictoriOS Driver Development Skill

Develop one hardware device (or one defined stage for large devices such as AMD Ellesmere) per iteration. Follow all rules in [AGENTS.md](../../../AGENTS.md) and [driver-template-and-wiring.md](./references/driver-template-and-wiring.md).

## References and Tools

- Host hardware backlog and status: [host-hardware-roadmap.md](./references/host-hardware-roadmap.md)
- Component layout, SysML, C++23, proof, and Vanguard templates: [driver-template-and-wiring.md](./references/driver-template-and-wiring.md)
- Scaffold validator: [check_driver_scaffold.py](./scripts/check_driver_scaffold.py)
- `lspci` parser and triage helper: [parse_lspci.py](./scripts/parse_lspci.py)

## Seven-Phase Device Loop

### Phase 0 — Device Selection, Hardware Capture, and Prerequisite Audit

1. Select one pending item or stage from [host-hardware-roadmap.md](./references/host-hardware-roadmap.md), or use the device named by the user.
   Run `python3 .agents/skills/driver-development/scripts/parse_lspci.py lspci.log` (or `--triage all` / `--format json`) to triage `lspci` or `lspci -nn` captures.
2. Confirm exact hardware identifiers before writing register code.
   `~/lspci.log` lacks numeric IDs (`-nn`), so request or capture `lspci -nnvvv -s <BDF>` to lock Vendor:Device IDs, Subsystem IDs, BAR types/sizes, and MSI/MSI-X capabilities.
3. Audit core prerequisites:
   - Check whether `include/victorios/hal/Pci.hpp` supports the target bus (bus 0 legacy `0xCF8`/`0xCFC` vs multi-bus/ECAM for buses `01`, `05`, `06`).
   - Check interrupt routing (`IoApic.hpp`, multi-IOAPIC, or MSI/MSI-X support).
   - Check VT-d IOMMU domain attachment (`IommuVtd.hpp`, `kernel/KernelMain.cpp`).
   - Check kernel capability slots, DMA frame registration (`ObjectTable::registerFrame`), and `ServiceProtocol.hpp` IPC opcodes.
4. If a prerequisite needs separate sign-off, stop and report it.
   Otherwise implement missing shared bus primitives in `include/victorios/hal/` and `kernel/` before creating the peripheral driver.

### Phase 1 — SysML v2 Model First

1. Create `userspace/drivers/<category>/<vendor>/<device>/models/sysml/<Device>Model.sysml` before writing C++ code.
   Keep `userspace/drv/` strictly for the core `drv.elf` system server.
   Use `generic` as `<vendor>` for vendor-neutral class standards (for example `usb/generic/xhci`, `usb/generic/ehci`, and `audio/generic/hda`).
2. If extending `include/victorios/hal/`, syscalls, or IPC protocols, update the matching core model under `models/sysml/` first.
3. Follow all VictoriOS SysML v2 rules:
   - Direct `doc /* ... */` block on every `package` and `def`.
   - Every `part`, `port`, and `action` `def` wired to a usage.
   - Every `requirement` tagged with `@NormativeRef` (`'standard'`, `volume`, `clause`, `normType`) citing the authoritative datasheet or specification.
   - Granularity: `<= 25` words, 1 sentence, single `shall`, `<= 2` conjunctions, no `and/or`, `>= 2` leaf children per parent, and leaf symbol binding.
   - Every requirement traced with `@VerificationTrace`.
4. Wire the driver part into `models/sysml/architecture/system.sysml` under `ExternalUserspaceDrivers`.

### Phase 2 — Hardware-Isolated Freestanding C++23 Driver Core and Server/Adapter

1. Place driver files in `userspace/drivers/<category>/<vendor>/<device>/` (`include/<category>/<vendor>/<device>/`, `src/`, and server entrypoint/adapter).
2. Use the freestanding C++23 subset with zero host STL headers (`<stdint.h>`, `<stddef.h>`, `victorios::types`).
3. Isolate register and bus I/O behind C++23 concepts so state transitions compile on the host.
   Use `victorios::hal::MmioDevice`, `Mmio64Device`, `PortIoDevice`, `PortIo32Device`, or driver-specific mockable traits.
4. Enforce hardware safety invariants:
   - `static_assert(sizeof(...))` on every hardware register, descriptor, and ring layout.
   - Statically bounded loops with explicit timeout counters.
   - Fail-closed initialisation and rollback on allocation or hardware failure with zero leaks.
   - Zero recycled DMA buffers before reuse.
   - Mask upper 16-bit write-1-to-clear (`R/W1C`) PCI `STATUS` bits (`0x0000FFFFU`) during 32-bit `kPciRegCommandStatus` writes.
   - Validate `device < 32` and `function < 8` in PCI probe functions.
   - Check both `BUSY == 0` and a terminal status bit when polling hardware transfers after `START`.
   - Release hardware read-to-claim semaphores (such as `INUSE_STS`) at the end of `initialize()`.
   - Never report submission success without programming a hardware-visible DMA ring, doorbell, and writeback fence.
   - Populate every multi-page scatter-gather descriptor field (including 64-bit upper pointers) and decode capability requirements such as `HCSPARAMS2` scratchpads before Run.
   - Quiesce DMA engines (`IAA`, port stop, or `COMRESET`) and confirm hardware ownership ended before zeroing or reusing DMA memory; verify `PRDBC` byte counts on completion.
   - Track producer/consumer ring capacity (reserving Link TRBs or sentinel slots), use `volatile` descriptor accesses with barriers, and return `RingFull`/`WouldBlock` when full.
   - Validate shared response-ring tags (codec address, solicited bit), route unsolicited events separately, and drain stale entries after timeouts.
   - Clear mixed `RW`/`RW1C` registers using explicit masks instead of zero writes.
   - Place `set_tests_properties(<name>_tests PROPERTIES LABELS "unit")` inside the driver `CMakeLists.txt` (avoid CMake 3.28 `DIRECTORY` syntax).
   - Explicit atomic memory ordering for rings and shared state.
   - VT-d IOMMU domain attachment for every bus-master DMA device in `kernel/KernelMain.cpp`.
   - Capability-bounded Ring-3 mapping (`sysQueryFramePhys`, `sysMapFrame`, `sysPortIo`, `sysIrqWait`, `sysIrqAck`, `sysIpcReplyRecv` / `sysIpcReplyRecvFast`) with static position-independent executable (`PIE`) hardening flags.
5. Follow Clean Code (`<= 800` file lines, `<= 50` function body lines, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity).
   Apply OOP discipline, directory-aligned namespaces (`MISRA-M23-022`), `///` Doxygen comments, and WebKit formatting (`clang-format -i`).
   Write Simplified Technical English (`ASD-STE100`) British English prose with metric SI units.
6. Create component documentation: `AGENTS.md`, `ARCHITECTURE.md`, `README.md`, and `verification/tcb_assumptions.md`. Update `models/sysml/verification/assumptions.sysml` and `verification/tcb_assumptions.md` whenever extending core TCB hardware semantics.

### Phase 3 — Formal Verification

Pair the driver with local proofs under `userspace/drivers/<category>/<vendor>/<device>/verification/`:

1. `bmc/<device>_bmc.cpp`: `ESBMC`/`CBMC` harness using mock MMIO/port I/O, nondeterministic inputs, and fail-closed bounds assertions.
   Use bounded unwinding (never `--no-unwinding-assertions`) and mandatory `VICTORIOS_BMC_VACUITY_PROBE` / `VANGUARD_VACUITY_PROBE`.
2. `smt/<device>_proof.py`: `Z3` bitvector proofs covering BAR/ring/DMA address bounds, register bitfield encoding, overflow freedom, non-aliasing, and `check_sat` non-vacuity checks.
3. `tla/<Device>.tla` and `<Device>.cfg`: model-check concurrent ring producer/consumer, IRQ mask/ack races, or reset/reclaim protocols.

### Phase 4 — Host TDD, Sanitisers, Fuzzing, and QEMU Verification

1. Add host `GTest` suites in `userspace/drivers/<category>/<vendor>/<device>/tests/<Device>Test.cpp` covering initialisation, happy paths, invalid/reject/error/fail/overflow/bounds/timeout/rollback paths, and zeroisation using deterministic mocks.
   Never mutate mock hardware flags directly inside test bodies to hide driver state leaks.
   Include adversarial tests for ring overflow/backpressure, timeout quiesce-before-reuse, short transfers (`PRDBC`), multi-page DMA crossings, capability-driven scratchpads, unsolicited/stale responses, and mixed `RW1C` clears.
2. Add `verification/fuzz/fuzz_<device>.cpp` whenever parsing untrusted hardware or firmware structures (VBIOS/AtomBIOS, USB descriptors, HDA verb responses, Ethernet frames, or descriptor rings).
3. When QEMU 10.x emulates the device, add or extend a QEMU test under `tests/qemu/`.
   See the emulation matrix in [driver-template-and-wiring.md](./references/driver-template-and-wiring.md).
4. Never run two QEMU suites concurrently. Before starting QEMU, check `pgrep -f "qemu-system-x86_64 -machine"` and kill stale processes first.

### Phase 5 — Build, `vanguard.toml`, and Quality-Gate Wiring

1. Confirm `tools/vanguard/vanguard.py` exists; initialise `tools/vanguard` first when absent.
2. Update per-driver entries in `userspace/drivers/CMakeLists.txt`, root `CMakeLists.txt`, and `vanguard.toml` following [driver-template-and-wiring.md](./references/driver-template-and-wiring.md).
   If introducing new hardware acronyms, also update `docs/acronym-allowlist.json`.
   Root `userspace/drivers/` CMake wiring, `vanguard.toml` directory roots, and `_audit_external_userspace_drivers` in `tools/victorios_verify_hooks.py` are already pre-wired.
3. Run the scaffold check:
   ```bash
   python3 .agents/skills/driver-development/scripts/check_driver_scaffold.py userspace/drivers/<category>/<vendor>/<device>
   ```
4. Format modified C/C++ files with `clang-format -i`.
5. For driver-only changes, run [Driver-only verification](../../../AGENTS.md#driver-only-verification) (targeted `<device>_tests`, the five shared static Vanguard gates, and local proofs without OS/QEMU suites).
   For changes affecting `include/victorios/hal/`, `kernel/`, core `models/sysml/`, or `tests/qemu/`, run [Full verification](../../../AGENTS.md#full-verification).

### Phase 6 — Roadmap Update and Handoff

1. Update the device row and Progress Log in [host-hardware-roadmap.md](./references/host-hardware-roadmap.md).
2. Record all five evidence columns (`Host Unit`, `Formal Proofs`, `QEMU Device`, `Bare Metal`, `Server Wired`) instead of a single label, along with remaining hardware-only follow-ups.
3. Summarise changes and propose the next device or stage from the roadmap.
