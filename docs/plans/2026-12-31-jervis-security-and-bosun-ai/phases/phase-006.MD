# Phase 006: Capability Sandboxing (`pledge` / `unveil`) & Manifest Confinement

[Back to Plan Index](../PLAN.md) | Previous: [Phase 005](./phase-005.MD) | Next: [Phase 007](./phase-007.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `006` |
| Title | Capability Sandboxing (`pledge` / `unveil`) & Manifest Confinement |
| Covered Regions | `R6` |
| Prerequisite Phases | `004`, `005` |
| Assigned Requirement Deltas | `VICTORIOS-MAC-001` (`-01..-02`), `VICTORIOS-MAC-002` (`-01..-03`), `VICTORIOS-MAC-003` (`-01..-03`) |
| Status | `PLANNED` |

## Objective

Enforce least-privilege execution automatically from each program's signed Phase `001` `manifest.json` before `main()` starts. Add irrevocable kernel `SyscallNumber::Pledge` syscall bitmasks, `vfs.elf` `VfsOp::Unveil` subtree capability tables, attenuated socket ceilings, and `init.elf`/`posix.elf` spawn integration.

## Entry Criteria

- Phase `004` (`MerkleVerity.hpp`, `KernelSecureExec.cpp`) and Phase `005` (`CetPkuMitigations.hpp`, allocator hardening) exit criteria verified green.
- `include/victorios/abi/Syscall.hpp` and `include/victorios/ipc/ServiceProtocol.hpp` ABI checks passing.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-MAC-001` | — | `R6` | The kernel mandatory confinement layer shall enforce irrevocable per-thread syscall bitmasks and monotonic capability-rights ceilings. | `include/victorios/sys/PledgePolicy.hpp`, `kernel/KernelPledge.cpp` | Parent trace |
| `VICTORIOS-MAC-001-01` | `VICTORIOS-MAC-001` | `R6` | The PledgePolicy header shall compute monotonic syscall promise intersections and attenuate capability rights across process transitions. | `include/victorios/sys/PledgePolicy.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` |
| `VICTORIOS-MAC-001-02` | `VICTORIOS-MAC-001` | `R6` | The kernel pledge unit shall enforce irrevocable per-thread syscall bitmasks and capability ceilings across fork, execve, and IPC. | `kernel/KernelPledge.cpp` (`new`) | `integration`, `security` |
| `VICTORIOS-MAC-002` | — | `R6` | The filesystem and network servers shall confine processes to explicit path subtrees and attenuated socket endpoints. | `include/victorios/fs/UnveilTable.hpp`, `userspace/vfs/VfsUnveilOps.cpp`, `include/victorios/net/SocketCapPolicy.hpp` | Parent trace |
| `VICTORIOS-MAC-002-01` | `VICTORIOS-MAC-002` | `R6` | The UnveilTable header shall canonicalise path prefixes, enforce subtree permission bits, and block ambient root traversal once locked. | `include/victorios/fs/UnveilTable.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-MAC-002-02` | `VICTORIOS-MAC-002` | `R6` | The VFS unveil unit shall validate caller subtree capabilities before resolving paths or following symbolic links. | `userspace/vfs/VfsUnveilOps.cpp` (`new`) | `integration`, `security` |
| `VICTORIOS-MAC-002-03` | `VICTORIOS-MAC-002` | `R6` | The SocketCapPolicy header shall restrict process sockets to declared protocols, bind addresses, port ranges, and traffic directions. | `include/victorios/net/SocketCapPolicy.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` |
| `VICTORIOS-MAC-003` | — | `R6` | The process spawn pipeline shall apply capability, pledge, unveil, and socket ceilings from signed manifests before main executes. | `include/victorios/sys/ManifestConfine.hpp`, `userspace/init/InitMain.cpp`, `userspace/posix/PosixSandboxSpawnOps.cpp` | Parent trace |
| `VICTORIOS-MAC-003-01` | `VICTORIOS-MAC-003` | `R6` | The ManifestConfine header shall translate parsed application manifests into monotonic CNode, pledge, unveil, and socket ceilings. | `include/victorios/sys/ManifestConfine.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` |
| `VICTORIOS-MAC-003-02` | `VICTORIOS-MAC-003` | `R6` | The init server shall apply signed manifest capability and pledge ceilings before starting supervised Ring-3 system servers. | `userspace/init/InitMain.cpp` (`modified`) | `smoke`, `integration`, `security` |
| `VICTORIOS-MAC-003-03` | `VICTORIOS-MAC-003` | `R6` | The POSIX sandbox spawn unit shall lock pledge, unveil, and socket ceilings before entering user main. | `userspace/posix/PosixSandboxSpawnOps.cpp` (`new`) | `integration`, `security` |

### Modified Requirements (`MODIFY`)

None. Existing `VICTORIOS-SEC-CAP-001..003` and `VICTORIOS-ABI-001` remain intact.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

- `models/sysml/requirements/sandbox_reqs.sysml`: Add `VICTORIOS-MAC-001..003` and all `8` leaves with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/sandbox_verify.sysml`: Bind each leaf to its single file, `Z3`/`ESBMC` proofs, and `tests/qemu/test_sandbox_confinement.py`.
- `models/sysml/abi/syscalls.sysml` and `models/sysml/abi/ipc_protocol.sysml`: Register `SyscallNumber::Pledge` and `VfsOp::Unveil` keeping ABI tables synchronised with `Syscall.hpp` and `ServiceProtocol.hpp`.
- `verification/tcb_assumptions.md`: Add `kernel/KernelPledge.cpp`, `userspace/vfs/VfsUnveilOps.cpp`, and `userspace/posix/PosixSandboxSpawnOps.cpp` under `VICTORIOS-TCB-005`.

## Implementation Work Packages

`userspace/vfs/VfsIpcHandlers.cpp` (`795` lines), `userspace/posix/PosixInternal.hpp` (`800` lines), and `userspace/posix/PosixProcOps.cpp` (`788` lines) sit at the `CC-009` limit. Place all `Unveil` and spawn-confinement logic in new companion `.cpp` units.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-006-01` | `ADD VICTORIOS-MAC-001-01` | `include/victorios/sys/PledgePolicy.hpp` (`new`) | `PledgePromise`, `PledgeState`, `narrowPledge`, `isSyscallAllowed`, `attenuateCapCeiling` | Add `@satisfies VICTORIOS-MAC-001-01`. |
| `WP-006-02` | `ADD VICTORIOS-MAC-001-02` | `kernel/KernelPledge.cpp` (`new`) | `sysPledge`, `checkThreadPledgeTrap`, `inheritPledgeOnFork`, `enforceIpcCapCeiling` | Synchronise `SyscallNumber::Pledge` in `Syscall.hpp`. |
| `WP-006-03` | `ADD VICTORIOS-MAC-002-01` | `include/victorios/fs/UnveilTable.hpp` (`new`) | `UnveilRights`, `UnveilEntry`, `canonicaliseUnveilPath`, `addUnveilRule`, `lockUnveilTable`, `checkUnveilAccess` | Blocks `..` traversal and unlocked `/` fallback. |
| `WP-006-04` | `ADD VICTORIOS-MAC-002-02` | `userspace/vfs/VfsUnveilOps.cpp` (`new`) | `handleVfsUnveil`, `checkCallerUnveilPath`, `clearCallerUnveilState` | Synchronise `VfsOp::Unveil` in `ServiceProtocol.hpp`. |
| `WP-006-05` | `ADD VICTORIOS-MAC-002-03` | `include/victorios/net/SocketCapPolicy.hpp` (`new`) | `SocketDir`, `SocketCapRule`, `SocketCapTable`, `allowSocketCreate`, `allowSocketBind`, `allowSocketConnect` | Covers inbound-only `TCP:443` and loopback-only `127.0.0.1:8080`. |
| `WP-006-06` | `ADD VICTORIOS-MAC-003-01` | `include/victorios/sys/ManifestConfine.hpp` (`new`) | `ConfinementBundle`, `compileManifestConfinement`, `verifyConfinementAttenuates` | Bridges Phase `001` `AppManifest.hpp`. |
| `WP-006-07` | `ADD VICTORIOS-MAC-003-02` | `userspace/init/InitMain.cpp` (`modified`) | `applyServerManifestCeilings` + existing symbols | Keep file `<= 800` lines (currently `223`). |
| `WP-006-08` | `ADD VICTORIOS-MAC-003-03` | `userspace/posix/PosixSandboxSpawnOps.cpp` (`new`) | `applyManifestOnSpawn`, `lockChildPledgeAndUnveil`, `pushChildSocketCaps` | Minimal hook from `posix.elf` spawn path. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/host/{PledgePolicyTest,UnveilTableTest,SocketCapPolicyTest,ManifestConfineTest}.cpp` | `VICTORIOS-MAC-001..003` | Non-zero executed tests, zero failures. |
| `smoke` | `qemu_uefi_boot_test` | `VICTORIOS-MAC-003-02` | Supervised Ring-3 servers boot cleanly under manifest ceilings. |
| `integration` / `security` | `tests/qemu/test_sandbox_confinement.py` | `VICTORIOS-MAC-001-02`, `002-02`, `003-02..03` | Negative privilege-escalation probes (`..` symlink escape, forbidden syscall, unbound socket) all trap and deny. |
| `coverage` | `host_coverage_check` | All four policy headers | Meets `>= 90% / 95% / 70%` floors. |
| `fuzz` | `tests/fuzz/FuzzParsers.cpp` (unveil path canonicalisation corpus) | `VICTORIOS-MAC-002-01` | `5000+` runs under `ASan`/`UBSan`/unsigned overflow. |
| Formal Proof (`Z3` / `ESBMC`) | `verification/smt/{pledge_monotonic,unveil_subtree,socket_cap,manifest_confine}_proof.py`, `verification/bmc/unveil_symlink_bmc.cpp` | `VICTORIOS-MAC-001-01`, `002-01,03`, `003-01` | `Z3` proves monotonic non-escalation (`unsat`), valid model (`sat`), mutant (`sat`); `ESBMC` vacuity probe fails. |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, zero violations. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-pledge-unveil-manifests.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **11-Discipline Waivers:** `system`, `performance`, `resilience`, `usability`, and `accessibility` receive phase waivers because Phase `006` enforces kernel/server sandboxing before network disaggregation and user-facing `bosun` workflows.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Overly tight default server manifest breaks `POSIX` compliance tests | High | Ship `custom` preset with permissive baseline manifests verified against `qemu_xcu_utilities_test`. |
| Symlink loop causes unbounded traversal during `unveil` resolution | High | Bound symlink follow depth statically inside `UnveilTable.hpp` and verify with `unveil_symlink_bmc.cpp`. |
| `ServiceProtocol.hpp` (`698` lines) approaches `800`-line `CC-009` limit | Medium | Add only `VfsOp::Unveil` enum entry and minimal struct definition without bloating inline helpers. |

- **Rollback Strategy:** Disable strict manifest locking under `VICTORIOS_POSTURE="custom"` or revert Phase `006` commits.

## Exit Criteria Checklist

- [ ] `models/sysml/requirements/sandbox_reqs.sysml`, `sandbox_verify.sysml`, `syscalls.sysml`, `ipc_protocol.sysml`, and `tcb_assumptions.md` updated first.
- [ ] All four `Z3` monotonic non-escalation proofs and `ESBMC` symlink harness pass.
- [ ] `tests/qemu/test_sandbox_confinement.py` verifies negative privilege-escalation blocking.
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
