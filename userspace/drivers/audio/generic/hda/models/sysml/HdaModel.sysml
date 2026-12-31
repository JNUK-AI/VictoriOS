package HdaStandards {
    doc /* Normative hardware standards catalogue for userspace/drivers/audio/generic/hda. */
    private import ScalarValues::*;

    item def NormativeSpecification {
        doc /* Metadata record describing an authoritative audio controller specification. */
        attribute identifier : String;
        attribute title : String;
        attribute version : String;
        attribute uri : String;
    }

    item HdaSpec10a : NormativeSpecification {
        doc /* Intel High Definition Audio Specification Revision 1.0a. */
        :>> identifier = "High Definition Audio Specification";
        :>> title = "High Definition Audio Specification";
        :>> version = "Rev. 1.0a";
        :>> uri = "https://www.intel.com/content/dam/www/public/us/en/documents/product-specifications/high-definition-audio-specification.pdf";
    }
}

package HdaTypes {
    doc /* Lifecycle and safety profile types for the generic HD Audio driver. */
    private import ScalarValues::*;

    enum def ControllerState {
        doc /* Lifecycle states for one HD Audio controller instance. */
        enum uninitialized;
        enum resetting;
        enum ready;
        enum streaming;
        enum error;
    }

    attribute def HdaProfile {
        doc /* Runtime safety flags governing PCI identity, BAR decoding, DMA, and isolation. */
        attribute lifecycle_state : ControllerState;
        attribute class_supported : Boolean;
        attribute bar_valid : Boolean;
        attribute dma_bounded : Boolean;
        attribute verb_valid : Boolean;
        attribute cap_confined : Boolean;
    }
}

package HdaRequirements {
    doc /* Scoped requirements governing userspace/drivers/audio/generic/hda. */
    private import HdaTypes::*;
    private import HdaStandards::*;
    private import VictoriosNormativeRef::*;

    requirement def <'VICTORIOS-DRV-HDA-001'> HdaDiscoveryReq {
        doc /* The driver shall validate HDA class identity, 64-bit BAR0 alignment, and command masking. */
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        subject profile : HdaProfile;
        require constraint {
            profile.class_supported and profile.bar_valid
        }
    }

    requirement def <'VICTORIOS-DRV-HDA-001-01'> HdaIdConstantsLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        doc /* The types header shall declare HDA PCI class codes and aperture sizes. */
    }

    requirement def <'VICTORIOS-DRV-HDA-001-02'> HdaPciOffsetsLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        doc /* The types header shall declare PCI configuration offsets and command masks. */
    }

    requirement def <'VICTORIOS-DRV-HDA-001-03'> HdaDeviceInfoLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        doc /* The types header shall define a fixed-size record holding discovered HDA coordinates. */
    }

    requirement def <'VICTORIOS-DRV-HDA-001-04'> HdaDiscoveryImplLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        doc /* The types implementation shall validate class codes and decode 64-bit BAR0 addresses. */
    }

    requirement def <'VICTORIOS-DRV-HDA-002'> HdaVerbAndDmaSafetyReq {
        doc /* The driver shall validate codec verbs, audio formats, and 128 B aligned DMA rings. */
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.6 / 4.4";
            normType = "shall";
        }
        subject profile : HdaProfile;
        require constraint {
            profile.dma_bounded and profile.verb_valid
        }
    }

    requirement def <'VICTORIOS-DRV-HDA-002-01'> HdaRegOffsetsLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.3";
            normType = "shall";
        }
        doc /* The types header shall declare global, CORB, RIRB, and stream register offsets. */
    }

    requirement def <'VICTORIOS-DRV-HDA-002-02'> HdaBitmasksLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.3";
            normType = "shall";
        }
        doc /* The types header shall declare GCAP, GCTL, CORB, RIRB, and stream bitmasks. */
    }

    requirement def <'VICTORIOS-DRV-HDA-002-03'> HdaBdlStructLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.6.3";
            normType = "shall";
        }
        doc /* The types header shall define a packed 16-byte buffer descriptor list entry. */
    }

    requirement def <'VICTORIOS-DRV-HDA-002-04'> HdaStatusEnumLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 4.2";
            normType = "shall";
        }
        doc /* The types header shall enumerate typed outcome codes for HDA operations. */
    }

    requirement def <'VICTORIOS-DRV-HDA-002-05'> HdaValidatorsImplLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.7 / 4.4";
            normType = "shall";
        }
        doc /* The types implementation shall encode verbs, audio formats, and check DMA bounds. */
    }

    requirement def <'VICTORIOS-DRV-HDA-002-06'> HdaRirbStreamOffsetsLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.3";
            normType = "shall";
        }
        doc /* The types header shall declare RIRB and stream descriptor register offsets. */
    }

    requirement def <'VICTORIOS-DRV-HDA-002-07'> HdaRirbCorrelationLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.6.2";
            normType = "shall";
        }
        doc /* The types module shall validate RIRB codec address and unsolicited flags. */
    }

    requirement def <'VICTORIOS-DRV-HDA-003'> HdaDriverOpsReq {
        doc /* The driver shall perform bounded reset, verb exchange, and output stream control. */
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 4.3 / 4.5";
            normType = "shall";
        }
        subject profile : HdaProfile;
        require constraint {
            profile.bar_valid and profile.dma_bounded and profile.verb_valid
        }
    }

    requirement def <'VICTORIOS-DRV-HDA-003-01'> HdaProbeLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        doc /* The driver header shall probe Intel and AMD HDA devices across reachable PCI buses. */
    }

    requirement def <'VICTORIOS-DRV-HDA-003-02'> HdaInitLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 4.3";
            normType = "shall";
        }
        doc /* The driver header shall reset the link and initialise CORB and RIRB DMA rings. */
    }

    requirement def <'VICTORIOS-DRV-HDA-003-03'> HdaVerbAndStreamLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 4.4 / 4.5";
            normType = "shall";
        }
        doc /* The driver header shall send bounded codec verbs, cache output run state, and control output streams. */
    }

    requirement def <'VICTORIOS-DRV-HDA-003-04'> HdaPrivateHelpersLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 4.3";
            normType = "shall";
        }
        doc /* The driver header shall isolate reset, ring setup, and interrupt helpers. */
    }

    requirement def <'VICTORIOS-DRV-HDA-003-05'> HdaUnsolQueueLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.6.2 / 4.4.2";
            normType = "shall";
        }
        doc /* The driver header shall queue unsolicited RIRB entries and drain stale responses. */
    }

    requirement def <'VICTORIOS-DRV-HDA-003-06'> HdaPcmStreamEngineLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.3.35 / 7.3.3";
            normType = "shall";
        }
        doc /* The PCM stream header shall configure codec output paths and submit bounded BDL audio frames with two-chunk ring wrap copies. */
    }

    requirement def <'VICTORIOS-DRV-HDA-004'> HdaRing3IsoReq {
        doc /* The Ring-3 adapter shall map HDA MMIO and DMA solely via kernel capabilities. */
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        subject profile : HdaProfile;
        require constraint {
            profile.cap_confined
        }
    }

    requirement def <'VICTORIOS-DRV-HDA-004-01'> HdaCapSlotsLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall declare fixed capability slots for HDA frames. */
    }

    requirement def <'VICTORIOS-DRV-HDA-004-02'> HdaMapAdapterLeaf {
        @NormativeRef {
            'standard' = "High Definition Audio Specification";
            volume = "Rev. 1.0a";
            clause = "Sec. 3.1";
            normType = "shall";
        }
        doc /* The Ring-3 adapter shall map device frames and query physical DMA addresses safely. */
    }

    dependency hda_001_std from HdaDiscoveryReq to HdaSpec10a;
    dependency hda_002_std from HdaVerbAndDmaSafetyReq to HdaSpec10a;
    dependency hda_003_std from HdaDriverOpsReq to HdaSpec10a;
    dependency hda_004_std from HdaRing3IsoReq to HdaSpec10a;
}

package HdaBlocks {
    doc /* Structural contract for the freestanding generic HD Audio driver. */
    private import HdaTypes::*;
    private import HdaRequirements::*;

    part def HdaController {
        doc /* Freestanding Ring-3 shared Intel and AMD HD Audio controller driver. */
        attribute profile : HdaProfile;
        assert satisfy requirement req001 : HdaDiscoveryReq by profile;
        assert satisfy requirement req002 : HdaVerbAndDmaSafetyReq by profile;
        assert satisfy requirement req003 : HdaDriverOpsReq by profile;
        assert satisfy requirement req004 : HdaRing3IsoReq by profile;
    }
}

package HdaVerification {
    doc /* Verification trace records for userspace/drivers/audio/generic/hda requirements. */
    private import HdaRequirements::*;
    private import VictoriosNormativeRef::*;

    verification def VerifyHda001 {
        doc /* Parent trace for VICTORIOS-DRV-HDA-001 discovery requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-001";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp, userspace/drivers/audio/generic/hda/src/HdaTypes.cpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaDiscoveryReq;
        }
    }

    verification def VerifyHda002 {
        doc /* Parent trace for VICTORIOS-DRV-HDA-002 verb and DMA requirements. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-002";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp, userspace/drivers/audio/generic/hda/src/HdaTypes.cpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaVerbAndDmaSafetyReq;
        }
    }

    verification def VerifyHda003 {
        doc /* Parent trace for VICTORIOS-DRV-HDA-003 driver operations. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-003";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaDriver.hpp, userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaPcm.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaDriverOpsReq;
        }
    }

    verification def VerifyHda004 {
        doc /* Parent trace auditing Ring-3 capability-confined HDA mapping. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-004";
            subsystem = "hda";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaRing3IsoReq;
        }
    }

    verification def TraceHda00101 {
        doc /* Traces VICTORIOS-DRV-HDA-001-01 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-001-01";
            parentRequirementId = "VICTORIOS-DRV-HDA-001";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaIdConstantsLeaf;
        }
    }

    verification def TraceHda00102 {
        doc /* Traces VICTORIOS-DRV-HDA-001-02 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-001-02";
            parentRequirementId = "VICTORIOS-DRV-HDA-001";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaPciOffsetsLeaf;
        }
    }

    verification def TraceHda00103 {
        doc /* Traces VICTORIOS-DRV-HDA-001-03 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-001-03";
            parentRequirementId = "VICTORIOS-DRV-HDA-001";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaDeviceInfoLeaf;
        }
    }

    verification def TraceHda00104 {
        doc /* Traces VICTORIOS-DRV-HDA-001-04 to HdaTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-001-04";
            parentRequirementId = "VICTORIOS-DRV-HDA-001";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/src/HdaTypes.cpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaDiscoveryImplLeaf;
        }
    }

    verification def TraceHda00201 {
        doc /* Traces VICTORIOS-DRV-HDA-002-01 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-002-01";
            parentRequirementId = "VICTORIOS-DRV-HDA-002";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaRegOffsetsLeaf;
        }
    }

    verification def TraceHda00202 {
        doc /* Traces VICTORIOS-DRV-HDA-002-02 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-002-02";
            parentRequirementId = "VICTORIOS-DRV-HDA-002";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaBitmasksLeaf;
        }
    }

    verification def TraceHda00203 {
        doc /* Traces VICTORIOS-DRV-HDA-002-03 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-002-03";
            parentRequirementId = "VICTORIOS-DRV-HDA-002";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaBdlStructLeaf;
        }
    }

    verification def TraceHda00204 {
        doc /* Traces VICTORIOS-DRV-HDA-002-04 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-002-04";
            parentRequirementId = "VICTORIOS-DRV-HDA-002";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaStatusEnumLeaf;
        }
    }

    verification def TraceHda00205 {
        doc /* Traces VICTORIOS-DRV-HDA-002-05 to HdaTypes.cpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-002-05";
            parentRequirementId = "VICTORIOS-DRV-HDA-002";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/src/HdaTypes.cpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaValidatorsImplLeaf;
        }
    }

    verification def TraceHda00206 {
        doc /* Traces VICTORIOS-DRV-HDA-002-06 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-002-06";
            parentRequirementId = "VICTORIOS-DRV-HDA-002";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaRirbStreamOffsetsLeaf;
        }
    }

    verification def TraceHda00301 {
        doc /* Traces VICTORIOS-DRV-HDA-003-01 to HdaDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-003-01";
            parentRequirementId = "VICTORIOS-DRV-HDA-003";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaDriver.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaProbeLeaf;
        }
    }

    verification def TraceHda00302 {
        doc /* Traces VICTORIOS-DRV-HDA-003-02 to HdaDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-003-02";
            parentRequirementId = "VICTORIOS-DRV-HDA-003";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaDriver.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaInitLeaf;
        }
    }

    verification def TraceHda00303 {
        doc /* Traces VICTORIOS-DRV-HDA-003-03 to HdaDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-003-03";
            parentRequirementId = "VICTORIOS-DRV-HDA-003";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaDriver.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaVerbAndStreamLeaf;
        }
    }

    verification def TraceHda00304 {
        doc /* Traces VICTORIOS-DRV-HDA-003-04 to HdaDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-003-04";
            parentRequirementId = "VICTORIOS-DRV-HDA-003";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaDriver.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaPrivateHelpersLeaf;
        }
    }

    verification def TraceHda00401 {
        doc /* Traces VICTORIOS-DRV-HDA-004-01 to HdaRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-004-01";
            parentRequirementId = "VICTORIOS-DRV-HDA-004";
            subsystem = "hda";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaCapSlotsLeaf;
        }
    }

    verification def TraceHda00402 {
        doc /* Traces VICTORIOS-DRV-HDA-004-02 to HdaRing3Adapter.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-004-02";
            parentRequirementId = "VICTORIOS-DRV-HDA-004";
            subsystem = "hda";
            status = "audited_tcb";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaRing3Adapter.hpp";
            smtProof = "";
            bmcProof = "";
            tlaModel = "";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaMapAdapterLeaf;
        }
    }

    verification def TraceHda00207 {
        doc /* Traces VICTORIOS-DRV-HDA-002-07 to HdaTypes.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-002-07";
            parentRequirementId = "VICTORIOS-DRV-HDA-002";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaTypes.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaRirbCorrelationLeaf;
        }
    }

    verification def TraceHda00305 {
        doc /* Traces VICTORIOS-DRV-HDA-003-05 to HdaDriver.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-003-05";
            parentRequirementId = "VICTORIOS-DRV-HDA-003";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaDriver.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaUnsolQueueLeaf;
        }
    }

    verification def TraceHda00306 {
        doc /* Traces VICTORIOS-DRV-HDA-003-06 to HdaPcm.hpp. */
        @VerificationTrace {
            requirementId = "VICTORIOS-DRV-HDA-003-06";
            parentRequirementId = "VICTORIOS-DRV-HDA-003";
            subsystem = "hda";
            status = "verified";
            targetPhase = "Phase 5";
            component = "userspace/drivers/audio/generic/hda/include/audio/generic/hda/HdaPcm.hpp";
            smtProof = "userspace/drivers/audio/generic/hda/verification/smt/hda_proof.py";
            bmcProof = "userspace/drivers/audio/generic/hda/verification/bmc/hda_bmc.cpp";
            tlaModel = "userspace/drivers/audio/generic/hda/verification/tla/Hda.tla";
            runtimeTest = "userspace/drivers/audio/generic/hda/tests/HdaTest.cpp";
        }
        objective {
            verify requirement req : HdaPcmStreamEngineLeaf;
        }
    }
}
