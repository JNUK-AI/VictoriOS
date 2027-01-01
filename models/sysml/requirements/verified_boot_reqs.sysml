package VictoriosVerifiedBootRequirements {
    doc /* Verified boot, mandatory code signing, Merkle verity, and authenticated disk encryption requirements. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-BOOT-003'> UefiVerifiedBootChain {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Verified Boot";
            clause = "VICTORIOS-BOOT-003";
            normType = "shall";
        }
        doc /* The UEFI verified boot chain shall disable pre-boot bus mastering, verify dual hybrid signatures, and extend TPM 2.0 measurements. */
    }

    requirement def <'VICTORIOS-BOOT-003-01'> VerifiedBootPolicyHeader {
        @NormativeRef {
            'standard' = "TCG PC Client";
            volume = "TPM 2.0";
            clause = "Sec. 3.3 / FIPS 204";
            normType = "shall";
        }
        doc /* The VerifiedBootPolicy header shall validate dual Ed25519 and ML-DSA-65 boot manifests and compute deterministic PCR digest extensions. */
    }

    requirement def <'VICTORIOS-BOOT-003-02'> UefiVerifiedBootGate {
        @NormativeRef {
            'standard' = "UEFI 2.10";
            volume = "Boot Services";
            clause = "Sec. 7.4 / TCG2";
            normType = "shall";
        }
        doc /* The UEFI verified boot unit shall clear PCI bus-master bits, verify boot images before ExitBootServices, and record TPM 2.0 measurements. */
    }

    requirement def <'VICTORIOS-BOOT-003-03'> UefiTcg2ManifestMeasurement {
        @NormativeRef {
            'standard' = "TCG EFI Protocol";
            volume = "TPM 2.0";
            clause = "Sec. 6.4 / FIPS 204";
            normType = "shall";
        }
        doc /* The UEFI verified boot unit shall validate ESP boot manifests against measured digests before extending TCG2 PCR banks. */
    }

    requirement def <'VICTORIOS-ELF-003'> ExecutionIntegritySubsystem {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Execution Integrity";
            clause = "VICTORIOS-ELF-003";
            normType = "shall";
        }
        doc /* The execution integrity subsystem shall enforce hybrid signature checks, BLAKE3 Merkle page verification, and non-executable writable mounts. */
    }

    requirement def <'VICTORIOS-ELF-003-01'> MerkleVerityHeader {
        @NormativeRef {
            'standard' = "BLAKE3";
            volume = "Merkle Verity";
            clause = "Sec. 2 / FIPS 204";
            normType = "shall";
        }
        doc /* The MerkleVerity header shall verify dual signatures, BLAKE3 Merkle page proofs, and non-executable mount flags before code mapping. */
    }

    requirement def <'VICTORIOS-ELF-003-02'> KernelSecureExecEnforcement {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "System Interfaces";
            clause = "exec / mmap";
            normType = "shall";
        }
        doc /* The kernel secure-exec unit shall block unsigned executables, unverified PROT_EXEC mappings, and writable-mount execution under hardened postures. */
    }

    requirement def <'VICTORIOS-ELF-003-03'> RuntimeLinkerVerity {
        @NormativeRef {
            'standard' = "POSIX.1-2024";
            volume = "Dynamic Linking";
            clause = "dlopen";
            normType = "shall";
        }
        doc /* The runtime linker verity unit shall verify shared-library Merkle digests and reject dlopen loads from writable mounts. */
    }

    requirement def <'VICTORIOS-BLK-002'> AuthenticatedBlockEncryption {
        @NormativeRef {
            'standard' = "IEEE 1619";
            volume = "Block Encryption";
            clause = "VICTORIOS-BLK-002";
            normType = "shall";
        }
        doc /* The block storage subsystem shall encrypt persistent sectors with TPM-sealed XTS-AES-256 and authenticate blocks via BLAKE3 Merkle trees. */
    }

    requirement def <'VICTORIOS-BLK-002-01'> BlkCryptoVolumeHeader {
        @NormativeRef {
            'standard' = "IEEE 1619";
            volume = "XTS-AES-256";
            clause = "Sec. 5.1 / BLAKE3";
            normType = "shall";
        }
        doc /* The BlkCryptoVolume header shall encrypt sectors with XTS-AES-256, verify BLAKE3 Merkle tags, and zeroise volume keys on teardown. */
    }

    requirement def <'VICTORIOS-BLK-002-02'> BlkServerKeySealing {
        @NormativeRef {
            'standard' = "TCG PC Client";
            volume = "Storage Key Sealing";
            clause = "TPM 2.0 Unseal";
            normType = "shall";
        }
        doc /* The block server shall unseal volume keys from TPM 2.0 policies and wipe active key material on shutdown or panic. */
    }

    requirement def <'VICTORIOS-BLK-002-03'> BlkCryptoAuthenticatedSectorIo {
        @NormativeRef {
            'standard' = "IEEE 1619";
            volume = "Authenticated XTS";
            clause = "Sec. 5.1 / FIPS 140-3";
            normType = "shall";
        }
        doc /* The BlkCryptoVolume header shall reject identical XTS key pairs, bind generation counters into Merkle tags, and authenticate sectors before decryption. */
    }
}
