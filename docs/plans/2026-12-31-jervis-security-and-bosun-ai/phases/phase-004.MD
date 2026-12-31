# Phase 004: Verified Boot (`TPM 2.0`), Mandatory Code Signing & Disk `AEAD`

[Back to Plan Index](../PLAN.md) | Previous: [Phase 003](./phase-003.MD) | Next: [Phase 005](./phase-005.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `004` |
| Title | Verified Boot (`TPM 2.0`), Mandatory Code Signing & Disk `AEAD` |
| Covered Regions | `R4` |
| Prerequisite Phases | `003` |
| Assigned Requirement Deltas | `VICTORIOS-BOOT-003` (`-01..-02`), `VICTORIOS-ELF-003` (`-01..-03`), `VICTORIOS-BLK-002` (`-01..-02`) |
| Status | `PLANNED` |

## Objective

Establish a continuous chain of trust from `UEFI` entry through every executed Ring-3 page and persistent `AHCI` disk block. When `TPM 2.0` hardware is absent, `custom`, `workstation`, and `aging_homelab` fall back to software `Argon2id` key derivation. Under `critical_infrastructure`, boot fails closed when mandatory `TPM 2.0` sealing or trust anchors are absent.

## Entry Criteria

- Phase `003` cryptography headers (`Curve25519.hpp`, `MlDsa65.hpp`, `Blake3SipHash.hpp`, `Aes256Gcm.hpp`, `KdfHmacArgon2.hpp`) verified green.
- Baseline `qemu_uefi_boot_test` and `tests/host/AhciBlockTest.cpp` green.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-BOOT-003` | — | `R4` | The UEFI verified boot chain shall disable pre-boot bus mastering, verify dual hybrid signatures, and extend TPM 2.0 measurements. | `include/victorios/boot/VerifiedBootPolicy.hpp`, `boot/uefi/EfiVerifiedBoot.cpp` | Parent trace |
| `VICTORIOS-BOOT-003-01` | `VICTORIOS-BOOT-003` | `R4` | The VerifiedBootPolicy header shall validate dual Ed25519 and ML-DSA-65 boot manifests and compute deterministic PCR digest extensions. | `include/victorios/boot/VerifiedBootPolicy.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-BOOT-003-02` | `VICTORIOS-BOOT-003` | `R4` | The UEFI verified boot unit shall clear PCI bus-master bits, verify boot images before ExitBootServices, and record TPM 2.0 measurements. | `boot/uefi/EfiVerifiedBoot.cpp` (`new`) | `integration`, `system`, `security` |
| `VICTORIOS-ELF-003` | — | `R4` | The execution integrity subsystem shall enforce hybrid signature checks, BLAKE3 Merkle page verification, and non-executable writable mounts. | `include/victorios/elf/MerkleVerity.hpp`, `kernel/KernelSecureExec.cpp`, `libc/ldso/LdsoVerity.cpp` | Parent trace |
| `VICTORIOS-ELF-003-01` | `VICTORIOS-ELF-003` | `R4` | The MerkleVerity header shall verify dual signatures, BLAKE3 Merkle page proofs, and non-executable mount flags before code mapping. | `include/victorios/elf/MerkleVerity.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-ELF-003-02` | `VICTORIOS-ELF-003` | `R4` | The kernel secure-exec unit shall block unsigned executables, unverified PROT_EXEC mappings, and writable-mount execution under hardened postures. | `kernel/KernelSecureExec.cpp` (`new`) | `integration`, `security` |
| `VICTORIOS-ELF-003-03` | `VICTORIOS-ELF-003` | `R4` | The runtime linker verity unit shall verify shared-library Merkle digests and reject dlopen loads from writable mounts. | `libc/ldso/LdsoVerity.cpp` (`new`) | `unit`, `integration`, `security` |
| `VICTORIOS-BLK-002` | — | `R4` | The block storage subsystem shall encrypt persistent sectors with TPM-sealed XTS-AES-256 and authenticate blocks via BLAKE3 Merkle trees. | `include/victorios/fs/BlkCryptoVolume.hpp`, `userspace/blk/BlkMain.cpp` | Parent trace |
| `VICTORIOS-BLK-002-01` | `VICTORIOS-BLK-002` | `R4` | The BlkCryptoVolume header shall encrypt sectors with XTS-AES-256, verify BLAKE3 Merkle tags, and zeroise volume keys on teardown. | `include/victorios/fs/BlkCryptoVolume.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-BLK-002-02` | `VICTORIOS-BLK-002` | `R4` | The block server shall unseal volume keys from TPM 2.0 policies and wipe active key material on shutdown or panic. | `userspace/blk/BlkMain.cpp` (`modified`) | `integration`, `resilience`, `security` |

### Modified Requirements (`MODIFY`)

None. Existing `VICTORIOS-BOOT-002`, `VICTORIOS-ELF-001`, and `VICTORIOS-SRV-BLK-001` stay preserved.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

- `models/sysml/requirements/verified_boot_reqs.sysml`: Add `VICTORIOS-BOOT-003`, `VICTORIOS-ELF-003`, `VICTORIOS-BLK-002`, and all `7` leaves with direct `doc /* ... */` text and `@NormativeRef`.
- `models/sysml/verification/verified_boot_verify.sysml`: Bind every leaf to its single file, proofs, and `tests/qemu/test_verified_boot.py`.
- `models/sysml/architecture/system.sysml`: Update `ModuleDagSpec` edges (`bootDeps = "crypto, types"`, `mmDeps = "abi, boot, crypto, ipc, sched, types"`, `fsDeps = "abi, crypto, mm, sys, types"`, `elfDeps = "abi, crypto, fs, mm, sched, sys, types"`, `libcDeps = "abi, crypto, ipc, types"`).
- `verification/tcb_assumptions.md`: Add `boot/uefi/EfiVerifiedBoot.cpp` under `VICTORIOS-TCB-003`, `TPM 2.0` `PCR` semantics under `VICTORIOS-TCB-004`, and `kernel/KernelSecureExec.cpp` under `VICTORIOS-TCB-005`.

## Implementation Work Packages

Keep `boot/uefi/EfiMain.cpp` (`719` lines) and `kernel/KernelExec.cpp` (`665` lines) below `800` lines by delegating new logic to dedicated companion units.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-004-01` | `ADD VICTORIOS-BOOT-003-01` | `include/victorios/boot/VerifiedBootPolicy.hpp` (`new`) | `BootManifest`, `PcrBankState`, `verifyDualBootSignature`, `extendPcrDigest`, `evaluateBootFallbackPolicy` | Add `@satisfies VICTORIOS-BOOT-003-01`. |
| `WP-004-02` | `ADD VICTORIOS-BOOT-003-02` | `boot/uefi/EfiVerifiedBoot.cpp` (`new`) | `clearAllPciBusMasters`, `verifyBootArtifacts`, `measureIntoTpm2`, `runVerifiedBootGate` | Minimal hook call from `EfiMain.cpp` before `ExitBootServices()`. |
| `WP-004-03` | `ADD VICTORIOS-ELF-003-01` | `include/victorios/elf/MerkleVerity.hpp` (`new`) | `VerityHeader`, `MerkleProof`, `verifyExecSignature`, `verifyMerklePage`, `checkNoExecMountPolicy` | Add `@satisfies VICTORIOS-ELF-003-01`. |
| `WP-004-04` | `ADD VICTORIOS-ELF-003-02` | `kernel/KernelSecureExec.cpp` (`new`) | `enforceSecureExec`, `verifyProtExecMapping`, `rejectWritableMountExec` | Minimal hook from `KernelExec.cpp` and `mmap` handler. |
| `WP-004-05` | `ADD VICTORIOS-ELF-003-03` | `libc/ldso/LdsoVerity.cpp` (`new`) | `verifySharedObjectMerkle`, `rejectWritableDlopen` | Add `@satisfies VICTORIOS-ELF-003-03`. |
| `WP-004-06` | `ADD VICTORIOS-BLK-002-01` | `include/victorios/fs/BlkCryptoVolume.hpp` (`new`) | `VolumeKeySlot`, `xtsEncryptSector`, `xtsDecryptSector`, `verifySectorMerkleTag`, `zeroiseVolumeKey` | Uses `Zeroize.hpp` and `Aes256Gcm.hpp`. |
| `WP-004-07` | `ADD VICTORIOS-BLK-002-02` | `userspace/blk/BlkMain.cpp` (`modified`) | `unsealBlkVolumeKey`, `wipeActiveVolumeKeys` + existing symbols | Keep file `<= 800` lines (currently `320`); run over core `AhciBlock.hpp`. |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/host/VerifiedBootPolicyTest.cpp`, `MerkleVerityTest.cpp`, `BlkCryptoVolumeTest.cpp`, `DynamicLinkTest.cpp` | `VICTORIOS-BOOT-003`, `ELF-003`, `BLK-002` | Valid manifests/pages pass; tampered byte or writable mount rejects. |
| `integration` | `tests/qemu/test_verified_boot.py` (`OVMF` + `swtpm`) | `VICTORIOS-BOOT-003-02`, `ELF-003-02..03`, `BLK-002-02` | Signed boot reaches shell; tampered `kernel.elf` halts; software fallback logs posture when `TPM` absent on non-critical presets. |
| `system` | `qemu_uefi_boot_test` and `tests/qemu/test_verified_boot.py` (`critical_infrastructure`) | `VICTORIOS-BOOT-003-02`, `BLK-002-02` | Fails closed without `TPM 2.0`; passes with `swtpm`. |
| `coverage` | `host_coverage_check` | `VerifiedBootPolicy.hpp`, `MerkleVerity.hpp`, `BlkCryptoVolume.hpp` | Meets `>= 90% / 95% / 70%` floors. |
| `fuzz` | `tests/fuzz/FuzzParsers.cpp` (boot manifest + Merkle proof corpus) | `VICTORIOS-BOOT-003-01`, `ELF-003-01`, `BLK-002-01` | `5000+` runs under `ASan`/`UBSan`/unsigned overflow. |
| `resilience` | Shutdown/panic key-wipe check in `test_verified_boot.py` | `VICTORIOS-BLK-002-02` | Volume key buffers read zero after panic/shutdown trigger. |
| `security` | Unsigned `execve`, `PROT_EXEC`, and `dlopen` negative probes | `VICTORIOS-ELF-003-02..03` | All rejected under `internet_service` and `critical_infrastructure`. |
| Formal Proof (`Z3` / `ESBMC`) | `verification/smt/{verified_boot,merkle_verity,blk_merkle}_proof.py`, `verification/bmc/{verified_boot,merkle_verity,blk_crypto}_bmc.cpp` | `VICTORIOS-BOOT-003-01`, `ELF-003-01`, `BLK-002-01` | `Z3` soundness `unsat`, valid `sat`, mutant `sat`; `ESBMC` vacuity probes fail. |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, acyclic `ModuleDagSpec`. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-verified-boot-disk-aead.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **QEMU Locking Rule:** Never run `test_verified_boot.py` concurrently with another QEMU suite; verify `pgrep -f "qemu-system-x86_64 -machine"` first.
- **11-Discipline Waivers:** `smoke`, `performance`, `usability`, and `accessibility` receive phase waivers; boot-to-shell timing budgets are re-measured in full benchmarking after Phase `009`.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Clearing PCI `BusMaster` disables firmware console or storage prematurely | High | Re-enable bus mastering only for explicitly owned `AHCI` controller inside `blk.elf` after `VT-d` setup. |
| `swtpm` unavailable in minimal CI container | Medium | Skip only `swtpm`-specific subtest cleanly when absent while still testing negative fallback and `critical_infrastructure` fail-closed rejection. |
| `EfiMain.cpp` exceeds `800`-line limit (`719` lines) | Medium | Place all verification logic in `EfiVerifiedBoot.cpp` and invoke one single gate function from `EfiMain.cpp`. |

- **Rollback Strategy:** Select `VICTORIOS_POSTURE="custom"` to disable mandatory enforcement, or revert Phase `004` commits cleanly.

## Exit Criteria Checklist

- [ ] `models/sysml/requirements/verified_boot_reqs.sysml`, `verified_boot_verify.sysml`, `system.sysml`, and `tcb_assumptions.md` updated first.
- [ ] Pure headers pass `Z3`, `ESBMC`, `gcov`, and `libFuzzer` checks with `0` new waivers.
- [ ] `test_verified_boot.py` verifies signed boot, tampered-image halt, `noexec` enforcement, and shutdown key wipe.
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
