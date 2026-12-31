# Phase 003: Formally Verified Constant-Time & Post-Quantum Cryptography

[Back to Plan Index](../PLAN.md) | Previous: [Phase 002](./phase-002.MD) | Next: [Phase 004](./phase-004.MD)

## Metadata

| Field | Value |
| :--- | :--- |
| Phase | `003` |
| Title | Formally Verified Constant-Time & Post-Quantum Cryptography |
| Covered Regions | `R3` |
| Prerequisite Phases | `001` |
| Assigned Requirement Deltas | `VICTORIOS-CRYPTO-001` (`-01..-04`), `VICTORIOS-CRYPTO-002` (`-01..-02`), `VICTORIOS-CRYPTO-003` (`-01..-02`), `VICTORIOS-CRYPTO-004` (`-01..-02`) |
| Status | `PLANNED` |

## Objective

Build a zero-STL, constant-time classical and post-quantum cryptography suite under `include/victorios/crypto/` (`cryptoDeps = "arch, types"`). Isolate `AES-NI`/`PCLMULQDQ` hardware instructions behind `include/victorios/arch/AesNiHw.hpp` with bit-sliced software fallbacks. Upgrade continuous entropy reseeding in `Entropy.hpp`, and enforce static constant-time rules via `libclang`.

## Entry Criteria

- Phase `001` posture configuration verified.
- `ModuleDagSpec` updated with `cryptoDeps = "arch, types"` before adding headers.
- Existing `tests/host/EntropyTest.cpp` (or `POSIX-2024-SEC-001-02` checks) green.

## Regions and Requirement Deltas

### Added Requirements (`ADD`)

| Requirement ID | Parent | Region | Verbatim `shall` Statement | Target File | Verification |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `VICTORIOS-CRYPTO-001` | — | `R3` | The symmetric cryptography suite shall provide constant-time authenticated encryption, cryptographic hashing, keyed pseudorandom functions, and memory-hard key derivation. | `include/victorios/crypto/ChaChaPoly1305.hpp`, `include/victorios/crypto/Aes256Gcm.hpp`, `include/victorios/crypto/Blake3SipHash.hpp`, `include/victorios/crypto/KdfHmacArgon2.hpp` | Parent trace |
| `VICTORIOS-CRYPTO-001-01` | `VICTORIOS-CRYPTO-001` | `R3` | The ChaChaPoly1305 header shall execute constant-time ChaCha20-Poly1305 and XChaCha20-Poly1305 authenticated encryption with automatic key zeroisation. | `include/victorios/crypto/ChaChaPoly1305.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-CRYPTO-001-02` | `VICTORIOS-CRYPTO-001` | `R3` | The Aes256Gcm header shall execute authenticated AES-256-GCM encryption through isolated hardware instructions or constant-time bit-sliced fallbacks. | `include/victorios/crypto/Aes256Gcm.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-CRYPTO-001-03` | `VICTORIOS-CRYPTO-001` | `R3` | The Blake3SipHash header shall compute deterministic BLAKE3 cryptographic digests and constant-time SipHash-2-4 keyed tags. | `include/victorios/crypto/Blake3SipHash.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-CRYPTO-001-04` | `VICTORIOS-CRYPTO-001` | `R3` | The KdfHmacArgon2 header shall compute constant-time HMAC-SHA-256, HMAC-SHA-512, HKDF expansions, and bounded-memory Argon2id derivations. | `include/victorios/crypto/KdfHmacArgon2.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-CRYPTO-002` | — | `R3` | The classical asymmetric suite shall provide constant-time Curve25519 operations and signature verification for external trust chains. | `include/victorios/crypto/Curve25519.hpp`, `include/victorios/crypto/P256RsaVerify.hpp` | Parent trace |
| `VICTORIOS-CRYPTO-002-01` | `VICTORIOS-CRYPTO-002` | `R3` | The Curve25519 header shall execute constant-time X25519 key agreement and deterministic Ed25519 signature generation and verification. | `include/victorios/crypto/Curve25519.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-CRYPTO-002-02` | `VICTORIOS-CRYPTO-002` | `R3` | The P256RsaVerify header shall verify ECDSA P-256 and RSA-PSS signatures against canonical public keys without heap allocation. | `include/victorios/crypto/P256RsaVerify.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `ESBMC` |
| `VICTORIOS-CRYPTO-003` | — | `R3` | The post-quantum cryptography suite shall implement lattice key encapsulation and digital signatures compliant with FIPS 203 and FIPS 204. | `include/victorios/crypto/MlKem768.hpp`, `include/victorios/crypto/MlDsa65.hpp` | Parent trace |
| `VICTORIOS-CRYPTO-003-01` | `VICTORIOS-CRYPTO-003` | `R3` | The MlKem768 header shall execute constant-time ML-KEM-768 encapsulation and X25519MLKEM768 hybrid shared-secret derivation. | `include/victorios/crypto/MlKem768.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-CRYPTO-003-02` | `VICTORIOS-CRYPTO-003` | `R3` | The MlDsa65 header shall execute bounded, constant-time ML-DSA-65 signature generation and verification over canonical byte arrays. | `include/victorios/crypto/MlDsa65.hpp` (`new`) | `unit`, `coverage`, `fuzz`, `Z3`, `ESBMC` |
| `VICTORIOS-CRYPTO-004` | — | `R3` | The cryptographic assurance layer shall mix continuous hardware entropy sources and reject secret-dependent control flow statically. | `include/victorios/sys/Entropy.hpp`, `tools/check_constant_time_ast.py` | Parent trace |
| `VICTORIOS-CRYPTO-004-01` | `VICTORIOS-CRYPTO-004` | `R3` | The Entropy header shall reseed the ChaCha20 generator continuously from RDSEED, interrupt timing jitter, and boot entropy pools. | `include/victorios/sys/Entropy.hpp` (`modified`) | `unit`, `coverage`, `ESBMC` |
| `VICTORIOS-CRYPTO-004-02` | `VICTORIOS-CRYPTO-004` | `R3` | The constant-time AST checker shall reject secret-dependent branches, variable-time divisions, and secret-indexed lookups across cryptographic headers. | `tools/check_constant_time_ast.py` (`new`) | `unit`, `security` |

### Modified Requirements (`MODIFY`)

None. Existing `POSIX-2024-SEC-001-02` remains satisfied.

### Deprecated Requirements (`DEPRECATE`)

None.

## Model-First `SysML` v2 and `TCB` Deltas

- `models/sysml/requirements/crypto_reqs.sysml`: Add `VICTORIOS-CRYPTO-001..004` and all `10` leaves with direct `doc /* ... */` text and `@NormativeRef` citing `RFC 8439`, `RFC 5869`, `RFC 9106`, `NIST FIPS 203`, and `NIST FIPS 204`.
- `models/sysml/verification/crypto_verify.sysml`: Bind every leaf to its single file, `Z3`/`ESBMC` proofs, and `NIST`/Wycheproof test suites.
- `models/sysml/architecture/system.sysml`: Add `cryptoDeps : String = "arch, types"` to `ModuleDagSpec` and add `CryptoSubsystem` part wired to `Microkernel`. Verify topological order stays acyclic.
- `verification/tcb_assumptions.md`: Add `include/victorios/arch/AesNiHw.hpp` hardware `AES-NI`/`PCLMULQDQ` assumption under `VICTORIOS-TCB-004`.

## Implementation Work Packages

Zero host STL headers inside `include/victorios/crypto/`. Zeroise every stack secret buffer before return (`Zeroize.hpp`). Keep each file `<= 800` lines and each function `<= 50` lines.

| Work Package | Action / Requirement ID | Target File (`new`/`modified`) | Planned Symbols (`<= 10` total) | `@satisfies` Updates |
| :--- | :--- | :--- | :--- | :--- |
| `WP-003-01` | `ADD VICTORIOS-CRYPTO-001-01` | `include/victorios/crypto/ChaChaPoly1305.hpp` (`new`) | `ChaCha20Block`, `Poly1305State`, `aeadSeal`, `aeadOpen`, `xAeadSeal`, `xAeadOpen`, `ctEqual` | Add `@satisfies VICTORIOS-CRYPTO-001-01`. |
| `WP-003-02` | `ADD VICTORIOS-CRYPTO-001-02` | `include/victorios/crypto/Aes256Gcm.hpp` (`new`) | `Aes256Key`, `aesEncryptBlockBitsliced`, `gcmGhash`, `aesGcmSeal`, `aesGcmOpen`, `hasHardwareAesNi` | Calls isolated `include/victorios/arch/AesNiHw.hpp` when `CPUID` reports `AES-NI`/`PCLMULQDQ`. |
| `WP-003-03` | `ADD VICTORIOS-CRYPTO-001-03` | `include/victorios/crypto/Blake3SipHash.hpp` (`new`) | `Blake3Hasher`, `blake3Hash`, `blake3KeyedHash`, `sipHash24`, `sipHash24Keyed` | Add `@satisfies VICTORIOS-CRYPTO-001-03`. |
| `WP-003-04` | `ADD VICTORIOS-CRYPTO-001-04` | `include/victorios/crypto/KdfHmacArgon2.hpp` (`new`) | `hmacSha256`, `hmacSha512`, `hkdfExtract`, `hkdfExpand`, `argon2idDerive` | Enforce static bounded memory ceiling in `argon2idDerive`. |
| `WP-003-05` | `ADD VICTORIOS-CRYPTO-002-01` | `include/victorios/crypto/Curve25519.hpp` (`new`) | `Fe25519`, `x25519Shared`, `ed25519Keypair`, `ed25519Sign`, `ed25519Verify` | Constant-time Montgomery ladder with canonical `s` check. |
| `WP-003-06` | `ADD VICTORIOS-CRYPTO-002-02` | `include/victorios/crypto/P256RsaVerify.hpp` (`new`) | `ecdsaP256Verify`, `rsaPssSha256Verify`, `parseCanonicalP256Key`, `parseCanonicalRsaKey` | Verify-only, zero heap allocation. |
| `WP-003-07` | `ADD VICTORIOS-CRYPTO-003-01` | `include/victorios/crypto/MlKem768.hpp` (`new`) | `MlKem768PublicKey`, `MlKem768SecretKey`, `mlKem768KeyGen`, `mlKem768Encaps`, `mlKem768Decaps`, `x25519MlKem768Combine` | `NIST FIPS 203` (`q = 3329` NTT) plus hybrid combiner. |
| `WP-003-08` | `ADD VICTORIOS-CRYPTO-003-02` | `include/victorios/crypto/MlDsa65.hpp` (`new`) | `MlDsa65PublicKey`, `MlDsa65SecretKey`, `mlDsa65KeyGen`, `mlDsa65Sign`, `mlDsa65Verify` | `NIST FIPS 204` (`q = 8380417` NTT) over canonical byte arrays. |
| `WP-003-09` | `ADD VICTORIOS-CRYPTO-004-01` | `include/victorios/sys/Entropy.hpp` (`modified`) | `reseedFromRdseed`, `mixIrqJitter`, `reseedMultiPool` + existing symbols | Retain `POSIX-2024-SEC-001-02`; keep file `<= 800` lines (currently `284`). |
| `WP-003-10` | `ADD VICTORIOS-CRYPTO-004-02` | `tools/check_constant_time_ast.py` (`new`) | `scan_crypto_header`, `check_secret_branch`, `check_secret_division`, `check_secret_index`, `main` | Integrate into `code_standards_check` via `CMakeLists.txt` (`APPEND`). |

## Verification, Formal Proof, and Regression Plan

| Discipline / Gate | Target / Command | Bound Requirements | Pass Criterion |
| :--- | :--- | :--- | :--- |
| `unit` | `tests/host/CryptoSymmetricTest.cpp`, `CryptoAsymmetricTest.cpp`, `CryptoPqTest.cpp`, `EntropyTest.cpp`, `tests/ci/test_constant_time_ast.py` | `VICTORIOS-CRYPTO-001..004` | Official `RFC`, `NIST` CAVP/ACVP, and Project Wycheproof vectors pass (`0` failures). |
| `coverage` | `host_coverage_check` | `include/victorios/crypto/*.hpp`, `Entropy.hpp` | Meets `>= 90%` line, `>= 95%` function, `>= 70%` branch floors (per-file `>= 80% / 60%`). |
| `fuzz` | `tests/fuzz/FuzzCrypto.cpp` (added to `vanguard.toml` `fuzz_targets`) | `VICTORIOS-CRYPTO-001..003` | `5000+` runs under `ASan`/`UBSan`/unsigned overflow, zero crashes. |
| `security` | `tools/check_constant_time_ast.py` negative AST fixtures | `VICTORIOS-CRYPTO-004-02` | Rejects synthetic secret-dependent branch, division, and lookup fixtures. |
| Formal Proof (`Z3` / `ESBMC`) | `verification/smt/{poly1305_limb,gcm_ghash,fe25519_limb,ntt_kem,ntt_dsa}_proof.py`, `verification/bmc/crypto_*_bmc.cpp`, `entropy_reseed_bmc.cpp` | `VICTORIOS-CRYPTO-001..004` | Soundness `unsat`, valid `sat`, mutant `sat`; `ESBMC` vacuity probes fail (`0` waivers). |
| `ste100` / `code-standards` / `dag` | `python3 tools/vanguard/vanguard.py {ste100,code-standards,dag} . build` | All phase files | Exit code `0`, `16`-module acyclic `ModuleDagSpec` verified. |
| `sysml-verify` | `python3 tools/vanguard/vanguard.py sysml-verify . build` | All repository leaves | Zero orphan code and green self-verification report. |
| Commit Report | `docs/reports/commits/YYYY-MM-DD-verified-pq-crypto.md` | Phase commit | Executive Summary, Mermaid and SVG visuals, LaTeX maths. |

- **11-Discipline Waivers:** `smoke`, `integration`, `system`, `performance`, `resilience`, `usability`, and `accessibility` receive phase waivers. Phase `003` delivers freestanding primitives before Phases `004` and `008` wire them into runtime flows.

## Risks, Mitigations, and Rollback Strategy

| Risk | Impact | Mitigation |
| :--- | :--- | :--- |
| Compiler transforms branchless constant-time selects into branches under `-O2` | High | Use compiler barrier masks inside `Secret<T>` helpers and run `check_constant_time_ast.py` plus disassembly spot checks. |
| Lattice NTT polynomial buffers blow kernel stack frames | High | Cap kernel stack usage with explicit static scratch arenas and `ESBMC` frame checks. |
| Unsigned arithmetic traps under `-fsanitize=unsigned-integer-overflow` | Medium | Annotate modular wraparound arithmetic explicitly without disabling global sanitiser flags. |

- **Rollback Strategy:** Revert Phase `003` commits and remove `cryptoDeps` from `ModuleDagSpec`; no prior subsystem links against `crypto/` yet.

## Exit Criteria Checklist

- [ ] `models/sysml/requirements/crypto_reqs.sysml`, `crypto_verify.sysml`, `system.sysml`, and `verification/tcb_assumptions.md` updated first.
- [ ] `python3 tools/vanguard/vanguard.py dag .` confirms acyclic `16`-module graph.
- [ ] All `NIST` CAVP/ACVP and Wycheproof `GTest` suites pass with zero failures and meet `gcov` floors.
- [ ] `tools/check_constant_time_ast.py` passes on all `include/victorios/crypto/` headers and rejects synthetic leaks.
- [ ] All `Z3` and `ESBMC` proofs pass with `0` new `bmc_mutator_waivers`.
- [ ] `ctest --test-dir build --output-on-failure -j 8` and all Vanguard gates pass with exit code `0`.
- [ ] Commit engineering report saved under `docs/reports/commits/`.
