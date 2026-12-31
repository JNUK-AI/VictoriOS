package XeonPcuRasStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/ras/intel/xeon_pcu_ras. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item IntelXeonE5V4Vol2 : NormativeSpecification {
        doc /* Intel Xeon E5 v4 Datasheet Volume 2 defining PCU error-source and thermal registers. */
        :>> identifier = "Intel Xeon E5 v4 Datasheet Vol. 2";
        :>> title = "Intel Xeon Processor E5 v4 Product Family Datasheet, Volume 2";
        :>> version = "Doc. 333810";
        :>> uri = "https://www.intel.com/content/www/us/en/design/resource-design-center.html";
    }
}

package XeonPcuRasTypes {
    doc /* Lifecycle and safety profile types for the Intel Xeon PCU RAS driver. */
    private import ScalarValues::*;

    enum def PcuRasState {
        doc /* Lifecycle states for one Xeon PCU RAS monitor instance. */
        enum uninitialised;
        enum ready;
        enum alarmed;
        enum error;
    }

    attribute def XeonPcuRasProfile {
        doc /* Runtime safety flags governing PCU reset attribution and thermal alarms. */
        attribute lifecycle_state : PcuRasState;
        attribute bdf_valid : Boolean;
        attribute fault_decoded : Boolean;
        attribute cap_confined : Boolean;
    }
}

package XeonPcuRasRequirements {
    doc /* Scoped requirements governing userspace/drivers/ras/intel/xeon_pcu_ras. */
    private import XeonPcuRasTypes::*;
    private import XeonPcuRasStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-XEONPCURAS-001'> PcuRasInitReq {
        doc /* The driver shall identify Broadwell-EP PCU functions and define status registers. */
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU PCI Functions";
            normType = "shall";
        }
        subject profile : XeonPcuRasProfile;
        require constraint {
            profile.bdf_valid
        }
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-001-01'> PcuIdsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU Device IDs";
            normType = "shall";
        }
        doc /* The types header shall declare all Broadwell-EP PCU device identifiers. */
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-001-02'> PcuRegsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU Register Offsets";
            normType = "shall";
        }
        doc /* The types header shall declare MCA_ERR_SRC_LOG, thermal, and power status offsets. */
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-001-03'> PcuRecordsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU Fault Records";
            normType = "shall";
        }
        doc /* The types header shall declare reset-cause, thermal-fault, and status records. */
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-001-04'> PcuDecodersLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU Fault Decoding";
            normType = "shall";
        }
        doc /* The types source shall decode PCU IDs, CATERR/IERR/MCERR, and thermal/power flags. */
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-002'> PcuRasOpsReq {
        doc /* The driver shall probe PCU functions, capture fault reports, and clear sticky flags. */
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU Error Reporting";
            normType = "shall";
        }
        subject profile : XeonPcuRasProfile;
        require constraint {
            profile.fault_decoded
        }
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-002-01'> PcuProbeLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU Discovery";
            normType = "shall";
        }
        doc /* The driver shall probe PCU functions with strict BDF bounds validation. */
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-002-02'> PcuCaptureLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU Status Read";
            normType = "shall";
        }
        doc /* The driver shall read error-source, thermal, and power status registers safely. */
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-002-03'> PcuClearLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCU Flag Clear";
            normType = "shall";
        }
        doc /* The driver shall clear sticky MCA_ERR_SRC_LOG bits via write-one-to-clear writes. */
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-003'> PcuRing3Req {
        doc /* The Ring-3 adapter shall map ECAM apertures solely via kernel capability slots. */
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "TCB Isolation";
            normType = "shall";
        }
        subject profile : XeonPcuRasProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-003-01'> PcuCapLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Capability Mapping";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall confine ECAM mappings to capability slots. */
    }

    requirement def <'VICTORIOS-DRV-XEONPCURAS-003-02'> PcuAliasLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Ring-3 Binding";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall bind the controller alias to volatile MMIO. */
    }
}

package XeonPcuRasBlocks {
    doc /* Architectural block definitions for userspace/drivers/ras/intel/xeon_pcu_ras. */
    private import XeonPcuRasTypes::*;

    part def XeonPcuRasController {
        doc /* Freestanding Intel Xeon E5 v4 PCU thermal, power, and reset-cause monitor. */
        attribute lifecycle_state : PcuRasState;
    }
}

package XeonPcuRasVerification {
    doc /* Verification trace records for userspace/drivers/ras/intel/xeon_pcu_ras. */
    private import XeonPcuRasRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyPcuRas001 {
        doc /* Parent trace for VICTORIOS-DRV-XEONPCURAS-001. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-001";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasTypes.hpp, userspace/drivers/ras/intel/xeon_pcu_ras/src/XeonPcuRasTypes.cpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuRasInitReq; }
    }

    verification def TracePcu00101 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-001-01 to XeonPcuRasTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-001-01";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-001";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuIdsLeaf; }
    }

    verification def TracePcu00102 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-001-02 to XeonPcuRasTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-001-02";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-001";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuRegsLeaf; }
    }

    verification def TracePcu00103 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-001-03 to XeonPcuRasTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-001-03";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-001";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuRecordsLeaf; }
    }

    verification def TracePcu00104 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-001-04 to XeonPcuRasTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-001-04";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-001";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/src/XeonPcuRasTypes.cpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuDecodersLeaf; }
    }

    verification def VerifyPcuRas002 {
        doc /* Parent trace for VICTORIOS-DRV-XEONPCURAS-002. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-002";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuRasOpsReq; }
    }

    verification def TracePcu00201 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-002-01 to XeonPcuRasDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-002-01";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-002";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuProbeLeaf; }
    }

    verification def TracePcu00202 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-002-02 to XeonPcuRasDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-002-02";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-002";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuCaptureLeaf; }
    }

    verification def TracePcu00203 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-002-03 to XeonPcuRasDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-002-03";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-002";
            subsystem = "xeon_pcu_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/smt/xeon_pcu_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/bmc/xeon_pcu_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_pcu_ras/verification/tla/XeonPcuRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuClearLeaf; }
    }

    verification def VerifyPcuRas003 {
        doc /* Parent trace auditing Ring-3 ECAM capability isolation. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-003";
            subsystem = "xeon_pcu_ras";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuRing3Req; }
    }

    verification def TracePcu00301 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-003-01 to XeonPcuRasRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-003-01";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-003";
            subsystem = "xeon_pcu_ras";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuCapLeaf; }
    }

    verification def TracePcu00302 {
        doc /* Traces VICTORIOS-DRV-XEONPCURAS-003-02 to Ring3XeonPcuRasController alias. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONPCURAS-003-02";
            parentRequirementId = "VICTORIOS-DRV-XEONPCURAS-003";
            subsystem = "xeon_pcu_ras";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_pcu_ras/include/ras/intel/xeon_pcu_ras/XeonPcuRasRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_pcu_ras/tests/XeonPcuRasTest.cpp";
        }
        objective { verify requirement req : PcuAliasLeaf; }
    }
}
