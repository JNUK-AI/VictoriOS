package BosunProgramVerify {
    doc /* Verification cases tracing bosun diagnostics, configure gate, and offline installer requirements. */
    private import VictoriosNormativeRef::*;
    private import BosunProgramRequirements::*;

    verification def TraceBosun001 {
        doc /* Traces requirement VICTORIOS-BOSUN-001 to BosunBriefing.hpp, BosunAskClient.cpp, and DriverBosunOverlay.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOSUN-001";
            subsystem = "Bosun";
            status = "verified";
            targetPhase = "Phase 6";
            component = "userspace/programs/bosun/include/bosun/BosunBriefing.hpp, userspace/programs/bosun/src/BosunAskClient.cpp, userspace/drv/DriverBosunOverlay.cpp";
            smtProof = "";
            bmcProof = "userspace/programs/bosun/verification/bmc/bosun_briefing_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/programs/bosun/tests/BosunBriefingTest.cpp";
        }
        objective {
            verify requirement req : BosunDiagnosticsAdvisor;
        }
    }

    verification def TraceBosun00101 {
        doc /* Traces leaf requirement VICTORIOS-BOSUN-001-01 to BosunBriefing.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOSUN-001-01";
            parentRequirementId = "VICTORIOS-BOSUN-001";
            subsystem = "Bosun";
            status = "verified";
            targetPhase = "Phase 6";
            component = "userspace/programs/bosun/include/bosun/BosunBriefing.hpp";
            smtProof = "";
            bmcProof = "userspace/programs/bosun/verification/bmc/bosun_briefing_bmc.cpp";
            tlaModel = "";
            runtimeTest = "userspace/programs/bosun/tests/BosunBriefingTest.cpp";
        }
        objective {
            verify requirement req : BosunBriefingHeaderReq;
        }
    }

    verification def TraceBosun00102 {
        doc /* Traces leaf requirement VICTORIOS-BOSUN-001-02 to BosunAskClient.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOSUN-001-02";
            parentRequirementId = "VICTORIOS-BOSUN-001";
            subsystem = "Bosun";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/programs/bosun/src/BosunAskClient.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/programs/bosun/tests/BosunAskClientTest.cpp";
        }
        objective {
            verify requirement req : BosunAskClientReq;
        }
    }

    verification def TraceBosun00103 {
        doc /* Traces leaf requirement VICTORIOS-BOSUN-001-03 to userspace/drv/DriverBosunOverlay.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOSUN-001-03";
            parentRequirementId = "VICTORIOS-BOSUN-001";
            subsystem = "Bosun";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/drv/DriverBosunOverlay.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_airgapped_bosun.py";
        }
        objective {
            verify requirement req : DriverBosunOverlayReq;
        }
    }

    verification def TraceBosun002 {
        doc /* Traces requirement VICTORIOS-BOSUN-002 to BosunConfigureGate.hpp, BosunMain.cpp, and make_offline_installer.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOSUN-002";
            subsystem = "Bosun";
            status = "verified";
            targetPhase = "Phase 6";
            component = "userspace/programs/bosun/include/bosun/BosunConfigureGate.hpp, userspace/programs/bosun/src/BosunMain.cpp, tools/make_offline_installer.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/programs/bosun/verification/tla/BosunConfigureProtocol.tla";
            runtimeTest = "userspace/programs/bosun/tests/BosunConfigureGateTest.cpp";
        }
        objective {
            verify requirement req : BosunConfigurationPipeline;
        }
    }

    verification def TraceBosun00201 {
        doc /* Traces leaf requirement VICTORIOS-BOSUN-002-01 to BosunConfigureGate.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOSUN-002-01";
            parentRequirementId = "VICTORIOS-BOSUN-002";
            subsystem = "Bosun";
            status = "verified";
            targetPhase = "Phase 6";
            component = "userspace/programs/bosun/include/bosun/BosunConfigureGate.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "userspace/programs/bosun/verification/tla/BosunConfigureProtocol.tla";
            runtimeTest = "userspace/programs/bosun/tests/BosunConfigureGateTest.cpp";
        }
        objective {
            verify requirement req : BosunConfigureGateHeaderReq;
        }
    }

    verification def TraceBosun00202 {
        doc /* Traces leaf requirement VICTORIOS-BOSUN-002-02 to BosunMain.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOSUN-002-02";
            parentRequirementId = "VICTORIOS-BOSUN-002";
            subsystem = "Bosun";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "userspace/programs/bosun/src/BosunMain.cpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/qemu/test_airgapped_bosun.py";
        }
        objective {
            verify requirement req : BosunMainUnitReq;
        }
    }

    verification def TraceBosun00203 {
        doc /* Traces leaf requirement VICTORIOS-BOSUN-002-03 to tools/make_offline_installer.py. */
        @VerificationTrace {
            requirementId = "VICTORIOS-BOSUN-002-03";
            parentRequirementId = "VICTORIOS-BOSUN-002";
            subsystem = "Bosun";
            status = "runtime";
            targetPhase = "Phase 6";
            component = "tools/make_offline_installer.py";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "tests/ci/test_offline_installer.py";
        }
        objective {
            verify requirement req : OfflineInstallerBuilderReq;
        }
    }
}
