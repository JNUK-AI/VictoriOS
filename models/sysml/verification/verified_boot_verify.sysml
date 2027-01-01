package VictoriosVerifiedBootVerify {
    doc /* Verification cases tracing verified boot, Merkle verity, and disk AEAD requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosVerifiedBootRequirements::*;

    verification def TraceBoot003 {
        doc /* Traces requirement VICTORIOS-BOOT-003 to the UEFI verified boot policy and gate. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOOT-003";
            subsystem = "Boot";
            status = "verified";
            targetPhase = "Phase 3";
            component = "include/victorios/boot/VerifiedBootPolicy.hpp, boot/uefi/EfiVerifiedBoot.cpp";
            smtProof = "verification/smt/verified_boot_proof.py";
            bmcProof = "verification/bmc/verified_boot_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/VerifiedBootPolicyTest.cpp";
        }
        objective {
            verify requirement req : UefiVerifiedBootChain;
        }
    }

    verification def TraceBoot00301 {
        doc /* Traces leaf requirement VICTORIOS-BOOT-003-01 to VerifiedBootPolicy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOOT-003-01";
            parentRequirementId = "VICTORIOS-BOOT-003";
            subsystem = "Boot";
            status = "verified";
            targetPhase = "Phase 3";
            component = "include/victorios/boot/VerifiedBootPolicy.hpp";
            smtProof = "verification/smt/verified_boot_proof.py";
            bmcProof = "verification/bmc/verified_boot_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/VerifiedBootPolicyTest.cpp";
        }
        objective {
            verify requirement req : VerifiedBootPolicyHeader;
        }
    }

    verification def TraceBoot00302 {
        doc /* Traces leaf requirement VICTORIOS-BOOT-003-02 to boot/uefi/EfiVerifiedBoot.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOOT-003-02";
            parentRequirementId = "VICTORIOS-BOOT-003";
            subsystem = "Boot";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "boot/uefi/EfiVerifiedBoot.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_verified_boot.py";
        }
        objective {
            verify requirement req : UefiVerifiedBootGate;
        }
    }

    verification def TraceBoot00303 {
        doc /* Traces leaf requirement VICTORIOS-BOOT-003-03 to boot/uefi/EfiVerifiedBoot.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOOT-003-03";
            parentRequirementId = "VICTORIOS-BOOT-003";
            subsystem = "Boot";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "boot/uefi/EfiVerifiedBoot.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_verified_boot.py";
        }
        objective {
            verify requirement req : UefiTcg2ManifestMeasurement;
        }
    }

    verification def TraceElf003 {
        doc /* Traces requirement VICTORIOS-ELF-003 to Merkle verity, kernel secure-exec, and loader verity. */
        @VerificationTrace {
            requirementId = "VICTORIOS-ELF-003";
            subsystem = "ELF";
            status = "verified";
            targetPhase = "Phase 3";
            component = "include/victorios/elf/MerkleVerity.hpp, kernel/KernelSecureExec.cpp, libc/src/loader/LdsoVerity.cpp";
            smtProof = "verification/smt/merkle_verity_proof.py";
            bmcProof = "verification/bmc/merkle_verity_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/MerkleVerityTest.cpp";
        }
        objective {
            verify requirement req : ExecutionIntegritySubsystem;
        }
    }

    verification def TraceElf00301 {
        doc /* Traces leaf requirement VICTORIOS-ELF-003-01 to MerkleVerity.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-ELF-003-01";
            parentRequirementId = "VICTORIOS-ELF-003";
            subsystem = "ELF";
            status = "verified";
            targetPhase = "Phase 3";
            component = "include/victorios/elf/MerkleVerity.hpp";
            smtProof = "verification/smt/merkle_verity_proof.py";
            bmcProof = "verification/bmc/merkle_verity_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/MerkleVerityTest.cpp";
        }
        objective {
            verify requirement req : MerkleVerityHeader;
        }
    }

    verification def TraceElf00302 {
        doc /* Traces leaf requirement VICTORIOS-ELF-003-02 to kernel/KernelSecureExec.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-ELF-003-02";
            parentRequirementId = "VICTORIOS-ELF-003";
            subsystem = "ELF";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "kernel/KernelSecureExec.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_verified_boot.py";
        }
        objective {
            verify requirement req : KernelSecureExecEnforcement;
        }
    }

    verification def TraceElf00303 {
        doc /* Traces leaf requirement VICTORIOS-ELF-003-03 to libc/src/loader/LdsoVerity.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-ELF-003-03";
            parentRequirementId = "VICTORIOS-ELF-003";
            subsystem = "ELF";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "libc/src/loader/LdsoVerity.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_verified_boot.py";
        }
        objective {
            verify requirement req : RuntimeLinkerVerity;
        }
    }

    verification def TraceBlk002 {
        doc /* Traces requirement VICTORIOS-BLK-002 to BlkCryptoVolume.hpp and BlkMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BLK-002";
            subsystem = "Storage";
            status = "verified";
            targetPhase = "Phase 3";
            component = "include/victorios/fs/BlkCryptoVolume.hpp, userspace/blk/BlkMain.cpp";
            smtProof = "verification/smt/blk_merkle_proof.py";
            bmcProof = "verification/bmc/blk_crypto_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/BlkCryptoVolumeTest.cpp";
        }
        objective {
            verify requirement req : AuthenticatedBlockEncryption;
        }
    }

    verification def TraceBlk00201 {
        doc /* Traces leaf requirement VICTORIOS-BLK-002-01 to BlkCryptoVolume.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BLK-002-01";
            parentRequirementId = "VICTORIOS-BLK-002";
            subsystem = "Storage";
            status = "verified";
            targetPhase = "Phase 3";
            component = "include/victorios/fs/BlkCryptoVolume.hpp";
            smtProof = "verification/smt/blk_merkle_proof.py";
            bmcProof = "verification/bmc/blk_crypto_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/BlkCryptoVolumeTest.cpp";
        }
        objective {
            verify requirement req : BlkCryptoVolumeHeader;
        }
    }

    verification def TraceBlk00202 {
        doc /* Traces leaf requirement VICTORIOS-BLK-002-02 to userspace/blk/BlkMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BLK-002-02";
            parentRequirementId = "VICTORIOS-BLK-002";
            subsystem = "Storage";
            status = "runtime";
            targetPhase = "Phase 3";
            component = "userspace/blk/BlkMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_verified_boot.py";
        }
        objective {
            verify requirement req : BlkServerKeySealing;
        }
    }

    verification def TraceBlk00203 {
        doc /* Traces leaf requirement VICTORIOS-BLK-002-03 to BlkCryptoVolume.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BLK-002-03";
            parentRequirementId = "VICTORIOS-BLK-002";
            subsystem = "Storage";
            status = "verified";
            targetPhase = "Phase 3";
            component = "include/victorios/fs/BlkCryptoVolume.hpp";
            smtProof = "verification/smt/blk_merkle_proof.py";
            bmcProof = "verification/bmc/blk_crypto_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/BlkCryptoVolumeTest.cpp";
        }
        objective {
            verify requirement req : BlkCryptoAuthenticatedSectorIo;
        }
    }
}
