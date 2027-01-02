# Phase 003: Ring-3 `ironduke.elf` Server & `VFS` Bridge

[Back to Plan Index](../PLAN.md) | Previous: [Phase 002](./phase-002.MD) | Next: [Phase 004](./phase-004.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `003` |
| Title | Ring-3 `ironduke.elf` Server & `VFS` Bridge |
| Covered Regions | `R3` |
| Prerequisite Phases | `002` |
| Assigned Requirement Deltas | `VICTORIOS-IRONDUKE-003`, `VICTORIOS-IRONDUKE-003-01`, `VICTORIOS-IRONDUKE-003-02`, `VICTORIOS-IRONDUKE-003-03`, `VICTORIOS-IRONDUKE-003-04`, `VICTORIOS-IRONDUKE-003-05` |
| Status | `PLANNED` |

## Objective

Implement the freestanding bridge header `include/victorios/fs/IronDukeBridgeOps.hpp`, the static-PIE Ring-3 `ironduke.elf` server under `userspace/ironduke/`, and the `VFS` delegation unit `userspace/vfs/VfsIronDukeMount.cpp`. Auto-mount secondary Iron Duke volumes at `/mnt/ironduke`, delegate `/` when a verified `ironduke.boot` `BootModule` is present (keeping `/dev` and `/proc` virtual), route extended `IronDukeOp` calls through `/dev/ironduke` and `VfsOp::IronDukeCtl`, and fail closed on server disconnect without affecting `ext2` or ramdisk.

## Entry Criteria

- Phase 002 exit criteria verified and green.
- `blk.elf` badge/port routing and `ServiceProtocol.hpp` constants are active.
- `external/fs/ironduke/include/ironduke/ipc/*` compiles cleanly under freestanding target flags.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-IRONDUKE-003` | — | `R3` | The Ring-3 Iron Duke server and `VFS` bridge shall serve verified `POSIX` mounts, rootfs handoff, and extended storage operations under `SMP`. | `models/sysml/requirements/ironduke_reqs.sysml` (modified) | `sysml-verify`, `integration`, `system` |
| `VICTORIOS-IRONDUKE-003-01` | `VICTORIOS-IRONDUKE-003` | `R3` | The Iron Duke bridge header shall translate mount prefixes, handle indices, error codes, and `IPC` credentials within fixed bounds. | `include/victorios/fs/IronDukeBridgeOps.hpp` (new) | `unit`, `coverage`, `fuzz`, `bmc`, `smt` |
| `VICTORIOS-IRONDUKE-003-02` | `VICTORIOS-IRONDUKE-003` | `R3` | The Iron Duke block transport shall issue eight-sector `4096 B` transfers and explicit flush barriers to `blk.elf` with bounded retry. | `userspace/ironduke/IronDukeBlkTransport.cpp` (new) | `unit`, `integration`, `resilience` |
| `VICTORIOS-IRONDUKE-003-03` | `VICTORIOS-IRONDUKE-003` | `R3` | The Iron Duke server shall run up to four `SMP` workers over `8192 B` `IPC` frames under monotonic lock ranks. | `userspace/ironduke/IronDukeMain.cpp` (new) | `integration`, `tla`, `resilience` |
| `VICTORIOS-IRONDUKE-003-04` | `VICTORIOS-IRONDUKE-003` | `R3` | The Iron Duke dispatcher shall authenticate shared frames, execute `IronDukeOp` mutations atomically, and export read-only `4 MB` tensor windows. | `userspace/ironduke/IronDukeDispatch.cpp` (new) | `unit`, `security`, `integration` |
| `VICTORIOS-IRONDUKE-003-05` | `VICTORIOS-IRONDUKE-003` | `R3` | The `VFS` Iron Duke bridge shall route `/mnt/ironduke`, rootfs handoff, and `/dev/ironduke` control calls with fail-closed disconnect recovery. | `userspace/vfs/VfsIronDukeMount.cpp` (new) | `unit`, `integration`, `resilience` |

### Modified Requirements (`MODIFY`)

None in this phase. Thin dispatch call-sites in `userspace/vfs/VfsMain.cpp` and `userspace/vfs/VfsIpcHandlers.cpp` stay within existing `VICTORIOS-SRV-VFS-001` leaves.

### Deprecated Requirements (`DEPRECATE`)

None in this phase.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model and `TCB` updates before editing source files:

- `models/sysml/requirements/ironduke_reqs.sysml` (modified): Add `VICTORIOS-IRONDUKE-003` and leaves `-01` through `-05` with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/traceability.sysml` (modified): Add `@VerificationTrace` entries binding every new leaf to its single file and symbol set.
- `verification/tcb_assumptions.md` (modified): Record `userspace/ironduke/IronDukeBlkTransport.cpp`, `userspace/ironduke/IronDukeMain.cpp`, `userspace/ironduke/IronDukeDispatch.cpp`, and `userspace/vfs/VfsIronDukeMount.cpp` under `VICTORIOS-TCB-005`. Keep `include/victorios/fs/IronDukeBridgeOps.hpp` outside `TCB` (pure verifiable header).

## Implementation Work Packages

Respect Clean Code limits (`<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity), `MISRA C++:2023` rules, `0 B` host STL in freestanding code, and bounded leaf fan-out (`<= 1` file and `<= 10` symbols per leaf).

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-003-01` | `ADD VICTORIOS-IRONDUKE-003-01` | `include/victorios/fs/IronDukeBridgeOps.hpp` (new) | `kIronDukeHandleBase`, `kMaxIronDukeHandles`, `matchIronDukeMount`, `translateIronDukeStatus`, `packIronDukeCredsTail`, `IronDukeHandleTable`, `validateCtlPayload` | Pure freestanding header (`<stddef.h>`, `<stdint.h>`, `victorios/*` only); tag every top-level symbol with `@satisfies VICTORIOS-IRONDUKE-003-01`. |
| `WP-003-02` | `ADD VICTORIOS-IRONDUKE-003-02` | `userspace/ironduke/IronDukeBlkTransport.{hpp,cpp}` (new) | `IronDukeBlkTransport`, `bindBlkBuffer`, `readSectorsBridge`, `writeSectorsBridge`, `flushBridge`, `kMaxBlkRetries` | Implements `ironduke::ipc::BlkIpcAdapter` (`8` sectors = `4096 B` `<= 7680 B`) with up to `3` `kErrPipe` failover retries. |
| `WP-003-03` | `ADD VICTORIOS-IRONDUKE-003-03` | `userspace/ironduke/IronDukeMain.cpp` (new) | `ironDukeServerEntry`, `initIronDukeWorkers`, `runIronDukeWorkerLoop`, `loadBootHandoffIfPresent` | Static-PIE `-O2 -flto`, `-fstack-protector-strong`, sealed `PT_GNU_RELRO`, up to `4` `SMP` workers, `-Wframe-larger-than=4096`. |
| `WP-003-04` | `ADD VICTORIOS-IRONDUKE-003-04` | `userspace/ironduke/IronDukeDispatch.cpp` (new) | `dispatchIronDukeFrame`, `handleMountOrRecovery`, `handlePosixFileOp`, `handleExtendedControlOp`, `exportTensorWindowCap` | Uses `SharedBufferCodec`, `SmpServerDispatcher`, `ServerLifecycle`, `IronDukeOp` (`0x701..0x7FF`), and read-only `4 MB` `TensorSharedWindow` capability export. |
| `WP-003-05` | `ADD VICTORIOS-IRONDUKE-003-05` | `userspace/vfs/VfsIronDukeMount.cpp` (new) + thin call-sites in `VfsMain.cpp` / `VfsIpcHandlers.cpp` | `initIronDukeBridge`, `tryDispatchIronDukePath`, `tryDispatchIronDukeHandle`, `dispatchIronDukeCtl`, `markIronDukeDisconnected` | Auto-mounts `/mnt/ironduke`; delegates `/` on verified `ironduke.boot` (preserving virtual `/dev` and `/proc`); serves `/dev/ironduke` via `VfsOp::IronDukeCtl`; fails closed (`-EIO`/`-ENOTCONN`) on disconnect. |
| `WP-003-06` | Build wiring | `CMakeLists.txt`, `vanguard.toml` (modified) | `ironduke_elf` build target, `userspace/ironduke` in `code_standards.cpp_roots` and `core` `doxygen.ast_profiles` | Links `ironduke_headers` and `userspace/lib/SyscallStubs.hpp`; embeds `ironduke.elf` into build artefacts when `VICTORIOS_ENABLE_IRONDUKE=ON`. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | Host `GTest` targeting `IronDukeBridgeOps.hpp` prefix/handle/status/creds rules | `VICTORIOS-IRONDUKE-003-01` | All boundary, overflow, and credential cases pass. |
| `integration` | Link `ironduke.elf` static-PIE and verify `-Wframe-larger-than=4096` and `PT_GNU_RELRO` | `VICTORIOS-IRONDUKE-003-02`, `-03`, `-04` | Clean link, zero stack frame over `4096 B`, zero host STL headers. |
| `security` | Verify unauthenticated `SharedIpcFrame` tail rejection and read-only non-exec `4 MB` tensor window flags | `VICTORIOS-IRONDUKE-003-04` | Invalid tag fails closed; tensor window lacks write and execute bits. |
| `resilience` | Verify `VfsIronDukeMount.cpp` disconnect marks open handles invalid and returns `-EIO`/`-ENOTCONN` | `VICTORIOS-IRONDUKE-003-05` | `ext2` and ramdisk mounts remain operational after simulated disconnect. |
| `ste100` | `python3 tools/vanguard/vanguard.py ste100 . build` | Models, headers, servers | Zero style, British English, or `SI` unit violations. |
| `code-standards` | `python3 tools/vanguard/vanguard.py code-standards . build` | New and modified files | Zero Clean Code or `MISRA C++:2023` violations. |
| Formal Proof (`Z3` / `TLA+` / `ESBMC`) | Deferred full execution to Phase 006 (`ironduke_bridge_proof.py`, `IronDukeIpcProtocol.tla`, `ironduke_bridge_bmc.cpp`) | `VICTORIOS-IRONDUKE-003-01`, `-03` | Placeholders prohibited; Phase 006 closes formal proofs. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-ironduke-phase003-server-vfs.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

*Phase 003 discipline waivers (deferred, zero permanent `vanguard.toml` waivers):* `coverage` thresholds, `fuzz`, `system` `QEMU` runs, `usability`, and `accessibility` execute in Phases 005 and 006.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Stack frame exceeds `4096 B` inside `ironduke.elf` Ring-3 workers | High | Enforce `-Wframe-larger-than=4096` on `ironduke.elf` and place large buffers in static `.bss` storage. |
| Lock inversion across `vfs.elf` (`S2_Vfs`) → `ironduke.elf` → `blk.elf` | High | Strictly enforce unidirectional RPC flow (`vfs` → `ironduke` → `blk`) and monotonic `LockRank` checks. |
| `/mnt/ironduke` disconnect leaves stale handles or breaks `/mnt` (`ext2`) | Medium | Isolate handles above `kIronDukeHandleBase` (`0x30000`), mark disconnected atomically, and fail closed without touching `ext2` slots. |

- **Rollback Strategy:** Revert Phase 003 commits or disable `VICTORIOS_ENABLE_IRONDUKE`; `vfs.elf` routes only `ext2`, ramdisk, and existing `<sys/mount.h>` providers.

## Exit Criteria Checklist

- [ ] `SysML` v2 deltas and `verification/tcb_assumptions.md` (`VICTORIOS-TCB-005`) updated first.
- [ ] `IronDukeBridgeOps.hpp` compiles cleanly on host and freestanding targets with zero host STL.
- [ ] `ironduke.elf` builds as static-PIE with `-fstack-protector-strong`, sealed `PT_GNU_RELRO`, and `<= 4096 B` max stack frame.
- [ ] `VfsIronDukeMount.cpp` handles `/mnt/ironduke`, `/` rootfs handoff, `/dev/ironduke`, and disconnect cleanup without breaking `ext2` or ramdisk.
- [ ] `format`, `dag`, `ste100`, `code-standards`, and `sysml-verify` pass with exit code `0`.
