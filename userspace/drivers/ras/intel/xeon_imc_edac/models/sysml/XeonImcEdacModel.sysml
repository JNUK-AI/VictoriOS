package XeonImcEdacStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/ras/intel/xeon_imc_edac. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item IntelXeonE5V4Vol2 : NormativeSpecification {
        doc /* Intel Xeon E5 v4 Datasheet Volume 2 defining IMC TAD, ECC, and thermal registers. */
        :>> identifier = "Intel Xeon E5 v4 Datasheet Vol. 2";
        :>> title = "Intel Xeon Processor E5 v4 Product Family Datasheet, Volume 2";
        :>> version = "Doc. 333810";
        :>> uri = "https://www.intel.com/content/www/us/en/design/resource-design-center.html";
    }
}

package XeonImcEdacTypes {
    doc /* Lifecycle and safety profile types for the Intel Xeon IMC EDAC driver. */
    private import ScalarValues::*;

    enum def ImcEdacState {
        doc /* Lifecycle states for one Xeon IMC EDAC monitor instance. */
        enum uninitialised;
        enum ready;
        enum degraded;
        enum error;
    }

    attribute def XeonImcEdacProfile {
        doc /* Runtime safety flags governing TAD decoding, ECC counting, and thermal alarms. */
        attribute lifecycle_state : ImcEdacState;
        attribute bdf_valid : Boolean;
        attribute tad_bounded : Boolean;
        attribute ecc_decoded : Boolean;
        attribute cap_confined : Boolean;
    }
}

package XeonImcEdacRequirements {
    doc /* Scoped requirements governing userspace/drivers/ras/intel/xeon_imc_edac. */
    private import XeonImcEdacTypes::*;
    private import XeonImcEdacStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-001'> ImcEdacInitReq {
        doc /* The driver shall identify Broadwell-EP IMC functions and declare register layouts. */
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "IMC PCI Functions";
            normType = "shall";
        }
        subject profile : XeonImcEdacProfile;
        require constraint {
            profile.bdf_valid
        }
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-001-01'> ImcIdsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "IMC Device IDs";
            normType = "shall";
        }
        doc /* The types header shall declare MC0 and MC1 vendor and device identifiers. */
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-001-02'> ImcRegsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "IMC Register Offsets";
            normType = "shall";
        }
        doc /* The types header shall declare TAD, CORRERRCNT, and DIMM temperature offsets. */
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-001-03'> ImcRecordsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "EDAC Fault Records";
            normType = "shall";
        }
        doc /* The types header shall declare status codes, metadata, and IMC fault reports. */
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-001-04'> ImcDecodersLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "TAD and ECC Decoding";
            normType = "shall";
        }
        doc /* The types source shall decode IMC IDs, TAD interleaves, ECC counters, and DIMM thermals. */
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-002'> ImcEdacOpsReq {
        doc /* The driver shall scan memory channels safely to report ECC or thermal faults. */
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Channel Error Monitoring";
            normType = "shall";
        }
        subject profile : XeonImcEdacProfile;
        require constraint {
            profile.tad_bounded and profile.ecc_decoded
        }
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-002-01'> ImcProbeLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "IMC Discovery";
            normType = "shall";
        }
        doc /* The driver shall probe MC0 and MC1 functions with bounded BDF validation. */
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-002-02'> ImcScanLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "ECC Counter Read";
            normType = "shall";
        }
        doc /* The driver shall read corrected error counts and DIMM thermal status per channel. */
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-002-03'> ImcClearLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "ECC Counter Reset";
            normType = "shall";
        }
        doc /* The driver shall clear latched ECC overflow counters cleanly on request. */
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-003'> ImcRing3Req {
        doc /* The Ring-3 adapter shall map ECAM apertures solely via kernel capability slots. */
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "TCB Isolation";
            normType = "shall";
        }
        subject profile : XeonImcEdacProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-003-01'> ImcCapLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Capability Mapping";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall confine ECAM mappings to capability slots. */
    }

    requirement def <'VICTORIOS-DRV-XEONIMCEDAC-003-02'> ImcAliasLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Ring-3 Binding";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall bind the controller alias to volatile MMIO. */
    }
}

package XeonImcEdacBlocks {
    doc /* Architectural block definitions for userspace/drivers/ras/intel/xeon_imc_edac. */
    private import XeonImcEdacTypes::*;

    part def XeonImcEdacController {
        doc /* Freestanding Intel Xeon E5 v4 IMC EDAC and DIMM thermal monitoring driver. */
        attribute lifecycle_state : ImcEdacState;
    }
}

package XeonImcEdacVerification {
    doc /* Verification trace records for userspace/drivers/ras/intel/xeon_imc_edac. */
    private import XeonImcEdacRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyImcEdac001 {
        doc /* Parent trace for VICTORIOS-DRV-XEONIMCEDAC-001. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-001";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacTypes.hpp, userspace/drivers/ras/intel/xeon_imc_edac/src/XeonImcEdacTypes.cpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcEdacInitReq; }
    }

    verification def TraceImc00101 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-001-01 to XeonImcEdacTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-001-01";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-001";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcIdsLeaf; }
    }

    verification def TraceImc00102 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-001-02 to XeonImcEdacTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-001-02";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-001";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcRegsLeaf; }
    }

    verification def TraceImc00103 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-001-03 to XeonImcEdacTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-001-03";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-001";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcRecordsLeaf; }
    }

    verification def TraceImc00104 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-001-04 to XeonImcEdacTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-001-04";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-001";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/src/XeonImcEdacTypes.cpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcDecodersLeaf; }
    }

    verification def VerifyImcEdac002 {
        doc /* Parent trace for VICTORIOS-DRV-XEONIMCEDAC-002. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-002";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcEdacOpsReq; }
    }

    verification def TraceImc00201 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-002-01 to XeonImcEdacDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-002-01";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-002";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcProbeLeaf; }
    }

    verification def TraceImc00202 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-002-02 to XeonImcEdacDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-002-02";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-002";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcScanLeaf; }
    }

    verification def TraceImc00203 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-002-03 to XeonImcEdacDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-002-03";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-002";
            subsystem = "xeon_imc_edac";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/smt/xeon_imc_edac_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_imc_edac/verification/bmc/xeon_imc_edac_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_imc_edac/verification/tla/XeonImcEdac.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcClearLeaf; }
    }

    verification def VerifyImcEdac003 {
        doc /* Parent trace auditing Ring-3 ECAM capability isolation. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-003";
            subsystem = "xeon_imc_edac";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcRing3Req; }
    }

    verification def TraceImc00301 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-003-01 to XeonImcEdacRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-003-01";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-003";
            subsystem = "xeon_imc_edac";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcCapLeaf; }
    }

    verification def TraceImc00302 {
        doc /* Traces VICTORIOS-DRV-XEONIMCEDAC-003-02 to Ring3XeonImcEdacController alias. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIMCEDAC-003-02";
            parentRequirementId = "VICTORIOS-DRV-XEONIMCEDAC-003";
            subsystem = "xeon_imc_edac";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_imc_edac/include/ras/intel/xeon_imc_edac/XeonImcEdacRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_imc_edac/tests/XeonImcEdacTest.cpp";
        }
        objective { verify requirement req : ImcAliasLeaf; }
    }
}
