# Iron Duke Filesystem Full Integration — Multi-Phase Change Plan

## Metadata

| Field | Value |
| :--- | :--- |
| Feature Title | `Iron Duke Filesystem Full Integration` |
| Slug | `ironduke-filesystem-integration` |
| Change Type | `feature` |
| Date | `2027-01-01` |
| Baseline Commit / Tag | `bada0a8` (upstream Iron Duke: `https://github.com/JNUK-AI/Iron-Duke.git`, submodule path `external/fs/ironduke`) |
| Capture Status | `LOCKED` |
| Total Regions | `6` |
| Requirement Deltas | `ADD: 29 (6 parents, 23 leaves), MODIFY: 1, DEPRECATE: 0` (`30` total) |
| Total Phases | `6` |

## Concept Brief

VictoriOS currently provides only `ext2` at `/mnt` and a read-only `TAR` ramdisk at `/`. It lacks crash-atomic copy-on-write (`CoW`) persistence, end-to-end Merkle integrity, snapshots, and zero-copy tensor windows. This feature integrates the formally verified Iron Duke filesystem as a non-recursive Git submodule under `external/fs/ironduke` with a Ring-3 `ironduke.elf` server, an opt-in `UEFI` verified boot loader, and host plus target `irondukectl` tooling. Every filesystem, cipher, pool, and boot-parsing component stays outside `Ring-0`.

### Baseline Context and Compatibility Policy

- **Existing Subsystems Affected:** `.gitmodules`, `CMakeLists.txt`, `vanguard.toml`, `include/victorios/ipc/ServiceProtocol.hpp`, `include/victorios/fs/`, `boot/uefi/`, `kernel/KernelBootServers.cpp`, `kernel/KernelM6.cpp`, `userspace/blk/BlkMain.cpp`, `userspace/init/InitMain.cpp`, `userspace/vfs/`, `userspace/ironduke/` (new), `userspace/programs/irondukectl/` (new), `tools/make_ramdisk.py`, `tools/run_qemu.py`, `models/sysml/`, `verification/`, `tests/`, and `docs/`.
- **Downstream Consumers:** Existing CTest quality gates, all `89` sovereign `POSIX.1-2024` `XCU` utilities, `ext2` (`/mnt`) storage consumers, `TAR` ramdisk (`/`) consumers, and `ESP` `UEFI` boot workflows.
- **Compatibility Policy:** Integration stays backwards-compatible and opt-in at both build and boot time. `VICTORIOS_ENABLE_IRONDUKE` defaults to `ON` and fails closed when the submodule header is missing; setting it `OFF` omits `ironduke.elf` cleanly. `KernelBootServers.cpp` and `init.elf` skip `ironduke.elf` when absent from `BootInfo`. `BOOTX64.EFI` preserves `ESP` boot unless `\EFI\VICTORIOS\ironduke.cfg` explicitly selects an Iron Duke `GPT` partition. `vfs.elf` leaves `ext2` (`/mnt`), ramdisk (`/`), and `<sys/mount.h>` `mount_provider()` behaviour unchanged.
- **Submodule Isolation Policy:** `external/fs/ironduke` points to `https://github.com/JNUK-AI/Iron-Duke.git` with a non-recursive checkout so VictoriOS clones omit the duplicate nested `tools/vanguard` copy. VictoriOS excludes `external/` from recursive `impl_roots`, `Doxyfile.in`, `format`, and `ste100` sweeps. VictoriOS CI runs VictoriOS bridge proofs, freestanding header smoke checks, sanitisers, fuzzers, and `QEMU` suites rather than re-running upstream Iron Duke's `87` internal proofs inside VictoriOS `sysml_verify`.
- **Module Graph Policy:** `ModuleDagSpec` stays acyclic. `IronDukeBridgeOps.hpp` lives inside existing `include/victorios/fs/` without adding cyclic edges. `models/sysml/architecture/system.sysml` wires `IronDukeServer`, `ExternalEcosystemSubmodules`, and `IPC`/supervision edges cleanly.
- **`TCB` Impact:** `0 B` of filesystem or cryptographic logic enters `Ring-0`. Thin integration glue updates `verification/tcb_assumptions.md` under `VICTORIOS-TCB-003` (`boot/uefi/EfiIronDukeBoot.cpp`) and `VICTORIOS-TCB-005` (`userspace/ironduke/*.cpp` and `userspace/vfs/VfsIronDukeMount.cpp`).

### Constraints (`SI` Units)

- **Block and `IPC` Frame Sizes:** Logical Iron Duke blocks equal `4096 B` (`8` sectors of `512 B`). `SharedIpcFrame` equals `8192 B` (`256 B` path, `7848 B` payload, `88 B` credentials tail). `blk.elf` transfers stay within `<= 7680 B`.
- **Boot Module ABI:** `ironduke.boot` equals `4096 B`. `BootInfo` stays at `v6` (`kMaxBootModules = 16`); adding `ironduke.elf` and `ironduke.boot` fits at `15 <= 16` modules.
- **Memory and Stack Budgets:** `ironduke.elf` enforces a `<= 4096 B` stack frame limit under `-O2 -flto` and exports read-only `4 MB` (`4194304 B`) shared tensor windows.
- **Concurrency and Timeouts:** `ironduke.elf` runs up to `4` `SMP` workers under monotonic lock ranks (`ReadShared` < `CommitExclusive` < `CheckpointFlush`). `qemu_ironduke_mount_test` and `qemu_ironduke_uefi_boot_test` each complete within `<= 180 s` under `RESOURCE_LOCK qemu_esp_lock`.
- **Code Size and Quality:** Every file stays within `<= 800` lines (`CC-009`). Every function stays within `<= 50` lines, `<= 5` parameters, `<= 4` nesting levels, and `<= 12` cyclomatic complexity. Every requirement leaf covers `<= 1` file and `<= 10` symbols.
- **Verification Floors:** `gcov` maintains `>= 90%` lines, `>= 95%` functions, and `>= 70%` branches under `include/victorios/` (`>= 80%` lines and `>= 60%` branches per file). `FuzzIronDukeBridge.cpp` runs at least `5000` iterations under `ASan`, `UBSan`, and `unsigned-integer-overflow`. Zero new `bmc_mutator_waivers` or testing-matrix waivers enter `vanguard.toml`.
- **Security and Encryption Invariants:** `blk.elf` serves raw sectors to `ironduke.elf` so Iron Duke `ChaCha20-Poly1305` `AEAD` and `BLAKE3` Merkle roots avoid double encryption while `ext2` keeps `BlkCryptoVolume` (`XTS-AES-256`). `BOOTX64.EFI` uses strictly read-only `EFI_BLOCK_IO_PROTOCOL` reads and halts fail-closed when all three Boot Environments fail Merkle checks. `/bin/irondukectl` applies `pledge` and `unveil` immediately after argument parsing.

### Explicit Non-Goals

- Modifying upstream `external/fs/ironduke` headers, `src/irondukectl/main.cpp`, or `vanguard.toml`.
- Re-running Iron Duke's `87` internal formal proofs inside VictoriOS `sysml_verify`.
- Live multi-drive hardware `RAID-Z` pass-through in `QEMU`.
- Upstream Iron Duke Stage R7 endurance fuzzing.
- Modifying `tools/bench_core_os.py` or Core OS microbenchmark baselines (deferred to a follow-up pass).
- Altering existing `ext2`, `TAR` ramdisk, `<sys/mount.h>` `mount_provider()`, or the `89` `XCU` utilities.

## Regions of Effort and Impact Matrix

| Region ID | Title | Owning Files / Components | Impacted Existing IDs | New ID Range | Delta Count |
| :--- | :--- | :--- | :--- | :--- | :---: |
| `R1` | Submodule, Build & `Vanguard` Wiring | `.gitmodules`, `external/fs/ironduke`, `CMakeLists.txt`, `vanguard.toml`, `AGENTS.md`, `ARCHITECTURE.md`, `models/sysml/architecture/system.sysml` | None | `VICTORIOS-IRONDUKE-001` (`-01`..`-03`) | `4` (`1`P, `3`L) |
| `R2` | Multi-Client `blk.elf`, `IPC` ABI & Server Provisioning | `include/victorios/ipc/ServiceProtocol.hpp`, `models/sysml/abi/ipc_protocol.sysml`, `userspace/blk/BlkMain.cpp`, `kernel/KernelBootServers.cpp`, `kernel/KernelM6.cpp`, `userspace/init/InitMain.cpp` | `VICTORIOS-SRV-BLK-001` (`MODIFY`) | `VICTORIOS-IRONDUKE-002` (`-01`..`-04`) | `6` (`1`P, `4`L, `1`M) |
| `R3` | Ring-3 `ironduke.elf` Server & `VFS` Bridge | `include/victorios/fs/IronDukeBridgeOps.hpp`, `userspace/ironduke/*`, `userspace/vfs/VfsIronDukeMount.cpp`, `userspace/vfs/VfsMain.cpp`, `userspace/vfs/VfsIpcHandlers.cpp`, `verification/tcb_assumptions.md` | None | `VICTORIOS-IRONDUKE-003` (`-01`..`-05`) | `6` (`1`P, `5`L) |
| `R4` | `UEFI` Verified Boot & `ironduke.boot` Rootfs Handoff | `boot/uefi/UefiTypes.hpp`, `boot/uefi/EfiIronDukeBoot.cpp`, `boot/uefi/EfiMain.cpp`, `boot/uefi/EfiVerifiedBoot.cpp`, `verification/tcb_assumptions.md` | None | `VICTORIOS-IRONDUKE-004` (`-01`..`-04`) | `5` (`1`P, `4`L) |
| `R5` | `irondukectl` Host Toolchain & `/bin/irondukectl` | `CMakeLists.txt`, `userspace/programs/irondukectl/*`, `userspace/programs/CMakeLists.txt`, `tools/make_ramdisk.py`, `docs/man/man1/irondukectl.1`, `vanguard.toml` | None | `VICTORIOS-IRONDUKE-005` (`-01`..`-03`) | `4` (`1`P, `3`L) |
| `R6` | Formal Proofs, `QEMU`/`OVMF` Suites & Regression Gates | `verification/{smt,tla,bmc}/*IronDuke*`, `tests/host/IronDukeBridgeTest.cpp`, `tests/fuzz/FuzzIronDukeBridge.cpp`, `tools/run_qemu.py`, `tests/qemu/test_qemu_ironduke*.py`, `vanguard.toml`, `models/sysml/verification/traceability.sysml` | None | `VICTORIOS-IRONDUKE-006` (`-01`..`-04`) | `5` (`1`P, `4`L) |

## Phase Dependency Graph

```mermaid
flowchart LR
    P001["Phase 001: Submodule, Build and Vanguard Wiring"] --> P002["Phase 002: Multi-Client blk.elf, IPC ABI and Provisioning"]
    P002 --> P003["Phase 003: Ring-3 ironduke.elf and VFS Bridge"]
    P001 --> P004["Phase 004: UEFI Verified Boot and ironduke.boot Handoff"]
    P003 --> P004
    P003 --> P005["Phase 005: irondukectl Host and Ring-3 Utility"]
    P004 --> P006["Phase 006: Formal Proofs, QEMU Suites and Regression Gates"]
    P005 --> P006
```

## Phase Index

| Phase | Title | Link | Covered Regions | Assigned Deltas | Depends On |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `001` | Submodule, Build & `Vanguard` Wiring | [Phase 001: Submodule, Build and Vanguard Wiring](./phases/phase-001.MD) | `R1` | `VICTORIOS-IRONDUKE-001`, `-01`..`-03` (`4`) | None |
| `002` | Multi-Client `blk.elf`, `IPC` ABI & Server Provisioning | [Phase 002: Multi-Client blk.elf, IPC ABI and Provisioning](./phases/phase-002.MD) | `R2` | `VICTORIOS-IRONDUKE-002`, `-01`..`-04`, `MODIFY VICTORIOS-SRV-BLK-001` (`6`) | `001` |
| `003` | Ring-3 `ironduke.elf` Server & `VFS` Bridge | [Phase 003: Ring-3 ironduke.elf and VFS Bridge](./phases/phase-003.MD) | `R3` | `VICTORIOS-IRONDUKE-003`, `-01`..`-05` (`6`) | `002` |
| `004` | `UEFI` Verified Boot & `ironduke.boot` Rootfs Handoff | [Phase 004: UEFI Verified Boot and ironduke.boot Handoff](./phases/phase-004.MD) | `R4` | `VICTORIOS-IRONDUKE-004`, `-01`..`-04` (`5`) | `001`, `003` |
| `005` | `irondukectl` Host Toolchain & `/bin/irondukectl` | [Phase 005: irondukectl Host and Ring-3 Utility](./phases/phase-005.MD) | `R5` | `VICTORIOS-IRONDUKE-005`, `-01`..`-03` (`4`) | `003` |
| `006` | Formal Proofs, `QEMU`/`OVMF` Suites & Regression Gates | [Phase 006: Formal Proofs, QEMU Suites and Regression Gates](./phases/phase-006.MD) | `R6` | `VICTORIOS-IRONDUKE-006`, `-01`..`-04` (`5`) | `004`, `005` |

## Master Requirements Delta Registry

| Action | Requirement ID | Parent | Region | Normative `shall` Statement | Target File (`new`/`modified`) | Verification | Phase |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `ADD` | `VICTORIOS-IRONDUKE-001` | — | `R1` | The build and verification system shall integrate the Iron Duke submodule under `external/fs/ironduke` without breaking VictoriOS quality gates. | `models/sysml/requirements/ironduke_reqs.sysml` (new) | `sysml-verify`, `dag`, `code-standards` | `001` |
| `ADD` | `VICTORIOS-IRONDUKE-001-01` | `VICTORIOS-IRONDUKE-001` | `R1` | The CMake configuration shall expose `external/fs/ironduke` headers as an interface target and fail closed when `VICTORIOS_ENABLE_IRONDUKE` lacks an initialised submodule. | `CMakeLists.txt` (modified) | `unit`, `smoke` | `001` |
| `ADD` | `VICTORIOS-IRONDUKE-001-02` | `VICTORIOS-IRONDUKE-001` | `R1` | The Vanguard configuration shall add `external/fs/ironduke/include` to compiler include paths while isolating upstream submodule sources from VictoriOS recursive sweeps. | `vanguard.toml` (modified) | `doxygen`, `code-standards`, `ste100`, `sanitisers` | `001` |
| `ADD` | `VICTORIOS-IRONDUKE-001-03` | `VICTORIOS-IRONDUKE-001` | `R1` | The system architecture model shall wire the Iron Duke server and external submodule boundary into VictoriOS without introducing `DAG` cycles. | `models/sysml/architecture/system.sysml` (modified) | `dag`, `sysml-verify` | `001` |
| `ADD` | `VICTORIOS-IRONDUKE-002` | — | `R2` | The kernel, block, and init servers shall provision isolated `IPC` channels, multi-drive block routing, and bounded supervision for `ironduke.elf`. | `models/sysml/requirements/ironduke_reqs.sysml` (modified) | `sysml-verify`, `integration` | `002` |
| `ADD` | `VICTORIOS-IRONDUKE-002-01` | `VICTORIOS-IRONDUKE-002` | `R2` | The `IPC` protocol header shall define Iron Duke buffer addresses, badge constants, and the `VfsOp::IronDukeCtl` opcode within existing wire bounds. | `include/victorios/ipc/ServiceProtocol.hpp` (modified) | `unit`, `sysml-verify` | `002` |
| `ADD` | `VICTORIOS-IRONDUKE-002-02` | `VICTORIOS-IRONDUKE-002` | `R2` | The block server shall demultiplex caller badges onto separate `8192 B` buffers and route raw Iron Duke transfers by explicit `AHCI` port. | `userspace/blk/BlkMain.cpp` (modified) | `unit`, `integration`, `resilience` | `002` |
| `ADD` | `VICTORIOS-IRONDUKE-002-03` | `VICTORIOS-IRONDUKE-002` | `R2` | The kernel boot loader shall mint endpoints, shared frames, and optional `ironduke.boot` capabilities for `ironduke.elf` while skipping absent modules cleanly. | `kernel/KernelBootServers.cpp` (modified) | `smoke`, `integration`, `security` | `002` |
| `ADD` | `VICTORIOS-IRONDUKE-002-04` | `VICTORIOS-IRONDUKE-002` | `R2` | The init server shall register `ironduke.elf` when present and supervise abnormal exits within bounded restart limits. | `userspace/init/InitMain.cpp` (modified) | `unit`, `resilience` | `002` |
| `MODIFY` | `VICTORIOS-SRV-BLK-001` | — | `R2` | The block server shall enforce disk block bounds, multi-client buffer isolation, port routing, and cache flushes. | `models/sysml/requirements/server_reqs.sysml` (modified) | `unit`, `sysml-verify` | `002` |
| `ADD` | `VICTORIOS-IRONDUKE-003` | — | `R3` | The Ring-3 Iron Duke server and `VFS` bridge shall serve verified `POSIX` mounts, rootfs handoff, and extended storage operations under `SMP`. | `models/sysml/requirements/ironduke_reqs.sysml` (modified) | `sysml-verify`, `integration`, `system` | `003` |
| `ADD` | `VICTORIOS-IRONDUKE-003-01` | `VICTORIOS-IRONDUKE-003` | `R3` | The Iron Duke bridge header shall translate mount prefixes, handle indices, error codes, and `IPC` credentials within fixed bounds. | `include/victorios/fs/IronDukeBridgeOps.hpp` (new) | `unit`, `coverage`, `fuzz`, `bmc`, `smt` | `003` |
| `ADD` | `VICTORIOS-IRONDUKE-003-02` | `VICTORIOS-IRONDUKE-003` | `R3` | The Iron Duke block transport shall issue eight-sector `4096 B` transfers and explicit flush barriers to `blk.elf` with bounded retry. | `userspace/ironduke/IronDukeBlkTransport.cpp` (new) | `unit`, `integration`, `resilience` | `003` |
| `ADD` | `VICTORIOS-IRONDUKE-003-03` | `VICTORIOS-IRONDUKE-003` | `R3` | The Iron Duke server shall run up to four `SMP` workers over `8192 B` `IPC` frames under monotonic lock ranks. | `userspace/ironduke/IronDukeMain.cpp` (new) | `integration`, `tla`, `resilience` | `003` |
| `ADD` | `VICTORIOS-IRONDUKE-003-04` | `VICTORIOS-IRONDUKE-003` | `R3` | The Iron Duke dispatcher shall authenticate shared frames, execute `IronDukeOp` mutations atomically, and export read-only `4 MB` tensor windows. | `userspace/ironduke/IronDukeDispatch.cpp` (new) | `unit`, `security`, `integration` | `003` |
| `ADD` | `VICTORIOS-IRONDUKE-003-05` | `VICTORIOS-IRONDUKE-003` | `R3` | The `VFS` Iron Duke bridge shall route `/mnt/ironduke`, rootfs handoff, and `/dev/ironduke` control calls with fail-closed disconnect recovery. | `userspace/vfs/VfsIronDukeMount.cpp` (new) | `unit`, `integration`, `resilience` | `003` |
| `ADD` | `VICTORIOS-IRONDUKE-004` | — | `R4` | The `UEFI` bootloader shall discover Iron Duke `GPT` partitions, Merkle-verify boot artefacts with fallback, and emit the `4096 B` rootfs handoff module. | `models/sysml/requirements/ironduke_reqs.sysml` (modified) | `sysml-verify`, `smoke`, `security` | `004` |
| `ADD` | `VICTORIOS-IRONDUKE-004-01` | `VICTORIOS-IRONDUKE-004` | `R4` | The `UEFI` types header shall declare read-only Block I/O protocol structures and optional Iron Duke boot-module table entries. | `boot/uefi/UefiTypes.hpp` (modified) | `unit`, `code-standards`, `doxygen` | `004` |
| `ADD` | `VICTORIOS-IRONDUKE-004-02` | `VICTORIOS-IRONDUKE-004` | `R4` | The `UEFI` Iron Duke boot unit shall read `GPT` partitions without disk writes and halt fail-closed when all Boot Environments fail. | `boot/uefi/EfiIronDukeBoot.cpp` (new) | `unit`, `integration`, `resilience` | `004` |
| `ADD` | `VICTORIOS-IRONDUKE-004-03` | `VICTORIOS-IRONDUKE-004` | `R4` | The `UEFI` bootloader main unit shall boot verified Iron Duke images when `ESP` configuration selects them and preserve `ESP` boot otherwise. | `boot/uefi/EfiMain.cpp` (modified) | `smoke`, `integration` | `004` |
| `ADD` | `VICTORIOS-IRONDUKE-004-04` | `VICTORIOS-IRONDUKE-004` | `R4` | The `UEFI` verified boot unit shall extend `TCG2` `PCR` banks with the Iron Duke root digest and handoff module before `ExitBootServices`. | `boot/uefi/EfiVerifiedBoot.cpp` (modified) | `security`, `integration` | `004` |
| `ADD` | `VICTORIOS-IRONDUKE-005` | — | `R5` | The Iron Duke operator toolchain shall provide host image formatting and a Ring-3 `/bin/irondukectl` utility with accessible diagnostics. | `userspace/programs/irondukectl/models/sysml/irondukectl_reqs.sysml` (new) | `sysml-verify`, `usability`, `accessibility` | `005` |
| `ADD` | `VICTORIOS-IRONDUKE-005-01` | `VICTORIOS-IRONDUKE-005` | `R5` | The build system shall compile host `irondukectl-host` from `external/fs/ironduke` sources for offline volume creation and `QEMU` image provisioning. | `CMakeLists.txt` (modified) | `unit`, `usability`, `accessibility` | `005` |
| `ADD` | `VICTORIOS-IRONDUKE-005-02` | `VICTORIOS-IRONDUKE-005` | `R5` | The VictoriOS `irondukectl` client shall marshal live `/dev/ironduke` commands and offline image operations while preserving exit codes zero through four. | `userspace/programs/irondukectl/src/IronDukeCtlClient.cpp` (new) | `unit`, `integration`, `sanitisers` | `005` |
| `ADD` | `VICTORIOS-IRONDUKE-005-03` | `VICTORIOS-IRONDUKE-005` | `R5` | The VictoriOS `irondukectl` entrypoint shall honour `NO_COLOR`, `--no-colour`, and `--json` flags while applying immediate pledge-unveil sandboxing. | `userspace/programs/irondukectl/src/Main.cpp` (new) | `unit`, `security`, `accessibility` | `005` |
| `ADD` | `VICTORIOS-IRONDUKE-006` | — | `R6` | The verification suites shall prove Iron Duke bridge safety formally and validate secondary mounts and `UEFI` rootfs boot inside `QEMU`. | `models/sysml/requirements/ironduke_reqs.sysml` (modified) | `sysml-verify`, `test-matrix` | `006` |
| `ADD` | `VICTORIOS-IRONDUKE-006-01` | `VICTORIOS-IRONDUKE-006` | `R6` | The formal verification suite shall prove bridge arithmetic, lock-rank ordering, and vacuity-checked memory safety via `Z3`, `TLA+`, and `ESBMC`. | `verification/smt/ironduke_bridge_proof.py` (new) | `smt`, `tla`, `bmc` | `006` |
| `ADD` | `VICTORIOS-IRONDUKE-006-02` | `VICTORIOS-IRONDUKE-006` | `R6` | The fuzz target shall exercise Iron Duke bridge codecs under `ASan`, `UBSan`, and `unsigned-integer-overflow` across at least `5000` `libFuzzer` runs. | `tests/fuzz/FuzzIronDukeBridge.cpp` (new) | `fuzz`, `sanitisers`, `coverage` | `006` |
| `ADD` | `VICTORIOS-IRONDUKE-006-03` | `VICTORIOS-IRONDUKE-006` | `R6` | The `QEMU` Iron Duke suite shall verify secondary `/mnt/ironduke` mounts alongside `ext2` under single-core and four-core `SMP` boots within `180 s`. | `tests/qemu/test_qemu_ironduke.py` (new) | `integration`, `system`, `resilience` | `006` |
| `ADD` | `VICTORIOS-IRONDUKE-006-04` | `VICTORIOS-IRONDUKE-006` | `R6` | The `QEMU` boot test shall validate opt-in `UEFI` `GPT` rootfs handoff, Boot Environment fallback, and tampered-volume halts within `180 s`. | `tests/qemu/test_qemu_ironduke_boot.py` (new) | `smoke`, `security`, `resilience` | `006` |

*Prior wording recorded for `MODIFY VICTORIOS-SRV-BLK-001`:* "The block server shall enforce disk block bounds, buffer isolation, and cache flushes."

## Model-First and Vanguard Verification Handoff

Update `models/sysml/*.sysml` before editing source files in every phase. Run the VictoriOS Vanguard gates after each phase:

```bash
python3 tools/vanguard/vanguard.py format .
python3 tools/vanguard/vanguard.py dag .
python3 tools/vanguard/vanguard.py ste100 . build
python3 tools/vanguard/vanguard.py code-standards . build
python3 tools/vanguard/vanguard.py test-matrix . build
python3 tools/vanguard/vanguard.py sysml-verify . build
python3 tools/vanguard/vanguard.py commit-report . --init --staged --slug ironduke-filesystem-integration
```

For authoritative containerised verification on non-pinned hosts, run `python3 tools/ci_container.py ctest --build-dir /tmp/victorios-build-ci`.
