package VictoriosSandboxVerify {
    doc /* Verification cases tracing capability sandboxing, pledge, unveil, and manifest confinement requirements. */
    private import VictoriosNormativeRef::*;
    private import VictoriosSandboxRequirements::*;

    verification def TraceMac001 {
        doc /* Traces requirement VICTORIOS-MAC-001 to PledgePolicy.hpp and KernelPledge.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-001";
            subsystem = "Security";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/PledgePolicy.hpp, kernel/KernelPledge.cpp";
            smtProof = "verification/smt/pledge_monotonic_proof.py";
            bmcProof = "verification/bmc/pledge_policy_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PledgePolicyTest.cpp";
        }
        objective {
            verify requirement req : KernelMandatoryConfinement;
        }
    }

    verification def TraceMac00101 {
        doc /* Traces leaf requirement VICTORIOS-MAC-001-01 to PledgePolicy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-001-01";
            parentRequirementId = "VICTORIOS-MAC-001";
            subsystem = "Security";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/PledgePolicy.hpp";
            smtProof = "verification/smt/pledge_monotonic_proof.py";
            bmcProof = "verification/bmc/pledge_policy_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PledgePolicyTest.cpp";
        }
        objective {
            verify requirement req : PledgePolicyHeader;
        }
    }

    verification def TraceMac00103 {
        doc /* Traces leaf requirement VICTORIOS-MAC-001-03 to PledgePolicy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-001-03";
            parentRequirementId = "VICTORIOS-MAC-001";
            subsystem = "Security";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/PledgePolicy.hpp";
            smtProof = "verification/smt/pledge_monotonic_proof.py";
            bmcProof = "verification/bmc/pledge_policy_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/PledgePolicyTest.cpp";
        }
        objective {
            verify requirement req : PledgeSyscallClassification;
        }
    }

    verification def TraceMac00102 {
        doc /* Traces leaf requirement VICTORIOS-MAC-001-02 to kernel/KernelPledge.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-001-02";
            parentRequirementId = "VICTORIOS-MAC-001";
            subsystem = "Security";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "kernel/KernelPledge.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_sandbox_confinement.py";
        }
        objective {
            verify requirement req : KernelPledgeEnforcement;
        }
    }

    verification def TraceMac002 {
        doc /* Traces requirement VICTORIOS-MAC-002 to UnveilTable.hpp, VfsUnveilOps.cpp, and SocketCapPolicy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-002";
            subsystem = "Security";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/fs/UnveilTable.hpp, userspace/vfs/VfsUnveilOps.cpp, include/victorios/net/SocketCapPolicy.hpp";
            smtProof = "verification/smt/unveil_subtree_proof.py";
            bmcProof = "verification/bmc/unveil_symlink_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/UnveilTableTest.cpp";
        }
        objective {
            verify requirement req : ServerPathAndSocketConfinement;
        }
    }

    verification def TraceMac00201 {
        doc /* Traces leaf requirement VICTORIOS-MAC-002-01 to UnveilTable.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-002-01";
            parentRequirementId = "VICTORIOS-MAC-002";
            subsystem = "Filesystem";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/fs/UnveilTable.hpp";
            smtProof = "verification/smt/unveil_subtree_proof.py";
            bmcProof = "verification/bmc/unveil_symlink_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/UnveilTableTest.cpp";
        }
        objective {
            verify requirement req : UnveilTableHeader;
        }
    }

    verification def TraceMac00202 {
        doc /* Traces leaf requirement VICTORIOS-MAC-002-02 to userspace/vfs/VfsUnveilOps.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-002-02";
            parentRequirementId = "VICTORIOS-MAC-002";
            subsystem = "Filesystem";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/vfs/VfsUnveilOps.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_sandbox_confinement.py";
        }
        objective {
            verify requirement req : VfsUnveilEnforcement;
        }
    }

    verification def TraceMac00203 {
        doc /* Traces leaf requirement VICTORIOS-MAC-002-03 to SocketCapPolicy.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-002-03";
            parentRequirementId = "VICTORIOS-MAC-002";
            subsystem = "Network";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/net/SocketCapPolicy.hpp";
            smtProof = "verification/smt/socket_cap_proof.py";
            bmcProof = "verification/bmc/socket_cap_policy_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/SocketCapPolicyTest.cpp";
        }
        objective {
            verify requirement req : SocketCapPolicyHeader;
        }
    }

    verification def TraceMac00204 {
        doc /* Traces leaf requirement VICTORIOS-MAC-002-04 to UnveilTable.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-002-04";
            parentRequirementId = "VICTORIOS-MAC-002";
            subsystem = "Filesystem";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/fs/UnveilTable.hpp";
            smtProof = "verification/smt/unveil_subtree_proof.py";
            bmcProof = "verification/bmc/unveil_symlink_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/UnveilTableTest.cpp";
        }
        objective {
            verify requirement req : UnveilSymlinkChainReq;
        }
    }

    verification def TraceMac00205 {
        doc /* Traces leaf requirement VICTORIOS-MAC-002-05 to userspace/vfs/VfsUnveilOps.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-002-05";
            parentRequirementId = "VICTORIOS-MAC-002";
            subsystem = "Filesystem";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/vfs/VfsUnveilOps.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_sandbox_confinement.py";
        }
        objective {
            verify requirement req : VfsTwoPathUnveilReq;
        }
    }

    verification def TraceMac003 {
        doc /* Traces requirement VICTORIOS-MAC-003 to ManifestConfine.hpp, InitMain.cpp, and PosixSandboxSpawnOps.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-003";
            subsystem = "Security";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ManifestConfine.hpp, userspace/init/InitMain.cpp, userspace/posix/PosixSandboxSpawnOps.cpp";
            smtProof = "verification/smt/manifest_confine_proof.py";
            bmcProof = "verification/bmc/manifest_confine_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ManifestConfineTest.cpp";
        }
        objective {
            verify requirement req : ManifestSpawnConfinement;
        }
    }

    verification def TraceMac00301 {
        doc /* Traces leaf requirement VICTORIOS-MAC-003-01 to ManifestConfine.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-003-01";
            parentRequirementId = "VICTORIOS-MAC-003";
            subsystem = "Security";
            status = "verified";
            targetPhase = "Phase 5";
            component = "include/victorios/sys/ManifestConfine.hpp";
            smtProof = "verification/smt/manifest_confine_proof.py";
            bmcProof = "verification/bmc/manifest_confine_bmc.cpp";
            tlaModel = "";
            runtimeTest = "tests/host/ManifestConfineTest.cpp";
        }
        objective {
            verify requirement req : ManifestConfineHeader;
        }
    }

    verification def TraceMac00302 {
        doc /* Traces leaf requirement VICTORIOS-MAC-003-02 to userspace/init/InitMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-003-02";
            parentRequirementId = "VICTORIOS-MAC-003";
            subsystem = "Init";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/init/InitMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_sandbox_confinement.py";
        }
        objective {
            verify requirement req : InitManifestCeilings;
        }
    }

    verification def TraceMac00303 {
        doc /* Traces leaf requirement VICTORIOS-MAC-003-03 to userspace/posix/PosixSandboxSpawnOps.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-MAC-003-03";
            parentRequirementId = "VICTORIOS-MAC-003";
            subsystem = "POSIX";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "userspace/posix/PosixSandboxSpawnOps.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_sandbox_confinement.py";
        }
        objective {
            verify requirement req : PosixSandboxSpawn;
        }
    }
}
