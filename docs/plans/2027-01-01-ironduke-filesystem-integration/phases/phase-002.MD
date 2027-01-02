# Phase 002: Multi-Client `blk.elf`, `IPC` ABI & Server Provisioning

[Back to Plan Index](../PLAN.md) | Previous: [Phase 001](./phase-001.MD) | Next: [Phase 003](./phase-003.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `002` |
| Title | Multi-Client `blk.elf`, `IPC` ABI & Server Provisioning |
| Covered Regions | `R2` |
| Prerequisite Phases | `001` |
| Assigned Requirement Deltas | `VICTORIOS-IRONDUKE-002`, `VICTORIOS-IRONDUKE-002-01`, `VICTORIOS-IRONDUKE-002-02`, `VICTORIOS-IRONDUKE-002-03`, `VICTORIOS-IRONDUKE-002-04`, `MODIFY VICTORIOS-SRV-BLK-001` |
| Status | `PLANNED` |

## Objective

Extend the Ring-3 `IPC` ABI with Iron Duke virtual buffer addresses, capability badge identifiers, and `VfsOp::IronDukeCtl`. Upgrade `blk.elf` to demultiplex multiple callers onto separate `8192 B` shared buffers and explicit `AHCI` ports so Iron Duke receives raw sectors without double encryption while `ext2` retains `BlkCryptoVolume`. Provision endpoints and shared frames for `ironduke.elf` in `KernelBootServers.cpp` and supervise it in `init.elf`, skipping cleanly when the module is absent.

## Entry Criteria

- Phase 001 exit criteria verified and green.
- `VICTORIOS_ENABLE_IRONDUKE=ON` resolves `external/fs/ironduke/include` cleanly.
- Existing `blk.elf`, `init.elf`, and `ext2` tests pass before edits.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-IRONDUKE-002` | — | `R2` | The kernel, block, and init servers shall provision isolated `IPC` channels, multi-drive block routing, and bounded supervision for `ironduke.elf`. | `models/sysml/requirements/ironduke_reqs.sysml` (modified) | `sysml-verify`, `integration` |
| `VICTORIOS-IRONDUKE-002-01` | `VICTORIOS-IRONDUKE-002` | `R2` | The `IPC` protocol header shall define Iron Duke buffer addresses, badge constants, and the `VfsOp::IronDukeCtl` opcode within existing wire bounds. | `include/victorios/ipc/ServiceProtocol.hpp` (modified) | `unit`, `sysml-verify` |
| `VICTORIOS-IRONDUKE-002-02` | `VICTORIOS-IRONDUKE-002` | `R2` | The block server shall demultiplex caller badges onto separate `8192 B` buffers and route raw Iron Duke transfers by explicit `AHCI` port. | `userspace/blk/BlkMain.cpp` (modified) | `unit`, `integration`, `resilience` |
| `VICTORIOS-IRONDUKE-002-03` | `VICTORIOS-IRONDUKE-002` | `R2` | The kernel boot loader shall mint endpoints, shared frames, and optional `ironduke.boot` capabilities for `ironduke.elf` while skipping absent modules cleanly. | `kernel/KernelBootServers.cpp` (modified) | `smoke`, `integration`, `security` |
| `VICTORIOS-IRONDUKE-002-04` | `VICTORIOS-IRONDUKE-002` | `R2` | The init server shall register `ironduke.elf` when present and supervise abnormal exits within bounded restart limits. | `userspace/init/InitMain.cpp` (modified) | `unit`, `resilience` |

### Modified Requirements (`MODIFY`)

| Requirement ID | Prior Wording | Updated `shall` Statement | Compatibility Impact |
| :--- | :--- | :--- | :--- |
| `VICTORIOS-SRV-BLK-001` | The block server shall enforce disk block bounds, buffer isolation, and cache flushes. | The block server shall enforce disk block bounds, multi-client buffer isolation, port routing, and cache flushes. | Backwards-compatible: `vfs.elf` (`ext2`) retains `BlkCryptoVolume` encryption on its existing buffer and default `AHCI` port. |

### Deprecated Requirements (`DEPRECATE`)

None in this phase.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model updates before editing source files:

- `models/sysml/requirements/ironduke_reqs.sysml` (modified): Add `VICTORIOS-IRONDUKE-002` and leaves `-01` through `-04` with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/requirements/server_reqs.sysml` (modified): Update `VICTORIOS-SRV-BLK-001` `doc` wording verbatim to match the Modified Requirements table.
- `models/sysml/abi/ipc_protocol.sysml` (modified): Mirror `VfsOp::IronDukeCtl` inside `VfsOps` and Iron Duke buffer/badge constants so `Vanguard` ABI checks stay exact.
- `models/sysml/verification/traceability.sysml` (modified): Add `@VerificationTrace` entries for `VICTORIOS-IRONDUKE-002` through `-04` and keep `VICTORIOS-SRV-BLK-001` traced.
- `verification/tcb_assumptions.md`: Verify existing `VICTORIOS-TCB-005` entries for `userspace/blk/BlkMain.cpp`, `kernel/KernelBootServers.cpp`, and `userspace/init/InitMain.cpp` remain accurate.

## Implementation Work Packages

Respect Clean Code limits (`<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity), `MISRA C++:2023` rules, and bounded leaf fan-out (`<= 1` file and `<= 10` symbols per leaf, counting existing `@satisfies` symbols).

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-002-01` | `ADD VICTORIOS-IRONDUKE-002-01` | `include/victorios/ipc/ServiceProtocol.hpp` (modified) | `kVfsIronDukeBufAddr`, `kIronDukeBlkBufAddr`, `kIronDukeBootInfoAddr`, `kBlkClientVfsBadge`, `kBlkClientIronDukeBadge`, `VfsOp::IronDukeCtl` | Tag each new constant and enum value with `@satisfies VICTORIOS-IRONDUKE-002-01`; verify zero overlap with existing `0x70000000xxxx` addresses and `VfsOp` values. |
| `WP-002-02` | `ADD VICTORIOS-IRONDUKE-002-02`, `MODIFY VICTORIOS-SRV-BLK-001` | `userspace/blk/BlkMain.cpp` (modified) | `selectCallerBuffer`, `selectTargetPort`, `shouldBypassBlkCrypto`, `dispatchBlkRequest` | Route `kBlkClientIronDukeBadge` to `kIronDukeBlkBufAddr` and explicit `AHCI` port with raw sectors (bypassing `BlkCryptoVolume`); keep `vfs.elf` on `BlkCryptoVolume`. |
| `WP-002-03` | `ADD VICTORIOS-IRONDUKE-002-03` | `kernel/KernelBootServers.cpp`, `kernel/KernelM6.cpp` (modified) | `populateIronDukeCaps`, `launchIronDukeIfPresent` | Mint `ironduke.elf` endpoint, `vfs <-> ironduke` and `ironduke <-> blk` `8192 B` frames, and optional read-only `ironduke.boot` frame; skip cleanly when `ironduke.elf` is absent. |
| `WP-002-04` | `ADD VICTORIOS-IRONDUKE-002-04` | `userspace/init/InitMain.cpp` (modified) | `registerOptionalIronDukeService`, `kCoreServiceCount` / optional slot table | Register `ironduke.elf` only when launched; preserve `kDefaultMaxRestarts = 3` bounded supervision. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | Host `GTest` checking `ServiceProtocol.hpp` address disjointness and `VfsOp::IronDukeCtl` ABI | `VICTORIOS-IRONDUKE-002-01` | Zero address or opcode collisions; `sizeof(SharedIpcBuffer) == 8192`. |
| `regression` | Existing `host_unit_tests`, `qemu_uefi_boot_test`, `qemu_smp4_boot_test` | `VICTORIOS-SRV-BLK-001`, `VICTORIOS-SRV-INIT-001` | Zero regressions when `ironduke.elf` is absent or present. |
| `smoke` | Boot QEMU with `ironduke.elf` absent (`VICTORIOS_ENABLE_IRONDUKE=OFF`) | `VICTORIOS-IRONDUKE-002-03`, `-04` | Clean boot to shell without errors or skipped-module panics. |
| `resilience` | Verify unknown badge rejection and out-of-range `AHCI` port rejection in `blk.elf` | `VICTORIOS-IRONDUKE-002-02` | Fail-closed `-EINVAL`/`-EPERM`; `ext2` buffer untouched. |
| `ste100` | `python3 tools/vanguard/vanguard.py ste100 . build` | Models and modified C++ | Zero style, British English, or `SI` unit violations. |
| `code-standards` | `python3 tools/vanguard/vanguard.py code-standards . build` | Modified files | Zero Clean Code or `MISRA C++:2023` violations. |
| Formal Proof (`Z3` / `TLA+` / `ESBMC`) | ABI check in `sysml-verify` (bridge/lock proofs execute in Phase 006) | `VICTORIOS-IRONDUKE-002-01` | `ipc_protocol.sysml` mirrors `ServiceProtocol.hpp` exactly. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-ironduke-phase002-ipc-blk.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

*Phase 002 discipline waivers (deferred, zero permanent `vanguard.toml` waivers):* `fuzz`, `coverage`, `system`, `performance`, `usability`, and `accessibility` execute in Phases 005 and 006.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Double encryption corrupts or slows Iron Duke volumes | High | Bypass `BlkCryptoVolume` strictly for `kBlkClientIronDukeBadge` while keeping `vfs.elf` (`ext2`) encrypted. |
| Caller badge spoofing selects wrong `AHCI` port or `ext2` buffer | High | Kernel stamps immutable endpoint badges; `blk.elf` rejects unrecognised badges and validates port bounds before `AHCI` access. |
| Virtual address collision in `0x70000000xxxx` IPC window | Medium | Enforce `static_assert` non-overlap checks in `ServiceProtocol.hpp` and host `GTest`. |

- **Rollback Strategy:** Revert Phase 002 commits or set `VICTORIOS_ENABLE_IRONDUKE=OFF` so `KernelBootServers.cpp` and `init.elf` skip `ironduke.elf` and `blk.elf` serves only `vfs.elf`.

## Exit Criteria Checklist

- [ ] `SysML` v2 deltas (`ironduke_reqs.sysml`, `server_reqs.sysml`, `ipc_protocol.sysml`, `traceability.sysml`) updated first.
- [ ] `ServiceProtocol.hpp` constants and `VfsOp::IronDukeCtl` match `ipc_protocol.sysml` exactly.
- [ ] `blk.elf` isolates caller buffers, routes explicit `AHCI` ports, and serves raw sectors strictly for Iron Duke.
- [ ] `KernelBootServers.cpp` and `init.elf` skip cleanly when `ironduke.elf` is absent from `BootInfo`.
- [ ] Existing `host_unit_tests`, `qemu_uefi_boot_test`, `qemu_smp4_boot_test`, `ste100`, `code-standards`, and `sysml-verify` pass.
