# Phase 003: Formally Verified Constant-Time and Post-Quantum Cryptography

## Executive Summary

Phase 003 adds a zero-STL, constant-time classical and post-quantum cryptography suite under `include/victorios/crypto/` (`cryptoDeps = "arch, types"`). Hardware `AES`-`NI` and `PCLMULQDQ` instructions stay isolated inside `include/victorios/arch/AesNiHw.hpp` behind a table-free Galois field fallback. The suite delivers `ChaCha20`-`Poly1305`, `XChaCha20`-`Poly1305`, `AES`-256-`GCM`, `BLAKE3`, `SipHash`-2-4, `HMAC`, `HKDF`, bounded-memory `Argon2id`, `X25519`, `Ed25519`, `ECDSA` `P-256`, `RSA`-`PSS`-`SHA`-256, `ML-KEM-768`, and `ML-DSA-65`. It also upgrades `Entropy.hpp` multi-source reseeding and adds `tools/check_constant_time_ast.py`.

## Module Architecture

Adding `crypto` between `arch` and `types` keeps the sixteen-module header dependency graph strictly acyclic.

```mermaid
flowchart LR
    Types["types"] --> Crypto["crypto (8 headers)"]
    Arch["arch/AesNiHw.hpp (TCB)"] --> Crypto
    Crypto --> Sym["ChaChaPoly1305 / Aes256Gcm / Blake3SipHash / KdfHmacArgon2"]
    Crypto --> Asym["Curve25519 / P256RsaVerify"]
    Crypto --> Pqc["MlKem768 / MlDsa65"]
    Ast["tools/check_constant_time_ast.py"] --> Crypto
```

## Mathematical Analysis

`FIPS` 203 `ML-KEM-768` compresses polynomial coefficients modulo $q = 3329$ without integer division. `Z3` proved that the initial shift constant had eleven mismatches at $d = 10$ and verified exact equivalence for the corrected multiplier.

$$
\operatorname{Compress}_d(x)=\left\lfloor\frac{((x\bmod q)\cdot 2^d+1664)\cdot 322542}{2^{30}}\right\rfloor\bmod 2^d
$$

`Poly1305` folds carries modulo $2^{130}-5$ via $2^{130}\equiv 5$. `Fe25519` folds carries modulo $2^{255}-19$ via $2^{256}\equiv 38$.

## Quantitative Footprint

The chart compares line counts across all eight cryptographic headers under `include/victorios/crypto/`. Every file obeys the `800`-line Clean Code ceiling.

```mermaid
xychart-beta
    title "Phase 003 Cryptographic Header Line Counts (max 800)"
    x-axis ["Aes256Gcm", "Blake3", "ChaChaPoly", "Curve25519", "KdfArgon2", "MlDsa65", "MlKem768", "P256Rsa"]
    y-axis "Lines" 0 --> 820
    bar [419, 414, 624, 650, 796, 784, 745, 624]
```

## Verification and Limits

Eleven `GTest` cases pass against official `RFC` 8439, `FIPS` 197, `NIST` `SP` 800-38D, `BLAKE3`, and `SipHash`-2-4 vectors. They also cover `RFC` 4231, `RFC` 5869, `RFC` 7748, `RFC` 8032, OpenSSL `P-256`, and OpenSSL `RSA`-2048-`PSS`. Five `Z3` scripts verify limb folding, `GHASH` reduction, and post-quantum compression bounds. Four `ESBMC` harnesses execute with vacuity probes and zero new waivers. `tools/check_constant_time_ast.py` rejects synthetic secret leaks and accepts all eight headers. Runtime integration into boot, disk, and transport arrives in Phases 004 and 008.
