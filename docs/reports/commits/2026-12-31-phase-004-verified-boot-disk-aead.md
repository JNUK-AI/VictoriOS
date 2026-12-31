# Phase 004: Verified Boot, Mandatory Code Signing, and Disk AEAD

## Executive Summary

Phase 004 establishes an unbroken trust chain from `UEFI` entry through executed Ring-3 pages and encrypted `AHCI` storage sectors. The bootloader clears `PCI` bus-master enable bits, hashes boot artefacts with `BLAKE3`, and probes `TPM 2.0` (`TCG2`) availability. Non-critical postures fall back to software `Argon2id` key derivation when `TPM 2.0` hardware is absent. Critical infrastructure halts fail-closed without a `TPM 2.0` anchor. Kernel and runtime-linker verity units enforce dual `Ed25519` and `ML-DSA-65` signatures plus non-executable writable mounts.

## Trust Chain Architecture

The diagram shows the verification path from firmware entry through memory execution and persistent block encryption.

```mermaid
flowchart LR
    Uefi["EfiVerifiedBoot.cpp (BusMaster clear)"] --> Policy["VerifiedBootPolicy.hpp (Ed25519 + ML-DSA-65)"]
    Policy --> Tpm["TPM 2.0 PCR / Argon2id Fallback"]
    Tpm --> Exec["KernelSecureExec.cpp / LdsoVerity.cpp"]
    Exec --> Merkle["MerkleVerity.hpp (BLAKE3 Tree)"]
    Tpm --> Blk["BlkMain.cpp / BlkCryptoVolume.hpp"]
    Blk --> Xts["XTS-AES-256 + Keyed BLAKE3 Tag"]
```

## Mathematical Formulation

`IEEE 1619` `XTS-AES-256` updates each 128-bit sector tweak $T_j$ inside the binary finite field using the irreducible polynomial $x^{128}+x^7+x^2+x+1$.

$$
T_{j+1}=(2\cdot T_j)\bmod(x^{128}+x^7+x^2+x+1)
$$

Deterministic `PCR` extension folds each 32-byte artefact digest $m$ into the active register via $P_{i+1}=\operatorname{BLAKE3}(P_i\Vert m)$.

## Quantitative Footprint

The chart compares line counts for the three new pure headers under `include/victorios/`. Every file remains well under the `800`-line Clean Code ceiling.

```mermaid
xychart-beta
    title "Phase 004 Header Line Counts (max 800)"
    x-axis ["VerifiedBootPolicy", "MerkleVerity", "BlkCryptoVolume"]
    y-axis "Lines" 0 --> 350
    bar [161, 168, 360]
```

## Verification Summary

Three `Z3` proofs verify `TPM 2.0` fail-closed policy, Merkle index bounds, and `GF(2^128)` tweak reduction. Three `ESBMC` harnesses execute with vacuity probes and zero new waivers. Host `GTest` suites verify dual signatures, two-level Merkle proofs, `XTS-AES-256` round-trips, and key zeroisation. The `QEMU` test verifies `PCI` bus-master clearing and software fallback logging when `swtpm` is absent.
