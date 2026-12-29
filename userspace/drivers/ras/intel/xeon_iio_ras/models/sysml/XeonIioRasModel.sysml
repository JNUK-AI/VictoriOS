package XeonIioRasStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/ras/intel/xeon_iio_ras. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item IntelXeonE5V4Vol2 : NormativeSpecification {
        doc /* Intel Xeon E5 v4 Datasheet Volume 2 defining IIO global error registers. */
        :>> identifier = "Intel Xeon E5 v4 Datasheet Vol. 2";
        :>> title = "Intel Xeon Processor E5 v4 Product Family Datasheet, Volume 2";
        :>> version = "Doc. 333810";
        :>> uri = "https://www.intel.com/content/www/us/en/design/resource-design-center.html";
    }

    item PcieBaseSpec50 : NormativeSpecification {
        doc /* PCI Express Base Specification defining Extended Capabilities and AER. */
        :>> identifier = "PCI Express Base Specification";
        :>> title = "PCI Express Base Specification";
        :>> version = "Rev. 5.0";
        :>> uri = "https://pcisig.com/specifications";
    }
}

package XeonIioRasTypes {
    doc /* Lifecycle and safety profile types for the Intel Xeon IIO RAS driver. */
    private import ScalarValues::*;

    enum def IioRasState {
        doc /* Lifecycle states for one Xeon IIO RAS controller instance. */
        enum uninitialised;
        enum ready;
        enum faulted;
        enum cleared;
    }

    attribute def XeonIioRasProfile {
        doc /* Runtime safety flags governing IIO probing, attribution, and AER correlation. */
        attribute lifecycle_state : IioRasState;
        attribute bdf_valid : Boolean;
        attribute error_classified : Boolean;
        attribute rw1c_safe : Boolean;
        attribute cap_confined : Boolean;
    }
}

package XeonIioRasRequirements {
    doc /* Scoped requirements governing userspace/drivers/ras/intel/xeon_iio_ras. */
    private import XeonIioRasTypes::*;
    private import XeonIioRasStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-XEONIIORAS-001'> IioRasInitReq {
        doc /* The driver shall identify Intel Xeon E5 v4 IIO RAS functions and define register offsets. */
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "IIO Global Error Registers";
            normType = "shall";
        }
        subject profile : XeonIioRasProfile;
        require constraint {
            profile.bdf_valid
        }
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-001-01'> IioRasIdsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCI Device IDs";
            normType = "shall";
        }
        doc /* The types header shall declare Intel Xeon IIO RAS vendor, device, and class identifiers. */
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-001-02'> IioRasRegsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Global Error Offsets";
            normType = "shall";
        }
        doc /* The types header shall declare GFERRST, GNERRST, GSYSST, and VT-d error register offsets. */
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-001-03'> IioRasRecordsLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Fault Classification Records";
            normType = "shall";
        }
        doc /* The types header shall declare severity enums, root-cause enums, and fault records. */
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-001-04'> IioRasDecodersLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Error Classification";
            normType = "shall";
        }
        doc /* The types source shall implement device matching and IIO fault classification helpers. */
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-002'> IioRasOpsReq {
        doc /* The driver shall probe 00:05.2, correlate PCIe AER snapshots, and clear errors safely. */
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Rev. 5.0";
            clause = "Sec. 7.8.4";
            normType = "shall";
        }
        subject profile : XeonIioRasProfile;
        require constraint {
            profile.error_classified and profile.rw1c_safe
        }
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-002-01'> IioRasProbeLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "PCI Configuration Access";
            normType = "shall";
        }
        doc /* The driver shall probe BDF coordinates with strict device and function bounds checks. */
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-002-02'> IioRasAttrLeaf {
        @NormativeRef {
            'standard' = "PCI Express Base Specification";
            volume = "Rev. 5.0";
            clause = "Sec. 7.8.4";
            normType = "shall";
        }
        doc /* The driver shall snapshot IIO global error registers and correlate root-port AER status. */
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-002-03'> IioRasClearLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Sticky Error Clear";
            normType = "shall";
        }
        doc /* The driver shall clear latched IIO and AER status bits via write-one-to-clear operations. */
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-003'> IioRasRing3Req {
        doc /* The Ring-3 adapter shall map ECAM apertures solely via kernel capability slots. */
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "TCB Isolation";
            normType = "shall";
        }
        subject profile : XeonIioRasProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-003-01'> IioRasCapLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Capability Mapping";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall confine ECAM mappings to capability slots. */
    }

    requirement def <'VICTORIOS-DRV-XEONIIORAS-003-02'> IioRasAliasLeaf {
        @NormativeRef {
            'standard' = "Intel Xeon E5 v4 Datasheet Vol. 2";
            volume = "Doc. 333810";
            clause = "Ring-3 Binding";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall bind the controller alias to volatile MMIO. */
    }
}

package XeonIioRasBlocks {
    doc /* Architectural block definitions for userspace/drivers/ras/intel/xeon_iio_ras. */
    private import XeonIioRasTypes::*;

    part def XeonIioRasController {
        doc /* Freestanding Intel Xeon E5 v4 IIO RAS and PCIe AER fault-attribution controller. */
        attribute lifecycle_state : IioRasState;
    }
}

package XeonIioRasVerification {
    doc /* Verification trace records for userspace/drivers/ras/intel/xeon_iio_ras. */
    private import XeonIioRasRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyIioRas001 {
        doc /* Parent trace for VICTORIOS-DRV-XEONIIORAS-001. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-001";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasTypes.hpp, userspace/drivers/ras/intel/xeon_iio_ras/src/XeonIioRasTypes.cpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasInitReq; }
    }

    verification def TraceIioRas00101 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-001-01 to XeonIioRasTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-001-01";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-001";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasIdsLeaf; }
    }

    verification def TraceIioRas00102 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-001-02 to XeonIioRasTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-001-02";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-001";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasRegsLeaf; }
    }

    verification def TraceIioRas00103 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-001-03 to XeonIioRasTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-001-03";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-001";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasTypes.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasRecordsLeaf; }
    }

    verification def TraceIioRas00104 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-001-04 to XeonIioRasTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-001-04";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-001";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/src/XeonIioRasTypes.cpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasDecodersLeaf; }
    }

    verification def VerifyIioRas002 {
        doc /* Parent trace for VICTORIOS-DRV-XEONIIORAS-002. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-002";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasOpsReq; }
    }

    verification def TraceIioRas00201 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-002-01 to XeonIioRasDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-002-01";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-002";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasProbeLeaf; }
    }

    verification def TraceIioRas00202 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-002-02 to XeonIioRasDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-002-02";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-002";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasAttrLeaf; }
    }

    verification def TraceIioRas00203 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-002-03 to XeonIioRasDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-002-03";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-002";
            subsystem = "xeon_iio_ras";
            status = "verified";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasDriver.hpp";
            smtProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/smt/xeon_iio_ras_proof.py";
            bmcProof = "userspace/drivers/ras/intel/xeon_iio_ras/verification/bmc/xeon_iio_ras_bmc.cpp";
            tlaModel = "userspace/drivers/ras/intel/xeon_iio_ras/verification/tla/XeonIioRas.tla";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasClearLeaf; }
    }

    verification def VerifyIioRas003 {
        doc /* Parent trace auditing Ring-3 ECAM capability isolation. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-003";
            subsystem = "xeon_iio_ras";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasRing3Req; }
    }

    verification def TraceIioRas00301 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-003-01 to XeonIioRasRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-003-01";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-003";
            subsystem = "xeon_iio_ras";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasCapLeaf; }
    }

    verification def TraceIioRas00302 {
        doc /* Traces VICTORIOS-DRV-XEONIIORAS-003-02 to Ring3XeonIioRasController alias. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-XEONIIORAS-003-02";
            parentRequirementId = "VICTORIOS-DRV-XEONIIORAS-003";
            subsystem = "xeon_iio_ras";
            status = "audited_tcb";
            targetPhase = "Phase B";
            component = "userspace/drivers/ras/intel/xeon_iio_ras/include/ras/intel/xeon_iio_ras/XeonIioRasRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/ras/intel/xeon_iio_ras/tests/XeonIioRasTest.cpp";
        }
        objective { verify requirement req : IioRasAliasLeaf; }
    }
}
