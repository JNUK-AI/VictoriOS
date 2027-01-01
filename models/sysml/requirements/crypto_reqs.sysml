package VictoriosCryptoRequirements {
    doc /* Constant-time classical and post-quantum cryptography requirements for VictoriOS. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-CRYPTO-001'> SymmetricCryptographySuite {
        @NormativeRef {
            'standard' = "RFC 8439";
            volume = "Symmetric";
            clause = "VICTORIOS-CRYPTO-001";
            normType = "shall";
        }
        doc /* The symmetric cryptography suite shall provide constant-time authenticated encryption, cryptographic hashing, keyed pseudorandom functions, and memory-hard key derivation. */
    }

    requirement def <'VICTORIOS-CRYPTO-001-01'> ChaChaPoly1305Aead {
        @NormativeRef {
            'standard' = "RFC 8439";
            volume = "AEAD";
            clause = "Sec. 2.8";
            normType = "shall";
        }
        doc /* The ChaChaPoly1305 header shall execute constant-time ChaCha20-Poly1305 and XChaCha20-Poly1305 authenticated encryption with automatic key zeroisation. */
    }

    requirement def <'VICTORIOS-CRYPTO-001-02'> Aes256GcmAead {
        @NormativeRef {
            'standard' = "NIST SP 800-38D";
            volume = "GCM";
            clause = "Sec. 7.1 / 7.2";
            normType = "shall";
        }
        doc /* The Aes256Gcm header shall execute authenticated AES-256-GCM encryption through isolated hardware instructions or constant-time bit-sliced fallbacks. */
    }

    requirement def <'VICTORIOS-CRYPTO-001-03'> Blake3AndSipHash {
        @NormativeRef {
            'standard' = "BLAKE3";
            volume = "Hashing";
            clause = "Sec. 2 / SipHash-2-4";
            normType = "shall";
        }
        doc /* The Blake3SipHash header shall compute deterministic BLAKE3 cryptographic digests and constant-time SipHash-2-4 keyed tags. */
    }

    requirement def <'VICTORIOS-CRYPTO-001-04'> KdfHmacAndArgon2id {
        @NormativeRef {
            'standard' = "RFC 5869";
            volume = "KDF";
            clause = "RFC 9106 Sec. 3";
            normType = "shall";
        }
        doc /* The KdfHmacArgon2 header shall compute constant-time HMAC-SHA-256, HMAC-SHA-512, HKDF expansions, and bounded-memory Argon2id derivations. */
    }

    requirement def <'VICTORIOS-CRYPTO-001-05'> StreamingBlake2bState {
        @NormativeRef {
            'standard' = "RFC 7693";
            volume = "BLAKE2b";
            clause = "Sec. 3.3";
            normType = "shall";
        }
        doc /* The KdfHmacArgon2 header shall stream arbitrary-length inputs through BLAKE2b without truncating Argon2id password or salt bytes. */
    }

    requirement def <'VICTORIOS-CRYPTO-002'> ClassicalAsymmetricSuite {
        @NormativeRef {
            'standard' = "RFC 7748";
            volume = "Asymmetric";
            clause = "VICTORIOS-CRYPTO-002";
            normType = "shall";
        }
        doc /* The classical asymmetric suite shall provide constant-time Curve25519 operations and signature verification for external trust chains. */
    }

    requirement def <'VICTORIOS-CRYPTO-002-01'> Curve25519Operations {
        @NormativeRef {
            'standard' = "RFC 7748";
            volume = "Curve25519";
            clause = "RFC 8032 Sec. 5.1";
            normType = "shall";
        }
        doc /* The Curve25519 header shall execute constant-time X25519 key agreement and deterministic Ed25519 signature generation and verification. */
    }

    requirement def <'VICTORIOS-CRYPTO-002-02'> P256AndRsaPssVerify {
        @NormativeRef {
            'standard' = "FIPS 186-5";
            volume = "Signatures";
            clause = "RFC 8017 Sec. 8.1";
            normType = "shall";
        }
        doc /* The P256RsaVerify header shall verify ECDSA P-256 and RSA-PSS signatures against canonical public keys without heap allocation. */
    }

    requirement def <'VICTORIOS-CRYPTO-003'> PostQuantumCryptographySuite {
        @NormativeRef {
            'standard' = "NIST FIPS 203";
            volume = "PQC";
            clause = "VICTORIOS-CRYPTO-003";
            normType = "shall";
        }
        doc /* The post-quantum cryptography suite shall implement lattice key encapsulation and digital signatures compliant with FIPS 203 and FIPS 204. */
    }

    requirement def <'VICTORIOS-CRYPTO-003-01'> MlKem768HybridKem {
        @NormativeRef {
            'standard' = "NIST FIPS 203";
            volume = "ML-KEM";
            clause = "Sec. 7.1 / 7.2 / 7.3";
            normType = "shall";
        }
        doc /* The MlKem768 header shall execute constant-time ML-KEM-768 encapsulation and X25519MLKEM768 hybrid shared-secret derivation. */
    }

    requirement def <'VICTORIOS-CRYPTO-003-02'> MlDsa65Signatures {
        @NormativeRef {
            'standard' = "NIST FIPS 204";
            volume = "ML-DSA";
            clause = "Sec. 6.1 / 6.2 / 6.3";
            normType = "shall";
        }
        doc /* The MlDsa65 header shall execute bounded, constant-time ML-DSA-65 signature generation and verification over canonical byte arrays. */
    }

    requirement def <'VICTORIOS-CRYPTO-004'> CryptographicAssuranceLayer {
        @NormativeRef {
            'standard' = "NIST SP 800-90A";
            volume = "Assurance";
            clause = "VICTORIOS-CRYPTO-004";
            normType = "shall";
        }
        doc /* The cryptographic assurance layer shall mix continuous hardware entropy sources and reject secret-dependent control flow statically. */
    }

    requirement def <'VICTORIOS-CRYPTO-004-01'> MultiSourceEntropyReseed {
        @NormativeRef {
            'standard' = "NIST SP 800-90A";
            volume = "Entropy";
            clause = "Sec. 8.6.8";
            normType = "shall";
        }
        doc /* The Entropy header shall reseed the ChaCha20 generator continuously from RDSEED, interrupt timing jitter, and boot entropy pools. */
    }

    requirement def <'VICTORIOS-CRYPTO-004-02'> ConstantTimeAstChecker {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "StaticAnalysis";
            clause = "VICTORIOS-CRYPTO-004-02";
            normType = "shall";
        }
        doc /* The constant-time AST checker shall reject secret-dependent branches, variable-time divisions, and secret-indexed lookups across cryptographic headers. */
    }
}
