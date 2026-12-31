# Internet-Grade Security, Unified Postures, Per-Commit QLoRA & Airgapped CPU-Only Herald/`bosun` Advisor — Multi-Phase Change Plan

## Metadata

| Field | Value |
| :--- | :--- |
| Feature Title | Internet-Grade Security, Unified Postures, Per-Commit QLoRA & Airgapped CPU-Only Herald/`bosun` Advisor |
| Slug | `jervis-security-and-bosun-ai` |
| Change Type | `security` |
| Date | `2026-12-31` |
| Baseline Commit / Tag | `472c3f0` (branch `security` / `origin/jervis`; `tools/vanguard` `929e0ef`) |
| Capture Status | `LOCKED` |
| Total Regions | `10` |
| Requirement Deltas | `ADD: 99 (27 parents, 72 leaves), MODIFY: 0, DEPRECATE: 0` |
| Total Phases | `10` |

## Concept Brief

VictoriOS requires Internet-grade cryptographic, verified-boot, exploit-mitigation, mandatory-confinement, network, and intrusion-tolerance controls across all deployment postures. Configuring raw reliability and security knobs offline creates high operator cognitive load on airgapped bare-metal hosts. This change introduces unified deployment postures, untracked per-commit `QLoRA` dataset generation, hardened `x86_64` security subsystems, and an airgapped `CPU`-only `herald.elf`/`bosun.elf` advisor. Every change preserves existing default build behaviour under `VICTORIOS_POSTURE="custom"` and ships zero external driver or `opencl` dependencies.

### Baseline Context and Compatibility Policy

- **Existing Subsystems Affected:** `CMakeLists.txt`, `boot/uefi/`, `kernel/`, `libc/`, `userspace/{init,drv,blk,vfs,net,posix}`, `models/sysml/`, `verification/`, and `tools/`.
- **Downstream Consumers:** Existing CTest quality gates, `POSIX.1-2024` `XCU` utilities, and in-tree `userspace/libs/{gguf,tokenizer,compute,speculative,json,http,sse}` consumers.
- **Compatibility Policy:** `VICTORIOS_POSTURE` defaults to `custom`, delegating to `VICTORIOS_RELIABILITY_PROFILE` and `VICTORIOS_SECURITY_PROFILE="baseline"`. This preserves `100%` existing CTest gate behaviour unless an operator selects a preset.
- **Branch Layout:** All ten phases execute on branch `security` at baseline `472c3f0` (`origin/jervis`). New code uses core `HAL` headers exclusively (`AhciBlock.hpp`, `E1000Nic.hpp`, `FramebufferConsole.hpp`, `SerialConsole.hpp`, `CmosRtc.hpp`, `IommuVtd.hpp`, `Pci.hpp`). Phase `010` reuses the `7` in-tree `CPU`-only Herald libraries (`gguf`, `tokenizer`, `compute`, `speculative`, `json`, `http`, `sse`).
- **Module Graph Policy:** `ModuleDagSpec` expands from `15` to `17` acyclic modules by adding `crypto` (`cryptoDeps = "arch, types"`) and `tls` (`tlsDeps = "abi, crypto, net, sys, types"`).
- **`TCB` Impact:** `verification/tcb_assumptions.md` adds scoped entries across four categories. `VICTORIOS-TCB-001` covers `VERW` in `Syscall.S` and `Interrupts.S`. `VICTORIOS-TCB-003` covers `EfiVerifiedBoot.cpp`. `VICTORIOS-TCB-004` covers `AesNiHw.hpp`, `TPM 2.0`, `CET`, `IA32_SPEC_CTRL`, and `PKRU` hardware semantics. `VICTORIOS-TCB-005` covers `KernelSecureExec.cpp`, `KernelPledge.cpp`, `VfsUnveilOps.cpp`, `PosixSandboxSpawnOps.cpp`, `NicDrvMain.cpp`, `NetSocketCapOps.cpp`, and `KernelSecurityAudit.cpp`. Pure policy headers stay outside `TCB`.

### Constraints (`SI` Units)

| Posture Preset | Host `RAM` Floor (OS Only / w/ Advisor) | Boot-to-Shell | `IPC` Overhead | Disk / USB Image Budget | Default `CPU` Advisor Profile |
| :--- | ---: | ---: | ---: | ---: | :--- |
| `workstation` | `>= 512 MB` / `>= 3072 MB` (`2B`) or `>= 4096 MB` (`4B`) | `<= 2.0 s` | `0%` | `<= 64 MB` OS (`+1.5..2.6 GB` `.gguf`) | Local `CPU` `Qwen3.5-2B` or `Qwen3.5-4B` Herald |
| `aging_homelab` | `>= 1536 MB` / `>= 3072 MB` (`2B`) | `<= 2.5 s` | `<= 5%` | `<= 64 MB` OS (`+1.5 GB` `.gguf`) | On-demand `CPU` `Qwen3.5-2B` (`0 MB` fallback `< 3072 MB`) |
| `internet_service` | `>= 2048 MB` / `>= 4096 MB` (`4B`) | `<= 3.0 s` | `<= 8%` | `<= 64 MB` OS (`+2.6 GB` `.gguf`) | On-demand loopback `CPU` `Qwen3.5-4B` Herald |
| `critical_infrastructure` | `>= 4096 MB` / `>= 4096 MB` | `<= 3.5 s` | `<= 20%` | `<= 64 MB` OS (`+2.6 GB` `.gguf`) | On-demand loopback `CPU` `Qwen3.5-4B` Herald |

- **Offline Build Reference:** `os_spec.json` stays within `<= 500 kB` inside `ramdisk.tar`.
- **Dataset Extraction Speed:** Deterministic Tier A extraction runs within `< 2 s` on `CPU` with zero `GPU` requirement.
- **Model Export Ceilings:** `Qwen3.5-2B-Q4_K_M.gguf` stays within `<= 1.5 GB`; `Qwen3.5-4B-Q4_K_M.gguf` stays within `<= 2.6 GB`.
- **Advisor Fallback:** Hosts with `RAM < 3072 MB` degrade to deterministic `bosun status` and `bosun explain` (`0 MB` LLM footprint).
- **Fault Containment:** Simplex worker supervision stops trapped pre-authentication workers within `<= 500 ms` and zeroises ephemeral keys before respawn.
- **Code Size and Quality:** Every source file stays within `<= 800` lines (`CC-009`). Every function stays within `<= 50` lines, and every leaf covers `<= 1` file and `<= 10` symbols.
- **Formal Hygiene:** Zero new `bmc_mutator_waivers`; every `Z3` proof verifies soundness (`unsat`), valid model (`sat`), and relaxed-guard mutant (`sat`).

### Explicit Non-Goals

- External hardware driver development or dependencies under `userspace/drivers/`.
- `GPU` inference or dependencies on `userspace/libs/opencl`.
- Tracked training datasets (`.jsonl`) or model weight blobs (`.gguf`) inside Git.
- Legacy transport protocol support (`TLS 1.2`, `TLS 1.1`, `SSH-1`, or permissive `ASN.1` `BER` decoding).
- Unattended configuration mutations produced directly by language model output without deterministic verification and explicit console `y/N` confirmation.

## Regions of Effort and Impact Matrix

| Region ID | Title | Owning Files / Components | Impacted Existing IDs | New ID Range | Delta Count |
| :--- | :--- | :--- | :--- | :--- | :---: |
| `R1` | Unified Postures, Schemas & `os_spec.json` | `CMakeLists.txt`, `include/victorios/sys/{SecurityPosture,RedundancyConfig,AppManifest}.hpp`, `models/schemas/*.schema.json`, `tools/{gen_os_spec,verify_posture_z3}.py` | None | `VICTORIOS-POSTURE-001..002` | `8` (`2`P, `6`L) |
| `R2` | Per-Commit Dataset & `Unsloth` `QLoRA` Gate | `.gitignore`, `tools/bosun_dataset/{extract_tier_a,synthesise_tier_b,oracle_filter,assemble_and_train}.py` | None | `VICTORIOS-CI-002` | `5` (`1`P, `4`L) |
| `R3` | Constant-Time & Post-Quantum Cryptography | `include/victorios/crypto/*.hpp`, `include/victorios/sys/Entropy.hpp`, `tools/check_constant_time_ast.py`, `include/victorios/arch/AesNiHw.hpp` | None | `VICTORIOS-CRYPTO-001..004` | `14` (`4`P, `10`L) |
| `R4` | Verified Boot (`TPM 2.0`), Code Signing & Disk `AEAD` | `include/victorios/boot/VerifiedBootPolicy.hpp`, `boot/uefi/EfiVerifiedBoot.cpp`, `include/victorios/elf/MerkleVerity.hpp`, `kernel/KernelSecureExec.cpp`, `libc/ldso/LdsoVerity.cpp`, `include/victorios/fs/BlkCryptoVolume.hpp`, `userspace/blk/BlkMain.cpp` | None | `VICTORIOS-BOOT-003`, `VICTORIOS-ELF-003`, `VICTORIOS-BLK-002` | `10` (`3`P, `7`L) |
| `R5` | `x86_64` `CET`, Side-Channel & Heap Hardening | `include/victorios/arch/CetPkuMitigations.hpp`, `kernel/arch/x86_64/{Syscall,Interrupts}.S`, `include/victorios/mm/{PageTable,KernelHeap}.hpp`, `include/victorios/sched/CoreDomainSched.hpp`, `include/victorios/libc/AllocatorHardening.hpp`, `include/victorios/boot/KaslrLayout.hpp` | None | `VICTORIOS-ARCH-002`, `VICTORIOS-MM-004` | `10` (`2`P, `8`L) |
| `R6` | `pledge` / `unveil` & Manifest Confinement | `include/victorios/sys/{PledgePolicy,ManifestConfine}.hpp`, `kernel/KernelPledge.cpp`, `include/victorios/fs/UnveilTable.hpp`, `userspace/vfs/VfsUnveilOps.cpp`, `include/victorios/net/SocketCapPolicy.hpp`, `userspace/init/InitMain.cpp`, `userspace/posix/PosixSandboxSpawnOps.cpp` | None | `VICTORIOS-MAC-001..003` | `11` (`3`P, `8`L) |
| `R7` | `e1000` `NIC` Split, Stateful `pf` & `WAN` TCP/IP | `include/victorios/net/{NicShmRing,NetFilter,NetSynCookie,NetTcpEngine,NetIpUdp}.hpp`, `userspace/nicdrv/NicDrvMain.cpp`, `userspace/net/NetSocketCapOps.cpp` | None | `VICTORIOS-FW-001..002`, `VICTORIOS-NET-002` | `10` (`3`P, `7`L) |
| `R8` | `TLS 1.3`, `WireGuard`, `SSH`, `DNSSEC` & `NTS` | `include/victorios/tls/{Tls13Engine,X509DerVerifier,SshTransportAuth}.hpp`, `include/victorios/net/{DnssecResolver,NtsClient,WireGuardNoise}.hpp`, `userspace/{tlsd/TlsKeyBrokerMain,sshd/SshdMain,wg/WgMain}.cpp` | None | `VICTORIOS-TLS-001..003`, `VICTORIOS-WG-001` | `13` (`4`P, `9`L) |
| `R9` | `Jervis` Simplex Convergence & Audit Log | `include/victorios/sys/{SimplexWorkerSupervisor,VotedSecurityGate,ForwardSecureAudit}.hpp`, `kernel/KernelSecurityAudit.cpp` | None | `VICTORIOS-INTRUSION-001..002` | `6` (`2`P, `4`L) |
| `R10` | `CPU` Herald, `bosun` & Offline USB Installer | `libc/src/HostedCxxShim.cpp`, `userspace/programs/herald/`, `userspace/programs/bosun/`, `userspace/drv/DriverBosunOverlay.cpp`, `tools/make_offline_installer.py` | None | `VICTORIOS-HERALD-001`, `VICTORIOS-BOSUN-001..002` | `12` (`3`P, `9`L) |

## Phase Dependency Graph

```mermaid
flowchart LR
    P001["Phase 001: Unified Postures and os_spec.json"] --> P002["Phase 002: Per-Commit Dataset and QLoRA"]
    P001 --> P003["Phase 003: Verified and PQ Cryptography"]
    P003 --> P004["Phase 004: TPM 2.0 Boot, Signing and Disk AEAD"]
    P001 --> P005["Phase 005: CET, Side-Channel and Heap Hardening"]
    P004 --> P006["Phase 006: pledge, unveil and Manifests"]
    P005 --> P006
    P006 --> P007["Phase 007: e1000 Split, pf and WAN TCP/IP"]
    P003 --> P008["Phase 008: TLS 1.3, WireGuard, SSH, DNSSEC, NTS"]
    P007 --> P008
    P008 --> P009["Phase 009: Simplex Convergence and Audit"]
    P002 --> P010["Phase 010: CPU Herald, bosun and Installer"]
    P009 --> P010
```

## Phase Index

| Phase | Title | Link | Covered Regions | Assigned Deltas | Depends On |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `001` | Unified Posture Profiles, App Manifests & Offline Build Spec | [Phase 001: Unified Postures and Build Spec](./phases/phase-001.MD) | `R1` | `VICTORIOS-POSTURE-001..002` (`8`) | None |
| `002` | Untracked Per-Commit Dataset Generator & `Unsloth` `QLoRA` Gate | [Phase 002: Per-Commit Dataset and QLoRA](./phases/phase-002.MD) | `R2` | `VICTORIOS-CI-002` (`5`) | `001` |
| `003` | Formally Verified Constant-Time & Post-Quantum Cryptography | [Phase 003: Constant-Time and PQ Crypto](./phases/phase-003.MD) | `R3` | `VICTORIOS-CRYPTO-001..004` (`14`) | `001` |
| `004` | Verified Boot (`TPM 2.0`), Mandatory Code Signing & Disk `AEAD` | [Phase 004: Verified Boot and Disk AEAD](./phases/phase-004.MD) | `R4` | `VICTORIOS-BOOT-003`, `ELF-003`, `BLK-002` (`10`) | `003` |
| `005` | `x86_64` Hardware Exploit Mitigations & Hardened Allocators | [Phase 005: CET and Heap Hardening](./phases/phase-005.MD) | `R5` | `VICTORIOS-ARCH-002`, `MM-004` (`10`) | `001` |
| `006` | Capability Sandboxing (`pledge` / `unveil`) & Manifest Confinement | [Phase 006: pledge, unveil and Manifests](./phases/phase-006.MD) | `R6` | `VICTORIOS-MAC-001..003` (`11`) | `004`, `005` |
| `007` | `e1000` `NIC` Disaggregation, Stateful `pf` & Hostile-`WAN` TCP/IP | [Phase 007: NIC Split and Stateful pf](./phases/phase-007.MD) | `R7` | `VICTORIOS-FW-001..002`, `NET-002` (`10`) | `006` |
| `008` | `TLS 1.3`, `WireGuard`, `SSH`, `DNSSEC` & `NTS` | [Phase 008: Transport Security Suite](./phases/phase-008.MD) | `R8` | `VICTORIOS-TLS-001..003`, `WG-001` (`13`) | `003`, `007` |
| `009` | `Jervis` Intrusion-Tolerant Convergence & Forward-Secure Audit | [Phase 009: Simplex Convergence and Audit](./phases/phase-009.MD) | `R9` | `VICTORIOS-INTRUSION-001..002` (`6`) | `008` |
| `010` | `CPU`-Only Herald, `bosun` Advisor & Airgapped Offline Installer | [Phase 010: CPU Herald, bosun and Installer](./phases/phase-010.MD) | `R10` | `VICTORIOS-HERALD-001`, `BOSUN-001..002` (`12`) | `002`, `009` |

## Master Requirements Delta Registry

| Action | Requirement ID | Parent | Region | Normative `shall` Statement | Target File (`new`/`modified`) | Verification | Phase |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `ADD` | `VICTORIOS-POSTURE-001` | — | `R1` | The deployment posture subsystem shall map build presets and security profiles onto compile-time reliability and confinement flags. | `CMakeLists.txt`, `include/victorios/sys/SecurityPosture.hpp`, `include/victorios/sys/RedundancyConfig.hpp` | Parent trace | `001` |
| `ADD` | `VICTORIOS-POSTURE-001-01` | `VICTORIOS-POSTURE-001` | `R1` | The build configuration shall resolve unified posture presets and security profiles while preserving custom reliability defaults. | `CMakeLists.txt` (`modified`) | `unit`, `integration` | `001` |
| `ADD` | `VICTORIOS-POSTURE-001-02` | `VICTORIOS-POSTURE-001` | `R1` | The security posture header shall resolve preset floors, memory budgets in MB, and runtime security flags without heap allocation. | `include/victorios/sys/SecurityPosture.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `001` |
| `ADD` | `VICTORIOS-POSTURE-001-03` | `VICTORIOS-POSTURE-001` | `R1` | The redundancy configuration header shall derive default quorum and standby settings from the active deployment posture preset. | `include/victorios/sys/RedundancyConfig.hpp` (`modified`) | `unit`, `coverage`, `Z3`, `ESBMC` | `001` |
| `ADD` | `VICTORIOS-POSTURE-002` | — | `R1` | The offline specification toolchain shall validate restricted schemas, emit the embedded build reference, and reject contradictory postures. | `include/victorios/sys/AppManifest.hpp`, `tools/gen_os_spec.py`, `tools/verify_posture_z3.py` | Parent trace | `001` |
| `ADD` | `VICTORIOS-POSTURE-002-01` | `VICTORIOS-POSTURE-002` | `R1` | The application manifest header shall parse capability manifests constrained to the thirteen Draft-07 schema keywords. | `include/victorios/sys/AppManifest.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `001` |
| `ADD` | `VICTORIOS-POSTURE-002-02` | `VICTORIOS-POSTURE-002` | `R1` | The specification generator shall validate restricted schemas and emit an os_spec.json artefact within 500 kB stamped with Git HEAD. | `tools/gen_os_spec.py` (`new`) | `unit`, `smoke`, `integration` | `001` |
| `ADD` | `VICTORIOS-POSTURE-002-03` | `VICTORIOS-POSTURE-002` | `R1` | The posture solver tool shall reject contradictory memory floors, quorum bounds, and firewall listener rules via Z3. | `tools/verify_posture_z3.py` (`new`) | `unit`, `security`, `Z3` | `001` |
| `ADD` | `VICTORIOS-CI-002` | — | `R2` | The dataset pipeline shall extract deterministic facts, synthesise oracle-filtered dialogues into untracked caches, and qualify fine-tuned models offline. | `tools/bosun_dataset/*.py` | Parent trace | `002` |
| `ADD` | `VICTORIOS-CI-002-01` | `VICTORIOS-CI-002` | `R2` | The Tier A extractor shall emit deterministic XCU contracts, quorum facts, and anti-Linux refusals within 2 s on CPU. | `tools/bosun_dataset/extract_tier_a.py` (`new`) | `unit`, `performance` | `002` |
| `ADD` | `VICTORIOS-CI-002-02` | `VICTORIOS-CI-002` | `R2` | The Tier B synthesiser shall hash source artefacts with SHA-256 and query the local Herald teacher on cache misses. | `tools/bosun_dataset/synthesise_tier_b.py` (`new`) | `unit`, `integration` | `002` |
| `ADD` | `VICTORIOS-CI-002-03` | `VICTORIOS-CI-002` | `R2` | The oracle filter shall reject Tier B dialogues failing schema bounds, Z3 quorum invariants, or VictoriOS shell syntax. | `tools/bosun_dataset/oracle_filter.py` (`new`) | `unit`, `security` | `002` |
| `ADD` | `VICTORIOS-CI-002-04` | `VICTORIOS-CI-002` | `R2` | The training assembler shall mix untracked shards, run QLoRA exports within 2.6 GB, and enforce offline qualification gates. | `tools/bosun_dataset/assemble_and_train.py` (`new`) | `unit`, `Z3`, `security` | `002` |
| `ADD` | `VICTORIOS-CRYPTO-001` | — | `R3` | The symmetric cryptography suite shall provide constant-time authenticated encryption, cryptographic hashing, keyed pseudorandom functions, and memory-hard key derivation. | `include/victorios/crypto/{ChaChaPoly1305,Aes256Gcm,Blake3SipHash,KdfHmacArgon2}.hpp` | Parent trace | `003` |
| `ADD` | `VICTORIOS-CRYPTO-001-01` | `VICTORIOS-CRYPTO-001` | `R3` | The ChaChaPoly1305 header shall execute constant-time ChaCha20-Poly1305 and XChaCha20-Poly1305 authenticated encryption with automatic key zeroisation. | `include/victorios/crypto/ChaChaPoly1305.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-001-02` | `VICTORIOS-CRYPTO-001` | `R3` | The Aes256Gcm header shall execute authenticated AES-256-GCM encryption through isolated hardware instructions or constant-time bit-sliced fallbacks. | `include/victorios/crypto/Aes256Gcm.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-001-03` | `VICTORIOS-CRYPTO-001` | `R3` | The Blake3SipHash header shall compute deterministic BLAKE3 cryptographic digests and constant-time SipHash-2-4 keyed tags. | `include/victorios/crypto/Blake3SipHash.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-001-04` | `VICTORIOS-CRYPTO-001` | `R3` | The KdfHmacArgon2 header shall compute constant-time HMAC-SHA-256, HMAC-SHA-512, HKDF expansions, and bounded-memory Argon2id derivations. | `include/victorios/crypto/KdfHmacArgon2.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-002` | — | `R3` | The classical asymmetric suite shall provide constant-time Curve25519 operations and signature verification for external trust chains. | `include/victorios/crypto/{Curve25519,P256RsaVerify}.hpp` | Parent trace | `003` |
| `ADD` | `VICTORIOS-CRYPTO-002-01` | `VICTORIOS-CRYPTO-002` | `R3` | The Curve25519 header shall execute constant-time X25519 key agreement and deterministic Ed25519 signature generation and verification. | `include/victorios/crypto/Curve25519.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-002-02` | `VICTORIOS-CRYPTO-002` | `R3` | The P256RsaVerify header shall verify ECDSA P-256 and RSA-PSS signatures against canonical public keys without heap allocation. | `include/victorios/crypto/P256RsaVerify.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-003` | — | `R3` | The post-quantum cryptography suite shall implement lattice key encapsulation and digital signatures compliant with FIPS 203 and FIPS 204. | `include/victorios/crypto/{MlKem768,MlDsa65}.hpp` | Parent trace | `003` |
| `ADD` | `VICTORIOS-CRYPTO-003-01` | `VICTORIOS-CRYPTO-003` | `R3` | The MlKem768 header shall execute constant-time ML-KEM-768 encapsulation and X25519MLKEM768 hybrid shared-secret derivation. | `include/victorios/crypto/MlKem768.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-003-02` | `VICTORIOS-CRYPTO-003` | `R3` | The MlDsa65 header shall execute bounded, constant-time ML-DSA-65 signature generation and verification over canonical byte arrays. | `include/victorios/crypto/MlDsa65.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-004` | — | `R3` | The cryptographic assurance layer shall mix continuous hardware entropy sources and reject secret-dependent control flow statically. | `include/victorios/sys/Entropy.hpp`, `tools/check_constant_time_ast.py` | Parent trace | `003` |
| `ADD` | `VICTORIOS-CRYPTO-004-01` | `VICTORIOS-CRYPTO-004` | `R3` | The Entropy header shall reseed the ChaCha20 generator continuously from RDSEED, interrupt timing jitter, and boot entropy pools. | `include/victorios/sys/Entropy.hpp` (`modified`) | `unit`, `coverage`, `ESBMC` | `003` |
| `ADD` | `VICTORIOS-CRYPTO-004-02` | `VICTORIOS-CRYPTO-004` | `R3` | The constant-time AST checker shall reject secret-dependent branches, variable-time divisions, and secret-indexed lookups across cryptographic headers. | `tools/check_constant_time_ast.py` (`new`) | `unit`, `security` | `003` |
| `ADD` | `VICTORIOS-BOOT-003` | — | `R4` | The UEFI verified boot chain shall disable pre-boot bus mastering, verify dual hybrid signatures, and extend TPM 2.0 measurements. | `include/victorios/boot/VerifiedBootPolicy.hpp`, `boot/uefi/EfiVerifiedBoot.cpp` | Parent trace | `004` |
| `ADD` | `VICTORIOS-BOOT-003-01` | `VICTORIOS-BOOT-003` | `R4` | The VerifiedBootPolicy header shall validate dual Ed25519 and ML-DSA-65 boot manifests and compute deterministic PCR digest extensions. | `include/victorios/boot/VerifiedBootPolicy.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `004` |
| `ADD` | `VICTORIOS-BOOT-003-02` | `VICTORIOS-BOOT-003` | `R4` | The UEFI verified boot unit shall clear PCI bus-master bits, verify boot images before ExitBootServices, and record TPM 2.0 measurements. | `boot/uefi/EfiVerifiedBoot.cpp` (`new`) | `integration`, `system`, `security` | `004` |
| `ADD` | `VICTORIOS-ELF-003` | — | `R4` | The execution integrity subsystem shall enforce hybrid signature checks, BLAKE3 Merkle page verification, and non-executable writable mounts. | `include/victorios/elf/MerkleVerity.hpp`, `kernel/KernelSecureExec.cpp`, `libc/ldso/LdsoVerity.cpp` | Parent trace | `004` |
| `ADD` | `VICTORIOS-ELF-003-01` | `VICTORIOS-ELF-003` | `R4` | The MerkleVerity header shall verify dual signatures, BLAKE3 Merkle page proofs, and non-executable mount flags before code mapping. | `include/victorios/elf/MerkleVerity.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `004` |
| `ADD` | `VICTORIOS-ELF-003-02` | `VICTORIOS-ELF-003` | `R4` | The kernel secure-exec unit shall block unsigned executables, unverified PROT_EXEC mappings, and writable-mount execution under hardened postures. | `kernel/KernelSecureExec.cpp` (`new`) | `integration`, `security` | `004` |
| `ADD` | `VICTORIOS-ELF-003-03` | `VICTORIOS-ELF-003` | `R4` | The runtime linker verity unit shall verify shared-library Merkle digests and reject dlopen loads from writable mounts. | `libc/ldso/LdsoVerity.cpp` (`new`) | `unit`, `integration`, `security` | `004` |
| `ADD` | `VICTORIOS-BLK-002` | — | `R4` | The block storage subsystem shall encrypt persistent sectors with TPM-sealed XTS-AES-256 and authenticate blocks via BLAKE3 Merkle trees. | `include/victorios/fs/BlkCryptoVolume.hpp`, `userspace/blk/BlkMain.cpp` | Parent trace | `004` |
| `ADD` | `VICTORIOS-BLK-002-01` | `VICTORIOS-BLK-002` | `R4` | The BlkCryptoVolume header shall encrypt sectors with XTS-AES-256, verify BLAKE3 Merkle tags, and zeroise volume keys on teardown. | `include/victorios/fs/BlkCryptoVolume.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `004` |
| `ADD` | `VICTORIOS-BLK-002-02` | `VICTORIOS-BLK-002` | `R4` | The block server shall unseal volume keys from TPM 2.0 policies and wipe active key material on shutdown or panic. | `userspace/blk/BlkMain.cpp` (`modified`) | `integration`, `resilience`, `security` | `004` |
| `ADD` | `VICTORIOS-ARCH-002` | — | `R5` | The x86_64 mitigation layer shall enforce control-flow integrity, microarchitectural buffer clearing, L1TF masking, protection keys, and core-domain isolation. | `include/victorios/arch/CetPkuMitigations.hpp`, `kernel/arch/x86_64/{Syscall,Interrupts}.S`, `include/victorios/mm/PageTable.hpp`, `include/victorios/sched/CoreDomainSched.hpp` | Parent trace | `005` |
| `ADD` | `VICTORIOS-ARCH-002-01` | `VICTORIOS-ARCH-002` | `R5` | The CetPkuMitigations header shall configure shadow-stack permissions, indirect-branch tracking, speculation barriers, and protection-key register masks. | `include/victorios/arch/CetPkuMitigations.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` | `005` |
| `ADD` | `VICTORIOS-ARCH-002-02` | `VICTORIOS-ARCH-002` | `R5` | The syscall entry assembly shall clear microarchitectural CPU buffers via VERW before every transition from Ring 0 to Ring 3. | `kernel/arch/x86_64/Syscall.S` (`modified`) | `smoke`, `system`, `performance` | `005` |
| `ADD` | `VICTORIOS-ARCH-002-03` | `VICTORIOS-ARCH-002` | `R5` | The PageTable header shall mask non-present PTE physical bits against L1TF and encode shadow-stack and protection-key attributes. | `include/victorios/mm/PageTable.hpp` (`modified`) | `unit`, `coverage`, `Z3`, `ESBMC` | `005` |
| `ADD` | `VICTORIOS-ARCH-002-04` | `VICTORIOS-ARCH-002` | `R5` | The CoreDomainSched header shall prevent simultaneous multithreading sibling cores from co-scheduling untrusted network parsers with secret-holding threads. | `include/victorios/sched/CoreDomainSched.hpp` (`new`) | `unit`, `coverage`, `TLA+`, `ESBMC` | `005` |
| `ADD` | `VICTORIOS-ARCH-002-05` | `VICTORIOS-ARCH-002` | `R5` | The interrupt return assembly shall clear microarchitectural CPU buffers via VERW before every interrupt return to Ring 3. | `kernel/arch/x86_64/Interrupts.S` (`modified`) | `smoke`, `system` | `005` |
| `ADD` | `VICTORIOS-MM-004` | — | `R5` | The memory allocation and layout subsystem shall isolate heap metadata, quarantine freed slots, and randomise kernel section addresses per boot. | `include/victorios/mm/KernelHeap.hpp`, `include/victorios/libc/AllocatorHardening.hpp`, `include/victorios/boot/KaslrLayout.hpp` | Parent trace | `005` |
| `ADD` | `VICTORIOS-MM-004-01` | `VICTORIOS-MM-004` | `R5` | The KernelHeap header shall enforce out-of-band metadata, randomised slot allocation, delayed quarantine rings, SipHash-masked pointers, and guard pages. | `include/victorios/mm/KernelHeap.hpp` (`modified`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `005` |
| `ADD` | `VICTORIOS-MM-004-02` | `VICTORIOS-MM-004` | `R5` | The AllocatorHardening header shall isolate userspace freelist metadata, mask pointers with SipHash-2-4, and quarantine freed allocations across guard pages. | `include/victorios/libc/AllocatorHardening.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `005` |
| `ADD` | `VICTORIOS-MM-004-03` | `VICTORIOS-MM-004` | `R5` | The KaslrLayout header shall derive collision-free, page-aligned per-boot kernel section offsets from hardware boot entropy. | `include/victorios/boot/KaslrLayout.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` | `005` |
| `ADD` | `VICTORIOS-MAC-001` | — | `R6` | The kernel mandatory confinement layer shall enforce irrevocable per-thread syscall bitmasks and monotonic capability-rights ceilings. | `include/victorios/sys/PledgePolicy.hpp`, `kernel/KernelPledge.cpp` | Parent trace | `006` |
| `ADD` | `VICTORIOS-MAC-001-01` | `VICTORIOS-MAC-001` | `R6` | The PledgePolicy header shall compute monotonic syscall promise intersections and attenuate capability rights across process transitions. | `include/victorios/sys/PledgePolicy.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` | `006` |
| `ADD` | `VICTORIOS-MAC-001-02` | `VICTORIOS-MAC-001` | `R6` | The kernel pledge unit shall enforce irrevocable per-thread syscall bitmasks and capability ceilings across fork, execve, and IPC. | `kernel/KernelPledge.cpp` (`new`) | `integration`, `security` | `006` |
| `ADD` | `VICTORIOS-MAC-002` | — | `R6` | The filesystem and network servers shall confine processes to explicit path subtrees and attenuated socket endpoints. | `include/victorios/fs/UnveilTable.hpp`, `userspace/vfs/VfsUnveilOps.cpp`, `include/victorios/net/SocketCapPolicy.hpp` | Parent trace | `006` |
| `ADD` | `VICTORIOS-MAC-002-01` | `VICTORIOS-MAC-002` | `R6` | The UnveilTable header shall canonicalise path prefixes, enforce subtree permission bits, and block ambient root traversal once locked. | `include/victorios/fs/UnveilTable.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `006` |
| `ADD` | `VICTORIOS-MAC-002-02` | `VICTORIOS-MAC-002` | `R6` | The VFS unveil unit shall validate caller subtree capabilities before resolving paths or following symbolic links. | `userspace/vfs/VfsUnveilOps.cpp` (`new`) | `integration`, `security` | `006` |
| `ADD` | `VICTORIOS-MAC-002-03` | `VICTORIOS-MAC-002` | `R6` | The SocketCapPolicy header shall restrict process sockets to declared protocols, bind addresses, port ranges, and traffic directions. | `include/victorios/net/SocketCapPolicy.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` | `006` |
| `ADD` | `VICTORIOS-MAC-003` | — | `R6` | The process spawn pipeline shall apply capability, pledge, unveil, and socket ceilings from signed manifests before main executes. | `include/victorios/sys/ManifestConfine.hpp`, `userspace/init/InitMain.cpp`, `userspace/posix/PosixSandboxSpawnOps.cpp` | Parent trace | `006` |
| `ADD` | `VICTORIOS-MAC-003-01` | `VICTORIOS-MAC-003` | `R6` | The ManifestConfine header shall translate parsed application manifests into monotonic CNode, pledge, unveil, and socket ceilings. | `include/victorios/sys/ManifestConfine.hpp` (`new`) | `unit`, `coverage`, `Z3`, `ESBMC` | `006` |
| `ADD` | `VICTORIOS-MAC-003-02` | `VICTORIOS-MAC-003` | `R6` | The init server shall apply signed manifest capability and pledge ceilings before starting supervised Ring-3 system servers. | `userspace/init/InitMain.cpp` (`modified`) | `smoke`, `integration`, `security` | `006` |
| `ADD` | `VICTORIOS-MAC-003-03` | `VICTORIOS-MAC-003` | `R6` | The POSIX sandbox spawn unit shall lock pledge, unveil, and socket ceilings before entering user main. | `userspace/posix/PosixSandboxSpawnOps.cpp` (`new`) | `integration`, `security` | `006` |
| `ADD` | `VICTORIOS-FW-001` | — | `R7` | The disaggregated NIC architecture shall isolate raw e1000 DMA rings inside nicdrv.elf across a bounded shared-memory ring. | `include/victorios/net/NicShmRing.hpp`, `userspace/nicdrv/NicDrvMain.cpp` | Parent trace | `007` |
| `ADD` | `VICTORIOS-FW-001-01` | `VICTORIOS-FW-001` | `R7` | The NicShmRing header shall validate bounded descriptor indices and frame lengths across shared memory without unbounded loops. | `include/victorios/net/NicShmRing.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `007` |
| `ADD` | `VICTORIOS-FW-001-02` | `VICTORIOS-FW-001` | `R7` | The NIC driver server shall isolate e1000 MMIO and VT-d DMA rings from unprivileged network protocol parsers. | `userspace/nicdrv/NicDrvMain.cpp` (`new`) | `smoke`, `integration`, `security` | `007` |
| `ADD` | `VICTORIOS-FW-002` | — | `R7` | The network packet filter shall enforce default-deny stateful flow tracking, source-address validation, rate limiting, and manifest pinholes. | `include/victorios/net/NetFilter.hpp`, `userspace/net/NetSocketCapOps.cpp` | Parent trace | `007` |
| `ADD` | `VICTORIOS-FW-002-01` | `VICTORIOS-FW-002` | `R7` | The NetFilter header shall enforce default-deny stateful flows, drop bogon or spoofed packets, and police per-source token buckets. | `include/victorios/net/NetFilter.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `007` |
| `ADD` | `VICTORIOS-FW-002-02` | `VICTORIOS-FW-002` | `R7` | The network socket capability unit shall bind manifest pinholes into NetFilter and reject unauthorised listener or outbound flows. | `userspace/net/NetSocketCapOps.cpp` (`new`) | `integration`, `security` | `007` |
| `ADD` | `VICTORIOS-NET-002` | — | `R7` | The hostile-WAN transport stack shall resist SYN floods, blind reset injection, overlapping IPv4 fragments, and ephemeral port prediction. | `include/victorios/net/{NetSynCookie,NetTcpEngine,NetIpUdp}.hpp` | Parent trace | `007` |
| `ADD` | `VICTORIOS-NET-002-01` | `VICTORIOS-NET-002` | `R7` | The NetSynCookie header shall issue stateless SipHash-2-4 SYN cookies under flood pressure and randomise ephemeral ports per RFC 6056. | `include/victorios/net/NetSynCookie.hpp` (`new`) | `unit`, `coverage`, `TLA+`, `ESBMC` | `007` |
| `ADD` | `VICTORIOS-NET-002-02` | `VICTORIOS-NET-002` | `R7` | The NetTcpEngine header shall enforce RFC 5961 challenge acknowledgements, bounded SACK pools, and stateless SYN-cookie handshakes. | `include/victorios/net/NetTcpEngine.hpp` (`modified`) | `unit`, `coverage`, `fuzz`, `TLA+` | `007` |
| `ADD` | `VICTORIOS-NET-002-03` | `VICTORIOS-NET-002` | `R7` | The NetIpUdp header shall drop overlapping IPv4 fragments, enforce path MTU discovery bounds, and cap reassembly memory pools. | `include/victorios/net/NetIpUdp.hpp` (`modified`) | `unit`, `coverage`, `fuzz` | `007` |
| `ADD` | `VICTORIOS-TLS-001` | — | `R8` | The TLS 1.3 subsystem shall enforce hybrid post-quantum key exchange, strict DER certificate validation, and isolated private-key brokering. | `include/victorios/tls/{Tls13Engine,X509DerVerifier}.hpp`, `userspace/tlsd/TlsKeyBrokerMain.cpp` | Parent trace | `008` |
| `ADD` | `VICTORIOS-TLS-001-01` | `VICTORIOS-TLS-001` | `R8` | The Tls13Engine header shall execute RFC 8446 TLS 1.3 handshakes with X25519MLKEM768 key exchange and zero legacy version downgrades. | `include/victorios/tls/Tls13Engine.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `TLA+`, `ESBMC` | `008` |
| `ADD` | `VICTORIOS-TLS-001-02` | `VICTORIOS-TLS-001` | `R8` | The X509DerVerifier header shall parse canonical X.509 v3 DER certificates, reject general BER encodings, and verify OCSP and SCT proofs. | `include/victorios/tls/X509DerVerifier.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `008` |
| `ADD` | `VICTORIOS-TLS-001-03` | `VICTORIOS-TLS-001` | `R8` | The TLS key broker server shall isolate PKU-protected private keys and sign handshake transcripts over capability IPC. | `userspace/tlsd/TlsKeyBrokerMain.cpp` (`new`) | `integration`, `security` | `008` |
| `ADD` | `VICTORIOS-TLS-002` | — | `R8` | The Secure Shell daemon shall separate pre-authentication parsing into an unprivileged child using Ed25519 and ChaCha20-Poly1305. | `include/victorios/tls/SshTransportAuth.hpp`, `userspace/sshd/SshdMain.cpp` | Parent trace | `008` |
| `ADD` | `VICTORIOS-TLS-002-01` | `VICTORIOS-TLS-002` | `R8` | The SshTransportAuth header shall execute Curve25519 key exchange, Ed25519 host authentication, and ChaCha20-Poly1305 packet encryption within bounded buffers. | `include/victorios/tls/SshTransportAuth.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `008` |
| `ADD` | `VICTORIOS-TLS-002-02` | `VICTORIOS-TLS-002` | `R8` | The SSH daemon shall confine pre-authentication network parsing inside an unprivileged pledged child process before session elevation. | `userspace/sshd/SshdMain.cpp` (`new`) | `integration`, `security` | `008` |
| `ADD` | `VICTORIOS-TLS-003` | — | `R8` | The naming and clock clients shall authenticate DNS records with DNSSEC over encrypted transport and timestamps with NTS. | `include/victorios/net/{DnssecResolver,NtsClient}.hpp` | Parent trace | `008` |
| `ADD` | `VICTORIOS-TLS-003-01` | `VICTORIOS-TLS-003` | `R8` | The DnssecResolver header shall verify DNSSEC signature chains over encrypted DoT or DoH transport and reject bogus answers. | `include/victorios/net/DnssecResolver.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `008` |
| `ADD` | `VICTORIOS-TLS-003-02` | `VICTORIOS-TLS-003` | `R8` | The NtsClient header shall authenticate NTP clock offsets via RFC 8915 TLS 1.3 key establishment and AEAD cookies. | `include/victorios/net/NtsClient.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` | `008` |
| `ADD` | `VICTORIOS-WG-001` | — | `R8` | The WireGuard subsystem shall establish post-quantum-enhanced Noise_IKpsk2 Layer-3 tunnels and stealth-drop unauthenticated UDP probes. | `include/victorios/net/WireGuardNoise.hpp`, `userspace/wg/WgMain.cpp` | Parent trace | `008` |
| `ADD` | `VICTORIOS-WG-001-01` | `VICTORIOS-WG-001` | `R8` | The WireGuardNoise header shall execute Noise_IKpsk2 handshakes with ML-KEM-768 pre-shared keys, replay windows, and stealth MAC1 drops. | `include/victorios/net/WireGuardNoise.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `TLA+`, `ESBMC` | `008` |
| `ADD` | `VICTORIOS-WG-001-02` | `VICTORIOS-WG-001` | `R8` | The WireGuard daemon shall route authenticated Layer-3 tunnel packets while dropping unauthenticated UDP packets silently. | `userspace/wg/WgMain.cpp` (`new`) | `integration`, `security` | `008` |
| `ADD` | `VICTORIOS-INTRUSION-001` | — | `R9` | The intrusion-tolerant supervisor shall contain faulted pre-authentication workers within 500 ms and gate live security policy mutations through majority voting. | `include/victorios/sys/{SimplexWorkerSupervisor,VotedSecurityGate}.hpp` | Parent trace | `009` |
| `ADD` | `VICTORIOS-INTRUSION-001-01` | `VICTORIOS-INTRUSION-001` | `R9` | The SimplexWorkerSupervisor header shall stop trapped workers within 500 ms, zeroise ephemeral keys, quarantine suspect frames, and respawn verified pages. | `include/victorios/sys/SimplexWorkerSupervisor.hpp` (`new`) | `unit`, `coverage`, `resilience`, `TLA+`, `ESBMC` | `009` |
| `ADD` | `VICTORIOS-INTRUSION-001-02` | `VICTORIOS-INTRUSION-001` | `R9` | The VotedSecurityGate header shall commit live firewall, posture, and trust-store mutations only after K-of-V majority agreement. | `include/victorios/sys/VotedSecurityGate.hpp` (`new`) | `unit`, `coverage`, `security`, `Z3`, `ESBMC` | `009` |
| `ADD` | `VICTORIOS-INTRUSION-002` | — | `R9` | The forward-secure audit subsystem shall ratchet BLAKE3-HMAC epoch keys and expose structured security denial events through /proc/security. | `include/victorios/sys/ForwardSecureAudit.hpp`, `kernel/KernelSecurityAudit.cpp` | Parent trace | `009` |
| `ADD` | `VICTORIOS-INTRUSION-002-01` | `VICTORIOS-INTRUSION-002` | `R9` | The ForwardSecureAudit header shall advance one-way BLAKE3-HMAC epoch chains and format single-line denial records without retroactive forgery. | `include/victorios/sys/ForwardSecureAudit.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` | `009` |
| `ADD` | `VICTORIOS-INTRUSION-002-02` | `VICTORIOS-INTRUSION-002` | `R9` | The kernel security audit unit shall expose /proc/security records and forward sealed log batches to authenticated remote drains. | `kernel/KernelSecurityAudit.cpp` (`new`) | `integration`, `resilience`, `security` | `009` |
| `ADD` | `VICTORIOS-HERALD-001` | — | `R10` | The local Herald inference service shall execute multi-threaded CPU Qwen 3.5 inference inside a loopback-only read-only capability sandbox. | `libc/src/HostedCxxShim.cpp`, `userspace/programs/herald/include/herald_app/CpuHeraldEngine.hpp`, `userspace/programs/herald/src/HeraldMain.cpp` | Parent trace | `010` |
| `ADD` | `VICTORIOS-HERALD-001-01` | `VICTORIOS-HERALD-001` | `R10` | The hosted C++23 runtime shim shall adapt pthread, mmap, dl_iterate_phdr, and thread-local destructors over in-tree libc.so. | `libc/src/HostedCxxShim.cpp` (`new`) | `unit`, `integration` | `010` |
| `ADD` | `VICTORIOS-HERALD-001-02` | `VICTORIOS-HERALD-001` | `R10` | The CpuHeraldEngine header shall run CPUID-gated AVX2 or portable x86_64 inference with thirteen-keyword Draft-07 grammar locking. | `userspace/programs/herald/include/herald_app/CpuHeraldEngine.hpp` (`new`) | `unit`, `coverage`, `performance` | `010` |
| `ADD` | `VICTORIOS-HERALD-001-03` | `VICTORIOS-HERALD-001` | `R10` | The Herald server entry unit shall bind 127.0.0.1 loopback exclusively with read-only model unveil and zero execve capabilities. | `userspace/programs/herald/src/HeraldMain.cpp` (`new`) | `security`, `Z3`, `system` | `010` |
| `ADD` | `VICTORIOS-BOSUN-001` | — | `R10` | The bosun diagnostics advisor shall explain hardware posture offline, stream loopback SSE answers, and update the console diagnostics overlay. | `userspace/programs/bosun/include/bosun/BosunBriefing.hpp`, `userspace/programs/bosun/src/BosunAskClient.cpp`, `userspace/drv/DriverBosunOverlay.cpp` | Parent trace | `010` |
| `ADD` | `VICTORIOS-BOSUN-001-01` | `VICTORIOS-BOSUN-001` | `R10` | The BosunBriefing header shall report CPUID features, ECC state, VT-d status, RAM floors in MB, and /proc/security explanations. | `userspace/programs/bosun/include/bosun/BosunBriefing.hpp` (`new`) | `unit`, `usability`, `accessibility`, `ESBMC` | `010` |
| `ADD` | `VICTORIOS-BOSUN-001-02` | `VICTORIOS-BOSUN-001` | `R10` | The bosun ask client shall attach os_spec.json and read-only /proc slices and stream SSE answers from loopback herald.elf. | `userspace/programs/bosun/src/BosunAskClient.cpp` (`new`) | `unit`, `integration`, `usability` | `010` |
| `ADD` | `VICTORIOS-BOSUN-001-03` | `VICTORIOS-BOSUN-001` | `R10` | The driver Bosun overlay unit shall render live posture, EDAC, redundancy, and security denial summaries on the diagnostics console. | `userspace/drv/DriverBosunOverlay.cpp` (`new`) | `smoke`, `usability`, `accessibility` | `010` |
| `ADD` | `VICTORIOS-BOSUN-002` | — | `R10` | The bosun configuration pipeline shall verify grammar-locked proposals before human confirmation and package airgapped USB installer images. | `userspace/programs/bosun/include/bosun/BosunConfigureGate.hpp`, `userspace/programs/bosun/src/BosunMain.cpp`, `tools/make_offline_installer.py` | Parent trace | `010` |
| `ADD` | `VICTORIOS-BOSUN-002-01` | `VICTORIOS-BOSUN-002` | `R10` | The BosunConfigureGate header shall verify constrained proposals against invariant checks, print /etc diffs, and require console confirmation. | `userspace/programs/bosun/include/bosun/BosunConfigureGate.hpp` (`new`) | `unit`, `security`, `TLA+`, `ESBMC` | `010` |
| `ADD` | `VICTORIOS-BOSUN-002-02` | `VICTORIOS-BOSUN-002` | `R10` | The bosun main unit shall dispatch status, explain, ask, and configure commands under manifest confinement. | `userspace/programs/bosun/src/BosunMain.cpp` (`new`) | `integration`, `system` | `010` |
| `ADD` | `VICTORIOS-BOSUN-002-03` | `VICTORIOS-BOSUN-002` | `R10` | The offline installer builder shall assemble a signed FAT32 ESP and Merkle-verified ext2 USB image with commit-matched GGUF weights. | `tools/make_offline_installer.py` (`new`) | `unit`, `system` | `010` |

## Model-First and Vanguard Verification Handoff

Update `models/sysml/` and local `userspace/programs/{herald,bosun}/models/sysml/` before editing implementation files. Run the full verification commands after each phase:

```bash
ctest --test-dir build --output-on-failure -j 8
python3 tools/vanguard/vanguard.py dag .
python3 tools/vanguard/vanguard.py ste100 . build
python3 tools/vanguard/vanguard.py code-standards . build
python3 tools/vanguard/vanguard.py test-matrix . build
python3 tools/vanguard/vanguard.py sysml-verify . build
python3 tools/vanguard/vanguard.py commit-report . --init --staged --slug jervis-security-and-bosun-ai
```
