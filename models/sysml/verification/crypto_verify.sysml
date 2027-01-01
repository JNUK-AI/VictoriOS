package VictoriosCryptoVerify {
    doc /* Verification cases tracing constant-time classical and post-quantum cryptography requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosCryptoRequirements::*;

    verification def TraceCrypto001 {
        doc /* Traces requirement VICTORIOS-CRYPTO-001 to the symmetric cryptography suite headers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-001";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/ChaChaPoly1305.hpp, include/victorios/crypto/Aes256Gcm.hpp, include/victorios/crypto/Blake3SipHash.hpp, include/victorios/crypto/KdfHmacArgon2.hpp";
            smtProof = "verification/smt/poly1305_limb_proof.py";
            bmcProof = "verification/bmc/crypto_symmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoSymmetricTest.cpp";
        }
        objective {
            verify requirement req : SymmetricCryptographySuite;
        }
    }

    verification def TraceCrypto00101 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-001-01 to ChaChaPoly1305.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-001-01";
            parentRequirementId = "VICTORIOS-CRYPTO-001";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/ChaChaPoly1305.hpp";
            smtProof = "verification/smt/poly1305_limb_proof.py";
            bmcProof = "verification/bmc/crypto_symmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoSymmetricTest.cpp";
        }
        objective {
            verify requirement req : ChaChaPoly1305Aead;
        }
    }

    verification def TraceCrypto00102 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-001-02 to Aes256Gcm.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-001-02";
            parentRequirementId = "VICTORIOS-CRYPTO-001";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/Aes256Gcm.hpp";
            smtProof = "verification/smt/gcm_ghash_proof.py";
            bmcProof = "verification/bmc/crypto_symmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoSymmetricTest.cpp";
        }
        objective {
            verify requirement req : Aes256GcmAead;
        }
    }

    verification def TraceCrypto00103 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-001-03 to Blake3SipHash.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-001-03";
            parentRequirementId = "VICTORIOS-CRYPTO-001";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/Blake3SipHash.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/crypto_symmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoSymmetricTest.cpp";
        }
        objective {
            verify requirement req : Blake3AndSipHash;
        }
    }

    verification def TraceCrypto00104 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-001-04 to KdfHmacArgon2.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-001-04";
            parentRequirementId = "VICTORIOS-CRYPTO-001";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/KdfHmacArgon2.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/crypto_symmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoSymmetricTest.cpp";
        }
        objective {
            verify requirement req : KdfHmacAndArgon2id;
        }
    }

    verification def TraceCrypto00105 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-001-05 to KdfHmacArgon2.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-001-05";
            parentRequirementId = "VICTORIOS-CRYPTO-001";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/KdfHmacArgon2.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/crypto_symmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoSymmetricTest.cpp";
        }
        objective {
            verify requirement req : StreamingBlake2bState;
        }
    }

    verification def TraceCrypto002 {
        doc /* Traces requirement VICTORIOS-CRYPTO-002 to the classical asymmetric suite headers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-002";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/Curve25519.hpp, include/victorios/crypto/P256RsaVerify.hpp";
            smtProof = "verification/smt/fe25519_limb_proof.py";
            bmcProof = "verification/bmc/crypto_asymmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoAsymmetricTest.cpp";
        }
        objective {
            verify requirement req : ClassicalAsymmetricSuite;
        }
    }

    verification def TraceCrypto00201 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-002-01 to Curve25519.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-002-01";
            parentRequirementId = "VICTORIOS-CRYPTO-002";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/Curve25519.hpp";
            smtProof = "verification/smt/fe25519_limb_proof.py";
            bmcProof = "verification/bmc/crypto_asymmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoAsymmetricTest.cpp";
        }
        objective {
            verify requirement req : Curve25519Operations;
        }
    }

    verification def TraceCrypto00202 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-002-02 to P256RsaVerify.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-002-02";
            parentRequirementId = "VICTORIOS-CRYPTO-002";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/P256RsaVerify.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/crypto_asymmetric_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoAsymmetricTest.cpp";
        }
        objective {
            verify requirement req : P256AndRsaPssVerify;
        }
    }

    verification def TraceCrypto003 {
        doc /* Traces requirement VICTORIOS-CRYPTO-003 to the post-quantum cryptography headers. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-003";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/MlKem768.hpp, include/victorios/crypto/MlDsa65.hpp";
            smtProof = "verification/smt/ntt_kem_proof.py";
            bmcProof = "verification/bmc/crypto_pq_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoPqTest.cpp";
        }
        objective {
            verify requirement req : PostQuantumCryptographySuite;
        }
    }

    verification def TraceCrypto00301 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-003-01 to MlKem768.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-003-01";
            parentRequirementId = "VICTORIOS-CRYPTO-003";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/MlKem768.hpp";
            smtProof = "verification/smt/ntt_kem_proof.py";
            bmcProof = "verification/bmc/crypto_pq_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoPqTest.cpp";
        }
        objective {
            verify requirement req : MlKem768HybridKem;
        }
    }

    verification def TraceCrypto00302 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-003-02 to MlDsa65.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-003-02";
            parentRequirementId = "VICTORIOS-CRYPTO-003";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/crypto/MlDsa65.hpp";
            smtProof = "verification/smt/ntt_dsa_proof.py";
            bmcProof = "verification/bmc/crypto_pq_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/CryptoPqTest.cpp";
        }
        objective {
            verify requirement req : MlDsa65Signatures;
        }
    }

    verification def TraceCrypto004 {
        doc /* Traces requirement VICTORIOS-CRYPTO-004 to Entropy.hpp and check_constant_time_ast.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-004";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/Entropy.hpp, tools/check_constant_time_ast.py";
            smtProof = "";
            bmcProof = "verification/bmc/entropy_reseed_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/EntropyTest.cpp";
        }
        objective {
            verify requirement req : CryptographicAssuranceLayer;
        }
    }

    verification def TraceCrypto00401 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-004-01 to Entropy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-004-01";
            parentRequirementId = "VICTORIOS-CRYPTO-004";
            subsystem = "Crypto";
            status = "verified";
            targetPhase = "Phase 2";
            component = "include/victorios/sys/Entropy.hpp";
            smtProof = "";
            bmcProof = "verification/bmc/entropy_reseed_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/EntropyTest.cpp";
        }
        objective {
            verify requirement req : MultiSourceEntropyReseed;
        }
    }

    verification def TraceCrypto00402 {
        doc /* Traces leaf requirement VICTORIOS-CRYPTO-004-02 to tools/check_constant_time_ast.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-CRYPTO-004-02";
            parentRequirementId = "VICTORIOS-CRYPTO-004";
            subsystem = "Crypto";
            status = "runtime";
            targetPhase = "Phase 2";
            component = "tools/check_constant_time_ast.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_constant_time_ast.py";
        }
        objective {
            verify requirement req : ConstantTimeAstChecker;
        }
    }
}
