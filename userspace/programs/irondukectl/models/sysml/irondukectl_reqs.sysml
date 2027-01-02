package IronDukeCtlRequirements {
    doc /* Normative requirements for the Iron Duke operator command-line utility under userspace/programs/irondukectl/. */
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-IRONDUKE-005'> IronDukeCtlToolchain {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Toolchain";
            clause = "VICTORIOS-IRONDUKE-005";
            normType = "shall";
        }
        doc /* The Iron Duke operator toolchain shall provide host image formatting and a Ring-3 /usr/bin/irondukectl utility with accessible diagnostics. */
    }

    requirement def <'VICTORIOS-IRONDUKE-005-01'> IronDukeCtlHostBuildLeaf01 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Toolchain";
            clause = "VICTORIOS-IRONDUKE-005-01";
            normType = "shall";
        }
        doc /* The build system shall compile host irondukectl-host from external/fs/ironduke sources for offline volume creation and QEMU image provisioning. */
    }

    requirement def <'VICTORIOS-IRONDUKE-005-02'> IronDukeCtlClientLeaf02 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Toolchain";
            clause = "VICTORIOS-IRONDUKE-005-02";
            normType = "shall";
        }
        doc /* The VictoriOS irondukectl client shall marshal live /dev/ironduke commands and offline image operations while preserving exit codes zero through four. */
    }

    requirement def <'VICTORIOS-IRONDUKE-005-03'> IronDukeCtlMainLeaf03 {
        @NormativeRef {
            'standard' = "VICTORIOS-SEC";
            volume = "Toolchain";
            clause = "VICTORIOS-IRONDUKE-005-03";
            normType = "shall";
        }
        doc /* The VictoriOS irondukectl entrypoint shall honour NO_COLOR, --no-colour, and --json flags while applying immediate pledge-unveil sandboxing. */
    }
}

package IronDukeCtlVerification {
    doc /* Local verification cases tracing Iron Duke operator toolchain requirements. */
    private import VictoriosNormativeRef::*;
    private import IronDukeCtlRequirements::*;

    verification def TraceIronDuke005 {
        doc /* Traces requirement VICTORIOS-IRONDUKE-005 to host build, client library, and CLI entrypoint. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-005";
            subsystem = "irondukectl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "CMakeLists.txt, userspace/programs/irondukectl/include/irondukectl/IronDukeCtlClient.hpp, userspace/programs/irondukectl/src/IronDukeCtlClient.cpp, userspace/programs/irondukectl/src/Main.cpp";
            smtProof = "userspace/programs/irondukectl/verification/smt/irondukectl_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/irondukectl/tests/IronDukeCtlTest.cpp";
        }
        objective {
            verify requirement req : IronDukeCtlToolchain;
        }
    }

    verification def TraceIronDuke00501 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-005-01 to root CMakeLists.txt. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-005-01";
            parentRequirementId = "VICTORIOS-IRONDUKE-005";
            subsystem = "irondukectl";
            status = "runtime";
            targetPhase = "Phase 5";
            component = "CMakeLists.txt";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/irondukectl/tests/IronDukeCtlTest.cpp";
        }
        objective {
            verify requirement req : IronDukeCtlHostBuildLeaf01;
        }
    }

    verification def TraceIronDuke00502 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-005-02 to IronDukeCtlClient.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-005-02";
            parentRequirementId = "VICTORIOS-IRONDUKE-005";
            subsystem = "irondukectl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/programs/irondukectl/src/IronDukeCtlClient.cpp";
            smtProof = "userspace/programs/irondukectl/verification/smt/irondukectl_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/irondukectl/tests/IronDukeCtlTest.cpp";
        }
        objective {
            verify requirement req : IronDukeCtlClientLeaf02;
        }
    }

    verification def TraceIronDuke00503 {
        doc /* Traces leaf requirement VICTORIOS-IRONDUKE-005-03 to Main.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-IRONDUKE-005-03";
            parentRequirementId = "VICTORIOS-IRONDUKE-005";
            subsystem = "irondukectl";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/programs/irondukectl/src/Main.cpp";
            smtProof = "userspace/programs/irondukectl/verification/smt/irondukectl_proof.py";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/irondukectl/tests/IronDukeCtlTest.cpp";
        }
        objective {
            verify requirement req : IronDukeCtlMainLeaf03;
        }
    }
}
