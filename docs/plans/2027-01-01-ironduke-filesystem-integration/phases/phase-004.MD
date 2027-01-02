# Phase 004: `UEFI` Verified Boot & `ironduke.boot` Rootfs Handoff

[Back to Plan Index](../PLAN.md) | Previous: [Phase 003](./phase-003.MD) | Next: [Phase 005](./phase-005.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `004` |
| Title | `UEFI` Verified Boot & `ironduke.boot` Rootfs Handoff |
| Covered Regions | `R4` |
| Prerequisite Phases | `001`, `003` |
| Assigned Requirement Deltas | `VICTORIOS-IRONDUKE-004`, `VICTORIOS-IRONDUKE-004-01`, `VICTORIOS-IRONDUKE-004-02`, `VICTORIOS-IRONDUKE-004-03`, `VICTORIOS-IRONDUKE-004-04` |
| Status | `PLANNED` |

## Objective

Enable opt-in `UEFI` booting from verified Iron Duke `GPT` partitions using strictly read-only `EFI_BLOCK_IO_PROTOCOL` reads. Trigger Iron Duke boot only when `\EFI\VICTORIOS\ironduke.cfg` exists on the `ESP`, fall back across `Trial`, `Active`, and `Fallback` Boot Environments, halt fail-closed if all three fail Merkle verification, extend `TCG2` `PCR` banks with the root digest, and emit the `4096 B` `ironduke.boot` `BootModule` inside `BootInfo` v6 (`15 <= 16` modules).

## Entry Criteria

- Phase 001 and Phase 003 exit criteria verified and green.
- `ironduke.elf` consumes the `4096 B` `ironduke.boot` handoff layout from `external/fs/ironduke/include/ironduke/boot/RootfsHandoffWire.hpp`.
- Existing `BOOTX64.EFI` `ESP` boot passes `qemu_uefi_boot_test`.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-IRONDUKE-004` | — | `R4` | The `UEFI` bootloader shall discover Iron Duke `GPT` partitions, Merkle-verify boot artefacts with fallback, and emit the `4096 B` rootfs handoff module. | `models/sysml/requirements/ironduke_reqs.sysml` (modified) | `sysml-verify`, `smoke`, `security` |
| `VICTORIOS-IRONDUKE-004-01` | `VICTORIOS-IRONDUKE-004` | `R4` | The `UEFI` types header shall declare read-only Block I/O protocol structures and optional Iron Duke boot-module table entries. | `boot/uefi/UefiTypes.hpp` (modified) | `unit`, `code-standards`, `doxygen` |
| `VICTORIOS-IRONDUKE-004-02` | `VICTORIOS-IRONDUKE-004` | `R4` | The `UEFI` Iron Duke boot unit shall read `GPT` partitions without disk writes and halt fail-closed when all Boot Environments fail. | `boot/uefi/EfiIronDukeBoot.cpp` (new) | `unit`, `integration`, `resilience` |
| `VICTORIOS-IRONDUKE-004-03` | `VICTORIOS-IRONDUKE-004` | `R4` | The `UEFI` bootloader main unit shall boot verified Iron Duke images when `ESP` configuration selects them and preserve `ESP` boot otherwise. | `boot/uefi/EfiMain.cpp` (modified) | `smoke`, `integration` |
| `VICTORIOS-IRONDUKE-004-04` | `VICTORIOS-IRONDUKE-004` | `R4` | The `UEFI` verified boot unit shall extend `TCG2` `PCR` banks with the Iron Duke root digest and handoff module before `ExitBootServices`. | `boot/uefi/EfiVerifiedBoot.cpp` (modified) | `security`, `integration` |

### Modified Requirements (`MODIFY`)

None in this phase. Existing `VICTORIOS-BOOT-002` and `VICTORIOS-BOOT-003` remain intact.

### Deprecated Requirements (`DEPRECATE`)

None in this phase.

## Model-First `SysML` v2 and `TCB` Deltas

Apply these model and `TCB` updates before editing bootloader files:

- `models/sysml/requirements/ironduke_reqs.sysml` (modified): Add `VICTORIOS-IRONDUKE-004` and leaves `-01` through `-04` with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/traceability.sysml` (modified): Add `@VerificationTrace` entries binding every new leaf to its single file and symbols.
- `verification/tcb_assumptions.md` (modified): Add `boot/uefi/EfiIronDukeBoot.cpp` under `VICTORIOS-TCB-003` (`uefiIronDukeReadOnlyBoot`).

## Implementation Work Packages

Respect Clean Code limits (`<= 50` lines per function, `<= 5` parameters, `<= 4` nesting levels, `<= 12` cyclomatic complexity), `MISRA C++:2023` rules, and bounded leaf fan-out (`<= 1` file and `<= 10` symbols per leaf).

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-004-01` | `ADD VICTORIOS-IRONDUKE-004-01` | `boot/uefi/UefiTypes.hpp` (modified) | `kEfiBlockIoProtocolGuid`, `EfiBlockIoMedia`, `EfiBlockIoProtocol` (read-only function pointer only), optional `ironduke.elf` entry spec | Omit `writeBlocks` pointer completely from the read-only protocol struct; verify `kBootModuleSpecCount + 2 <= kMaxBootModules (16)`. |
| `WP-004-02` | `ADD VICTORIOS-IRONDUKE-004-02` | `boot/uefi/EfiIronDukeBoot.cpp` (new) | `EfiReadOnlyBlockReader`, `parseIronDukeCfg`, `locateIronDukePartition`, `loadVerifiedBootEnvironment`, `encodeIronDukeHandoffModule` | Satisfies `ironduke::boot::FirmwareBlockReader`; reuses `GptPartitionLocator`, `UefiBlockAdapter`, `BootEnvironmentSelector`, `VerifiedBootLoader`, and `RootfsHandoffWire`; halts fail-closed if `Trial`, `Active`, and `Fallback` all fail. |
| `WP-004-03` | `ADD VICTORIOS-IRONDUKE-004-03` | `boot/uefi/EfiMain.cpp` (modified) | `tryLoadIronDukeBoot`, updated `loadBootModules` | Reads `\EFI\VICTORIOS\ironduke.cfg` on `ESP`; when absent runs untouched `ESP` boot; when present emits `4096 B` `ironduke.boot` `BootModule` inside `BootInfo` v6 without bumping `kBootInfoVersion`. |
| `WP-004-04` | `ADD VICTORIOS-IRONDUKE-004-04` | `boot/uefi/EfiVerifiedBoot.cpp` (modified) | `measureIronDukeBootHandoff` | Extends `TCG2` `PCR` banks with Iron Duke root Merkle digest and `ironduke.boot` module digest before `ExitBootServices`. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | Build `BOOTX64.EFI` with `EfiIronDukeBoot.cpp` and verify `static_assert(FirmwareBlockReader<EfiReadOnlyBlockReader>)` | `VICTORIOS-IRONDUKE-004-01`, `-02` | Zero write methods exposed; clean PE/COFF link. |
| `smoke` | `qemu_uefi_boot_test` without `\EFI\VICTORIOS\ironduke.cfg` | `VICTORIOS-IRONDUKE-004-03` | Existing `ESP` boot behaves identically (`BootInfo` v6 intact). |
| `security` | Static check that `EfiBlockIoProtocol` omits `writeBlocks` and `TCG2` extends PCRs on Iron Duke boot | `VICTORIOS-IRONDUKE-004-02`, `-04` | Zero disk-write paths; measurement precedes `ExitBootServices`. |
| `resilience` | End-to-end fallback and fail-closed halt test executes in Phase 006 (`qemu_ironduke_uefi_boot_test`) | `VICTORIOS-IRONDUKE-004-02` | Halts fail-closed on full corruption; never downgrades silently to `ESP`. |
| `ste100` | `python3 tools/vanguard/vanguard.py ste100 . build` | Models and bootloader code | Zero style, British English, or `SI` unit violations. |
| `code-standards` | `python3 tools/vanguard/vanguard.py code-standards . build` | Bootloader sources | Zero Clean Code or `MISRA C++:2023` violations. |
| Formal Proof (`Z3` / `TLA+` / `ESBMC`) | Upstream `ironduke::boot` proofs remain pinned; `BootInfo` v6 invariants verified by `sysml-verify` | `VICTORIOS-IRONDUKE-004-01` | Zero `BootInfo` ABI version drift (`v6`, `<= 16` modules). |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-ironduke-phase004-uefi-boot.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

*Phase 004 discipline waivers (deferred, zero permanent `vanguard.toml` waivers):* `coverage`, `fuzz`, `system`, `performance`, `usability`, and `accessibility` execute in Phases 005 and 006.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Secondary Iron Duke data disk hijacks normal `ESP` boot | High | Require explicit `\EFI\VICTORIOS\ironduke.cfg` on `ESP` before probing Iron Duke `GPT` partitions. |
| Silent downgrade to `ESP` masks tampered Iron Duke boot volume | High | Halt fail-closed whenever `\EFI\VICTORIOS\ironduke.cfg` is present and all three Boot Environments fail Merkle verification. |
| `BootInfo` v6 overflows `kMaxBootModules` (`16`) | Medium | Count module entries statically (`15 <= 16`) and guard array writes with bounds checks. |

- **Rollback Strategy:** Remove `\EFI\VICTORIOS\ironduke.cfg` from the `ESP` to immediately revert to standard `ESP` boot, or revert Phase 004 commits.

## Exit Criteria Checklist

- [ ] `SysML` v2 deltas and `verification/tcb_assumptions.md` (`VICTORIOS-TCB-003`) updated first.
- [ ] `EfiBlockIoProtocol` exposes strictly read-only operations and satisfies `FirmwareBlockReader`.
- [ ] `BOOTX64.EFI` preserves `ESP` boot when `\EFI\VICTORIOS\ironduke.cfg` is absent.
- [ ] `BOOTX64.EFI` extends `TCG2` `PCR`s and emits `4096 B` `ironduke.boot` inside `BootInfo` v6 without bumping `kBootInfoVersion`.
- [ ] `qemu_uefi_boot_test`, `format`, `ste100`, `code-standards`, and `sysml-verify` pass with exit code `0`.
